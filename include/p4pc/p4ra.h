/* RetroAchievements, Casual mode (docs/platform/retroachievements.md): the player integration the loader and the game loop call.
 * Off by default; refused in Golden mode, with mods or packs, in test/harness/scripted runs. With it off nothing of RetroAchievements runs, allocates or touches guest
 * memory. The same entry points also drive Recomp Achievements (RecompLauncher, docs/platform/recomp_achievements.md), which has no setting and does nothing unless
 * the launcher started the game; with neither system running p4_ra_active stays 0. */
#ifndef P4PC_P4RA_H
#define P4PC_P4RA_H

#ifdef __cplusplus
extern "C" {
#endif

/* 1 while RetroAchievements or Recomp Achievements (docs/platform/recomp_achievements.md) is running this process (read by the update loop). */
extern int p4_ra_active;

/* Set by the memory card when the game read a whole save in (a game load): Recomp Achievements tells the launcher, which counts unlocks right after it as Casual. */
extern void (*p4pc_save_loaded_hook)(void);

/* `p4pc --ra-login`: asks for the user name and password on the console, logs in, stores `[retroachievements] user`, `token` and `enabled = 1` in p4pc.ini.
 * Returns -1 when argv is not that command (the caller goes on), else the process exit code. The password is never stored or printed. */
int p4ra_login_cli(int argc, char **argv);

/* Startup, after the packages are admitted and before the game runs. `iso_path` is the player's disc image (P4PC_ISO when NULL). Decides with the gate
 * (src/platform/ra/p4ra_gate.h), logs one line when it says no, and otherwise logs in with the stored token and starts loading the set in the
 * background. Never fails the boot. */
void p4ra_init(const char *iso_path);

/* The end of one update of the game (p4dt_end_update, src/platform/dt.c): the PS2 ticks of the update are p4_dt_ticks (`completed` 0 treats it as none). Runs the set twice per tick,
 * and Recomp Achievements' rules (when the launcher started the game) the same number of times with the same memory view. */
void p4_ra_after_update(int completed);

/* Called by the input pump on every pad read: when the game has not updated for a second (paused, stalled, in the background) it runs rc_client_idle once a second, so the
 * sign-in, queued unlocks and the session ping carry on. Costs one compare while the game runs; does nothing with RetroAchievements off. */
void p4_ra_idle_pump(void);

/* One line for the Config > SUPPORT page and the log: "off", "not logged in", "<user>: <game>, N/M achievements"... into buffer. */
void p4ra_status_line(char *buffer, unsigned capacity);

#ifdef __cplusplus
}
#endif
#endif
