/* RetroAchievements notices on screen (docs/platform/retroachievements.md, "On screen"): every event kind of rc_client, drawn through the mod overlay's SCREEN context
 * (text over the status plate, the game's own font calls), each one labelled RetroAchievements so a player can tell it from anything else.
 *   - toasts (signed in, sign-in failed, sign in again, game ready, no set, unlock, set completed, server error, offline, online): a queue shown one at a time at
 *     the top of the screen; an unlock shows five seconds, a completed set eight (bigger), the "no set" note is dim and shorter;
 *   - the progress indicator ("Title 12/30"): one small line in the bottom right corner, until the hide event or five seconds;
 *   - the challenge indicator: one small line in the bottom left corner while a challenge is under way ("CHALLENGE: title" / "CHALLENGES: 2").
 * Three overlay text runs are used at most (the toast's two lines count as two); the overlay allows four per context. Game thread only; nothing exists until a
 * notice arrives. Badge pictures are not drawn (the overlay has no image from the network; docs). */
#ifndef P4PC_PLATFORM_RA_P4RA_UI_H
#define P4PC_PLATFORM_RA_P4RA_UI_H

#include "p4ra_core.h"

/* Owner id of the overlay items (a mod owner is a small index; this one is never a mod). */
#define P4RA_UI_OWNER 0x52410001u

void p4ra_ui_push(const P4RaNotice *notice);
/* Once per game update with the PS2 ticks it completed: ages the shown toast (5 s = 150 ticks), starts the next, expires the progress line. */
void p4ra_ui_update(int ticks);
void p4ra_ui_release(void);

/* Pure helper (host test): `source` folded to the game's ASCII glyphs and cut to at most max_glyphs, with "..." when it was cut. Returns the length written. */
size_t p4ra_ui_fold(char *out, size_t capacity, const char *source, size_t max_glyphs);

/* Test hooks: what is on screen now. */
int p4ra_ui_challenges(void);
int p4ra_ui_progress_shown(void);
int p4ra_ui_queued(void);

#endif
