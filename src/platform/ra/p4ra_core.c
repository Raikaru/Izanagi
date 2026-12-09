/* RetroAchievements, Casual mode: the rc_client wrapper (p4ra_core.h, docs/platform/retroachievements.md). */
#include "p4ra_core.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "p4pc/guest.h"
#include "rc_client.h"
#include "rc_consoles.h"
#include "rc_error.h"

#define PENDING_MAX 64
#define UNMAPPED_LOGGED 16
#define TICK_EVALUATIONS 2 /* the PS2 game updates every second vsync; an emulator evaluates the set at each vsync */

typedef struct Pending {
    uint32_t id; /* 0: free */
    int failed;  /* the transport refused it: delivered as a client error by the next tick */
    rc_client_server_callback_t callback;
    void *callback_data;
} Pending;

struct P4RaCore {
    P4RaConfig config;
    rc_client_t *client;
    Pending pending[PENDING_MAX];
    uint32_t next_id;
    P4RaStats stats;
    char user_agent[160];
    uint32_t unmapped_seen[UNMAPPED_LOGGED];
    unsigned unmapped_seen_count;
    P4RaLoginDone login_done;
    void *login_done_user;
};

static P4RaCore *core_of(const rc_client_t *client)
{
    return (P4RaCore *)rc_client_get_userdata(client);
}

static void say(P4RaCore *core, const char *format, ...) __attribute__((format(printf, 2, 3)));
static void say(P4RaCore *core, const char *format, ...)
{
    char text[256];
    va_list args;

    if (core->config.on_log == NULL) {
        return;
    }
    va_start(args, format);
    vsnprintf(text, sizeof text, format, args);
    va_end(args);
    core->config.on_log(core->config.user, text);
}

static void notice(P4RaCore *core, P4RaNoticeKind kind, const char *title, const char *text, unsigned points)
{
    if (core->config.on_notice != NULL) {
        core->config.on_notice(core->config.user, kind, title != NULL ? title : "", text != NULL ? text : "", points);
    }
}

/* ---- the memory view -------------------------------------------------------------------------------------------------------------------- */

uint32_t p4ra_core_peek(P4RaCore *core, uint32_t address, uint8_t *buffer, uint32_t bytes)
{
    core->stats.reads++;
    if (bytes == 0 || address < P4RA_RAM_FIRST || (uint64_t)address + bytes - 1u > P4RA_RAM_LAST) {
        unsigned i;

        core->stats.unmapped_reads++;
        if (core->stats.first_unmapped == 0) {
            core->stats.first_unmapped = address != 0 ? address : 0xFFFFFFFFu;
        }
        for (i = 0; i < core->unmapped_seen_count; i++) {
            if (core->unmapped_seen[i] == address) {
                return 0;
            }
        }
        if (core->unmapped_seen_count < UNMAPPED_LOGGED) {
            core->unmapped_seen[core->unmapped_seen_count++] = address;
            say(core, "p4ra: unmapped read 0x%08x size %u (outside System RAM: refused)", (unsigned)address, (unsigned)bytes);
        }
        return 0;
    }
    memcpy(buffer, P4_G2H(address), bytes);
    return bytes;
}

static uint32_t read_memory(uint32_t address, uint8_t *buffer, uint32_t bytes, rc_client_t *client)
{
    return p4ra_core_peek(core_of(client), address, buffer, bytes);
}

/* ---- the server call ---------------------------------------------------------------------------------------------------------------------- */

static void server_call(const rc_api_request_t *request, rc_client_server_callback_t callback, void *callback_data, rc_client_t *client)
{
    P4RaCore *core = core_of(client);
    Pending *slot = NULL;
    int i;

    for (i = 0; i < PENDING_MAX; i++) {
        if (core->pending[i].id == 0) {
            slot = &core->pending[i];
            break;
        }
    }
    if (slot == NULL) {
        rc_api_server_response_t refused = {"too many requests in flight", 27, RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR};

        callback(&refused, callback_data);
        return;
    }
    if (++core->next_id == 0) {
        core->next_id = 1;
    }
    slot->id = core->next_id;
    slot->failed = 0;
    slot->callback = callback;
    slot->callback_data = callback_data;
    core->stats.requests++;
    if (core->config.transport.submit == NULL ||
        core->config.transport.submit(core->config.transport.user, slot->id, request->url, request->post_data, request->content_type, core->user_agent) != 0) {
        slot->failed = 1;
    }
}

void p4ra_core_complete(P4RaCore *core, uint32_t id, int http_status, const char *body, size_t length)
{
    int i;

    for (i = 0; i < PENDING_MAX; i++) {
        if (core->pending[i].id == id && id != 0) {
            Pending done = core->pending[i];
            rc_api_server_response_t response;

            core->pending[i].id = 0;
            if (http_status <= 0) {
                response.body = "request failed";
                response.body_length = 14;
                response.http_status_code = RC_API_SERVER_RESPONSE_RETRYABLE_CLIENT_ERROR;
            } else {
                response.body = body != NULL ? body : "";
                response.body_length = body != NULL ? length : 0;
                response.http_status_code = http_status;
            }
            done.callback(&response, done.callback_data);
            return;
        }
    }
}

static void deliver_failed(P4RaCore *core)
{
    int i;

    for (i = 0; i < PENDING_MAX; i++) {
        if (core->pending[i].id != 0 && core->pending[i].failed) {
            p4ra_core_complete(core, core->pending[i].id, 0, NULL, 0);
        }
    }
}

/* ---- events, logging ---------------------------------------------------------------------------------------------------------------------- */

static void log_message(const char *message, const rc_client_t *client)
{
    P4RaCore *core = core_of(client);

    /* A request body carries the password or the token: nothing that looks like one is passed on. */
    if (strstr(message, "&p=") != NULL || strstr(message, "&t=") != NULL || strstr(message, "assword") != NULL || strstr(message, "token") != NULL) {
        say(core, "p4ra: (message withheld)");
        return;
    }
    say(core, "p4ra: rc_client: %s", message);
}

static void event_handler(const rc_client_event_t *event, rc_client_t *client)
{
    P4RaCore *core = core_of(client);
    char text[64];

    switch (event->type) {
    case RC_CLIENT_EVENT_ACHIEVEMENT_TRIGGERED:
        core->stats.unlocks++;
        core->stats.achievements_unlocked++;
        say(core, "p4ra: achievement %u unlocked", (unsigned)event->achievement->id);
        notice(core, P4RA_NOTICE_UNLOCK, event->achievement->title, event->achievement->description, event->achievement->points);
        break;
    case RC_CLIENT_EVENT_GAME_COMPLETED:
        notice(core, P4RA_NOTICE_MASTERY, rc_client_get_game_info(client) != NULL ? rc_client_get_game_info(client)->title : "", "All achievements earned", 0);
        break;
    case RC_CLIENT_EVENT_SUBSET_COMPLETED:
        notice(core, P4RA_NOTICE_MASTERY, event->subset != NULL ? event->subset->title : "", "All achievements of the subset earned", 0);
        break;
    case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_SHOW:
    case RC_CLIENT_EVENT_ACHIEVEMENT_PROGRESS_INDICATOR_UPDATE:
        snprintf(text, sizeof text, "%s", event->achievement->measured_progress);
        notice(core, P4RA_NOTICE_PROGRESS, event->achievement->title, text, 0);
        break;
    case RC_CLIENT_EVENT_SERVER_ERROR:
        say(core, "p4ra: server error (%s): %s", event->server_error->api != NULL ? event->server_error->api : "?",
            event->server_error->error_message != NULL ? event->server_error->error_message : "?");
        notice(core, P4RA_NOTICE_ERROR, "RetroAchievements server error", event->server_error->error_message, 0);
        break;
    case RC_CLIENT_EVENT_DISCONNECTED:
        notice(core, P4RA_NOTICE_INFO, "RetroAchievements offline", "Unlocks are sent when the connection returns", 0);
        break;
    case RC_CLIENT_EVENT_RECONNECTED:
        notice(core, P4RA_NOTICE_INFO, "RetroAchievements online", "Pending unlocks were sent", 0);
        break;
    default:
        /* Leaderboards, challenge indicators and hardcore resets: leaderboards exist only in Hardcore, which this port never enables. */
        break;
    }
}

/* ---- life cycle ------------------------------------------------------------------------------------------------------------------------- */

static void enforce_casual(P4RaCore *core)
{
    if (rc_client_get_hardcore_enabled(core->client)) {
        rc_client_set_hardcore_enabled(core->client, 0);
    }
    core->stats.hardcore = rc_client_get_hardcore_enabled(core->client) != 0;
}

P4RaCore *p4ra_core_create(const P4RaConfig *config)
{
    P4RaCore *core;
    char clause[64];

    if (config == NULL || config->user_agent_base == NULL || config->user_agent_base[0] == '\0') {
        return NULL;
    }
    core = (P4RaCore *)calloc(1, sizeof *core);
    if (core == NULL) {
        return NULL;
    }
    core->config = *config;
    core->client = rc_client_create(read_memory, server_call);
    if (core->client == NULL) {
        free(core);
        return NULL;
    }
    rc_client_set_userdata(core->client, core);
    /* Casual mode only (RetroAchievements policy for recomps and decomps, 2026-12-06): off before anything else, and enforced again at every login and load. */
    rc_client_set_hardcore_enabled(core->client, 0);
    rc_client_set_event_handler(core->client, event_handler);
    rc_client_enable_logging(core->client, RC_CLIENT_LOG_LEVEL_WARN, log_message);
    if (config->host != NULL && config->host[0] != '\0') {
        rc_client_set_host(core->client, config->host);
    }
    clause[0] = '\0';
    rc_client_get_user_agent_clause(core->client, clause, sizeof clause);
    snprintf(core->user_agent, sizeof core->user_agent, "%s %s", config->user_agent_base, clause);
    enforce_casual(core);
    return core;
}

void p4ra_core_destroy(P4RaCore *core)
{
    if (core == NULL) {
        return;
    }
    rc_client_destroy(core->client);
    free(core);
}

size_t p4ra_core_user_agent(const P4RaCore *core, char *buffer, size_t capacity)
{
    return (size_t)snprintf(buffer, capacity, "%s", core->user_agent);
}

const P4RaStats *p4ra_core_stats(const P4RaCore *core)
{
    return &core->stats;
}

unsigned p4ra_core_pending(const P4RaCore *core)
{
    unsigned n = 0;
    int i;

    for (i = 0; i < PENDING_MAX; i++) {
        n += core->pending[i].id != 0;
    }
    return n;
}

void *p4ra_core_client(P4RaCore *core)
{
    return core->client;
}

static void login_result(int result, const char *error_message, rc_client_t *client, void *userdata)
{
    P4RaCore *core = (P4RaCore *)userdata;
    const rc_client_user_t *user = rc_client_get_user_info(client);

    enforce_casual(core);
    if (result == RC_OK && user != NULL) {
        core->stats.logged_in = 1;
        snprintf(core->stats.user, sizeof core->stats.user, "%s", user->display_name != NULL ? user->display_name : user->username);
        notice(core, P4RA_NOTICE_LOGIN, core->stats.user, "Logged in to RetroAchievements (Casual mode)", 0);
        say(core, "p4ra: logged in as %s", core->stats.user);
    } else {
        core->stats.logged_in = 0;
        notice(core, P4RA_NOTICE_ERROR, "RetroAchievements login failed", error_message != NULL ? error_message : rc_error_str(result), 0);
        say(core, "p4ra: login failed: %s", error_message != NULL ? error_message : rc_error_str(result));
    }
    if (core->login_done != NULL) {
        P4RaLoginDone done = core->login_done;
        void *done_user = core->login_done_user;

        core->login_done = NULL;
        done(done_user, result == RC_OK && user != NULL, user != NULL ? user->username : "", user != NULL && user->token != NULL ? user->token : "",
             error_message != NULL ? error_message : rc_error_str(result));
    }
}

int p4ra_core_login_token(P4RaCore *core, const char *user, const char *token)
{
    if (user == NULL || user[0] == '\0' || token == NULL || token[0] == '\0') {
        return -1;
    }
    rc_client_begin_login_with_token(core->client, user, token, login_result, core);
    return 0;
}

int p4ra_core_login_password(P4RaCore *core, const char *user, const char *password, P4RaLoginDone done, void *user_data)
{
    if (user == NULL || user[0] == '\0' || password == NULL || password[0] == '\0') {
        return -1;
    }
    core->login_done = done;
    core->login_done_user = user_data;
    rc_client_begin_login_with_password(core->client, user, password, login_result, core);
    return 0;
}

void p4ra_core_logout(P4RaCore *core)
{
    rc_client_logout(core->client);
    core->stats.logged_in = 0;
    core->stats.game_loaded = 0;
    core->stats.user[0] = '\0';
}

static void load_result(int result, const char *error_message, rc_client_t *client, void *userdata)
{
    P4RaCore *core = (P4RaCore *)userdata;
    const rc_client_game_t *game = rc_client_get_game_info(client);
    rc_client_user_game_summary_t summary;
    char text[96];

    enforce_casual(core);
    if (result != RC_OK || game == NULL || game->id == 0) {
        core->stats.game_loaded = 0;
        core->stats.game_id = 0;
        if (result == RC_NO_GAME_LOADED || (result == RC_OK && (game == NULL || game->id == 0))) {
            notice(core, P4RA_NOTICE_INFO, "RetroAchievements", "This disc has no achievement set", 0);
        } else {
            notice(core, P4RA_NOTICE_ERROR, "RetroAchievements could not load the game", error_message != NULL ? error_message : rc_error_str(result), 0);
        }
        say(core, "p4ra: no set loaded: %s", error_message != NULL ? error_message : rc_error_str(result));
        return;
    }
    memset(&summary, 0, sizeof summary);
    rc_client_get_user_game_summary(client, &summary);
    core->stats.game_loaded = 1;
    core->stats.game_id = game->id;
    core->stats.achievements = summary.num_promoted_achievements;
    core->stats.achievements_unlocked = summary.num_unlocked_achievements;
    snprintf(core->stats.game_title, sizeof core->stats.game_title, "%s", game->title != NULL ? game->title : "");
    snprintf(text, sizeof text, "%u of %u achievements, %u of %u points", (unsigned)summary.num_unlocked_achievements,
             (unsigned)summary.num_promoted_achievements, (unsigned)summary.points_unlocked, (unsigned)summary.points_available);
    notice(core, P4RA_NOTICE_GAME, core->stats.game_title, text, 0);
    say(core, "p4ra: game %u loaded: %s (%u achievements)", (unsigned)game->id, core->stats.game_title, core->stats.achievements);
}

int p4ra_core_load_iso(P4RaCore *core, const char *iso_path)
{
    if (iso_path == NULL || iso_path[0] == '\0') {
        return -1;
    }
    rc_client_begin_identify_and_load_game(core->client, RC_CONSOLE_PLAYSTATION_2, iso_path, NULL, 0, load_result, core);
    return 0;
}

int p4ra_core_load_hash(P4RaCore *core, const char *hash)
{
    if (hash == NULL) {
        return -1;
    }
    rc_client_begin_load_game(core->client, hash, load_result, core);
    return 0;
}

void p4ra_core_unload(P4RaCore *core)
{
    rc_client_unload_game(core->client);
    core->stats.game_loaded = 0;
    core->stats.game_id = 0;
}

void p4ra_core_tick(P4RaCore *core, int ticks)
{
    int i;

    if (core->config.transport.poll != NULL) {
        core->config.transport.poll(core->config.transport.user, core);
    }
    deliver_failed(core);
    if (!rc_client_is_game_loaded(core->client) || ticks <= 0) {
        core->stats.idles++;
        rc_client_idle(core->client);
        return;
    }
    for (i = 0; i < ticks * TICK_EVALUATIONS; i++) {
        core->stats.frames++;
        rc_client_do_frame(core->client);
    }
}
