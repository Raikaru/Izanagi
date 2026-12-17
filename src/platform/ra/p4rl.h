/* Recomp Achievements (RecompLauncher's own achievement system), memory rules only: the port's side of third_party/rl_achievements (docs/platform/recomp_achievements.md).
 *
 * RecompLauncher starts the game with RL_SESSION naming a local pipe or socket and sends the list of rules for this game; the library (rl_ach_*) evaluates them on PS2 RAM
 * and tells the launcher about each unlock; the launcher shows the toast, saves, syncs and does the Ranked checks. The port never talks to an account or a server for this
 * and draws nothing: started without the launcher every call returns at once. It is separate from RetroAchievements (p4ra.c): they share the memory view (p4ra_mem.h),
 * the evaluation cadence and the gate (p4ra_gate.h), nothing else. Game thread only. */
#ifndef P4PC_PLATFORM_RA_P4RL_H
#define P4PC_PLATFORM_RA_P4RL_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct P4RlStats {
    int started;                 /* the library was initialised this run */
    uint64_t frames;             /* rl_ach_frame calls (P4RA_TICK_EVALUATIONS per game tick) */
    uint64_t reads;              /* memory reads the rules made */
    uint64_t unmapped_reads;     /* reads outside System RAM (refused: they return 0 bytes, rcheevos switches that rule off) */
    uint32_t first_unmapped;     /* the first such address, 0 if none */
    uint64_t unlocks;            /* unlocks the rules reported */
} P4RlStats;

/* Starts the library for this run. `refusal` is the gate's answer (p4ra_gate_reason with the sign-in parts satisfied; NULL or "" when the run may take part): anything else
 * leaves the library untouched, so the launcher never hears from this process and nothing is read or evaluated. `game_id` is the id on recomplauncher.com and `version` the release
 * (a leading 'v' is dropped), both sent in the launcher's hello. Returns 1 when started. Without RL_SESSION (or the launcher's Android intent) the library connects to nothing. */
int p4rl_start(const char *refusal, const char *game_id, const char *version);

/* The end of one update (p4_ra_after_update): `ticks` PS2 ticks passed. Runs the rules P4RA_TICK_EVALUATIONS times per tick. An update that is not a tick (the 60 to 144 fps
 * mode's in-between updates) does nothing: the rules look at the PS2's own state only. */
void p4rl_after_update(int ticks);

/* The memory the player loaded a save into changed under the rules (a save load, a memory card import): tells the launcher so a burst of unlocks right after it is Casual. */
void p4rl_save_loaded(void);

/* 1 once p4rl_start started the library. */
int p4rl_active(void);
/* 1 while connected to RecompLauncher. */
int p4rl_connected(void);
const P4RlStats *p4rl_stats(void);

/* The process is leaving: the last messages get a moment to go out, then the connection closes. Safe without p4rl_start. */
void p4rl_stop(void);

#ifdef __cplusplus
}
#endif
#endif
