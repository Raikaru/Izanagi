/* RetroAchievements, Casual mode: the player integration (include/p4pc/p4ra.h, docs/platform/retroachievements.md). */
#include "p4pc/p4ra.h"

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
#include "p4pc/packs.h"
#include "../config/p4cfg.h"
#include "p4ra_core.h"
#include "p4ra_gate.h"
#include "p4ra_net.h"
#include "p4ra_ui.h"

#if defined(_WIN32)
#include <io.h>
#include <windows.h>
#else
#include <termios.h>
#include <unistd.h>
#endif

int p4_ra_active;

static P4RaCore *sCore;
static char sStatus[160] = "off";

static void host_log(void *user, const char *message)
{
    (void)user;
    fprintf(stderr, "%s\n", message);
}

static void host_notice(void *user, P4RaNoticeKind kind, const char *title, const char *text, unsigned points)
{
    (void)user;
    p4ra_ui_push(kind, title, text, points);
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

static int supported_os(void)
{
#if defined(__ANDROID__) || (defined(__APPLE__) && defined(TARGET_OS_IPHONE) && TARGET_OS_IPHONE)
    return 0;
#else
    return 1;
#endif
}

void p4ra_status_line(char *buffer, unsigned capacity)
{
    if (capacity == 0) {
        return;
    }
    if (sCore != NULL) {
        const P4RaStats *s = p4ra_core_stats(sCore);

        if (s->game_loaded) {
            snprintf(buffer, capacity, "%s: %u of %u achievements", s->user, s->achievements_unlocked, s->achievements);
        } else if (s->logged_in) {
            snprintf(buffer, capacity, "%s: no set loaded", s->user);
        } else {
            snprintf(buffer, capacity, "logging in");
        }
        return;
    }
    snprintf(buffer, capacity, "%s", sStatus);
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
}

void p4ra_init(const char *iso_path)
{
    P4RaGateInput gate;
    const char *reason;
    const char *user;
    char token[160];
    char base[96];
    P4RaConfig config;
    int have_token;

    p4cfg_load();
    memset(&gate, 0, sizeof gate);
    gate.enabled = p4cfg_int("retroachievements.enabled", 0) != 0;
    if (!gate.enabled) {
        return; /* off: nothing to say, nothing to run */
    }
    if (iso_path == NULL || iso_path[0] == '\0') {
        iso_path = p4_host_getenv("P4PC_ISO");
    }
    user = p4cfg_str("retroachievements.user", "");
    have_token = p4cfg_ra_token(token, sizeof token) == 1;
    gate.player_run = p4cfg_player_run();
    gate.plain_ps2 = p4_game_mode() == P4_GAME_MODE_PS2;
    gate.mods_staged = p4_mods_count() != 0;
    gate.packs_staged = p4_packs_count() != 0;
    gate.scripted = p4_mod_witness_enabled() || p4_packages_automation_requested();
    gate.supported_os = supported_os();
    gate.has_user = user[0] != '\0';
    gate.has_token = have_token;
    gate.has_disc = iso_path != NULL && iso_path[0] != '\0';
    reason = p4ra_gate_reason(&gate);
    if (reason != NULL) {
        snprintf(sStatus, sizeof sStatus, "off: %s", reason);
        fprintf(stderr, "p4ra: %s\n", reason);
        return;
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
        memset(token, 0, sizeof token);
        return;
    }
    if (p4ra_core_login_token(sCore, user, token) != 0 || p4ra_core_load_iso(sCore, iso_path) != 0) {
        fprintf(stderr, "p4ra: could not start\n");
    }
    memset(token, 0, sizeof token);
    atexit(shutdown_ra);
    p4_ra_active = 1;
    {
        char agent[200];

        p4ra_core_user_agent(sCore, agent, sizeof agent);
        fprintf(stderr, "p4ra: on, Casual mode, user %s, User-Agent %s\n", user, agent);
    }
}

void p4_ra_after_update(int completed)
{
    int ticks = completed != 0 ? (int)p4_dt_ticks : 0;

    if (sCore == NULL) {
        return;
    }
    p4ra_core_tick(sCore, ticks);
    p4ra_ui_update(ticks);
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
