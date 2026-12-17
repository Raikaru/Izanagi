/* The one view of the PS2's memory that the achievement systems read (docs/platform/retroachievements.md, "How the set reads the game"): RetroAchievements' client
 * (p4ra_core.c) and Recomp Achievements' memory rules (p4rl.c) both read the console through p4ra_mem_read, so there is one bounds check, one memcpy and one
 * answer to "what does the port represent". Read only; never writes, allocates or touches anything else. */
#ifndef P4PC_PLATFORM_RA_P4RA_MEM_H
#define P4PC_PLATFORM_RA_P4RA_MEM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* The RA address map of the PS2 (rcheevos rc_consoles: _rc_memory_regions_playstation2; Recomp Achievements' lists use the same addresses). Only System RAM is a view of
 * the port's state: the kernel area (BIOS) is not emulated and the scratchpad is not kept faithfully, so a read there is refused. */
#define P4RA_RAM_FIRST 0x00100000u
#define P4RA_RAM_LAST 0x01FFFFFFu
#define P4RA_SCRATCHPAD_FIRST 0x02000000u
#define P4RA_SCRATCHPAD_LAST 0x02003FFFu

/* The PS2 game updates every second vsync; an emulator evaluates the set at each vsync, so a set is evaluated this many times per game tick (hit counts and
 * "for N frames" conditions are written against that cadence). One update of the port, `ticks` PS2 ticks, runs P4RA_TICK_EVALUATIONS * ticks evaluations of every system. */
#define P4RA_TICK_EVALUATIONS 2

/* Copies `bytes` bytes of guest memory at the PS2 address `address` into `buffer`. Returns `bytes`, or 0 (nothing copied) for anything the port does not represent: zero
 * bytes, the kernel area, the scratchpad, or past the top of System RAM. */
uint32_t p4ra_mem_read(uint32_t address, uint8_t *buffer, uint32_t bytes);

#ifdef __cplusplus
}
#endif
#endif
