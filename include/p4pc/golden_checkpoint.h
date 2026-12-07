/* Golden mode's play-data checkpoint: the snapshot that BF 4149 restores.
 *
 * Golden's field root task (the P4G.exe function at 0x642D50, the counterpart of the PS2 FldRootUpdate 0x155360) copies the whole play-data block
 * (0xA344 bytes at 0x4DDC3B0) to a second block (0x4DE66F8) at 0x643C24: once per field load, when the field is ready (the field script has run, the
 * root leaves its load states), for the tile dungeon floors (field 40..59, room 0: the PS2 "band A") and for the dungeon lobby / boss-room fields 23..31
 * (room 1 or 2; field 23 also room 3; field 29 only room 2). The restore is BF 4149 (0x68C1D0), which the party-wipe procedure `dng_decease` of field.bf
 * runs on "Continue" before RESET_FLOOR and the floor call: the party returns to the floor with exactly the play data it entered the floor with.
 * docs/golden_mode/specs/re/dungeon-checkpoint-continue-golden-vs-ps2.md has the reading and the PS2 comparison.
 *
 * The PS2 guest keeps the play data in the save-image sections (include/p4pc/lockstep_save_sections.inc), so the checkpoint is those sections (names, party,
 * community, items, personas, flags, script values, calendar, money, knowledge ...; not the three sections the image derives at save time from the field
 * state, nor the step table and the non-compact blocks, which Golden's block cannot hold) plus what Golden mode keeps outside guest memory: the flag/value
 * extension past the PS2 arrays (golden_flags.h) and the two native sidecars (expanded item table, enemy knowledge). PS2 mode never calls this. */
#ifndef P4PC_GOLDEN_CHECKPOINT_H
#define P4PC_GOLDEN_CHECKPOINT_H
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The exact guard of 0x643BC1..0x643C22 for the current field id (major) and room (minor): 1 when Golden takes the checkpoint for this field. */
int p4_golden_checkpoint_wanted(uint32_t major, uint32_t minor);

/* The field root's "ready" point (the PS2 FldRootUpdate state 12 -> 13 transition, after the field script): takes the checkpoint when
 * p4_golden_checkpoint_wanted() says so for the field id and room of the field scene state (iGpffff9db0 +0 / +4). Golden mode only (the caller tests p4_game_mode()). */
void p4_golden_checkpoint_field_ready(void);
/* The same for a given field id and room. */
void p4_golden_checkpoint_floor_ready(uint32_t major, uint32_t minor);

/* Copies the play data into the checkpoint (replacing the previous one). Returns 0 on success, nonzero when a sidecar could not be captured (the previous
 * checkpoint is then dropped: a half-built one is never kept). */
int p4_golden_checkpoint_take(void);

/* BF 4149: copies the checkpoint over the live play data. Returns 1 when it restored, 0 when no checkpoint exists (nothing is touched; the real build
 * would copy its zeroed snapshot block over the save: not reproduced) and -1 when the native state is no longer the captured one (nothing is touched). */
int p4_golden_checkpoint_restore(void);

/* 1 once a checkpoint exists. */
int p4_golden_checkpoint_valid(void);

/* FNV-1a 64 of the checkpoint's guest bytes (0 when none), and of the same sections live, for witness logs and tests. */
uint64_t p4_golden_checkpoint_digest(void);
uint64_t p4_golden_checkpoint_live_digest(void);

#ifdef __cplusplus
}
#endif
#endif
