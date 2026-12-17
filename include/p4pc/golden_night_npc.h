/* Golden's night NPC tables and scripts (docs/golden_mode/specs/re/field-npc-night-tables-golden.md).
 *
 * P4G.exe (FUN_00675750 and FUN_00675AF0 for the pack and disc loads of the table and the script, FUN_0067D090 for the disc requests) names a field's NPC table and NPC script by the
 * time slot: with the slot byte 5 (night) it asks for `n%03d_%03d_yoru.bin` / `n%03d_%03d_yoru.bf` (`field/table/`, `field/script/`, or the pack member), in every other slot for the plain
 * `n%03d_%03d.bin` / `.bf`. The yoru files REPLACE the plain ones: a room that has no yoru file has no NPC table and no NPC script at night. The PS2 engine (k_fldNpcTable.c) only ever
 * asks for the plain names, so without this hook Golden mode serves the day table and script at night (the Shopping District South street at 4/17 night showed the daytime NPCs
 * instead of Morooka, who sets flag 3399). Golden has six rooms with yoru files: 7_001, 8_001, 8_002, 8_009, 10_002 (each next to its plain pair) and 8_011 (night only). */
#ifndef P4PC_GOLDEN_NIGHT_NPC_H
#define P4PC_GOLDEN_NIGHT_NPC_H
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The time slot at which Golden asks for the night files. */
enum { P4_GOLDEN_NIGHT_SLOT = 5 };

/* 1 in Golden mode when `time_slot` (only its low byte counts, like datGetTimeSlot() & 0xFF) selects the night files. */
int p4_golden_night_npc_active(unsigned time_slot);
/* Rewrites `path` in place, `nNNN_MMM.bin|.bf` -> `nNNN_MMM_yoru.bin|.bf` (any directory prefix kept), when the night files are selected. Names of any other shape, a buffer without room for the longer
 * name and every other mode or slot are left as they are. Returns 1 when the name was rewritten. */
int p4_golden_night_npc_name(char *path, size_t capacity, unsigned time_slot);

#ifdef __cplusplus
}
#endif
#endif
