/* F12 in the game: the player's diagnostic report (docs/platform/diagnostics.md, "F12"). Connects the key, the renderer's picture of the last frame, the game's area and
 * the overlay's text to the support layer (src/platform/config/support_page.c), which makes the zip. Desktop player runs only (the support layer is not there on
 * Android, whose launcher has Export logs), and a harness run that sets P4PC_F12_TEST. */
#ifndef P4PC_DIAG_P4F12_GLUE_H
#define P4PC_DIAG_P4F12_GLUE_H

#include <stddef.h>

/* After p4support_init: hooks F12 and the end of each game update, when the support layer is running. Does nothing otherwise. */
void p4f12_install(void);

/* The notice's text for a message (pure, for the test): `source` folded to the game's ASCII glyphs and cut to `max` glyphs with "..." when it was cut. */
size_t p4f12_fold(char *out, size_t capacity, const char *source, size_t max_glyphs);

#endif
