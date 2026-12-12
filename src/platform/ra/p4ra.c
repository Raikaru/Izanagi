/* RetroAchievements, Casual mode: the player integration (include/p4pc/p4ra.h, docs/platform/retroachievements.md). */
#include "p4pc/p4ra.h"
#include "p4pc/settings.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "p4pc/build_id.h"
#include "p4pc/dt.h"
#include "p4pc/game_mode.h"
#include "p4pc/hostpath.h"
#include "p4pc/mod_fidelity.h"
#include "p4pc/mods.h"
#include "p4pc/os.h"
#include "p4pc/packages.h"
#include "p4pc/packs.h"
#include "../config/p4cfg.h"
#include "../pad/pad_sdl.h"
#include "p4ra_core.h"
#include "p4ra_ctl.h"
#include "p4ra_page.h"
#include "p4ra_gate.h"
#include "p4ra_net.h"
#include "p4ra_ui.h"
#include "p4rl.h"

#if defined(_WIN32)
#include <io.h>
#include <windows.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

int p4_ra_active;

static P4RaCore *sCore;
static int sRaOn;                 /* RetroAchievements evaluates (the client exists and the player has it on); p4_ra_active is this or Recomp Achievements running */
static SDL_Mutex *sLock;          /* the core is single threaded: a game update, the idle pump of a stalled game and the Config's controls never overlap */
static uint64_t sLastRunNs;       /* the last time the core ran (an update or an idle pass) */
static int sTitleSeen;            /* the title screen's task existed at the last look (a rising edge is "the game went back to the title") */
static unsigned sTitleLook;

extern void *kwlnTaskGetTaskByName(const void *name);

static void host_log(void *user, const char *message)
{
    (void)user;
    fprintf(stderr, "%s\n", message);
}

static void host_notice(void *user, const P4RaNotice *notice)
{
    (void)user;
    p4ra_ui_push(notice);
}

static const char *os_name(void)
{
#if defined(_WIN32)
    return "Windows";
#elif defined(__APPLE__)
    return "macOS";
#elif defined(__ANDROID__)
    return "Android";
#else
    return "Linux";
#endif
}

static void user_agent_base(char *out, size_t cap)
{
    const char *version = p4_build_version();

    if (version[0] == 'v') {
        version++;
    }
    snprintf(out, cap, "Izanagi/%s (%s)", version[0] != '\0' ? version : p4_build_id(), os_name());
}

/* The mod policy (p4ra_gate.h): how many staged mods / packs can change the game, and whether the bundled Hard mode is one. A package whose capability claims say
 * "cosmetic only" (a cosmetic claim and no files, script, semantic, table or native claim) does not count. */
static void classify_packages(unsigned *gameplay_mods, unsigned *gameplay_packs, unsigned *cosmetic, int *hard_mode)
{
    size_t i;

    *gameplay_mods = *gameplay_packs = *cosmetic = 0;
    *hard_mode = 0;
    for (i = 0; i < p4_packages_count(); i++) {
        const P4PackageInfo *info = p4_packages_info(i);
        const P4PackageProvider *provider = p4_packages_provider(i);

        if (info == NULL || provider == NULL) {
            (*gameplay_mods)++; /* unknown: counts as changing the game */
            continue;
        }
        if (p4ra_gate_claims_cosmetic_only(p4_package_provider_claims(provider))) {
            (*cosmetic)++;
            continue;
        }
        if (info->kind == P4_PACKAGE_ENGINE_PACK) {
            (*gameplay_packs)++;
        } else {
            (*gameplay_mods)++;
            if (strcmp(info->id, "p4pc.hardmode") == 0) {
                *hard_mode = 1;
            }
        }
    }
}

static int supported_os(void)
{
#if defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE
    return 0; /* no transport on iOS yet (Android has one: p4ra_net.c) */
#else
    return 1;
#endif
}

/* ---- the run's state ---------------------------------------------------------------------------------------------------------------------- */

static struct {
    int initialised;      /* p4ra_init ran (a player run) */
    int enabled;          /* [retroachievements] enabled */
    int blocked;          /* refused for this run */
    char reason[160];
    char iso[1100];       /* the player's disc image */
    char user[64];        /* stored user name (the token is read when needed and never kept) */
    char failure[160];
    int exit_hook;
    unsigned revision;
} R;

static void touch(void)
{
    R.revision++;
}

/* The update loop calls p4_ra_after_update while either achievement system runs: RetroAchievements (sRaOn) or Recomp Achievements (p4rl_active). */
static void refresh_active(void)
{
    p4_ra_active = sRaOn || p4rl_active();
}

static void say_player(const char *text)
{
    if (p4_settings_active()) {
        p4_settings_message(text);
    }
}

static const char *short_reason(const char *reason)
{
    if (strstr(reason, "Golden") != NULL) {
        return "Off in Golden mode";
    }
    if (strstr(reason, "Hard mode") != NULL) {
        return "Off in Hard mode";
    }
    if (strstr(reason, "mods") != NULL) {
        return "Off while mods are on";
    }
    if (strstr(reason, "packs") != NULL) {
        return "Off while packs are on";
    }
    if (strstr(reason, "harness") != NULL || strstr(reason, "scripted") != NULL) {
        return "Off in test runs";
    }
    if (strstr(reason, "platform") != NULL) {
        return "Not available here yet";
    }
    return "Off for this run";
}

void p4ra_ctl_info(P4RaPageInfo *out)
{
    const P4RaStats *s;

    memset(out, 0, sizeof *out);
    out->enabled = R.enabled;
    out->blocked = R.blocked;
    snprintf(out->reason, sizeof out->reason, "%s", R.blocked ? R.reason : "");
    snprintf(out->reason_short, sizeof out->reason_short, "%s", R.blocked ? short_reason(R.reason) : "");
    snprintf(out->failure, sizeof out->failure, "%s", R.failure);
    if (R.blocked) {
        out->state = P4RA_STATE_BLOCKED;
    } else if (!R.enabled) {
        out->state = P4RA_STATE_OFF;
    } else if (sCore == NULL) {
        out->state = P4RA_STATE_SIGNED_OUT;
    } else {
        s = p4ra_core_stats(sCore);
        snprintf(out->user, sizeof out->user, "%s", s->user);
        snprintf(out->game, sizeof out->game, "%s", s->game_title);
        out->achievements = s->achievements;
        out->unlocked = s->achievements_unlocked;
        out->points = s->points;
        out->points_unlocked = s->points_unlocked;
        switch (p4ra_core_status(sCore)) {
        case P4RA_STATUS_SIGNING_IN:
            out->state = P4RA_STATE_SIGNING_IN;
            break;
        case P4RA_STATUS_SIGNED_IN:
            out->state = P4RA_STATE_SIGNED_IN;
            break;
        case P4RA_STATUS_LOADING:
            out->state = P4RA_STATE_LOADING;
            break;
        case P4RA_STATUS_ACTIVE:
            out->state = P4RA_STATE_ACTIVE;
            break;
        case P4RA_STATUS_NO_GAME:
            out->state = P4RA_STATE_NO_SET;
            break;
        default:
            out->state = P4RA_STATE_SIGNED_OUT;
            break;
        }
    }
    /* the revision moves with everything the page shows */
    out->revision = R.revision * 31u + (unsigned)out->state * 7u + out->unlocked * 131u + (unsigned)(out->failure[0] != '\0') + (unsigned)(out->user[0] != '\0') * 3u;
}

void p4ra_status_line(char *buffer, unsigned capacity)
{
    P4RaPageInfo info;

    if (capacity == 0) {
        return;
    }
    p4ra_ctl_info(&info);
    switch (info.state) {
    case P4RA_STATE_OFF:
        snprintf(buffer, capacity, "off");
        break;
    case P4RA_STATE_BLOCKED:
        snprintf(buffer, capacity, "off: %s", info.reason);
        break;
    case P4RA_STATE_ACTIVE:
        snprintf(buffer, capacity, "%s: %u of %u achievements", info.user, info.unlocked, info.achievements);
        break;
    case P4RA_STATE_NO_SET:
        snprintf(buffer, capacity, "%s: no set for this copy", info.user);
        break;
    case P4RA_STATE_SIGNED_OUT:
        snprintf(buffer, capacity, "signed out");
        break;
    default:
        snprintf(buffer, capacity, "signing in or loading");
        break;
    }
}

/* The process is leaving: an unlock earned in the last moments is still being sent. Give the requests in flight up to 4 s to be answered, then stop the worker. */
static void shutdown_ra(void)
{
    unsigned waited;

    if (sCore != NULL) {
        for (waited = 0; waited < 4000u && p4ra_core_pending(sCore) != 0; waited += 20) {
            p4ra_core_tick(sCore, 0);
            SDL_Delay(20);
        }
        p4ra_core_tick(sCore, 0);
    }
    p4ra_net_stop();
    p4rl_stop();
}

static void ensure_exit_hook(void)
{
    if (!R.exit_hook) {
        R.exit_hook = 1;
        atexit(shutdown_ra);
    }
}

/* Creates the client (once per run) and starts evaluating. Signs in with the stored token and loads the set when there is one; otherwise it waits for the Config page's sign-in. */
static int start_core(void)
{
    char token[160];
    char base[96];
    P4RaConfig config;
    int have_token;

    if (sCore != NULL) {
        sRaOn = 1;
        refresh_active();
        return 0;
    }
    memset(&config, 0, sizeof config);
    user_agent_base(base, sizeof base);
    config.user_agent_base = base;
    p4ra_net_transport(&config.transport);
    config.on_notice = host_notice;
    config.on_log = host_log;
    sCore = p4ra_core_create(&config);
    if (sCore == NULL) {
        fprintf(stderr, "p4ra: could not create the RetroAchievements client\n");
        return -1;
    }
    have_token = p4cfg_ra_token(token, sizeof token) == 1 && R.user[0] != '\0';
    if (have_token) {
        if (p4ra_core_login_token(sCore, R.user, token) != 0 || (R.iso[0] != '\0' && p4ra_core_load_iso(sCore, R.iso) != 0)) {
            fprintf(stderr, "p4ra: could not start\n");
        }
    }
    memset(token, 0, sizeof token);
    if (sLock == NULL) {
        sLock = SDL_CreateMutex();
    }
    sLastRunNs = p4_os_now_ns();
    ensure_exit_hook();
    p4pc_pad_idle_hook = p4_ra_idle_pump;
    sRaOn = 1;
    refresh_active();
    {
        char agent[200];

        p4ra_core_user_agent(sCore, agent, sizeof agent);
        fprintf(stderr, "p4ra: on, Casual mode, %s%s, User-Agent %s\n", have_token ? "user " : "not signed in", have_token ? R.user : "", agent);
    }
    touch();
    return 0;
}

int p4ra_ctl_set_enabled(int on)
{
    const P4CfgChange change = {"retroachievements.enabled", on ? "1" : "0"};

    if (!R.initialised || (on && R.blocked)) {
        return -1;
    }
    if (p4cfg_set_batch(&change, 1) != 0) {
        return -1;
    }
    R.enabled = on != 0;
    if (on) {
        if (start_core() != 0) {
            return -1;
        }
    } else {
        /* off: the client stays (it may hold an unlock still being sent) but nothing evaluates, no popup shows, the update loop skips it */
        sRaOn = 0;
        refresh_active();
        p4ra_ui_release();
    }
    touch();
    return 0;
}

static void sign_in_done(void *user_data, int ok, const char *user, const char *token, const char *message)
{
    (void)user_data;
    if (!ok) {
        snprintf(R.failure, sizeof R.failure, "%s", message != NULL && message[0] != '\0' ? message : "Sign-in failed");
        say_player("Sign-in failed. See the status line.");
        touch();
        return;
    }
    {
        const P4CfgChange changes[] = {{"retroachievements.user", user}, {"retroachievements.token", token}, {"retroachievements.enabled", "1"}};

        if (p4cfg_set_batch(changes, sizeof changes / sizeof changes[0]) != 0) {
            snprintf(R.failure, sizeof R.failure, "Signed in, but the settings file could not be written");
            say_player("Signed in, but the sign-in could not be saved.");
        } else {
            R.failure[0] = '\0';
            say_player("Signed in to RetroAchievements.");
        }
    }
    snprintf(R.user, sizeof R.user, "%s", user);
    R.enabled = 1;
    if (R.iso[0] != '\0') {
        (void)p4ra_core_load_iso(sCore, R.iso);
    }
    touch();
}

int p4ra_ctl_sign_in(const char *user, const char *password)
{
    int rc;

    if (!R.initialised || R.blocked) {
        return -1;
    }
    if (user == NULL || user[0] == '\0' || password == NULL || password[0] == '\0') {
        snprintf(R.failure, sizeof R.failure, "Enter a user name and a password first");
        touch();
        return -1;
    }
    if (start_core() != 0) {
        snprintf(R.failure, sizeof R.failure, "Could not start the RetroAchievements client");
        touch();
        return -1;
    }
    SDL_LockMutex(sLock);
    p4ra_core_logout(sCore); /* a sign-in in flight or an earlier user goes away first */
    R.failure[0] = '\0';
    R.enabled = 1;
    sRaOn = 1;
    refresh_active();
    rc = p4ra_core_login_password(sCore, user, password, sign_in_done, NULL);
    SDL_UnlockMutex(sLock);
    touch();
    return rc;
}

void p4ra_ctl_sign_out(void)
{
    const P4CfgChange changes[] = {{"retroachievements.user", ""}, {"retroachievements.token", ""}};

    if (!R.initialised) {
        return;
    }
    if (sCore != NULL) {
        SDL_LockMutex(sLock);
        p4ra_core_logout(sCore);
        SDL_UnlockMutex(sLock);
    }
    (void)p4cfg_set_batch(changes, sizeof changes / sizeof changes[0]);
    R.user[0] = '\0';
    R.failure[0] = '\0';
    p4ra_ui_release();
    touch();
}

int p4ra_ctl_list(P4RaListFn fn, void *user)
{
    int n;

    if (sCore == NULL) {
        return 0;
    }
    SDL_LockMutex(sLock);
    n = p4ra_core_list(sCore, fn, user);
    SDL_UnlockMutex(sLock);
    return n;
}

const char *p4ra_ctl_saved_user(void)
{
    return R.user;
}

/* Recomp Achievements (p4rl.c, docs/platform/recomp_achievements.md): the same gate as RetroAchievements (a player run, plain PS2, no Hard mode, no gameplay mod or pack,
 * not scripted), minus what only RetroAchievements needs (its sign-in and the disc, which the launcher's list does not use). It has no setting of its own: the launcher
 * decides by starting the game with a session. A refusal is told only when a launcher is there to be refused. */
static void start_recomp_achievements(const P4RaGateInput *run)
{
    P4RaGateInput gate = *run;
    const char *reason;
    const char *session = p4_host_getenv("RL_SESSION");
    const char *version = p4_build_version();
    int launcher_may_be_present = (session != NULL && session[0] != '\0');

#ifdef __ANDROID__
    launcher_may_be_present = 1; /* the launcher's session is an intent extra there, which only the library reads */
#endif
    gate.enabled = gate.has_user = gate.has_token = gate.has_disc = 1;
    reason = p4ra_gate_reason(&gate);
    if (reason != NULL && !launcher_may_be_present) {
        return;
    }
    if (reason != NULL) {
        (void)p4rl_start(reason, "izanagi", version);
        return;
    }
    if (p4rl_start(NULL, "izanagi", version)) {
        ensure_exit_hook();
        p4pc_save_loaded_hook = p4rl_save_loaded;
        refresh_active();
    }
}

void p4ra_init(const char *iso_path)
{
    P4RaGateInput gate;
    const char *reason;
    unsigned gameplay_mods, gameplay_packs, cosmetic;

    p4cfg_load();
    memset(&R, 0, sizeof R);
    if (iso_path == NULL || iso_path[0] == '\0') {
        iso_path = p4_host_getenv("P4PC_ISO");
    }
    snprintf(R.iso, sizeof R.iso, "%s", iso_path != NULL ? iso_path : "");
    snprintf(R.user, sizeof R.user, "%s", p4cfg_str("retroachievements.user", ""));
    R.enabled = p4cfg_int("retroachievements.enabled", 0) != 0;
    /* What no sign-in can change: the run itself. The credentials are not part of it (the Config page signs in), so the gate sees them as present. */
    memset(&gate, 0, sizeof gate);
    gate.enabled = 1;
    gate.player_run = p4cfg_player_run();
    gate.plain_ps2 = p4_game_mode() == P4_GAME_MODE_PS2;
    classify_packages(&gameplay_mods, &gameplay_packs, &cosmetic, &gate.hard_mode);
    gate.mods_staged = gameplay_mods != 0;
    gate.packs_staged = gameplay_packs != 0;
    if (cosmetic != 0 && R.enabled) {
        fprintf(stderr, "p4ra: %u cosmetic-only package%s do not block RetroAchievements\n", cosmetic, cosmetic == 1 ? "" : "s");
    }
    gate.scripted = p4_mod_witness_enabled() || p4_packages_automation_requested();
    gate.supported_os = supported_os();
    gate.has_user = gate.has_token = 1;
    gate.has_disc = R.iso[0] != '\0';
    reason = p4ra_gate_reason(&gate);
    if (reason != NULL) {
        R.blocked = 1;
        snprintf(R.reason, sizeof R.reason, "%s", reason);
    }
    R.initialised = 1;
    start_recomp_achievements(&gate);
    if (p4cfg_player_run()) {
        p4ra_page_register(); /* the Config page is there in every player run, so the player can see why it is off */
    }
    if (!R.enabled) {
        return; /* off: nothing to say, nothing to run */
    }
    if (R.blocked) {
        fprintf(stderr, "p4ra: %s\n", R.reason);
        return;
    }
    (void)start_core();
}

/* The title screen is a task of the game ("titleDrawProc", title_driver.c): it appears again when the game goes back to the title, which is the closest thing the
 * port has to the console's reset (the retail soft reset restarts the game at the title). Looked at twice a second of game time; a rising edge resets the set. */
static void watch_title(void)
{
    int title;

    if (++sTitleLook < 15u) {
        return;
    }
    sTitleLook = 0;
    title = kwlnTaskGetTaskByName("titleDrawProc") != NULL;
    if (title && !sTitleSeen) {
        p4ra_core_reset(sCore);
    }
    sTitleSeen = title;
}

void p4_ra_after_update(int completed)
{
    int ticks = completed != 0 ? (int)p4_dt_ticks : 0;

    if (sRaOn && sCore != NULL) {
        SDL_LockMutex(sLock);
        sLastRunNs = p4_os_now_ns();
        p4ra_core_tick(sCore, ticks);
        if (ticks > 0) {
            watch_title();
        }
        p4ra_ui_update(ticks);
        SDL_UnlockMutex(sLock);
    }
    /* The same update, the same memory view, the same cadence (P4RA_TICK_EVALUATIONS per tick): Recomp Achievements' rules (nothing without a launcher). */
    p4rl_after_update(ticks);
}

/* While the game does not update (a stall, a pause, the app in the background where the thread still pumps events): about once a second, so the sign-in, the queued
 * unlocks and the session ping carry on. A running game never gets here: its updates keep sLastRunNs fresh. */
void p4_ra_idle_pump(void)
{
    const uint64_t now = p4_os_now_ns();

    if (!sRaOn || sCore == NULL || now - sLastRunNs < 1000000000ull) {
        return;
    }
    SDL_LockMutex(sLock);
    if (now - sLastRunNs >= 1000000000ull) {
        sLastRunNs = now;
        p4ra_core_idle(sCore);
    }
    SDL_UnlockMutex(sLock);
}

/* ---- p4pc --ra-login --------------------------------------------------------------------------------------------------------------------- */

typedef struct LoginResult {
    int done, ok;
    char user[64];
    char token[160];
    char message[160];
} LoginResult;

static void login_done(void *user_data, int ok, const char *user, const char *token, const char *message)
{
    LoginResult *r = (LoginResult *)user_data;

    r->ok = ok;
    snprintf(r->user, sizeof r->user, "%s", user);
    snprintf(r->token, sizeof r->token, "%s", token);
    snprintf(r->message, sizeof r->message, "%s", message);
    r->done = 1;
}

static int read_line(const char *prompt, char *out, size_t cap, int hidden)
{
    size_t n;

    fputs(prompt, stdout);
    fflush(stdout);
#if defined(_WIN32)
    HANDLE in = GetStdHandle(STD_INPUT_HANDLE);
    DWORD mode = 0;
    int have_mode = hidden && GetConsoleMode(in, &mode);

    if (have_mode) {
        SetConsoleMode(in, mode & ~(DWORD)ENABLE_ECHO_INPUT);
    }
#else
    struct termios old, quiet;
    int have_mode = hidden && tcgetattr(STDIN_FILENO, &old) == 0;

    if (have_mode) {
        quiet = old;
        quiet.c_lflag &= ~(tcflag_t)ECHO;
        tcsetattr(STDIN_FILENO, TCSANOW, &quiet);
    }
#endif
    if (fgets(out, (int)cap, stdin) == NULL) {
        out[0] = '\0';
    }
#if defined(_WIN32)
    if (have_mode) {
        SetConsoleMode(in, mode);
    }
#else
    if (have_mode) {
        tcsetattr(STDIN_FILENO, TCSANOW, &old);
    }
#endif
    if (hidden) {
        fputs("\n", stdout);
    }
    n = strlen(out);
    while (n > 0 && (out[n - 1] == '\n' || out[n - 1] == '\r')) {
        out[--n] = '\0';
    }
    return n > 0;
}

static int login_run(void)
{
    char user[64], password[128];
    P4RaConfig config;
    P4RaCore *core;
    LoginResult result;
    char base[96];
    unsigned waited;
    p4cfg_load();
    if (p4cfg_path() == NULL) {
        fprintf(stdout, "No settings file (P4PC_CONFIG=none?): cannot store the login.\n");
        return 2;
    }
    fprintf(stdout, "RetroAchievements login (Casual mode only). Your password is sent once to retroachievements.org and is never stored; a token is saved in\n%s\n", p4cfg_path());
    snprintf(user, sizeof user, "%s", p4cfg_str("retroachievements.user", ""));
    if (!read_line("RetroAchievements user name: ", user, sizeof user, 0) && user[0] == '\0') {
        fprintf(stdout, "No user name.\n");
        return 2;
    }
    if (!read_line("Password (not shown): ", password, sizeof password, 1)) {
        fprintf(stdout, "No password.\n");
        return 2;
    }
    memset(&config, 0, sizeof config);
    user_agent_base(base, sizeof base);
    config.user_agent_base = base;
    p4ra_net_transport(&config.transport);
    core = p4ra_core_create(&config);
    if (core == NULL) {
        fprintf(stdout, "Could not start the client.\n");
        return 1;
    }
    memset(&result, 0, sizeof result);
    p4ra_core_login_password(core, user, password, login_done, &result);
    memset(password, 0, sizeof password);
    for (waited = 0; !result.done && waited < 45000u; waited += 20) {
        p4ra_core_tick(core, 0);
        SDL_Delay(20);
    }
    p4ra_core_destroy(core);
    p4ra_net_stop();
    if (!result.done || !result.ok) {
        fprintf(stdout, "Login failed: %s\n", result.done ? result.message : "no answer (check your connection)");
        return 1;
    }
    {
        const P4CfgChange changes[] = {{"retroachievements.user", result.user}, {"retroachievements.token", result.token}, {"retroachievements.enabled", "1"}};

        if (p4cfg_set_batch(changes, sizeof changes / sizeof changes[0]) != 0) {
            fprintf(stdout, "Logged in, but the settings file could not be written.\n");
            memset(result.token, 0, sizeof result.token);
            return 1;
        }
    }
    memset(result.token, 0, sizeof result.token);
    fprintf(stdout, "Logged in as %s. RetroAchievements is on (set [retroachievements] enabled = 0 to turn it off).\n", result.user);
    return 0;
}

int p4ra_login_cli(int argc, char **argv)
{
    int rc;
#if defined(_WIN32)
    int allocated = 0;
#endif

    if (argc < 2 || strcmp(argv[1], "--ra-login") != 0) {
        return -1;
    }
#if defined(_WIN32)
    /* A windowed program: it prints to the console it was started from, or opens one when there is none (a double click), and then waits for Enter so the answer can be read. */
    if (!AttachConsole(ATTACH_PARENT_PROCESS)) {
        allocated = AllocConsole();
    }
    (void)p4_host_freopen("CONOUT$", "w", stdout);
    (void)p4_host_freopen("CONOUT$", "w", stderr);
    (void)p4_host_freopen("CONIN$", "r", stdin);
#endif
    rc = login_run();
#if defined(_WIN32)
    if (allocated) {
        char line[8];

        fputs("Press Enter to close.", stdout);
        fflush(stdout);
        if (fgets(line, sizeof line, stdin) == NULL) {
            line[0] = '\0';
        }
    }
#endif
    return rc;
}
