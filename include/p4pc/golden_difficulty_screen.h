/* Golden's difficulty screens drawn natively over the PS2 engine (Golden mode only).
 *
 * BF 151 (`mode_init`, P4G.exe 0x71DEB0) runs the new-game screen: `p4_golden_difficulty_screen_run` is called by the BF interpreter every frame, returns 0 while the screen
 * is up (the command yields) and 1 once the player confirmed a difficulty (the preset's flags are applied and the difficulty word stored). The screen's data comes from the
 * player's install through the Golden VFS (`title/mode_init.arc`: the message banks, the table, the bike frames, the disclaimer picture); its look and flow follow the
 * task (docs/golden_mode/specs/re/difficulty-golden-vs-ps2.md section 7). The draw is queued into the last ordering-table bucket from the same call, so it is on the screen
 * whenever the command is. */
#ifndef P4PC_GOLDEN_DIFFICULTY_SCREEN_H
#define P4PC_GOLDEN_DIFFICULTY_SCREEN_H
#ifdef __cplusplus
extern "C" {
#endif

/* 1 once the player has chosen (or the screen could not load: Normal is applied and the command continues), 0 while it runs. */
int p4_golden_difficulty_screen_run(void);
/* 1 while the screen is up. */
int p4_golden_difficulty_screen_active(void);

#ifdef __cplusplus
}
#endif
#endif
