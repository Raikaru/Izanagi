/* The player's controls over RetroAchievements (docs/platform/retroachievements.md, "In the game's Config"): what the Config page (p4ra_page.c) asks and does. Implemented by
 * p4ra.c against the running core; a host test of the page supplies its own. Game thread only. */
#ifndef P4PC_PLATFORM_RA_P4RA_CTL_H
#define P4PC_PLATFORM_RA_P4RA_CTL_H

#include <stddef.h>

#include "p4ra_core.h"

#define P4RA_CREDIT "Powered by RetroAchievements (retroachievements.org)"

typedef enum P4RaPageState {
    P4RA_STATE_OFF = 0,    /* the player has not turned it on */
    P4RA_STATE_BLOCKED,    /* on, but refused for this run: Golden mode, a gameplay mod, Hard mode, a harness ... (reason) */
    P4RA_STATE_SIGNED_OUT, /* on, nobody signed in */
    P4RA_STATE_SIGNING_IN,
    P4RA_STATE_SIGNED_IN,  /* signed in, no set asked for yet */
    P4RA_STATE_LOADING,
    P4RA_STATE_ACTIVE,     /* the set runs */
    P4RA_STATE_NO_SET      /* signed in, but RetroAchievements has no set for this copy (or it could not be loaded) */
} P4RaPageState;

typedef struct P4RaPageInfo {
    P4RaPageState state;
    int enabled;                /* [retroachievements] enabled */
    int blocked;                /* a refusal that no setting of RetroAchievements can lift (reason says which) */
    char reason[160];           /* why it is refused, "" otherwise */
    char reason_short[48];      /* the same in a few words for a status line ("Off in Hard mode") */
    char user[48];              /* the signed-in user, "" otherwise */
    char game[96];              /* the game's title on RetroAchievements, "" until loaded */
    char failure[160];          /* the last sign-in failure the player has not seen succeed, "" otherwise */
    unsigned achievements, unlocked, points, points_unlocked;
    unsigned revision;          /* changes whenever something above changes: the page's snapshot revision */
} P4RaPageInfo;

void p4ra_ctl_info(P4RaPageInfo *out);
/* Turns RetroAchievements on or off for this run and for the next (the setting). 0, or -1 (refused: the reason is in the info). */
int p4ra_ctl_set_enabled(int on);
/* Signs in with a user name and a password: the password is used for this one request and never kept (the caller clears its buffer after the call), the token the answer
 * brings is stored like the other secrets, RetroAchievements is turned on and the game's set is loaded. 0 when the request started, -1 otherwise (info.failure says why). */
int p4ra_ctl_sign_in(const char *user, const char *password);
/* Signs out and forgets the stored token and user. */
void p4ra_ctl_sign_out(void);
/* The set's achievements for the list screen (p4ra_core_list). */
int p4ra_ctl_list(P4RaListFn fn, void *user);
/* The stored user name, for the sign-in boxes ("" when none). */
const char *p4ra_ctl_saved_user(void);

#endif
