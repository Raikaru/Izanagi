/* SPDX-License-Identifier: LicenseRef-reconstructed */
/* The delta-time clock (include/p4pc/dt.h): whole-tick accumulator, step size and deadline grid, all in integers so that a run on a virtual clock
 * is exact and a rate's cumulative time never drifts. No guest, host or game dependency: tests/dt_test.c drives it directly. */
#include "p4pc/dt.h"

#include <stdlib.h>

/* The nominal period of a rate in units, rounded down to a whole unit would drift by a fraction of a unit per update; p4dtc_nominal divides the
 * cumulative time instead. */
uint64_t p4dtc_nominal(uint32_t rate, uint64_t n)
{
    /* n updates at `rate` take n / rate seconds = n * 3e9 / rate units. 3e9 * n fits 64 bits for n up to 6e9 (a month at 144/s). */
    return (n * 3000000000ull) / (rate != 0 ? rate : 1u);
}

uint32_t p4dt_limit_rate(uint32_t rate, float swap_hz)
{
    if (rate > P4DT_RATE_MIN && swap_hz >= 29.5f) {
        uint32_t cap = (uint32_t)(swap_hz + 0.5f);

        if (cap < P4DT_RATE_MIN)
            cap = P4DT_RATE_MIN;
        if (rate > cap)
            return cap;
    }
    return rate;
}

uint32_t p4dt_clamp_rate(long value)
{
    return value < P4DT_RATE_MIN ? P4DT_RATE_MIN : value > P4DT_RATE_MAX ? P4DT_RATE_MAX : (uint32_t)value;
}

uint32_t p4dt_parse_rate(const char *text, uint32_t fallback)
{
    char *end;
    long v;

    if (text == NULL || text[0] == '\0')
        return fallback;
    v = strtol(text, &end, 10);
    if (end == text || v < 1)
        return fallback;
    return p4dt_clamp_rate(v);
}

float p4dtc_phase(const P4DtClock *c)
{
    float ph = (float)((double)c->acc / (double)P4DT_TICK_UNITS);

    return ph >= 1.0f ? 0.99999994f : ph; /* a phase a unit below the tick rounds to 1.0f: never reaches it */
}

void p4dtc_reset(P4DtClock *c, uint32_t rate)
{
    c->rate = rate < P4DT_RATE_MIN ? P4DT_RATE_MIN : rate > P4DT_RATE_MAX ? P4DT_RATE_MAX : rate;
    c->last_units = 0;
    /* The first update after a reset is a tick update (the clock starts at the end of a tick): the tick updates then fall on the same 1/30 s grid as the
     * updates of the mode off, so everything that waits on the scheduler's time (disc, sound) completes on the same tick at every rate. */
    c->acc = P4DT_TICK_UNITS - P4DT_TICK_UNITS * 30u / c->rate;
    c->frames = 0;
    c->base_units = 0;
    c->grid = 0;
}

void p4dtc_begin(P4DtClock *c, uint64_t now_units, float *dt, int32_t *ticks)
{
    uint64_t step;
    int first;

    if (c->last_units == 0 || now_units <= c->last_units) {
        /* The first update after a reset (or a clock that did not move): one nominal period. */
        step = P4DT_TICK_UNITS * 30u / c->rate;
    } else {
        step = now_units - c->last_units;
        if (step > P4DT_TICK_UNITS)
            step = P4DT_TICK_UNITS;
    }
    first = c->last_units == 0;
    c->last_units = now_units;
    c->frames++;
    c->acc += step;
    if (c->acc >= P4DT_TICK_UNITS) {
        c->acc -= P4DT_TICK_UNITS;
        *ticks = 1;
    } else {
        *ticks = 0;
    }
    /* step is an integer number of units, a whole tick is 1e8 of them: the quotient is exact for the nominal periods of 30, 60 and 120. */
    *dt = (float)((double)step / (double)P4DT_TICK_UNITS);
    /* The first update is a tick that carries the whole tick: the update before it (the plain tick of the mode off) ended a tick ago, and a run at 30 has
     * advanced its continuous state by 1.0 at every tick. The next tick updates add one period each, so the state after every tick update equals the
     * 30 Hz run's (at a rate that divides 30 evenly; at 90 and 144 the tick falls up to one period late). */
    if (first)
        *dt = 1.0f;
}

uint64_t p4dtc_deadline(P4DtClock *c, uint64_t now_units)
{
    uint64_t due;
    uint64_t late_limit = 3u * (3000000000ull / c->rate);

    if (c->grid == 0 && c->base_units == 0)
        c->base_units = now_units;
    c->grid++;
    due = c->base_units + p4dtc_nominal(c->rate, c->grid);
    if (now_units > due + late_limit) {
        /* Far behind (a load, the app in the background): restart the grid here instead of replaying the lost time. */
        c->base_units = now_units;
        c->grid = 1;
        due = c->base_units + p4dtc_nominal(c->rate, 1);
    }
    return due;
}

float p4dt_clock_step(float time, float dt, float duration)
{
    float next = time + dt;

    if (next >= duration - 0.001f)
        next = duration;
    return next;
}

float p4dt_phase_step(float phase, float dt, float period)
{
    float next = phase + dt;

    if (next >= period)
        next = next - period;
    return next;
}

/* ---- the roster tables (include/p4pc/dt.h): task names, compared on their first 23 characters ---- */
const char *const p4dt_cont_names[] = {
    /* the frame itself */
    "clear ot", "mainDraw(drawOt)", "--- showraster ---", "draw scene(linkOt)", "effect_after", "shadow map camera", "renderTex for shadow",
    /* the player, the collision world and the camera */
    "field event", "rotate pc", "collision controler", "collision update", "field camera controler", "SceneManager Task", "SceneManager Draw",
    /* what the field draws every update */
    "field filter", "field 2d panel", "player icon draw", "DayMonDraw", "fadeDraw", "CalcMsgMng", "itfMsgEff", "bustup",
    /* the NPCs of the field: path walks and turns (slice 1b) */
    "npc control",
    /* the TV dungeon floors (slice 2): the party HP/SP panel, the L1/R1 camera turn, the static of the TV world (the CHECK icon is converted too: it no longer has an idle predicate) */
    "cmpPartyPanelDraw", "field camera rotation", "field noise",
    /* Inaba (8:2): the event markers' debug draws, stateless (they queue a node only while their work flag is set) */
    "draw spline", "draw point",
    /* events (slice 4): the blur filter queues its ordering-table node on every update (its handler and counter step on the tick) */
    "evtFilter", "shdFilter",
    /* the camp (menus slice): the menu task queues the node of its draw callback on every update (the callback steps the submenus one tick ahead on a copy and shows
     * the tweens between the ticks), the screen-transition grid effect likewise */
    "cmpMain", "cmpMiscSwapAnim",
    /* the stripes behind a menu (nLine): the task queues the draw node on every update, the counter steps on the tick, the sweeps are shown between the ticks */
    "nLine",
    /* the persona status panel of the camp: the update queues the node of the draw callback on every update (the callback steps the panel's counters one tick ahead on a
     * copy and shows the tweens between the ticks), its phase machine steps on the tick */
    "shdPersonaStatusDraw",
    /* the calendar changes (a day, a period of the day): each update queues the node of the draw callback, which is a function of the state machine's state and frame
     * (shown at the frame plus the phase), the state machines step on the tick */
    "cldDayChange", "cldDayChangeMonth", "cldTimeChange",
    /* the field rain: its update rebuilds the pool into the PTank and queues the draw on every update; the spawn timers (random draws) and the drops' fall are the PS2's per tick */
    "rain",
    /* the loading spinner: its update queues the node of the draw callback on every update (the callback steps the turn one tick ahead on a copy), its show/hide steps are on the tick */
    "loadingProc",
    /* the shops (Daidara, Y_Fcl*): the draw task redraws the state's lists and numbers on every update (its state machine steps on the tick), the tween panels (WeaponShopSprProc)
     * show their tweens between the ticks, the fade rectangles (YazyDrawBox: the value panels) are a speculative step */
    "Y_FclShopDrawMainProc", "WeaponShopSprProc", "YazyDrawBox",
    /* the item shops (Shiroku Store): the draw task redraws its bands, list and prices on every update (the state machine steps on the tick), the panels show their own
     * position tween between the ticks */
    "46ShopDraw", "ItemShopSprProc",
    /* the community rank-up: the sequence's update queues the node of its draw callback on every update (the callback steps the renderer one tick ahead on a copy and shows the
     * counters between the ticks), its state machine and fade counter step on the tick; the card effect queues the entries' steps and the sparkles as one speculative callback;
     * the effect tasks (shdEPL) only advance and flush their effect, which sub-tick updates already show at the last tick's state */
    "cmmRankUpSequence", "cmmCardEffect", "shdEPL",
    NULL,
};
const char *const p4dt_ok_names[] = {
    "fontMan", "MsgAssist", "sequence observer", "fadeCalc", "effect_crossfade", "effect_epl", "fclBank", "DayMonMain",
    "field root", "draw cylinder", "epl(kosaka)",
    /* the dungeon floor's loader: a state machine (file copies, the field root), no drawing, no clock */
    "automatic dungeon ", /* the task name ends in a space */
    /* events (slice 4): the event player and its loaders, the model-motion queue, the screen tint (evtFog), the scene icon loader, the model fade and the
     * delayed model free: state machines and clocks on the tick, no drawing of their own (the BF script tasks are admitted by their update function). Task
     * names are cut at 23 characters. */
    "evtEvent", "evtEditLoad", "evtPMFileReader", "evtStartScript", "evtMDL_LOAD", "evtModelMotion", "evtFog", "setup field resource", "scnIcon",
    "delay model(RMD) destro", "rmd fade(kosaka)", "script shutdown(kosaka)",
    /* the day's scheduler (starts the calendar's scripts), the community activation check and the icon effect's delayed free: state machines, nothing drawn */
    "sdlScheduler", "cmmActive", "IconEplDestroyDell",
    /* the camp (menus slice): the texture loader of the screen wipe (the wipe itself is drawn by the menus) */
    "cmpMiscPlayerPanelDraw",
    /* the persona panel's portrait loader (a state machine over the disc and the filer, no drawing) */
    "shdPersonaDispCtlDraw",
    /* the shop's state machine (the fade in and out, the stock) and the list rebuild requests: nothing drawn */
    "Y_FclShopMainProc", "ListProc", "46ShopSystem",
    /* the rank-up's card task (a state machine over the sprite pack, the portraits and the confirm; its node is an empty callback) and the portrait loaders */
    "cmmRankUp", "cmpCommuRaceCardDraw",
    /* the shops' Talk menu: the weapon shop's talk, the item shop's talk and the weapon shop's material talk are state machines over a message window slot (the windows
     * are drawn by CalcMsgMng): nothing drawn, nothing continuous */
    "WeaponShopTalkProc", "ItemShopTalkProc", "WShopMaterialTalkProc",
    NULL,
};
