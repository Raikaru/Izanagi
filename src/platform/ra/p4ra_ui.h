/* RetroAchievements toasts (docs/platform/retroachievements.md, "On screen"): a queue of notices shown one at a time through the mod overlay's SCREEN context
 * (text over the status plate), drawn by the game's own font calls. Game thread only; nothing exists until a notice is pushed. */
#ifndef P4PC_PLATFORM_RA_P4RA_UI_H
#define P4PC_PLATFORM_RA_P4RA_UI_H

#include "p4ra_core.h"

/* Owner id of the overlay items (a mod owner is a small index; this one is never a mod). */
#define P4RA_UI_OWNER 0x52410001u

void p4ra_ui_push(P4RaNoticeKind kind, const char *title, const char *text, unsigned points);
/* Once per game update with the PS2 ticks it completed: ages the shown toast (5 s = 150 ticks), starts the next. */
void p4ra_ui_update(int ticks);
void p4ra_ui_release(void);

/* Pure helper (host test): `source` folded to the game's ASCII glyphs and cut to at most max_glyphs, with "..." when it was cut. Returns the length written. */
size_t p4ra_ui_fold(char *out, size_t capacity, const char *source, size_t max_glyphs);

#endif
