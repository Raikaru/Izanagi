/* Recomp Achievements (RecompLauncher), memory rules only: see p4rl.h. */
#include "p4rl.h"

#include <stdio.h>
#include <string.h>

#include "p4ra_mem.h"
#include "rl_achievements.h"

#define UNMAPPED_LOGGED 16

static P4RlStats sStats;
static uint32_t sUnmappedSeen[UNMAPPED_LOGGED];
static unsigned sUnmappedSeenCount;

/* The library's read callback: the same view RetroAchievements reads. A read the port does not represent returns 0 bytes, which rcheevos treats as an invalid value, so a rule
 * on the kernel area or the scratchpad can never fire (the library tells the launcher the rule is broken for this build). */
static uint32_t read_memory(uint32_t address, uint8_t *buffer, uint32_t bytes, void *user)
{
    unsigned i;

    (void)user;
    sStats.reads++;
    if (p4ra_mem_read(address, buffer, bytes) != 0) {
        return bytes;
    }
    sStats.unmapped_reads++;
    if (sStats.first_unmapped == 0) {
        sStats.first_unmapped = address != 0 ? address : 0xFFFFFFFFu;
    }
    for (i = 0; i < sUnmappedSeenCount; i++) {
        if (sUnmappedSeen[i] == address) {
            return 0;
        }
    }
    if (sUnmappedSeenCount < UNMAPPED_LOGGED) {
        sUnmappedSeen[sUnmappedSeenCount++] = address;
        fprintf(stderr, "p4rl: unmapped read 0x%08x size %u (outside System RAM: refused)\n", (unsigned)address, (unsigned)bytes);
    }
    return 0;
}

static void on_unlock(uint32_t id, void *user)
{
    (void)id;
    (void)user;
    sStats.unlocks++;
}

int p4rl_start(const char *refusal, const char *game_id, const char *version)
{
    if (sStats.started) {
        return 1;
    }
    if (refusal != NULL && refusal[0] != '\0') {
        fprintf(stderr, "p4rl: Recomp Achievements is not started (it follows the same rules as RetroAchievements): %s\n", refusal);
        return 0;
    }
    if (version != NULL && version[0] == 'v') {
        version++;
    }
    memset(&sStats, 0, sizeof sStats);
    sUnmappedSeenCount = 0;
    rl_ach_set_info(game_id, version);
    rl_ach_on_unlock(on_unlock, NULL);
    /* "ps2": the console whose addresses the lists use (the same as RetroAchievements'). Returns 1 when connected to the launcher; 0 (not started from it) is the
     * normal case, the library then does nothing. */
    if (rl_ach_init("ps2", read_memory, NULL)) {
        fprintf(stderr, "p4rl: connected to RecompLauncher (Recomp Achievements, memory rules)\n");
    }
    sStats.started = 1;
    return 1;
}

void p4rl_after_update(int ticks)
{
    int i;

    if (!sStats.started || ticks <= 0) {
        return;
    }
    for (i = 0; i < ticks * P4RA_TICK_EVALUATIONS; i++) {
        sStats.frames++;
        rl_ach_frame();
    }
}

void p4rl_save_loaded(void)
{
    if (sStats.started) {
        rl_ach_save_loaded();
    }
}

int p4rl_active(void)
{
    return sStats.started;
}

int p4rl_connected(void)
{
    return sStats.started && rl_ach_connected();
}

const P4RlStats *p4rl_stats(void)
{
    return &sStats;
}

void p4rl_stop(void)
{
    if (!sStats.started) {
        return;
    }
    rl_ach_shutdown();
    sStats.started = 0;
}
