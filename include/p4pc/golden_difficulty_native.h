/* Golden's difficulty over the guest's play data (include/p4pc/golden_difficulty.h has the pure part). Golden mode only: every entry returns the neutral answer
 * (factor 1.0, no retry) in PS2 mode, so the overrides that call it keep the PS2 body there.
 *
 * The state is play data the save image already carries: the ten flags 4100..4109 live in the retail flag array (word 128, bits 4..13 of 0x0079B1CC) and the difficulty word
 * is script value 127 (0x0079B688, +0x1FC of Golden's second bit area), so saves, the Continue checkpoint (BF 4149) and the battle-retry snapshots keep them without a new section. */
#ifndef P4PC_GOLDEN_DIFFICULTY_NATIVE_H
#define P4PC_GOLDEN_DIFFICULTY_NATIVE_H
#include <stdint.h>
#include "p4pc/golden_difficulty.h"
#include "p4pc/golden_difficulty_hook.h"

#ifdef __cplusplus
extern "C" {
#endif

/* 1 in Golden mode. */
/* The ten flags as one word (bit i = flag 4100 + i); 0 in PS2 mode. */
P4GoldenModeBits p4_golden_difficulty_bits(void);
/* The factor a hit gets from the difficulty (1.0 in PS2 mode). */
/* An enemy's EXP / money before it is paid out: (int)((float)base * factor) in Golden mode, base unchanged in PS2 mode. The amounts are u16 in the unit table and the
 * accessors that call this return u16: a product past 65535 is clamped to 65535 (no stock enemy reaches it). */
/* 1 when the party may retry a lost battle (flag 4109). 0 in PS2 mode. */

/* Witness diagnostic (P4PC_GOLDEN_DIFFICULTY_TRACE=1): one line per hit with every factor of the tail. */

/* The difficulty word of the play data (0 = custom). A word of 0 whose flags equal a preset reads as that preset (what the custom page's applier computes), and the
 * play data keeps the derived word: a save made before the word existed holds 0 with every flag clear, which is Normal. */
int p4_golden_difficulty_word(void);
void p4_golden_difficulty_set_word(int word);
/* Applies preset 0..4 of the table to the play data (the flags of 0x719780) and stores the word; returns the word, or -1 for a bad preset / a PS2-mode call. */
int p4_golden_difficulty_apply_preset(const P4GoldenModeTable *table, unsigned preset);
/* The play data's flag access in the shape golden_difficulty.h's appliers take (flags below 0x1600 only). */
const P4GoldenModeFlags *p4_golden_difficulty_flag_io(void);
/* 1 while Golden's Camp offers the difficulty page: flag dword +0x100 & 3, flags 2048 (a clear exists) / 2049, in the retail flag array. P4PC_GOLDEN_DIFFICULTY_UNLOCK=1 (witness
 * diagnostic) offers it without them. */
int p4_golden_difficulty_change_allowed(void);
/* The new-game default: every column flag cleared, word = Normal (BF 151 before its screen exists, and its fallback). */
void p4_golden_difficulty_choose_normal(void);

#ifdef __cplusplus
}
#endif
#endif
