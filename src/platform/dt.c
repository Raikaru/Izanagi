/* SPDX-License-Identifier: LicenseRef-reconstructed */
/* The delta-time mode (docs/platform/delta_time.md, include/p4pc/dt.h): the update loop at display rate for the converted parts of the game.
 *
 * One update of the game is one kwlnRunFrame. In the mode an update is either a tick update (a 30 Hz tick has been crossed: everything the PS2
 * does per update runs, as it does today) or a sub-tick update (nothing discrete runs: only the tasks that are converted to continuous state, and the
 * flip). The mode is on for an update only while every task alive is known (the roster below): a game state with an unknown task (a menu, a
 * battle, a shop) runs at the PS2's own 30 Hz update, exactly as the pinned game. */
#include "p4pc/dt.h"

/* The roster tables (src/platform/dt_core.c): NULL-terminated lists of task names, compared on their first 23 characters (a task's 24-byte name field keeps a
 * NUL). CONT tasks run on every update, OK tasks on the tick only. Declared here and not in dt.h: every mirrored unit that includes dt.h would gain two
 * foreign declarations in the rewriter census. tests/dt_test.c checks every entry against the game's task names. */
extern const char *const p4dt_cont_names[];
extern const char *const p4dt_ok_names[];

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
    uint32_t work = g32(node, 0x38);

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
    return nameIn(p4dt_cont_names, name) || envList("P4PC_DT_CONT", name);
}

static int taskOk(const char *name)
{
    static int any = -1;

    if (any < 0)
        any = getenv("P4PC_DT_ANY") != NULL && getenv("P4PC_DT_ANY")[0] == '1';
    return any || nameIn(p4dt_ok_names, name) || envList("P4PC_DT_OK", name);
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

            /* The mode runs where a converted state lives: the field (its root task) or a shop (the shop controller; the shop loads its own scene and the field root is gone). */
            if (strncmp(name, "field root", 0x18) == 0 || strncmp(name, "Y_FclShopMainProc", 0x18) == 0 || strncmp(name, "46ShopSystem", 0x18) == 0)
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
            fprintf(stderr, "p4pc dt: off at flip %u after %llu updates (%llu sub-tick)\n", (unsigned)p4pc_flip_count(), (unsigned long long)sUpdates,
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
static struct {
    uint8_t *ptr;
    uint32_t len;
    uint8_t bytes[STASH_BYTES];
} sStash[STASH_MAX];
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
    memcpy(sStash[sStashN].bytes, ptr, len);
    sStashN++;
}

static void stashRestore(void)
{
    int i;

    /* newest first: a field stashed twice in one update ends with its first (the tick's) bytes */
    for (i = sStashN - 1; i >= 0; i--)
        memcpy(sStash[i].ptr, sStash[i].bytes, sStash[i].len);
    sStashN = 0;
}

void p4dt_begin_update(void)
{
    const uint32_t rate = p4dt_effective_rate();
    int hold = 0;

    stashRestore();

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
            fprintf(stderr, "p4pc dt: on at flip %u (%u/s)\n", (unsigned)p4pc_flip_count(), (unsigned)rate);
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
    if (p4_dt_ticks == 0)
        sSubs++;
}

/* RetroAchievements, Casual mode (include/p4pc/p4ra.h, docs/platform/retroachievements.md): the end of every update is where the set is evaluated, after the
 * update has finished (never inside the game's own code, so the decomp mirror is untouched). 0 unless the player turned it on and nothing refuses it. */
extern int p4_ra_active;
extern void p4_ra_after_update(int completed);

static void p4dtStateLog(void);

void p4dt_end_update(void)
{
    p4dtStateLog();
    if (p4_ra_active) {
        p4_ra_after_update(1);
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

int p4dt_spec_begin(void *work, uint32_t len);
void p4dt_spec_end(void);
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

/* ---- P4PC_DT_BFLOG: the BF commands' tick timestamps ---- */

#define SCR_WORK_PC 0x18u /* ScrScriptWork.pc: the first word after the 24-byte procedure name */
#define TASK_WORK 0x38u
#define EVT_NODE_TASK_UPDATE 0x002857C0u /* evtNodeTaskUpdate (FUN_002857C0): the update of the "evtEvent" task */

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
    p4pc_dt_flip(p4dtc_deadline(&sGrid, p4pc_dt_sched_ns() * P4DT_NS_UNITS) / P4DT_NS_UNITS, p4_dt_ticks != 0);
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

void p4dt_probe_task_begin(const void *task)
{
    (void)task;
    if (probeOn()) {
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

void p4dt_probe_task_end(const void *task)
{
    const char *name = (const char *)task;
    uint32_t added, i;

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
