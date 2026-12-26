/* SPDX-License-Identifier: LicenseRef-reconstructed */
/* Delta time (docs/platform/delta_time.md).
 *
 * The PS2 game updates once per tick (1/30 s). The delta-time mode runs the update at the display rate (video.framerate 31..144, default
 * 60 in a player run) for the parts of the game that have been converted, as Persona 4 Golden does; everything else keeps the PS2's tick.
 *
 *   p4_dt        how many ticks of continuous (float) state this update advances: exactly 1.0f whenever the mode is off. A converted site
 *                writes `x = x + v * p4_dt;` (two statements, never fused): at 1.0f the product is v bit for bit, so the pinned game (30,
 *                the lockstep and the gates) does not change.
 *   p4_dt_ticks  whole 30 Hz ticks this update crosses: exactly 1 whenever the mode is off, else 0 or 1. Integer counters, waits, one-shot
 *                work and every random draw stay on the tick: they run when p4_dt_ticks != 0 (a converted counter does `c += p4_dt_ticks`).
 *   p4_dt_active 1 while the update loop runs at display rate (dt mode on for this update), else 0.
 *
 * All three are read-only for the game; src/platform/dt.c sets them once per update, before kwlnRunFrame. */
#ifndef P4PC_DT_H
#define P4PC_DT_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

extern float p4_dt;
extern int32_t p4_dt_ticks;
extern int32_t p4_dt_active;
/* p4_dt_phase: how far into the current 30 Hz tick this update is, 0 <= phase < 1: 0 on a tick update and whenever the mode is off, else the time
 * the sub-tick updates since the last tick have accumulated (0.5 at 60, 0.25/0.5/0.75 at 120). A converted tween that keeps an integer tick
 * counter shows its value at (counter + phase) on a sub-tick update, so it moves smoothly while the counter, and everything that reads it, stays on the tick. */
extern float p4_dt_phase;

/* CrossfadeAdvance draws before incrementing. Between ticks, interpolate from the frame just drawn. */
static inline float p4dt_fade_elapsed(unsigned frame, int ticks, float phase)
{
    return ticks || !frame ? (float)frame : (float)(frame - 1) + phase;
}

#define P4DT_RATE_MIN 30
#define P4DT_RATE_MAX 144
#define P4DT_RATE_DEFAULT 60

/* ---- the clock (src/platform/dt_core.c; pure, no guest or host dependencies) ---- */

/* Time unit of the clock: 1/(3e9) s, so a tick (1/30 s) is exactly P4DT_TICK_UNITS and a nanosecond is 3 units. */
#define P4DT_TICK_UNITS 100000000ull
#define P4DT_NS_UNITS 3ull

typedef struct P4DtClock {
    uint32_t rate;       /* target updates per second, P4DT_RATE_MIN..P4DT_RATE_MAX */
    uint64_t last_units; /* time of the previous update's start (units); 0 before the first */
    uint64_t acc;        /* time since the last whole tick (units), 0..P4DT_TICK_UNITS-1 */
    uint64_t frames;     /* updates since the reset */
    uint64_t base_units; /* the deadline grid's origin (units) */
    uint64_t grid;       /* deadlines handed out since the origin */
} P4DtClock;

/* A rate from a setting, clamped to 30..144 (30 is "off": the PS2's own update). */
uint32_t p4dt_clamp_rate(long value);
/* `rate` limited by a display that completes `swap_hz` swaps a second (0 or below 29.5: not known or not waiting, no limit); never below 30. */
uint32_t p4dt_limit_rate(uint32_t rate, float swap_hz);
/* Parses a setting string ("60"); NULL or garbage gives `fallback`, anything else is clamped. */
uint32_t p4dt_parse_rate(const char *text, uint32_t fallback);

/* The clocks of converted animations, in ticks as floats. Each is two statements and exact at dt = 1.0f (the integer counter of the PS2 as a float):
 * p4dt_clock_step advances `time` by dt and lands exactly on `duration` once it is within 0.001 tick of it (a sum of fractions never misses the end);
 * p4dt_phase_step advances a looping `phase` by dt and wraps it at `period`. */
float p4dt_clock_step(float time, float dt, float duration);
float p4dt_phase_step(float phase, float dt, float period);

/* Whether an animation layer runs on the ticks only: the animation of a PROP (a scene object or a field resource model with a hierarchy of at most P4DT_PROP_NODES nodes: a TV
 * with its static, a sign, a lamp) is sampled at the PS2's 30 Hz, so the picture of every tick is shown unchanged until the next one; a character's (dozens of bones) is
 * continuous. `type` is the model's class (4 scene object, 5 field resource model), `nodes` the animation hierarchy's node count. */
#define P4DT_PROP_NODES 8
int p4dt_layer_ticks_only(unsigned type, int nodes);

/* How far into the current tick the clock is after p4dtc_begin: acc / tick, 0 <= phase < 1. */
float p4dtc_phase(const P4DtClock *c);

void p4dtc_reset(P4DtClock *c, uint32_t rate);
/* One update begins at `now_units` (a monotonic time): sets *dt (ticks, 0 < dt <= 1.0f) and *ticks (0 or 1). The first update after a reset
 * takes one nominal period. A gap of a tick or more (a load, a hitch, a slow frame) gives dt = 1.0f and one tick, the PS2's own step: the game
 * runs slow, it never takes a step larger than the pinned one. */
void p4dtc_begin(P4DtClock *c, uint64_t now_units, float *dt, int32_t *ticks);
/* The next deadline of the fixed grid (units): origin + n * period, n counted from the first call after a reset; a deadline already more
 * than three periods behind `now_units` restarts the grid at now. */
uint64_t p4dtc_deadline(P4DtClock *c, uint64_t now_units);
/* The same, with every 30 Hz tick boundary a deadline (a virtual clock): the deadline before a boundary that falls between two is the boundary. */
uint64_t p4dtc_deadline_aligned(P4DtClock *c, uint64_t now_units);
/* A schedule is a list of per-update intervals (units): "60" is the nominal period of that rate, "jitter:60:3" one with a deterministic spread.
 * p4dtc_nominal(rate, n) is the exact time of update n (units), without cumulative rounding. */
uint64_t p4dtc_nominal(uint32_t rate, uint64_t n);

/* ---- the driver (src/platform/dt.c) ---- */

/* The configured rate (video.framerate / P4PC_FRAMERATE): 30 means off. */
uint32_t p4dt_rate(void);
/* The display's refresh rate in Hz while a swap waits for the display's blank (the renderer writes it: p4gl_context.c), 0 when a swap does not wait or the
 * rate is not known. The mode never updates faster than a swap can complete: a configured rate above it runs at it (the S20+ shows 60 Hz at its QHD+ size or
 * with its standard motion smoothness; 120 updates into 60 swaps made the carried clock late, dropped scheduler time and starved the audio streams). */
extern volatile float p4_dt_swap_hz;
/* The rate the mode runs at: p4dt_rate() limited by the display, never below 30. */
uint32_t p4dt_effective_rate(void);
/* Before kwlnRunFrame: decides this update (on or off, tick or sub-tick) and publishes p4_dt, p4_dt_ticks and p4_dt_active. */
void p4dt_begin_update(void);
/* After kwlnRunFrame. */
void p4dt_end_update(void);
/* The flip (RASTERSHOWRASTER): in the mode, waits for the display-rate deadline instead of the next 60 Hz tick; otherwise p4pc_vsync_wait(). */
void p4dt_flip(void);
/* 1 while the mode has run since the CRI handshake last slept: the game thread may hold wakeups that the CRI server queued during the mode
 * (src/cri/cri_glue.c drops them before its first handshake sleep, then reports it with p4dt_stale_wakeups_done). */
int p4dt_stale_wakeups(void);
void p4dt_stale_wakeups_done(void);
/* 1 when this update is a sub-tick one: dt mode on and no tick crossed. */
int p4dt_sub_update(void);
/* The live pad record for tasks that run on a sub-tick update (0x94 bytes, as D_008C0240): the master record with the current held buttons
 * and sticks and no new edges. */
void p4dt_pad_live(uint8_t *out94);
/* Whether the task named `name` runs on a sub-tick update (the converted ones); every other task runs on ticks only. */
int p4dt_task_runs_sub(const char *name);
/* 1 inside a speculative step (p4dt_spec_begin .. p4dt_spec_end): the step's block is put back afterwards, so it must not start tasks or loads (a created task stays). */
int p4dt_spec_active(void);
/* A model's pose update (mdlUpdateHierarchyPose) reads and consumes the look-at controller's flags: a sub-tick update runs with the flags the tick's update saw and leaves the flags as it left them. */
void p4dt_look_pose_begin(uint16_t *flags);
void p4dt_look_pose_end(uint16_t *flags);
/* Game ticks since the start (every update that crosses a tick, mode on or off): the timestamp of P4PC_DT_BFLOG lines. */
uint64_t p4dt_game_ticks(void);
/* P4PC_DT_BFLOG=1: after each update of a task, logs the BF script tasks whose program counter moved: `p4pc bf: t=<tick> <procedure> pc a->b`. The
 * lines of two runs of one walk are identical at every rate (the event timeline is on the tick). No-op unless the variable is set. */
void p4dt_bf_log(const void *task);
/* The PS2's animation clock of a layer for the game logic that reads it on a tick (mdlGetLayerWeight: "the animation has reached its end frame"). The layer clock of the
 * mode is the sum of the partial steps of every update and is not the PS2's float sum of whole ticks: at the end clamp of a clip the two sit on different sides of the
 * end time (34.99998 against 35.00000 frames) and a swing that ends on the tick at 30 ended one tick earlier at 45 and 144 updates a second (public issue 42).
 * p4dt_layer_clock_set records the clock a layer was set to (mdlSetLayerTime) and the tick; p4dt_layer_clock_read replays the retail adds `time = time + step` of the ticks
 * since (the clip's end time `duration` clamps it, 0 for none) and returns that on a tick update when it agrees with the layer's own clock to a quarter step, else `real`. */
float p4dtc_clock_replay(float t0, float step, float duration, uint64_t n); /* src/platform/dt_core.c, the arithmetic of p4dt_layer_clock_read */
void p4dt_layer_clock_set(const void *layer, float time);
float p4dt_layer_clock_read(const void *layer, float real, float step, float duration);
/* P4PC_DT_PROBE: per-task bookkeeping around one task update (kwlnTaskRunUpdate); both are no-ops unless the probe is on. */
void p4dt_probe_task_begin(const void *task);
void p4dt_probe_task_end(const void *task);

#ifdef __cplusplus
}
#endif

#endif
