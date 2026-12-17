/* SPDX-License-Identifier: LicenseRef-reconstructed */
/* The delta-time mode (docs/platform/delta_time.md, include/p4pc/dt.h): the update loop at display rate for the converted parts of the game.
 *
 * One update of the game is one kwlnRunFrame. In the mode an update is either a tick update (a 30 Hz tick has been crossed: everything the PS2
 * does per update runs, as it does today) or a sub-tick update (nothing discrete runs: only the tasks that are converted to continuous state, and the
 * flip). The mode is on for an update only while every task alive is known (the roster below): a game state with an unknown task (a menu, a
 * battle, a shop) runs at the PS2's own 30 Hz update, exactly as the pinned game. */
#include "p4pc/dt.h"
#include "p4pc/dt_stash.h"

/* The roster tables (src/platform/dt_core.c): NULL-terminated lists of task names, compared on their first 23 characters (a task's 24-byte name field keeps a
 * NUL). CONT tasks run on every update, OK tasks on the tick only. Declared here and not in dt.h: every mirrored unit that includes dt.h would gain two
 * foreign declarations in the rewriter census. tests/dt_test.c checks every entry against the game's task names. */
extern const char *const p4dt_cont_names[];
extern const char *const p4dt_ok_names[];

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "p4pc/gmem.h"
#include "p4pc/hostpath.h"
#include "p4pc/os.h"
#include "p4pc/platform.h"
#include "config/p4cfg.h"
#include "p4pc/settings.h"

float p4_dt = 1.0f;
int32_t p4_dt_ticks = 1;
int32_t p4_dt_active = 0;
float p4_dt_phase = 0.0f;
static uint64_t sGameTicks;
static int sSpecNodes; /* the speculative ordering-table nodes of this update (see p4dt_spec_node) */
volatile float p4_dt_swap_hz = 0.0f;

extern int32_t p4pc_pad_peek_packet(uint8_t *out) __attribute__((weak));

/* ---- configuration ---- */

static uint32_t sRate;
static int sRateInit;

/* The Config row: Frame rate cycles 30 (the PS2's own update everywhere) and the rates the mode supports; the choice is saved and takes effect at the
 * next update. */
static const uint32_t kRates[] = {30, 60, 90, 120, 144};

static void rateFormat(char *value, size_t capacity, void *unused)
{
    (void)unused;
    snprintf(value, capacity, "%u", (unsigned)p4dt_rate());
}

static void rateAdjust(int direction, void *unused)
{
    const uint32_t cur = p4dt_rate();
    size_t i = 0, n = sizeof kRates / sizeof kRates[0];
    char text[16];

    (void)unused;
    for (size_t k = 0; k < n; k++)
        if (kRates[k] <= cur)
            i = k;
    if (direction == 0)
        direction = 1;
    i = (i + n + (size_t)(direction > 0 ? 1 : n - 1)) % n;
    snprintf(text, sizeof text, "%u", (unsigned)kRates[i]);
    if (p4cfg_set_str("video.framerate", text) == 0) {
        sRate = kRates[i];
        fprintf(stderr, "p4pc dt: frame rate %u (Config)\n", (unsigned)sRate);
    } else {
        p4_settings_message("Save failed. Nothing changed.");
    }
}

uint32_t p4dt_rate(void)
{
    if (!sRateInit) {
        static const P4SettingsEntry row = {.label = "Frame rate", .format = rateFormat, .adjust = rateAdjust, .flags = 0,
                                            .description = "Updates a second where the game runs on delta time (the field so far); the rest stays at 30."};
        const char *v = p4cfg_get("video.framerate");

        sRateInit = 1;
        /* A player run takes the default, every other run (tests, gates, captures, the lockstep) the PS2's 30: they name a rate explicitly. */
        sRate = p4dt_parse_rate(v, p4cfg_player_run() ? P4DT_RATE_DEFAULT : P4DT_RATE_MIN);
        if (sRate > P4DT_RATE_MIN)
            fprintf(stderr, "p4pc dt: delta-time mode, %u updates/s where the roster allows (video.framerate)\n", (unsigned)sRate);
        if (p4cfg_player_run())
            p4_settings_register(&row);
    }
    return sRate;
}

uint32_t p4dt_effective_rate(void)
{
    return p4dt_limit_rate(p4dt_rate(), p4_dt_swap_hz);
}

/* ---- the roster ----
 * CONT: a task that runs on every update of the mode: converted (its continuous state advances by p4_dt, its counters by p4_dt_ticks) or with no
 *       per-tick state at all. Everything that draws each update is here, because the ordering table is rebuilt every update.
 * OK:   a task with no drawing that runs on the 30 Hz tick only (its update is skipped on a sub-tick update): a state machine, a loader, a service.
 * Anything else alive turns the mode off for the update. P4PC_DT_CONT / P4PC_DT_OK add names (';' separated), P4PC_DT_ANY=1 admits every task
 * as OK: experiments, never a player. */
/* The two tables are in src/platform/dt_core.c (tests/dt_test.c checks their names against the game's task names). */

/* Tasks known by their update function, not their name: the BF script tasks are named by the procedure they run (sdl04_18_AM_A, f006_006_init,
 * 176_commu_open, ...), so the roster cannot list them. They are tick-only (OK): the script VM runs its commands, waits and timers on the tick, which
 * is what keeps every BF command on the PS2's tick at every rate. */
#define TASK_UPDATE_FN 0x30u
#define SCR_RUN_TASK_STEP 0x0029D870u /* scrRunTaskStep (FUN_0029D870) */
static const uint32_t kOkFn[] = {
    SCR_RUN_TASK_STEP,
    0,
};

static int fnOk(uint32_t fn)
{
    int i;

    for (i = 0; kOkFn[i] != 0; i++)
        if (kOkFn[i] == fn)
            return 1;
    return 0;
}

static int nameIn(const char *const *table, const char *name)
{
    int i;

    for (i = 0; table[i] != NULL; i++)
        if (strncmp(table[i], name, 0x18) == 0)
            return 1;
    return 0;
}

static int envList(const char *env, const char *name)
{
    const char *p = getenv(env);
    size_t n = strnlen(name, 0x18);

    while (p != NULL && *p != '\0') {
        const char *e = strchr(p, ';');
        size_t len = e != NULL ? (size_t)(e - p) : strlen(p);

        if (len == n && strncmp(p, name, n) == 0)
            return 1;
        p = e != NULL ? e + 1 : p + len;
    }
    return 0;
}

#define TASK_PRIORITY 0x20u
#define TASK_NEXT_IN_LIST 0x3Cu

static uint32_t g32(uint32_t guest, uint32_t off)
{
    return P4_G32(guest + off);
}

/* A task on the roster that is only idle part of the time: the mode is on only while it is idle (no effect plays). The fade controller (fadeCalc) was
 * here until the events slice: its counter is on the tick and fadeDraw (every update) reads it, so a fade no longer turns the mode off. */
static int idleEpl(uint32_t node)
{
    static int busy = -1;
    uint32_t work = g32(node, 0x38);

    /* The effect player is converted (docs/platform/delta_time.md, "The effect player"): it no longer turns the mode off while an effect plays. P4PC_DT_EPLBUSY=1 restores the old rule
     * (the gate's negative control). */
    if (busy < 0)
        busy = getenv("P4PC_DT_EPLBUSY") != NULL && getenv("P4PC_DT_EPLBUSY")[0] == '1';
    if (!busy)
        return 1;
    return work == 0 || P4_G32(work) != 2;
}

static const struct {
    const char *name;
    int (*idle)(uint32_t node);
} kIdle[] = {
    {"epl(kosaka)", idleEpl},
};

static int taskCont(const char *name)
{
    /* P4PC_DT_TICKONLY=<names> runs those tasks on the tick only whatever the roster says (the battle gate's negative control: a battle that is on the roster but not converted) */
    if (envList("P4PC_DT_TICKONLY", name))
        return 0;
    return nameIn(p4dt_cont_names, name) || envList("P4PC_DT_CONT", name);
}

static int taskOk(const char *name)
{
    static int any = -1;

    if (any < 0)
        any = getenv("P4PC_DT_ANY") != NULL && getenv("P4PC_DT_ANY")[0] == '1';
    return any || nameIn(p4dt_ok_names, name) || envList("P4PC_DT_OK", name) || envList("P4PC_DT_TICKONLY", name);
}

/* P4PC_DT_BTL_SUBSIM=1: the battle task runs its whole sim on the sub-tick updates too (the battle gate's negative control: a conversion that moved the sim off the tick). */
int p4dt_battle_subsim(void);
int p4dt_battle_subsim(void)
{
    static int on = -1;

    if (on < 0)
        on = getenv("P4PC_DT_BTL_SUBSIM") != NULL;
    return on;
}

int p4dt_task_runs_sub(const char *name)
{
    return taskCont(name);
}

/* ---- the task lists ---- */

#define LIST_RUNNING 0x00764AF4u /* iGpffffba04 */
#define LIST_WAITING 0x00764ADCu /* iGpffffb9ec */

/* 1 when every live task is on the roster and the field is running; the names of the others are logged once (P4PC_DT_LOG). */
static int rosterAllows(void)
{
    static int logOn = -1;
    static char seen[64][0x19];
    static int nseen;
    static size_t sLastBusy;
    uint32_t heads[2] = {LIST_RUNNING, LIST_WAITING};
    int field = 0, ok = 1, l;

    if (logOn < 0)
        logOn = getenv("P4PC_DT_LOG") != NULL;
    for (l = 0; l < 2; l++) {
        uint32_t node = g32(heads[l], 0);
        int guard = 0;

        while (node != 0 && guard++ < 2048) {
            const char *name = (const char *)P4_G2H(node);

            /* The mode runs where a converted state lives: the field (its root task), a shop (the shop controller; the shop loads its own scene and the field root is gone), a
             * battle (its task: the harness battle has no field underneath) or the city map (its task: the exit script ends the field before the map's scene loads). A home task
             * alone is never enough: every other task alive must be on the roster too. */
            if (strncmp(name, "field root", 0x18) == 0 || strncmp(name, "Y_FclShopMainProc", 0x18) == 0 || strncmp(name, "46ShopSystem", 0x18) == 0 ||
                strncmp(name, "battle", 0x18) == 0 || strncmp(name, "L map", 0x18) == 0)
                field = 1;
            {
                size_t k;

                for (k = 0; k < sizeof kIdle / sizeof kIdle[0]; k++)
                    if (strncmp(kIdle[k].name, name, 0x18) == 0 && !kIdle[k].idle(node)) {
                        ok = 0;
                        if (logOn && sLastBusy != k + 1) {
                            sLastBusy = k + 1;
                            fprintf(stderr, "p4pc dt: task \"%s\" is busy (flip %u)\n", kIdle[k].name, (unsigned)p4pc_flip_count());
                        }
                    }
            }
            if (!taskCont(name) && !taskOk(name) && !fnOk(g32(node, TASK_UPDATE_FN))) {
                ok = 0;
                if (logOn && nseen < 64) {
                    int i;

                    for (i = 0; i < nseen; i++)
                        if (strncmp(seen[i], name, 0x18) == 0)
                            break;
                    if (i == nseen) {
                        memcpy(seen[nseen], name, 0x18);
                        seen[nseen][0x18] = 0;
                        nseen++;
                        fprintf(stderr, "p4pc dt: task \"%.24s\" (update %08x) is not on the roster (flip %u)\n", name, (unsigned)g32(node, TASK_UPDATE_FN),
                                (unsigned)p4pc_flip_count());
                    }
                }
            }
            node = g32(node, TASK_NEXT_IN_LIST);
        }
    }
    return field && ok;
}

/* ---- the update loop ---- */

static P4DtClock sMeasure; /* the step of each update, on p4pc_dt_clock_ns */
static P4DtClock sGrid;    /* the deadlines of the flips, on the scheduler's time */
static int sOn;
static uint32_t sOnRate; /* the rate the clocks were reset for */
static uint64_t sUpdates, sSubs, sTicks, sOffUpdates;
static int sStaleWakeups; /* the mode has run since the CRI handshake last slept */

/* The mode ends: this update is a plain tick update (one tick; dt 1, or the rest of the tick when the mode ends on the tick that completes one). */
static void goOff(float dt)
{
    if (sOn) {
        sOn = 0;
        p4pc_dt_carry_slack_ns(0);
        if (getenv("P4PC_DT_LOG") != NULL)
            fprintf(stderr, "p4pc dt: off at flip %u tick %llu after %llu updates (%llu sub-tick)\n", (unsigned)p4pc_flip_count(), (unsigned long long)sGameTicks, (unsigned long long)sUpdates,
                    (unsigned long long)sSubs);
    }
    p4_dt = dt;
    p4_dt_ticks = 1;
    p4_dt_active = 0;
    p4_dt_phase = 0.0f;
    sGameTicks++;
    sOffUpdates++;
}

/* ---- fields a sub-tick update shows between the ticks (the fcl tween engine, src/Yajima/y_draw.c) ----
 * p4dt_stash keeps the tick's bytes of a field that a sub-tick update is about to overwrite with the tween shown between the ticks; the next update puts them back
 * before any task runs, so the state machines that read the fields on the tick (a tween that starts where another one is, a flag that waits for one to end) see the PS2's
 * values and the draw of the sub-tick update has used the shown ones. Every update begins by putting back what the update before it stashed (newest first). */
#define STASH_MAX 4096
#define STASH_BYTES 8
#define GP_CURRENT_CAMERA 0x00764B70u /* iGpffffba80: kwlnGetCamera() */

/* What a stashed field belongs to (include/p4pc/dt_stash.h; public issue 54's follow-up): the camera's stash is put back at the start of the NEXT update, and a battle, a floor
 * change or the end of an event may destroy the camera task, the player's frame and the camera's matrices in between: the bytes would be written into freed memory, or into whatever
 * was allocated there since. An entry with an owner is put back only while the owner is what it was when the entry was made; otherwise it is dropped (nothing is left to put back). */
static P4DtStashOwner sOwner; /* the owner of the p4dt_stash calls made while it is set (the camera's stash functions set it and clear it) */
static uint64_t sStashDropped, sStashPutBack, sStashRestores;

static P4DtStashEntry sStash[STASH_MAX];
static int sStashN;

void p4dt_stash(void *ptr, uint32_t len);
void p4dt_stash(void *ptr, uint32_t len)
{
    if (!p4_dt_active || p4_dt_ticks != 0 || ptr == NULL || len == 0 || len > STASH_BYTES)
        return;
    if (sStashN == STASH_MAX)
        return;
    sStash[sStashN].ptr = (uint8_t *)ptr;
    sStash[sStashN].len = len;
    sStash[sStashN].owner = sOwner;
    memcpy(sStash[sStashN].bytes, ptr, len);
    sStashN++;
}

/* a position (three floats, 12 bytes) */
void p4dt_stash_v3(void *v);
void p4dt_stash_v3(void *v)
{
    p4dt_stash(v, 8);
    p4dt_stash((uint8_t *)v + 8, 4);
}

/* 1 when the field camera task `node` is alive with the work block `work` (both task lists: the running one and the waiting one). */
static int cameraTaskAlive(uint32_t node, uint32_t work)
{
    uint32_t heads[2] = {LIST_RUNNING, LIST_WAITING};
    int l;

    for (l = 0; l < 2; l++) {
        uint32_t n = g32(heads[l], 0);
        int guard = 0;

        while (n != 0 && guard++ < 2048) {
            if (n == node)
                return strncmp((const char *)P4_G2H(n), "field camera controler", 22) == 0 && g32(n, 0x38u) == work;
            n = g32(n, TASK_NEXT_IN_LIST);
        }
    }
    return 0;
}

static uint32_t worldWord(void *user, uint32_t guest)
{
    (void)user;
    return P4_G32(guest);
}

static int worldCameraTaskAlive(void *user, uint32_t node, uint32_t work)
{
    (void)user;
    return cameraTaskAlive(node, work);
}

static void stashRestore(void)
{
    static int check = -1, log = -1;
    static const P4DtStashWorld world = {worldWord, worldCameraTaskAlive, GP_CURRENT_CAMERA, NULL};
    int dropped = 0, put;

    if (check < 0) {
        const char *e = getenv("P4PC_DT_STASHCHECK"); /* 0: the old behaviour (every entry is put back), the owners still counted: the gate's negative control */
        check = e == NULL || atoi(e) != 0;
        log = getenv("P4PC_DT_LOG") != NULL;
    }
    if (sStashN == 0)
        return;
    put = p4dt_stash_restore(sStash, sStashN, &world, check, &dropped);
    sStashPutBack += (uint64_t)put;
    sStashRestores++;
    if (dropped != 0) {
        sStashDropped += (uint64_t)dropped;
        if (log)
            fprintf(stderr, "p4pc dt: stash: %d of %d entries %s, their owner is gone (flip %u, %llu in all)\n", dropped, sStashN, check ? "dropped" : "WRITTEN ANYWAY (P4PC_DT_STASHCHECK=0)",
                    (unsigned)p4pc_flip_count(), (unsigned long long)sStashDropped);
    }
    if (log && sStashRestores % 1000u == 0)
        fprintf(stderr, "p4pc dt: stash: %llu entries put back, %llu dropped in %llu restores (flip %u)\n", (unsigned long long)sStashPutBack, (unsigned long long)sStashDropped,
                (unsigned long long)sStashRestores, (unsigned)p4pc_flip_count());
    sStashN = 0;
}

/* The field camera's frame (the current camera's parent frame: its modelling matrix at +0x10 and the world matrix at +0x50) is a continuous state that the camera task
 * rewrites on every update from the player's (shown) position; the PS2's tick logic reads it (the player's heading is the stick turned by the camera's yaw), so a
 * tick must find what the last tick's update left, as at 30: a sub-tick update stashes it before any task runs and the next update puts it back. */
static void p4dtStashCameraFrame(void)
{
    uint32_t cam = P4_G32(GP_CURRENT_CAMERA), frame, k;

    if (cam < 0x100000u || cam > 0x02000000u)
        return;
    frame = P4_G32(cam + 4u);
    if (frame < 0x100000u || frame > 0x02000000u)
        return;
    sOwner.kind = P4DT_STASH_CAMFRAME;
    sOwner.a = cam;
    sOwner.b = frame;
    for (k = 0x10u; k < 0x90u; k += 8u)
        p4dt_stash(P4_G2H(frame + k), 8);
    memset(&sOwner, 0, sizeof sOwner);
}

void p4dt_begin_update(void)
{
    const uint32_t rate = p4dt_effective_rate();
    int hold = 0;

    stashRestore();
    sSpecNodes = 0;

    if (rate <= P4DT_RATE_MIN || !rosterAllows()) {
        /* The mode ends on a tick boundary: the plain tick updates after it then begin where the mode's tick updates would have, on the same 1/30 s grid
         * as a run that never had the mode (an update in the middle of a tick takes the whole tick, and the disc and the sound, which complete on the
         * scheduler's time, would see it half a tick early: every wait after a switch ended a tick off). A switch in the middle of a tick runs on as a
         * sub-tick update (its unknown tasks wait for the tick) up to the tick that ends the mode. */
        if (!(sOn && rate > P4DT_RATE_MIN && rate == sOnRate && p4dtc_phase(&sMeasure) > 0.0f)) {
            goOff(1.0f);
            return;
        }
        hold = 1;
    }
    if (sOn && rate != sOnRate)
        sOn = 0; /* the display changed its refresh rate (or the setting did): the clocks start over at the new rate */
    if (!sOn) {
        sOn = 1;
        sOnRate = rate;
        p4dtc_reset(&sMeasure, rate);
        p4dtc_reset(&sGrid, rate);
        {
            /* The carried clock keeps its own late limit (kernel_thread.c KT_CARRY_MAX_NS): a shorter one drops scheduler time at every late wait and the audio's
             * stream producers, which run on that clock, fall behind the device (docs/platform/delta_time.md). P4PC_DT_SLACK_MS overrides it for an experiment. */
            const char *sl = getenv("P4PC_DT_SLACK_MS");
            p4pc_dt_carry_slack_ns(sl != NULL ? (uint64_t)(atof(sl) * 1e6) : 0);
        }
        if (getenv("P4PC_DT_LOG") != NULL)
            fprintf(stderr, "p4pc dt: on at flip %u tick %llu (%u/s)\n", (unsigned)p4pc_flip_count(), (unsigned long long)sGameTicks, (unsigned)rate);
    }
    p4dtc_begin(&sMeasure, p4pc_dt_clock_ns() * P4DT_NS_UNITS, &p4_dt, &p4_dt_ticks);
    if (hold && p4_dt_ticks != 0) {
        goOff(p4_dt); /* the continuous state is already part of a tick ahead: this update adds the rest of it */
        return;
    }
    p4_dt_active = 1;
    p4_dt_phase = p4_dt_ticks != 0 ? 0.0f : p4dtc_phase(&sMeasure);
    sGameTicks += (uint64_t)p4_dt_ticks;
    sStaleWakeups = 1;
    sUpdates++;
    sTicks += (uint64_t)p4_dt_ticks;
    if (p4_dt_ticks == 0) {
        sSubs++;
        p4dtStashCameraFrame();
    }
    {
        /* P4PC_DT_TICKLOG=<from>,<to> logs the tick, phase and step of every update between two flips: the shown time of a captured frame (tools/dt_battle_smooth.py) */
        static int init;
        static unsigned lo, hi;

        if (!init) {
            const char *e = getenv("P4PC_DT_TICKLOG");

            init = 1;
            if (e != NULL)
                sscanf(e, "%u,%u", &lo, &hi);
        }
        if (hi != 0 && p4pc_flip_count() >= lo && p4pc_flip_count() <= hi)
            fprintf(stderr, "p4pc dtu: flip %u ticks %d phase %.3f dt %.4f\n", (unsigned)p4pc_flip_count(), (int)p4_dt_ticks, (double)p4_dt_phase, (double)p4_dt);
    }
}

/* RetroAchievements, Casual mode (include/p4pc/p4ra.h, docs/platform/retroachievements.md): the end of every update is where the set is evaluated, after the
 * update has finished (never inside the game's own code, so the decomp mirror is untouched). 0 unless the player turned it on and nothing refuses it. */
extern int p4_ra_active;
extern void p4_ra_after_update(int completed);

static void p4dtStateLog(void);

static void p4dtPacketLog(void);
static void p4dtFieldLog(void);
static void p4dtRngLogOutside(void);
static void p4dtPlayerLog(void);

/* Called at the end of every update by p4dt_end_update when set (the F12 report: src/platform/diag/p4f12_glue.c); NULL in every run that has no use for it. Declared where it is
 * used, not in dt.h: that header reaches every game source, and the 64-bit rewriter's census counts what it sees there. */
void (*p4dt_update_hook)(void);

void p4dt_end_update(void)
{
    p4dtPlayerLog();
    p4dtRngLogOutside();
    p4dtStateLog();
    p4dtPacketLog();
    p4dtFieldLog();
    if (p4_ra_active) {
        p4_ra_after_update(1);
    }
    if (p4dt_update_hook != NULL) {
        p4dt_update_hook();
    }
}

uint64_t p4dt_game_ticks(void)
{
    return sGameTicks;
}

/* ---- speculative draw callbacks (menus slice) ----
 * A draw callback that steps its own animation (a menu's tweens, a transition's frame counter) cannot be split into a step and a draw. On a sub-tick
 * update p4dt_spec_begin saves the work block of the callback and the game's random generator, the callback runs one tick ahead (its integer counters
 * advance, its tweens are evaluated between the tick and the next one: p4dt_spec_frame), and p4dt_spec_end puts everything back, so the state the next tick
 * reads is the PS2's and the random draws of the speculative step are drawn again, the same, by the real tick. Nothing is saved on a tick update or with the
 * mode off: the callback is the retail function. */
#define SPEC_REGIONS 4
#define RNG_GEN_SLOT 0x00764708u /* iGpffffb618: offset of the current generator in D_008872E0 */
#define RNG_GEN_TABLE 0x008872E0u
static struct {
    uint8_t *work;
    uint32_t len;
    uint8_t *saved;
} sSpecRegion[SPEC_REGIONS];
static int sSpecDepth;
static uint32_t sSpecRngAddr;
static uint8_t sSpecRngSaved[16];
static uint8_t *sSpecRngTable;
static uint32_t sSpecRngTableLen;
static int sSpecDir = 1; /* the direction of the counters the step advances: 1 up, -1 down */

/* A model's look-at blend (mdlUpdateHierarchyPose: the head turns toward its target by `blend` of the remaining distance each tick): the factor (1 - blend) one update keeps. */
float p4dt_keep_step(float keep, float dt);
float p4dt_look_keep(float keep);
float p4dt_look_keep(float keep)
{
    return p4dt_keep_step(keep, p4_dt);
}

/* The slerp factor of one look-at update (the head's rotation moves `blend` of the way to its target each tick): the factor of the p4_dt of a tick, 1 - (1 - blend) ^ p4_dt; blend itself at 1.0f. */
float p4dt_look_blend(float blend);
float p4dt_look_blend(float blend)
{
    if (p4_dt == 1.0f || blend <= 0.0f || blend >= 1.0f)
        return blend;
    return 1.0f - p4dt_keep_step(1.0f - blend, p4_dt);
}

int p4dt_spec_begin(void *work, uint32_t len);
void p4dt_spec_end(void);
/* the field camera task ("field camera controler", FldCameraTaskUpdate): its block is 0x2D8 bytes */

/* The field camera runs on every update; its persistent state (the wall slide's owed yaw, the distance, its caches) advances on the tick with the PS2's whole step, and
 * a sub-tick update is a speculative step on a copy of the block (shown between the ticks, put back by p4dt_spec_end). Returns 1 when a step was begun. */
int p4dt_task_spec_begin(const void *task);
int p4dt_task_spec_begin(const void *task)
{
    uint32_t guest;

    if (!p4_dt_active || p4_dt_ticks != 0)
        return 0;
    guest = P4_H2G(task);
    if (strncmp((const char *)task, "field camera controler", 22) != 0)
        return 0;
    {
        /* the frames the camera keeps its state in (the follow target's frame at +0xC and the camera's parent frame at +0x10 of its block): their matrices are rewritten by
         * every update, so they are put back by the next one, as the camera's own frame is */
        uint32_t work = g32(guest, 0x38u), slot, k, fr;

        for (slot = 0xCu; slot <= 0x10u; slot += 4u) {
            fr = g32(work, slot);
            if (fr < 0x100000u || fr > 0x02000000u)
                continue;
            sOwner.kind = P4DT_STASH_CAMTASK;
            sOwner.a = guest;
            sOwner.b = work;
            sOwner.c = work + slot;
            sOwner.d = fr;
            for (k = 0x10u; k < 0x90u; k += 8u)
                p4dt_stash(P4_G2H(fr + k), 8);
        }
        memset(&sOwner, 0, sizeof sOwner);
    }
    {
        /* the three matrices the camera block points to (slotBuffer +0x2BC, matrix +0x2C0, cachedMatrix +0x2C4: the follow smoothing's memory) */
        uint32_t work = g32(guest, 0x38u), slot, k, m;

        for (slot = 0x2BCu; slot <= 0x2C4u; slot += 4u) {
            m = g32(work, slot);
            if (m < 0x100000u || m > 0x02000000u)
                continue;
            sOwner.kind = P4DT_STASH_CAMTASK;
            sOwner.a = guest;
            sOwner.b = work;
            sOwner.c = work + slot;
            sOwner.d = m;
            for (k = 0; k < 0x40u; k += 8u)
                p4dt_stash(P4_G2H(m + k), 8);
        }
        memset(&sOwner, 0, sizeof sOwner);
    }
    return p4dt_spec_begin(P4_G2H(g32(guest, 0x38u)), 0x2D8u);
}
float p4dt_spec_frame(void);
void p4dt_spec_direction(int direction);

int p4dt_spec_begin(void *work, uint32_t len)
{
    if (!p4_dt_active || p4_dt_ticks != 0 || work == NULL || len == 0 || sSpecDepth >= SPEC_REGIONS)
        return 0;
    if (sSpecDepth == 0) {
        uint32_t gen = P4_G32(RNG_GEN_SLOT);
        uint32_t st = RNG_GEN_TABLE + gen;
        uint32_t base = P4_G32(st);
        uint32_t max = P4_G32(st + 0xC);

        sSpecRngAddr = st;
        memcpy(sSpecRngSaved, P4_G2H(st), sizeof sSpecRngSaved);
        sSpecRngTableLen = max > base && max - base <= 0x4000 ? max - base : 0;
        if (sSpecRngTableLen != 0) {
            sSpecRngTable = (uint8_t *)realloc(sSpecRngTable, sSpecRngTableLen);
            memcpy(sSpecRngTable, P4_G2H(base), sSpecRngTableLen);
        }
    }
    sSpecRegion[sSpecDepth].work = (uint8_t *)work;
    sSpecRegion[sSpecDepth].len = len;
    sSpecRegion[sSpecDepth].saved = (uint8_t *)realloc(sSpecRegion[sSpecDepth].saved, len);
    memcpy(sSpecRegion[sSpecDepth].saved, work, len);
    sSpecDepth++;
    sSpecDir = 1;
    return 1;
}

void p4dt_spec_end(void)
{
    if (sSpecDepth == 0)
        return;
    sSpecDepth--;
    memcpy(sSpecRegion[sSpecDepth].work, sSpecRegion[sSpecDepth].saved, sSpecRegion[sSpecDepth].len);
    if (sSpecDepth == 0) {
        uint32_t base = *(const uint32_t *)sSpecRngSaved;

        memcpy(P4_G2H(sSpecRngAddr), sSpecRngSaved, sizeof sSpecRngSaved);
        if (sSpecRngTableLen != 0)
            memcpy(P4_G2H(base), sSpecRngTable, sSpecRngTableLen);
    }
}

/* Where a tween whose counter the speculative step has just advanced is shown: an up-counter minus the tick the step added plus the phase, a down-counter
 * (a fade out) plus the tick it removed minus the phase. */
float p4dt_spec_frame(void)
{
    if (sSpecDepth == 0)
        return 0.0f;
    return sSpecDir >= 0 ? p4_dt_phase - 1.0f : 1.0f - p4_dt_phase;
}

void p4dt_spec_direction(int direction)
{
    sSpecDir = direction;
}

int p4dt_spec_active(void);
int p4dt_spec_active(void)
{
    return sSpecDepth != 0;
}

/* ---- speculative ordering-table nodes (battle slices) ----
 * A task whose draw callbacks step their own state (the battle's panel, the sky) queues the node of such a callback on every update; on a sub-tick update it registers
 * the node (p4dt_spec_node, before it appends it) with the work block the callback steps. The ordering table's walker (sdkOtFlushBuckets) asks p4dt_ot_spec_begin for
 * every node it calls: a registered node runs as a speculative callback (p4dt_spec_begin / p4dt_spec_end around the call: the block and the random generator are put
 * back, so the tick that follows steps the same state from the same values and draws the same random numbers). Nothing is registered on a tick update or with the mode off. */
#define SPEC_NODES 64
static struct {
    const void *node;
    void *region;
    uint32_t len;
} sSpecNode[SPEC_NODES];

void p4dt_spec_node(const void *node, void *region, uint32_t len);
int p4dt_ot_spec_begin(const void *node);

void p4dt_spec_node(const void *node, void *region, uint32_t len)
{
    if (!p4_dt_active || p4_dt_ticks != 0 || node == NULL || region == NULL || len == 0 || sSpecNodes >= SPEC_NODES)
        return;
    sSpecNode[sSpecNodes].node = node;
    sSpecNode[sSpecNodes].region = region;
    sSpecNode[sSpecNodes].len = len;
    sSpecNodes++;
}

int p4dt_ot_spec_begin(const void *node)
{
    int i;

    for (i = 0; i < sSpecNodes; i++)
        if (sSpecNode[i].node == node)
            return p4dt_spec_begin(sSpecNode[i].region, sSpecNode[i].len);
    return 0;
}

/* ---- P4PC_DT_STATELOG=<file>: the battle gate (docs/platform/delta_time.md, "The battle gate") ----
 * After every tick update (every update at 30) while a battle is alive, one line of the battle's discrete state and the random generator, keyed by the tick since
 * the battle began. A converted battle must write the same lines at every frame rate: its sim is the PS2's, on the tick. */
#define BTL_CTX_PTR 0x0076449Cu /* gp-0x4C54: the battle context (btlTaskCreate) */

static void p4dtStateLog(void)
{
    static int init;
    static FILE *out;
    static uint64_t first = 0;
    static int began;
    uint32_t ctx, gen, st, base, max, i;
    uint64_t h = 1469598103934665603ull;

    if (!init) {
        const char *e = p4_host_getenv("P4PC_DT_STATELOG");

        init = 1;
        if (e != NULL && e[0] != '\0')
            out = p4_host_fopen(e, "w");
    }
    if (out == NULL || (p4_dt_active && p4_dt_ticks == 0))
        return;
    ctx = P4_G32(BTL_CTX_PTR);
    if (ctx < 0x100000u || ctx > 0x02000000u || (P4_G32(ctx + 0xC) & 1u) == 0) {
        began = 0;
        return;
    }
    if (!began) {
        began = 1;
        first = sGameTicks;
    }
    gen = P4_G32(RNG_GEN_SLOT);
    st = RNG_GEN_TABLE + gen;
    base = P4_G32(st);
    max = P4_G32(st + 0xC);
    for (i = 0; i < 16; i++)
        h = (h ^ ((const uint8_t *)P4_G2H(st))[i]) * 1099511628211ull;
    if (max > base && max - base <= 0x4000u)
        for (i = 0; i < max - base; i++)
            h = (h ^ ((const uint8_t *)P4_G2H(base))[i]) * 1099511628211ull;
    fprintf(out, "t=%llu state=%u flags=%08x bflags=%08x end=%d turns=%d queue=%04x acount=%d rng=%016llx\n", (unsigned long long)(sGameTicks - first), P4_G32(ctx + 0x2FC),
            P4_G32(ctx + 0xC), P4_G32(ctx + 0x10), (int)(int16_t)(P4_G32(ctx + 0x1C) & 0xFFFFu), (int)P4_G32(ctx + 0x20), P4_G32(ctx + 0x290) & 0xFFFFu, (int)P4_G32(ctx + 0x294),
            (unsigned long long)h);
    fflush(out);
}

/* ---- P4PC_DT_PKTLOG=<n>: which battle packets live on each of the four lists (step sides 0 and 1 of the battle task, 2 of the 3D draw, 3 of the 2D draw) ----
 * Every n updates, for each list the distinct (type, update function) pairs and how many packets share them; the lines show what a side that draws runs. */
static void p4dtPacketLog(void)
{
    static int init;
    static uint32_t every;
    uint32_t ctx, list;

    if (!init) {
        const char *e = getenv("P4PC_DT_PKTLOG");

        init = 1;
        every = e != NULL && e[0] != '\0' ? (uint32_t)atoi(e) : 0;
    }
    if (every == 0 || (p4_dt_active && p4_dt_ticks == 0) || sGameTicks % every != 0)
        return;
    ctx = P4_G32(BTL_CTX_PTR);
    if (ctx < 0x100000u || ctx > 0x02000000u || (P4_G32(ctx + 0xC) & 1u) == 0)
        return;
    for (list = 0; list < 4; list++) {
        uint32_t seen[16][3];
        int n = 0, i, guard = 0;
        uint32_t pk = P4_G32(ctx + 0x198 + list * 8 + 4);

        while (pk != 0 && guard++ < 4096) {
            uint32_t type = g32(pk, 0x40), fn = g32(pk, 0x6C);

            for (i = 0; i < n; i++)
                if (seen[i][0] == type && seen[i][1] == fn)
                    break;
            if (i == n && n < 16) {
                seen[n][0] = type;
                seen[n][1] = fn;
                seen[n][2] = 0;
                n++;
            }
            if (i < 16)
                seen[i][2]++;
            pk = g32(pk, 0x7C);
        }
        for (i = 0; i < n; i++)
            fprintf(stderr, "p4pc dtpkt: t=%llu list %u type %04x update %08x x%u\n", (unsigned long long)sGameTicks, (unsigned)list, (unsigned)seen[i][0], (unsigned)seen[i][1],
                    (unsigned)seen[i][2]);
    }
}

/* ---- P4PC_DT_FLDLOG=<file>: the field's actors (F2: enemies and followers) at every game tick ----
 * After every tick update (every update at 30), one line per live actor of the field's table (15 actors of 0x750 bytes at D_007E8C00: the model at +0x50, the active word at
 * +0x54, the kind at +0x1C8; the model's matrix position at +0x30) with its position, then the random generator's hash: the AI, the pop scheduler and the movement are on
 * the tick, so a walk with a still player must write the same lines at every frame rate. */
#define FLD_ACTORS 0x007E8C00u
#define FLD_ACTOR_STRIDE 0x750u
#define FLD_ACTOR_COUNT 15u

static void p4dtFieldLog(void)
{
    static int init;
    static FILE *out;
    uint32_t i, gen, st, base, max, k;
    uint64_t h = 1469598103934665603ull;
    int n = 0;

    if (!init) {
        const char *e = p4_host_getenv("P4PC_DT_FLDLOG");

        init = 1;
        if (e != NULL && e[0] != '\0')
            out = p4_host_fopen(e, "w");
    }
    if (out == NULL || (p4_dt_active && p4_dt_ticks == 0))
        return;
    for (i = 0; i < FLD_ACTOR_COUNT; i++) {
        uint32_t a = FLD_ACTORS + i * FLD_ACTOR_STRIDE, model = g32(a, 0x50);

        if (g32(a, 0x54) == 0 || model < 0x100000u || model > 0x02000000u)
            continue;
        {
            const float *pos = (const float *)P4_G2H(model + 0x30);

            fprintf(out, "t=%llu a%u kind=%u pos=%.3f,%.3f,%.3f\n", (unsigned long long)sGameTicks, (unsigned)i, (unsigned)(g32(a, 0x1C8) & 0xFFFFu), (double)pos[0], (double)pos[1], (double)pos[2]);
        }
        n++;
    }
    gen = P4_G32(RNG_GEN_SLOT);
    st = RNG_GEN_TABLE + gen;
    base = P4_G32(st);
    max = P4_G32(st + 0xC);
    for (k = 0; k < 16; k++)
        h = (h ^ ((const uint8_t *)P4_G2H(st))[k]) * 1099511628211ull;
    if (max > base && max - base <= 0x4000u)
        for (k = 0; k < max - base; k++)
            h = (h ^ ((const uint8_t *)P4_G2H(base))[k]) * 1099511628211ull;
    fprintf(out, "t=%llu actors=%d rng=%016llx\n", (unsigned long long)sGameTicks, n, (unsigned long long)h);
}

/* P4PC_DT_PLAYERLOG=<file>: the player's model position after every update (tick or sub-tick), with the game tick and the update's phase (the model pointer is D_007EFA00[0]) */
static void p4dtPlayerLog(void)
{
    static int init;
    static FILE *out;
    uint32_t model;

    if (!init) {
        const char *e = p4_host_getenv("P4PC_DT_PLAYERLOG");

        init = 1;
        if (e != NULL && e[0] != '\0')
            out = p4_host_fopen(e, "w");
    }
    if (out == NULL)
        return;
    model = g32(0x007EFA00u, 0);
    if (model < 0x100000u || model > 0x02000000u)
        return;
    {
        const float *pos = (const float *)P4_G2H(model + 0x30);
        const float *at = (const float *)P4_G2H(model + 0x20);

        {
            uint32_t cam = P4_G32(0x00764B70u), fr = cam >= 0x100000u && cam < 0x02000000u ? P4_G32(cam + 4u) : 0;
            const float *cm = fr >= 0x100000u && fr < 0x02000000u ? (const float *)P4_G2H(fr + 0x10u) : (const float *)at;

            fprintf(out, "t=%llu %s ph=%.3f pos=%.3f,%.3f,%.3f at=%.6f,%.6f cam_at=%.6f,%.6f cam_pos=%.4f,%.4f,%.4f pad=%04x,%02x%02x\n", (unsigned long long)sGameTicks,
                    p4_dt_active && p4_dt_ticks == 0 ? "SUB " : "tick", (double)p4_dt_phase, (double)pos[0], (double)pos[1], (double)pos[2], (double)at[0], (double)at[2], (double)cm[8], (double)cm[10],
                    (double)cm[12], (double)cm[13], (double)cm[14], (unsigned)(g32(0x008C024Cu, 0) & 0xFFFFu), (unsigned)(g32(0x008C025Cu, 0) & 0xFFu), (unsigned)((g32(0x008C025Cu, 0) >> 8) & 0xFFu));
        }
    }
}

/* ---- P4PC_DT_BFLOG: the BF commands' tick timestamps ---- */

#define SCR_WORK_PC 0x18u /* ScrScriptWork.pc: the first word after the 24-byte procedure name */
#define TASK_WORK 0x38u
#define EVT_NODE_TASK_UPDATE 0x002857C0u /* evtNodeTaskUpdate (FUN_002857C0): the update of the "evtEvent" task */

/* ---- the look-at controller's flags across a tick's sub-tick updates (public issue 42: a classmate's head twitched above 30 fps) ----
 * The pose update (mdlUpdateHierarchyPose) consumes the controller's flag word: the control task asks for a release or a target with a bit on the tick (mdlSetLookAtRequested,
 * mdlSetLookAtTargetPoint) and the pose update that reads it clears the mode bits once the head is back. The sub-tick updates between two ticks run no control task, so they
 * saw the consumed word: a head the tick released took the engaged path of the blend (the look pose's weight raised, the release weight put back to one) and the drawn pose
 * differed from the tick's on the frames between the ticks. A sub-tick update now runs with the word the tick's first pose update of that controller saw (without the
 * rotation-reset bit 0x200, which the first update consumes once) and leaves the word as the tick's last pose update left it. */
#define LOOKREC 128
static struct {
    const uint16_t *c;
    uint64_t tick;
    uint16_t entry, exit;
} sLookRec[LOOKREC];

static int lookRecFind(const uint16_t *c, int create)
{
    int i, free = -1, oldest = 0;

    for (i = 0; i < LOOKREC; i++) {
        if (sLookRec[i].c == c)
            return i;
        if (sLookRec[i].c == NULL) {
            if (free < 0)
                free = i;
        } else if (sLookRec[i].tick < sLookRec[oldest].tick) {
            oldest = i;
        }
    }
    if (!create)
        return -1;
    i = free >= 0 ? free : oldest;
    sLookRec[i].c = c;
    sLookRec[i].tick = ~0ull;
    return i;
}

void p4dt_look_pose_begin(uint16_t *flags)
{
    int i;

    if (!p4_dt_active || flags == NULL)
        return;
    if (p4_dt_ticks != 0) {
        i = lookRecFind(flags, 1);
        if (sLookRec[i].tick != sGameTicks) {
            sLookRec[i].tick = sGameTicks;
            sLookRec[i].entry = *flags;
            sLookRec[i].exit = *flags;
        }
        return;
    }
    i = lookRecFind(flags, 0);
    if (i >= 0 && sLookRec[i].tick == sGameTicks)
        *flags = (uint16_t)(sLookRec[i].entry & ~0x200u);
}

void p4dt_look_pose_end(uint16_t *flags)
{
    int i;

    if (!p4_dt_active || flags == NULL)
        return;
    i = lookRecFind(flags, 0);
    if (i < 0 || sLookRec[i].tick != sGameTicks)
        return;
    if (p4_dt_ticks != 0)
        sLookRec[i].exit = *flags;
    else
        *flags = sLookRec[i].exit;
}

/* P4PC_DT_LOOKLOG=<file> (diagnostic, public issue 42: the classroom): after every update of "field camera controler" the camera's near-fade latch (faded +0x298, fadeTask +0x2A8) and
 * the chased model's colour alpha and draw flags; after every update of "npc control" the NPC's head look controller (flags, blend, rotation quaternion, target) of its model. */
static void p4dtLookLog(const void *task)
{
    static int init;
    static FILE *out;
    const char *name = (const char *)task;
    uint32_t guest, work;

    if (!init) {
        const char *e = p4_host_getenv("P4PC_DT_LOOKLOG");

        init = 1;
        if (e != NULL && e[0] != '\0')
            out = p4_host_fopen(e, "w");
    }
    if (out == NULL)
        return;
    guest = P4_H2G(task);
    work = g32(guest, 0x38u);
    if (work < 0x100000u || work > 0x02000000u)
        return;
    if (strncmp(name, "field camera controler", 22) == 0) {
        uint32_t res = g32(work, 0x288u), model = res >= 0x100000u && res < 0x02000000u ? g32(res, 0x164u) : 0;

        if (model < 0x100000u || model > 0x02000000u)
            return;
        fprintf(out, "t=%llu %s ph=%.3f CAM faded=%u fadeTask=%08x dist=%.2f/%.2f min=%.1f modelcol=%08x flags=%08x\n", (unsigned long long)sGameTicks,
                p4_dt_active && p4_dt_ticks == 0 ? "SUB " : "tick", (double)p4_dt_phase, (unsigned)g32(work, 0x298u), (unsigned)g32(work, 0x2A8u),
                (double)*(const float *)P4_G2H(work + 0x294u), (double)*(const float *)P4_G2H(work + 0x28Cu), (double)*(const float *)P4_G2H(work + 0x290u),
                (unsigned)g32(model, 0xD0u), (unsigned)g32(model, 0xD8u));
    } else if (strncmp(name, "npc control", 11) == 0) {
        uint32_t actor = g32(work, 0x0Cu), model = actor >= 0x100000u && actor < 0x02000000u ? g32(actor, 0x164u) : 0;
        const float *q;

        if (model < 0x100000u || model > 0x02000000u || g32(work, 0u) < 4u)
            return;
        q = (const float *)P4_G2H(model + 0x150u);
        fprintf(out, "t=%llu %s ph=%.3f NPC %08x state=%u look=%04x blend=%.4f q=%.5f,%.5f,%.5f,%.5f tgt=%.1f,%.1f,%.1f modelcol=%08x pos=%.1f,%.1f,%.1f\n", (unsigned long long)sGameTicks,
                p4_dt_active && p4_dt_ticks == 0 ? "SUB " : "tick", (double)p4_dt_phase, (unsigned)model, (unsigned)g32(work, 0u), (unsigned)(g32(model, 0x140u) & 0xFFFFu),
                (double)*(const float *)P4_G2H(model + 0x144u), (double)q[0], (double)q[1], (double)q[2], (double)q[3], (double)*(const float *)P4_G2H(model + 0x17Cu),
                (double)*(const float *)P4_G2H(model + 0x180u), (double)*(const float *)P4_G2H(model + 0x184u), (unsigned)g32(model, 0xD0u),
                (double)*(const float *)P4_G2H(model + 0x30u), (double)*(const float *)P4_G2H(model + 0x34u), (double)*(const float *)P4_G2H(model + 0x38u));
    }
}

/* The field camera between two ticks (public issue 42: "the camera can sometimes start shaking" near the classroom's walls). A sub-tick update is a speculative step of the camera
 * task (slice 19): its wall handling (the ray from the player to the wanted position, FldFrame_RaycastField, and the sphere test) is evaluated at the camera's yaw half way between
 * two ticks, where a corner or a frame of the wall can be in the way that neither tick sees: the camera is pulled in to the wall's distance for that one update and is back at
 * the next tick (measured: about one sub-tick update in a hundred while the camera is turned against a wall, 50 units nearer than both ticks). The PS2 never evaluates
 * the wall there. The camera frame's position (relative to its parent, which sits on the player) after every tick update is kept; a sub-tick update whose camera is more than
 * a fifth nearer than the nearer of the last two ticks (and 6 units) is moved back along its own line to where the two ticks put it. P4PC_DT_CAMSMOOTH=0 turns it off. */
static void p4dtCameraSmooth(const void *task)
{
    static int rule = -1;
    static float tick[2][3];
    static int have;
    uint32_t cam, fr;
    float *pos;
    float len, l0, l1, lo, e, margin;

    if (!p4_dt_active) {
        have = 0;
        return;
    }
    if (strncmp((const char *)task, "field camera controler", 22) != 0)
        return;
    if (rule < 0) {
        const char *e2 = p4_host_getenv("P4PC_DT_CAMSMOOTH");

        rule = e2 == NULL || atoi(e2) != 0;
    }
    if (!rule)
        return;
    cam = P4_G32(0x00764B70u);
    if (cam < 0x100000u || cam >= 0x02000000u)
        return;
    fr = P4_G32(cam + 4u);
    if (fr < 0x100000u || fr >= 0x02000000u)
        return;
    pos = (float *)P4_G2H(fr + 0x40u); /* the camera frame's modelling matrix (+0x10), position row (+0x30) */
    if (p4_dt_ticks != 0) {
        memcpy(tick[0], tick[1], sizeof tick[0]);
        memcpy(tick[1], pos, sizeof tick[1]);
        if (have < 2)
            have++;
        return;
    }
    if (have < 2)
        return;
    len = sqrtf(pos[0] * pos[0] + pos[1] * pos[1] + pos[2] * pos[2]);
    l0 = sqrtf(tick[0][0] * tick[0][0] + tick[0][1] * tick[0][1] + tick[0][2] * tick[0][2]);
    l1 = sqrtf(tick[1][0] * tick[1][0] + tick[1][1] * tick[1][1] + tick[1][2] * tick[1][2]);
    lo = l0 < l1 ? l0 : l1;
    margin = 0.2f * lo > 6.0f ? 0.2f * lo : 6.0f;
    if (len <= 0.0f || len >= lo - margin)
        return;
    e = l1 + p4_dt_phase * (l1 - l0);
    if (e < lo - margin)
        e = lo - margin;
    {
        const float k = e / len;

        pos[0] *= k;
        pos[1] *= k;
        pos[2] *= k;
        /* The frame's world matrix is out of date: RwFrameUpdateObjects marks the hierarchy dirty the way RenderWare does, root flags AND the root's link in the dirty frame
         * list. Setting the private flags by hand (public issue 54) left a frame that claims to be listed and is not: RwFrameUpdateObjects then never listed it, and the
         * RwFrameRemoveChild / RwFrameDestroy that follows (a battle or a floor change) unlinked a link that was in no list, which turned the dirty list into a ring that
         * _rwFrameSyncDirty (CameraBeginUpdate) walked forever. */
        extern void *func_003e9680(void *); /* RwFrameUpdateObjects */

        func_003e9680(P4_G2H(fr));
    }
}

/* The field camera recovers its distance from a wall all or nothing (FldCameraTaskUpdate: the distance goes up by the player's step, at most 15, and is kept only when the 55 unit
 * sphere is free at the new distance, else it is put back: a camera that rests against a wall tries and fails on every tick). A sub-tick update is a speculative step that tries the
 * same whole step, with the same test, and then shows the share of it that the phase is: `position` (the camera's wanted position, which the update hands to K_ClumpLookAtBasis) is
 * moved back along the push from `after` to `before + phase * (after - before)`. The step used to be scaled by the phase (twice: the square of it) and tested at that partial
 * distance, where the sphere was free: the camera showed 1.7 and 6.7 units out (at 90) between two ticks that both put it against the wall (public issue 42, the classroom). */
void p4dt_cam_shown(float *position, const float *push, float before, float after);
void p4dt_cam_shown(float *position, const float *push, float before, float after)
{
    float shown, k;

    if (!p4_dt_active || p4_dt_ticks != 0 || after <= 0.0f || after == before)
        return;
    shown = before + (after - before) * p4_dt_phase;
    k = 1.0f - shown / after;
    position[0] -= push[0] * k;
    position[1] -= push[1] * k;
    position[2] -= push[2] * k;
}

void p4dt_bf_log(const void *task)
{
    static int on = -1;
    static struct {
        uint32_t work;
        int32_t pc;
    } last[512];
    static int n;
    const char *name = (const char *)task;
    uint32_t guest, work;
    int32_t pc;
    int i;

    p4dtLookLog(task);
    p4dtCameraSmooth(task);
    if (on < 0)
        on = getenv("P4PC_DT_BFLOG") != NULL;
    if (!on)
        return;
    guest = P4_H2G(task);
    if (g32(guest, TASK_UPDATE_FN) == EVT_NODE_TASK_UPDATE) {
        /* The event player: its timeline frame (EvtEventWork.frame), which every event command is keyed to. */
        static int32_t lastFrame = -2;
        uint32_t evtTask = g32(g32(guest, TASK_WORK), 0x0C); /* EvtEventTask.eventTask */
        int32_t frame = evtTask != 0 ? (int32_t)g32(g32(evtTask, TASK_WORK), 0x14) : -1;

        if (frame != lastFrame) {
            fprintf(stderr, "p4pc ev: t=%llu frame %d->%d\n", (unsigned long long)sGameTicks, (int)lastFrame, (int)frame);
            lastFrame = frame;
        }
        {
            /* EvtEventWork.waitFlags: what the event waits on (message window 0x20, fade 0x2000, tasks 0x200..0x800, the script loader 0x80000, ...) */
            static uint32_t lastWait = 0xFFFFFFFFu;
            uint32_t wait = evtTask != 0 ? g32(g32(evtTask, TASK_WORK), 0) : 0;

            if (wait != lastWait) {
                fprintf(stderr, "p4pc evw: t=%llu wait %08x->%08x\n", (unsigned long long)sGameTicks, (unsigned)(lastWait == 0xFFFFFFFFu ? 0u : lastWait), (unsigned)wait);
                lastWait = wait;
            }
        }
        return;
    }
    if (g32(guest, TASK_UPDATE_FN) != SCR_RUN_TASK_STEP)
        return;
    work = g32(guest, TASK_WORK);
    if (work == 0)
        return;
    pc = (int32_t)g32(work, SCR_WORK_PC);
    for (i = 0; i < n; i++)
        if (last[i].work == work)
            break;
    if (i == n) {
        if (n == 512)
            return;
        last[n].work = work;
        last[n].pc = -1;
        n++;
    }
    if (last[i].pc != pc) {
        fprintf(stderr, "p4pc bf: t=%llu %.24s pc %d->%d\n", (unsigned long long)sGameTicks, name, (int)last[i].pc, (int)pc);
        last[i].pc = pc;
    }
}

int p4dt_stale_wakeups(void)
{
    return sStaleWakeups;
}

void p4dt_stale_wakeups_done(void)
{
    sStaleWakeups = 0;
}

/* The step of an animation layer's clock (mdlAdvanceLayer): p4_dt of the update, except a prop's layer (p4dt_layer_ticks_only: the Midnight Channel's TV in the room, whose
 * static is a looping animation of a few nodes whose every sample is a different picture), which takes the whole tick on a tick update and nothing between the ticks, as the
 * PS2 shows it. `layer` is the layer's state inside the model (layer 0 at +0xEC, layer 1 at +0x190; the model's class is at +0xD4, its animation hierarchy at layer +0x20 with
 * the node count at +4). P4PC_DT_PROPS=0 turns the rule off. */
float p4dt_layer_dt(const void *layer);
float p4dt_layer_dt(const void *layer)
{
    static int rule = -1;
    uint32_t la, h;
    int nodes;

    if (!p4_dt_active || layer == NULL)
        return p4_dt;
    if (rule < 0) {
        const char *e = p4_host_getenv("P4PC_DT_PROPS");

        rule = e == NULL || atoi(e) != 0;
    }
    if (!rule)
        return p4_dt;
    la = (uint32_t)P4_H2G(layer);
    h = g32(la, 0x20u);
    if (h < 0x100000u || h > 0x02000000u)
        return p4_dt;
    nodes = (int)g32(h, 4u);
    /* the layer is slot 0 (+0xEC) or slot 1 (+0x190) of its model: either model's class qualifies (the other candidate reads the model's matrices) */
    if (!p4dt_layer_ticks_only(g32(la - 0xECu, 0xD4u) & 0xFFFFu, nodes) && !p4dt_layer_ticks_only(g32(la - 0x190u, 0xD4u) & 0xFFFFu, nodes))
        return p4_dt;
    return p4_dt_ticks != 0 ? 1.0f : 0.0f;
}

/* ---- the PS2's layer clock for tick reads (include/p4pc/dt.h) ---- */
#define CLK_MAX 128
static struct {
    const void *layer;
    uint64_t tick;
    float t0;
} sClk[CLK_MAX];

void p4dt_layer_clock_set(const void *layer, float time);
void p4dt_layer_clock_set(const void *layer, float time)
{
    int i, slot = -1, oldest = 0;

    for (i = 0; i < CLK_MAX; i++) {
        if (sClk[i].layer == layer) {
            slot = i;
            break;
        }
        if (sClk[i].layer == NULL) {
            if (slot < 0)
                slot = i;
        } else if (sClk[i].tick < sClk[oldest].tick) {
            oldest = i;
        }
    }
    if (slot < 0)
        slot = oldest;
    sClk[slot].layer = layer;
    sClk[slot].tick = sGameTicks;
    sClk[slot].t0 = time;
}

float p4dt_layer_clock_read(const void *layer, float real, float step, float duration);
float p4dt_layer_clock_read(const void *layer, float real, float step, float duration)
{
    int i;
    uint64_t n;
    float s, diff;

    if (!p4_dt_active || p4_dt_ticks == 0 || !(step > 0.0f))
        return real;
    for (i = 0; i < CLK_MAX && sClk[i].layer != layer; i++)
        ;
    if (i == CLK_MAX || sGameTicks < sClk[i].tick)
        return real;
    n = sGameTicks - sClk[i].tick; /* the clock is set by the logic of a tick update and advanced one step by every update after it, the set tick's included (the model's advance follows the logic) */
    if (n > 4096)
        return real;
    s = p4dtc_clock_replay(sClk[i].t0, step, duration, n);
    diff = s > real ? s - real : real - s;
    return diff <= step * 0.25f ? s : real;
}

/* A layer whose non-looping clip has ended (mdlAdvanceLayer's `finished` path: the clock is clamped at the clip's end and every update after the ending one poses it with the plain
 * animation pose, func_00397c40, without the look-at pass of mdlUpdateHierarchyPose) keeps the pose the tick left it on a sub-tick update. The tick that ended the clip posed it
 * with the look-at pass; the updates between that tick and the next (which is where the script starts the next clip) posed the plain pose, so the head chain and the hair on it
 * jumped for two frames at every clip end above 30 fps (public issue 42, "very quick head turns in cutscenes"; docs/platform/delta_time.md, slice 27). The ticks pose as the
 * PS2 does. P4PC_DT_FINISHED=0 restores the old behaviour (the bone-pop gate's negative control). */
int p4dt_finished_hold(const void *layer);
int p4dt_finished_hold(const void *layer)
{
    static int on = -1, logOn = -1;
    static struct {
        const void *l;
        uint64_t t;
    } last[64];
    int i, slot = -1;

    if (on < 0) {
        const char *e = p4_host_getenv("P4PC_DT_FINISHED");

        on = !(e != NULL && e[0] == '0');
        logOn = p4_host_getenv("P4PC_DT_BONELOG") != NULL;
    }
    if (!p4_dt_active || p4_dt_ticks != 0)
        return 0;
    if (logOn) { /* the bone-pop trace's coverage: every finished layer that a sub-tick update met, once per layer and tick (with P4PC_DT_FINISHED=0 too: the layers the old code posed plain) */
        for (i = 0; i < 64; i++) {
            if (last[i].l == layer) {
                slot = i;
                break;
            }
            if (last[i].l == NULL && slot < 0)
                slot = i;
        }
        if (slot < 0)
            slot = 0;
        if (last[slot].l != layer || last[slot].t != sGameTicks) {
            last[slot].l = layer;
            last[slot].t = sGameTicks;
            fprintf(stderr, "p4pc finished: t=%llu layer=%08x\n", (unsigned long long)sGameTicks, (unsigned)P4_H2G(layer));
        }
    }
    return on;
}

/* P4PC_DT_BONELOG=<first tick>,<last tick>: the delta-time bone-pop trace (tools/dt_trace_gate.py `bonepop`, docs/platform/delta_time.md, slice 27). Every skinned draw of the game ticks
 * first..last hands over the hierarchy it reads (src/render/p4gl_atomic.c: the node matrices as the update and the draw-time pose updates left them); the translation of every node is
 * printed once per change (a hierarchy whose nodes are the same as at its last report prints nothing: the reader holds the last line until the next one). A character whose head
 * chain jumps for a frame or two and is back shows as a line whose nodes are far from both its neighbours'. */
void p4dt_bone_observe(const void *hier, const float *nodes, int numNodes);
void p4dt_bone_observe(const void *hier, const float *nodes, int numNodes)
{
    static int on = -1;
    static unsigned lo, hi;
    static struct {
        const void *h;
        uint64_t hash;
    } seen[256];
    uint64_t hash = 1469598103934665603ull;
    int i, k, slot = -1;
    char line[8192];
    size_t len;

    if (on < 0) {
        const char *e = getenv("P4PC_DT_BONELOG");

        on = e != NULL && sscanf(e, "%u,%u", &lo, &hi) == 2;
    }
    if (!on || sGameTicks < lo || sGameTicks > hi || nodes == NULL || numNodes <= 0 || numNodes > 200)
        return;
    for (i = 0; i < numNodes; i++) {
        for (k = 12; k < 15; k++) {
            uint32_t bits;

            memcpy(&bits, &nodes[16 * i + k], sizeof bits);
            hash = (hash ^ bits) * 1099511628211ull;
        }
    }
    for (i = 0; i < 256; i++) {
        if (seen[i].h == hier) {
            slot = i;
            break;
        }
        if (seen[i].h == NULL && slot < 0)
            slot = i;
    }
    if (slot < 0)
        slot = 0;
    if (seen[slot].h == hier && seen[slot].hash == hash)
        return;
    seen[slot].h = hier;
    seen[slot].hash = hash;
    len = (size_t)snprintf(line, sizeof line, "p4pc bone: flip %u t=%llu h=%llx n=%d", (unsigned)p4pc_flip_count(), (unsigned long long)sGameTicks, (unsigned long long)(uintptr_t)hier, numNodes);
    for (i = 0; i < numNodes && len + 40 < sizeof line; i++)
        len += (size_t)snprintf(line + len, sizeof line - len, " %.2f,%.2f,%.2f", (double)nodes[16 * i + 12], (double)nodes[16 * i + 13], (double)nodes[16 * i + 14]);
    fprintf(stderr, "%s\n", line);
}

int p4dt_sub_update(void)
{
    return p4_dt_active != 0 && p4_dt_ticks == 0;
}

void p4dt_probe_frame(unsigned flip);

void p4dt_flip(void)
{
    p4dt_probe_frame(p4pc_flip_count() + 1u);
    if (!p4_dt_active) {
        p4pc_vsync_wait();
        return;
    }
    /* The deadline of the next update: the fixed grid of the rate, on the scheduler's time. */
    {
        /* The grid sits a hair after the 60 Hz boundaries (P4PC_DT_GRID_NS, default 100 us): a deadline that ties with a boundary of the CRI server's pass (every
         * deadline at 60, every other one at 120) woke the game thread before the pass that completes a disc read, so the tick saw the read one tick late (the
         * battle gate at 60: the loading states 2 to 6 lasted 2 to 4 ticks longer than at 30). */
        static int64_t skew = -1;
        if (skew < 0) {
            const char *e = getenv("P4PC_DT_GRID_NS");
            skew = e != NULL ? atoll(e) : 100000;
        }
        static int aligned = -1;
        uint64_t now = p4pc_dt_sched_ns() * P4DT_NS_UNITS;

        if (aligned < 0)
            aligned = p4_os_virtual_clock() && getenv("P4PC_DT_NOALIGN") == NULL; /* a real clock keeps its even grid: the update starts when the display lets it */
        p4pc_dt_flip((aligned ? p4dtc_deadline_aligned(&sGrid, now) : p4dtc_deadline(&sGrid, now)) / P4DT_NS_UNITS + (uint64_t)skew, p4_dt_ticks != 0);
    }
}

/* ---- the pad of a sub-tick update ---- */

#define PAD_MASTER 0x008C02E0u /* D_008C02E0: two SdkPadRecord of 0x4A bytes */
#define PAD_RECORDS 0x94u

void p4dt_pad_live(uint8_t *out)
{
    uint8_t pkt[32];
    uint8_t *rec = out; /* record 0 */
    uint16_t buttons, cooked;
    uint8_t lx, ly, rx, ry;
    int analog = 0;

    memcpy(out, P4_G2H(PAD_MASTER), PAD_RECORDS);
    memset(pkt, 0, sizeof pkt);
    pkt[0] = 0xFF;
    if (p4pc_pad_peek_packet != NULL && p4pc_pad_peek_packet(pkt) != 0 && pkt[0] == 0 &&
        (pkt[1] == 0x41 || pkt[1] == 0x73 || pkt[1] == 0x79)) {
        analog = pkt[1] != 0x41;
        buttons = (uint16_t)(((uint8_t)~pkt[2] << 8) | (uint8_t)~pkt[3]);
    } else {
        buttons = 0;
    }
    /* SdkPadRecord (include/sdk_pad_record.h): buttons +0x0C, pressed +0x0E, repeat +0x12, directions +0x16, directionPressed +0x18, the sticks +0x1C..0x1F
     * (leftX, leftY, rightX, rightY = packet 6, 7, 4, 5), and sdkPadCookInput's rule for the direction bits. */
    lx = analog ? pkt[6] : 0x80;
    ly = analog ? pkt[7] : 0x80;
    rx = analog ? pkt[4] : 0x80;
    ry = analog ? pkt[5] : 0x80;
    cooked = (uint16_t)(buttons & 0xF0);
    if (lx > 0xA5) cooked |= 0x2000;
    if (lx < 0x5B) cooked |= 0x8000;
    if (ly > 0xA5) cooked |= 0x4000;
    if (ly < 0x5B) cooked |= 0x1000;
    if (rx > 0xA5) cooked |= 0x40;
    if (rx < 0x5B) cooked |= 0x80;
    if (ry > 0xA5) cooked |= 0x20;
    if (ry < 0x5B) cooked |= 0x10;
    memcpy(rec + 0x0C, &buttons, 2);
    memset(rec + 0x0E, 0, 2);  /* pressed: edges belong to the tick */
    memset(rec + 0x12, 0, 2);  /* repeat */
    memcpy(rec + 0x16, &cooked, 2);
    memset(rec + 0x18, 0, 2);  /* directionPressed */
    rec[0x1C] = lx;
    rec[0x1D] = ly;
    rec[0x1E] = rx;
    rec[0x1F] = ry;
}

/* ---- P4PC_DT_PROBE: what each task of the field does per update ---- */

typedef struct {
    char name[0x19];
    uint32_t prio, fn;
    uint64_t calls, nodes, records;
} ProbeRow;

static ProbeRow sProbe[256];
static int sProbeRows;
static int sProbeOn = -1;
static uint32_t sProbeEvery;
static uint32_t sNodesBefore;
static unsigned long long sRecordsBefore;
extern void p4gl_rt_counters(unsigned long long out[6]) __attribute__((weak));

static unsigned long long recordsNow(void)
{
    unsigned long long c[6] = {0, 0, 0, 0, 0, 0};

    if (p4gl_rt_counters != NULL)
        p4gl_rt_counters(c);
    return c[0];
}

#define OT_BUCKETS 0x00793E80u
#define OT_BUCKET_COUNT 0xD8u

static uint32_t otNodes(void)
{
    uint32_t n = 0, b;

    for (b = 0; b < OT_BUCKET_COUNT; b++) {
        uint32_t node = g32(OT_BUCKETS + b * 0x30u, 0);
        int guard = 0;

        while (node != 0 && guard++ < 20000) {
            n++;
            node = g32(node, 0);
        }
    }
    return n;
}

/* P4PC_DT_NODELOG=<names>: every update of a task of those names (';' separated, exact) logs the ordering-table nodes it queued, with the tick or the sub-tick (the 30 Hz
 * look of a draw that only the tick makes: a draw task's count is 0 on every SUB line) */
static int nodeLogOn(void)
{
    static int on = -1;

    if (on < 0)
        on = getenv("P4PC_DT_NODELOG") != NULL && getenv("P4PC_DT_NODELOG")[0] != '\0';
    return on;
}

static int probeOn(void)
{
    if (sProbeOn < 0) {
        const char *e = getenv("P4PC_DT_PROBE");

        sProbeOn = e != NULL && e[0] != '\0' && e[0] != '0';
        sProbeEvery = sProbeOn ? (uint32_t)atoi(e) : 0;
        if (sProbeOn && sProbeEvery < 2)
            sProbeEvery = 300;
    }
    return sProbeOn;
}

/* P4PC_DT_RNGTRACE=1: a task whose update changed the random generator on a sub-tick update is logged (a sub-tick update draws no random number: the draws are the PS2's, on the tick) */
static uint64_t rngHash(void)
{
    uint32_t gen = P4_G32(RNG_GEN_SLOT), st = RNG_GEN_TABLE + gen, base = P4_G32(st), max = P4_G32(st + 0xC), k;
    uint64_t h = 1469598103934665603ull;

    for (k = 0; k < 16; k++)
        h = (h ^ ((const uint8_t *)P4_G2H(st))[k]) * 1099511628211ull;
    if (max > base && max - base <= 0x4000u)
        for (k = 0; k < max - base; k++)
            h = (h ^ ((const uint8_t *)P4_G2H(base))[k]) * 1099511628211ull;
    return h;
}

static int rngTraceOn(void)
{
    static int on = -1;

    if (on < 0)
        on = getenv("P4PC_DT_RNGTRACE") != NULL;
    return on && p4_dt_active && p4_dt_ticks == 0;
}
static uint64_t sRngBefore;

/* P4PC_DT_RNGLOG=<file>: every task update that changed the random generator, on every update (a tick or a sub-tick one), with the game tick: runs at different
 * rates must write the same lines (the task, its update function and the generator after it) */
static FILE *rngLogFile(void)
{
    static int init;
    static FILE *out;

    if (!init) {
        const char *e = p4_host_getenv("P4PC_DT_RNGLOG");

        init = 1;
        if (e != NULL && e[0] != '\0')
            out = p4_host_fopen(e, "w");
    }
    return out;
}

static uint64_t sRngLogged;

/* a draw made outside every task's update (the update's own code, a draw callback of the ordering table): logged at the end of the update */
static void p4dtRngLogOutside(void)
{
    if (rngLogFile() != NULL) {
        uint64_t now = rngHash();

        if (now != sRngLogged)
            fprintf(rngLogFile(), "t=%llu %s OUTSIDE rng=%016llx\n", (unsigned long long)sGameTicks, p4_dt_active && p4_dt_ticks == 0 ? "SUB" : "tick", (unsigned long long)now);
        sRngLogged = now;
    }
}

void p4dt_probe_task_begin(const void *task)
{
    (void)task;
    if (rngTraceOn() || rngLogFile() != NULL)
        sRngBefore = rngHash();
    if (probeOn() || nodeLogOn()) {
        sNodesBefore = otNodes();
        sRecordsBefore = recordsNow();
    }
}

static void probeReport(void)
{
    int i;

    fprintf(stderr, "p4pc dtprobe: flip %u, %d tasks seen (the window since the last report: calls = updates the task ran, nodes = ordering-table nodes it queued, gl = GL records it issued itself)\n",
            (unsigned)p4pc_flip_count(), sProbeRows);
    for (i = 0; i < sProbeRows; i++) {
        if (sProbe[i].calls != 0)
            fprintf(stderr, "p4pc dtprobe: prio %5u  %-26s fn %08x calls %6llu  nodes/call %6.2f  gl/call %7.2f\n", (unsigned)sProbe[i].prio, sProbe[i].name, (unsigned)sProbe[i].fn,
                    (unsigned long long)sProbe[i].calls, (double)sProbe[i].nodes / (double)sProbe[i].calls,
                    (double)sProbe[i].records / (double)sProbe[i].calls);
        sProbe[i].calls = sProbe[i].nodes = sProbe[i].records = 0;
    }
}

static uint64_t fnvRange(uint32_t addr, uint32_t len)
{
    uint64_t h = 1469598103934665603ull;
    uint32_t k;

    for (k = 0; k < len; k++)
        h = (h ^ ((const uint8_t *)P4_G2H(addr))[k]) * 1099511628211ull;
    return h;
}

/* P4PC_DT_CAMLOG=<file>: at every update the field camera task ran, a hash of its block, of the matrices and frames it keeps its state in */
static void camLog(const void *task)
{
    static int init;
    static FILE *out;
    uint32_t g, work, k, v;

    if (!init) {
        const char *e = p4_host_getenv("P4PC_DT_CAMLOG");

        init = 1;
        if (e != NULL && e[0] != '\0')
            out = p4_host_fopen(e, "w");
    }
    if (out == NULL)
        return;
    g = P4_H2G(task);
    if (strncmp((const char *)task, "field camera controler", 22) != 0)
        return;
    work = g32(g, 0x38u);
    fprintf(out, "t=%llu %s block=%016llx", (unsigned long long)sGameTicks, p4_dt_active && p4_dt_ticks == 0 ? "SUB " : "tick", (unsigned long long)fnvRange(work, 0x2D8u));
    for (k = 0xCu; k <= 0x10u; k += 4u) {
        v = g32(work, k);
        fprintf(out, " fr%x=%016llx", (unsigned)k, (unsigned long long)(v > 0x100000u && v < 0x02000000u ? fnvRange(v + 0x10u, 0x80u) : 0));
    }
    for (k = 0x2BCu; k <= 0x2C4u; k += 4u) {
        v = g32(work, k);
        fprintf(out, " m%x=%016llx", (unsigned)k, (unsigned long long)(v > 0x100000u && v < 0x02000000u ? fnvRange(v, 0x40u) : 0));
    }
    fprintf(out, "\n");
    {
        static unsigned lo = 1, hi;
        static int hinit;

        if (!hinit) {
            const char *e = p4_host_getenv("P4PC_DT_CAMHEX");

            hinit = 1;
            if (e != NULL)
                sscanf(e, "%u,%u", &lo, &hi);
        }
        if (hi != 0 && !(p4_dt_active && p4_dt_ticks == 0) && sGameTicks >= lo && sGameTicks <= hi) {
            fprintf(out, "hex t=%llu", (unsigned long long)sGameTicks);
            for (k = 0; k < 0x2D8u; k += 4u)
                fprintf(out, " %x:%08x", (unsigned)k, (unsigned)g32(work, k));
            fprintf(out, "\n");
        }
    }
}

void p4dt_probe_task_end(const void *task)
{
    const char *name = (const char *)task;
    uint32_t added, i;

    {
        /* P4PC_DT_TASKFIRST=<file>: the game tick at which each task name was first seen (and when it comes back after a gap of more than 3 ticks) */
        static int init;
        static FILE *out;
        static struct {
            char name[24];
            uint64_t last;
        } seen[512];
        static int n;

        if (!init) {
            const char *e = p4_host_getenv("P4PC_DT_TASKFIRST");

            init = 1;
            if (e != NULL && e[0] != '\0')
                out = p4_host_fopen(e, "w");
        }
        if (out != NULL) {
            int i;

            for (i = 0; i < n; i++)
                if (strncmp(seen[i].name, (const char *)task, 23) == 0)
                    break;
            if (i == n && n < 512) {
                memset(seen[n].name, 0, sizeof seen[n].name);
                memcpy(seen[n].name, task, 23);
                seen[n].last = sGameTicks + 4;
                n++;
                fprintf(out, "t=%llu first %.23s\n", (unsigned long long)sGameTicks, (const char *)task);
            } else if (i < n) {
                if (sGameTicks > seen[i].last + 3)
                    fprintf(out, "t=%llu again %.23s (gap %llu)\n", (unsigned long long)sGameTicks, (const char *)task, (unsigned long long)(sGameTicks - seen[i].last));
                seen[i].last = sGameTicks;
            }
        }
    }
    camLog(task);
    if (rngLogFile() != NULL) {
        uint64_t now = rngHash();

        sRngLogged = now;
        if (now != sRngBefore)
            fprintf(rngLogFile(), "t=%llu %s task \"%.24s\" fn %08x rng=%016llx\n", (unsigned long long)sGameTicks, p4_dt_active && p4_dt_ticks == 0 ? "SUB" : "tick", name,
                    (unsigned)g32(P4_H2G(task), TASK_UPDATE_FN), (unsigned long long)now);
    }
    if (rngTraceOn() && rngHash() != sRngBefore)
        fprintf(stderr, "p4pc dtrng: flip %u phase %.2f: task \"%.24s\" (update %08x) drew a random number on a sub-tick update\n", (unsigned)p4pc_flip_count(), (double)p4_dt_phase, name, (unsigned)g32(P4_H2G(task), TASK_UPDATE_FN));
    if (nodeLogOn() && envList("P4PC_DT_NODELOG", name))
        fprintf(stderr, "p4pc dtnode: flip %u %s \"%.24s\" fn %08x +%d nodes\n", (unsigned)p4pc_flip_count(), p4_dt_active && p4_dt_ticks == 0 ? "SUB " : "tick", name,
                (unsigned)g32(P4_H2G(task), TASK_UPDATE_FN), (int)(otNodes() - sNodesBefore));
    if (!probeOn())
        return;
    added = otNodes() - sNodesBefore;
    for (i = 0; i < (uint32_t)sProbeRows; i++)
        if (strncmp(sProbe[i].name, name, 0x18) == 0)
            break;
    if (i == (uint32_t)sProbeRows) {
        if (sProbeRows >= 256)
            return;
        memcpy(sProbe[i].name, name, 0x18);
        sProbe[i].name[0x18] = 0;
        sProbe[i].prio = *(const uint32_t *)(name + TASK_PRIORITY);
        sProbe[i].fn = *(const uint32_t *)(name + TASK_UPDATE_FN);
        sProbeRows++;
    }
    sProbe[i].calls++;
    sProbe[i].nodes += (added & 0x80000000u) ? 0u : added; /* the clear-ot task empties the table */
    sProbe[i].records += recordsNow() - sRecordsBefore;
}

void p4dt_probe_frame(unsigned flip)
{
    if (probeOn() && sProbeEvery != 0 && flip % sProbeEvery == 0)
        probeReport();
}
