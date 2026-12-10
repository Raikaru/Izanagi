/* RetroAchievements, Casual mode (docs/platform/retroachievements.md): the rc_client wrapper.
 *
 * Nothing here knows about settings, mods, the overlay or threads: the player integration (p4ra.c) and the host test (tests/ra_test.c) supply a
 * transport and a notice sink. The core owns one rc_client, keeps it in Casual mode for its whole life (hardcore is switched off before
 * anything else and never switched on), gives rcheevos a read-only view of PS2 EE RAM (the guest block: a guest address IS the PS2 address,
 * docs/port64.md) and evaluates the set twice per game tick, like an emulator evaluating once per vsync while the game updates every second vsync.
 *
 * Everything runs on ONE thread, the game thread: the transport may fetch on another thread but hands every response back through
 * P4RaTransport.poll, which the core calls from p4ra_core_tick. */
#ifndef P4PC_PLATFORM_RA_P4RA_CORE_H
#define P4PC_PLATFORM_RA_P4RA_CORE_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The RA address map of the PS2 (rcheevos rc_consoles: _rc_memory_regions_playstation2). Only System RAM is a view of the port's state: the
 * kernel area (BIOS) is not emulated and the scratchpad is not kept faithfully, so a read there is refused (counted, first address logged). */
#define P4RA_RAM_FIRST 0x00100000u
#define P4RA_RAM_LAST 0x01FFFFFFu
#define P4RA_SCRATCHPAD_FIRST 0x02000000u
#define P4RA_SCRATCHPAD_LAST 0x02003FFFu

typedef struct P4RaCore P4RaCore;

/* The RetroAchievements event kinds a game has to show (the RecompAchievements guide's list, each one our own overlay draws, labelled RetroAchievements). */
typedef enum P4RaNoticeKind {
    P4RA_NOTICE_SIGNED_IN = 1,   /* title: the user name */
    P4RA_NOTICE_SIGN_IN_FAILED,  /* text: why (wrong password, no connection) */
    P4RA_NOTICE_SIGN_IN_AGAIN,   /* the stored sign-in stopped working: sign in again */
    P4RA_NOTICE_GAME_READY,      /* title: the game, text: "N of M achievements unlocked (casual)" */
    P4RA_NOTICE_GAME_NOT_FOUND,  /* no set for this copy: raised once per client */
    P4RA_NOTICE_UNLOCK,          /* title = achievement title, text = description, points, id */
    P4RA_NOTICE_COMPLETED,       /* every achievement of the game (or a subset) earned: title = the game or subset */
    P4RA_NOTICE_PROGRESS,        /* a measured achievement: title = achievement title, text = "3/10"; also on every update */
    P4RA_NOTICE_PROGRESS_HIDE,
    P4RA_NOTICE_CHALLENGE_SHOW,  /* a challenge is under way: title = achievement title, id */
    P4RA_NOTICE_CHALLENGE_HIDE,  /* id */
    P4RA_NOTICE_SERVER_ERROR,    /* text: what RetroAchievements refused */
    P4RA_NOTICE_DISCONNECTED,    /* offline: unlocks are kept and sent later */
    P4RA_NOTICE_RECONNECTED      /* back online: everything waiting was sent */
} P4RaNoticeKind;

typedef struct P4RaNotice {
    P4RaNoticeKind kind;
    unsigned id;            /* the achievement's RetroAchievements id, or 0 */
    const char *title;      /* never NULL */
    const char *text;       /* never NULL */
    const char *image_url;  /* the badge or game icon (rcheevos' URL; nothing downloads it in this port), "" when none */
    unsigned points;
} P4RaNotice;

/* Called on the game thread, from p4ra_core_tick / p4ra_core_idle / a login or load answer. The strings are valid during the call only. */
typedef void (*P4RaNoticeFn)(void *user, const P4RaNotice *notice);
typedef void (*P4RaLogFn)(void *user, const char *message);

/* Where the client stands: the Config page's status line. */
typedef enum P4RaStatus {
    P4RA_STATUS_SIGNED_OUT = 0,
    P4RA_STATUS_SIGNING_IN,
    P4RA_STATUS_SIGNED_IN, /* signed in, no game asked for yet */
    P4RA_STATUS_LOADING,   /* the set is being identified and fetched */
    P4RA_STATUS_ACTIVE,    /* the set runs */
    P4RA_STATUS_NO_GAME    /* signed in, but RetroAchievements has no set for this copy (or the load failed) */
} P4RaStatus;

typedef struct P4RaTransport {
    void *user;
    /* Starts one HTTPS request (POST when post_data is not NULL) and returns 0, or -1 when it cannot be started. The strings die after the call: copy them.
     * The answer comes back through p4ra_core_complete(core, id, ...), called from `poll` on the game thread, exactly once per accepted id. */
    int (*submit)(void *user, uint32_t id, const char *url, const char *post_data, const char *content_type, const char *user_agent);
    /* Called by p4ra_core_tick on the game thread: deliver every finished request with p4ra_core_complete. */
    void (*poll)(void *user, P4RaCore *core);
} P4RaTransport;

typedef struct P4RaConfig {
    const char *user_agent_base;   /* "Izanagi/<version> (<os>)": the rcheevos clause is appended; required, never empty */
    const char *host;              /* NULL: the real server (retailers use only NULL; tests name a fake) */
    P4RaTransport transport;
    P4RaNoticeFn on_notice;        /* may be NULL */
    uint64_t (*now_ms)(void *user);/* a clock for rcheevos' retry timers, NULL: rcheevos' own (tests use a fake one to age an offline queue) */
    P4RaLogFn on_log;              /* may be NULL (not `log`: compat.h makes that a math macro); never receives a request body, a token or a password */
    void *user;                    /* for notice and log */
} P4RaConfig;

typedef struct P4RaStats {
    uint64_t frames;               /* rc_client_do_frame calls */
    uint64_t idles;                /* rc_client_idle calls */
    uint64_t reads;                /* memory reads rcheevos made */
    uint64_t unmapped_reads;       /* reads outside System RAM (refused: they return 0 bytes) */
    uint32_t first_unmapped;       /* the first such address (0 if none) */
    uint32_t resets;               /* rc_client_reset calls that reached a loaded game */
    uint32_t requests;             /* HTTP requests handed to the transport */
    uint32_t unlocks;              /* achievements triggered this run */
    uint32_t game_id;              /* 0 until a game is loaded */
    unsigned achievements;         /* in the loaded set (all subsets) */
    unsigned achievements_unlocked;
    int logged_in;
    int signing_in;                /* a sign-in request is in flight */
    int loading;                   /* a game load is in flight */
    int game_loaded;
    unsigned points;               /* points of the loaded set */
    unsigned points_unlocked;
    unsigned offline_pending;      /* 1 while rcheevos holds unlocks it could not send (between DISCONNECTED and RECONNECTED) */
    int hardcore;                  /* always 0: asserted after login and load */
    char user[48];
    char game_title[96];
} P4RaStats;

/* Creates the client, sets Casual mode, installs the memory view, the server call, the event handler and the User-Agent. NULL on failure. */
P4RaCore *p4ra_core_create(const P4RaConfig *config);
void p4ra_core_destroy(P4RaCore *core);

/* Login with a stored token (a normal start). Asynchronous: the result is a SIGNED_IN / SIGN_IN_FAILED / SIGN_IN_AGAIN notice and stats->logged_in. */
int p4ra_core_login_token(P4RaCore *core, const char *user, const char *token);
/* Login with the password (the one-time `--ra-login`): done(user_data, ok, user, token, message) runs on the game thread; the token is the long-lived
 * connect token to store. The password is not kept. */
typedef void (*P4RaLoginDone)(void *user_data, int ok, const char *user, const char *token, const char *message);
int p4ra_core_login_password(P4RaCore *core, const char *user, const char *password, P4RaLoginDone done, void *user_data);
void p4ra_core_logout(P4RaCore *core);

P4RaStatus p4ra_core_status(const P4RaCore *core);

/* The game was reset or went back to the title: rcheevos forgets half-done hit counts and starts the set again (rc_client_reset). */
void p4ra_core_reset(P4RaCore *core);
/* About once a second while the game does not update (rc_client_idle): polls the transport, sends queued unlocks, keeps the session alive. */
void p4ra_core_idle(P4RaCore *core);

/* The loaded set for a list screen: every achievement of the core set (not unpromoted ones), `group` is "Almost There", "Locked", "Unlocked" or
 * "Unsupported". Calls fn once per achievement in display order and returns how many; strings are valid during the call. */
typedef struct P4RaAchievement {
    const char *group;
    unsigned id;
    const char *title;
    const char *description;
    unsigned points;
    int unlocked;
    const char *progress; /* "12/30" or "" */
} P4RaAchievement;
typedef void (*P4RaListFn)(const P4RaAchievement *achievement, void *user);
int p4ra_core_list(P4RaCore *core, P4RaListFn fn, void *user);

/* Identifies the disc image at `iso_path` (PS2 hash: MD5 of the boot executable's name and bytes, rcheevos rc_hash_ps2) and loads its set. May be called
 * while the login is still in flight (rc_client continues the load when it completes; a failed login fails the load). Asynchronous. Returns 0 when the load started. */
int p4ra_core_load_iso(P4RaCore *core, const char *iso_path);
/* Loads a set by a known hash (tests). */
int p4ra_core_load_hash(P4RaCore *core, const char *hash);
void p4ra_core_unload(P4RaCore *core);

/* A finished request (called from the transport's poll). http_status <= 0 is a connection failure (retried by rc_client). */
void p4ra_core_complete(P4RaCore *core, uint32_t id, int http_status, const char *body, size_t length);

/* One game update. Polls the transport, then evaluates the set: `ticks` is 0 for an update the PS2 would not have run (a 60+ fps sub-tick update, a
 * paused or loading update: rc_client_idle) and the number of PS2 ticks the update completed otherwise; each tick is two evaluations. */
void p4ra_core_tick(P4RaCore *core, int ticks);

const P4RaStats *p4ra_core_stats(const P4RaCore *core);
/* Requests handed to the transport that have not been answered yet (an unlock being sent, a ping). The exit path waits for them to reach zero. */
unsigned p4ra_core_pending(const P4RaCore *core);
/* The rcheevos client, for the host test. */
void *p4ra_core_client(P4RaCore *core);
/* The memory view alone: what rcheevos reads for (address, bytes). Returns the bytes copied, 0 for an address the view does not represent. */
uint32_t p4ra_core_peek(P4RaCore *core, uint32_t address, uint8_t *buffer, uint32_t bytes);

/* The text of a version, "Izanagi/<version> (<os>) <rcheevos clause>"; buffer receives it. */
size_t p4ra_core_user_agent(const P4RaCore *core, char *buffer, size_t capacity);

#ifdef __cplusplus
}
#endif
#endif
