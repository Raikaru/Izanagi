/* SPDX-License-Identifier: LicenseRef-reconstructed */
/* The delta-time clock (src/platform/dt_core.c, include/p4pc/dt.h): whole ticks come out of display-rate updates exactly, a rate never drifts against the
 * 30 Hz tick, a long gap is never a step larger than the pinned one, and the deadline grid is fixed. Pure integer arithmetic: no host clock is read. */
#include "p4pc/dt.h"
#include "p4pc/dt_stash.h"

extern const char *const p4dt_cont_names[];
extern const char *const p4dt_ok_names[];
float p4dt_keep_step(float keep, float dt); /* src/platform/dt_core.c, declared where it is used: dt.h is included by every converted unit */

#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond, ...)                                    \
    do {                                                    \
        if (!(cond)) {                                      \
            fprintf(stderr, "dt_test: FAIL %s:%d: ", __FILE__, __LINE__); \
            fprintf(stderr, __VA_ARGS__);                   \
            fputc('\n', stderr);                            \
            failures++;                                     \
        }                                                   \
    } while (0)

/* Exercise the actual scene manager override. The camera must see the interpolated
 * position, then the next update must start from the last whole tick (#57). */
typedef unsigned char u8;
typedef int32_t s32;
typedef struct { u8 *next; int cameraRes[1]; } ResrcHeader, ResrcRecord;
static ResrcRecord sceneCamera = {NULL, {1}};
static int sceneShakes, sceneMarks, sceneDraws;
static float scenePosition, sceneSaved, sceneShown;
int32_t p4_dt_ticks;
float p4_dt_phase;

void p4gl_scene_camera_tick(void) { ++sceneMarks; }
static u8 *MT_Scene_GetResListHead(int type) { return type == 7 ? (u8 *)&sceneCamera : NULL; }
static void MT_Scene_UpdateShake(void) { ++sceneShakes; }
static void MT_Scene_UpdateResource(u8 *resource) { (void)resource; scenePosition += 5.0f; }
static void MT_Scene_SubBegin(void) { sceneSaved = scenePosition; }
static void MT_Scene_SubEval(u8 *resource, float phase) { (void)resource; scenePosition += 5.0f * phase; }
static void MT_Scene_SubEnd(void) { scenePosition = sceneSaved; }
static void MT_Scene_UpdateCameraResource(u8 *camera) { (void)camera; ++sceneDraws; sceneShown = scenePosition; }

#include "../overrides/0026db60.c"

static void test_scene_updates(void)
{
    for (int frame = 0; frame < 90; ++frame) {
        p4_dt_ticks = frame % 3 == 0;
        p4_dt_phase = (float)(frame % 3) / 3.0f;
        MT_SceneManager_TaskUpdate(NULL);
        float expected = 5.0f * (float)(frame / 3 + 1);
        CHECK(scenePosition == expected, "scene state advanced between ticks at frame %d", frame);
        CHECK(fabsf(sceneShown - (expected + 5.0f * p4_dt_phase)) < 1e-4f, "camera phase at frame %d", frame);
    }
    CHECK(sceneShakes == 30 && sceneMarks == 90 && sceneDraws == 90, "30 scene ticks and 90 camera passes");
    sceneCamera.cameraRes[0] = 0;
    MT_SceneManager_TaskUpdate(NULL);
    CHECK(scenePosition == 150.0f && sceneDraws == 90, "restore state even without an enabled camera");
}

static void test_rate_limit(void)
{
    CHECK(p4dt_limit_rate(120, 60.000004f) == 60, "120 on a 60 Hz display runs at 60");
    CHECK(p4dt_limit_rate(144, 119.88f) == 120, "144 on a 119.88 Hz display runs at 120");
    CHECK(p4dt_limit_rate(90, 60.0f) == 60 && p4dt_limit_rate(60, 60.0f) == 60, "90 -> 60, 60 stays");
    CHECK(p4dt_limit_rate(60, 144.0f) == 60 && p4dt_limit_rate(144, 240.0f) == 144, "a faster display does not raise it");
    CHECK(p4dt_limit_rate(120, 0.0f) == 120 && p4dt_limit_rate(120, 12.0f) == 120, "an unknown or implausible refresh rate limits nothing");
    CHECK(p4dt_limit_rate(30, 60.0f) == 30 && p4dt_limit_rate(60, 45.0f) == 45, "30 stays off; 45 Hz limits 60 to 45");
}

static void test_rate_settings(void)
{
    CHECK(p4dt_parse_rate("60", 30) == 60, "60");
    CHECK(p4dt_parse_rate("144", 30) == 144, "144");
    CHECK(p4dt_parse_rate("240", 30) == 144, "clamped high: %u", p4dt_parse_rate("240", 30));
    CHECK(p4dt_parse_rate("10", 60) == 30, "clamped low: %u", p4dt_parse_rate("10", 60));
    CHECK(p4dt_parse_rate("30", 60) == 30, "30");
    CHECK(p4dt_parse_rate("", 60) == 60, "empty gives the fallback");
    CHECK(p4dt_parse_rate(NULL, 45) == 45, "NULL gives the fallback");
    CHECK(p4dt_parse_rate("fast", 60) == 60, "garbage gives the fallback");
    CHECK(p4dt_parse_rate("0", 60) == 60, "zero gives the fallback");
    CHECK(p4dt_clamp_rate(-5) == 30 && p4dt_clamp_rate(1000000) == 144, "clamp");
}

/* Updates at `rate` on the exact nominal times: the ticks and the sum of dt over a tick. */
static void run_rate(uint32_t rate, uint64_t seconds)
{
    P4DtClock c;
    uint64_t n, ticks = 0, sub = 0;
    double dtsum = 0.0;
    float dt;
    int32_t t;

    p4dtc_reset(&c, rate);
    for (n = 1; n <= seconds * rate; n++) {
        p4dtc_begin(&c, 1000000000ull * 3u + p4dtc_nominal(rate, n), &dt, &t);
        CHECK(t == 0 || t == 1, "ticks is 0 or 1: %d", (int)t);
        CHECK(dt > 0.0f && dt <= 1.0f, "dt in (0, 1]: %g", (double)dt);
        ticks += (uint64_t)t;
        sub += t == 0;
        dtsum += (double)dt;
    }
    /* No drift: exactly 30 ticks a second (the first update counts one nominal period, the rest are exact). */
    CHECK(ticks == seconds * 30u, "rate %u: %llu ticks over %llu s", (unsigned)rate, (unsigned long long)ticks, (unsigned long long)seconds);
    CHECK(fabs(dtsum - ((double)ticks + 1.0 - 30.0 / (double)rate)) < 1e-3 * (double)ticks + 1e-6, "rate %u: dt sums to %.6f for %llu ticks (the first update carries a whole tick)", (unsigned)rate, dtsum, (unsigned long long)ticks);
    if (rate == 30)
        CHECK(sub == 0, "30 has no sub-tick update");
    else
        CHECK(sub == seconds * (uint64_t)rate - ticks, "sub-tick updates %llu", (unsigned long long)sub);
}

static void test_rates(void)
{
    run_rate(30, 10);
    run_rate(60, 10);
    run_rate(90, 10);
    run_rate(120, 10);
    run_rate(144, 10);
    run_rate(31, 10);
    run_rate(75, 10);
    /* An hour of 144 (no cumulative rounding error): the tick count is exact. */
    run_rate(144, 3600);
}

/* At 60 the pattern is tick, sub, tick, sub (the first update after a reset is a tick: the tick updates stay on the 1/30 s grid of the mode off) and dt is
 * exactly 0.5; at 30 every update is a tick and dt is exactly 1.0f: the pinned values. */
static void test_exact_values(void)
{
    P4DtClock c;
    float dt;
    int32_t t;
    uint64_t n;

    p4dtc_reset(&c, 60);
    for (n = 1; n <= 8; n++) {
        p4dtc_begin(&c, 3000000000ull + p4dtc_nominal(60, n), &dt, &t);
        CHECK(dt == (n == 1 ? 1.0f : 0.5f), "60: dt %.9g", (double)dt);
        CHECK(t == (int32_t)(n % 2 == 1), "60: update %llu ticks %d", (unsigned long long)n, (int)t);
    }
    p4dtc_reset(&c, 30);
    for (n = 1; n <= 8; n++) {
        p4dtc_begin(&c, 3000000000ull + p4dtc_nominal(30, n), &dt, &t);
        CHECK(dt == 1.0f && t == 1, "30: dt %.9g ticks %d", (double)dt, (int)t);
    }
    p4dtc_reset(&c, 120);
    for (n = 1; n <= 8; n++) {
        p4dtc_begin(&c, 3000000000ull + p4dtc_nominal(120, n), &dt, &t);
        CHECK(dt == (n == 1 ? 1.0f : 0.25f), "120: dt %.9g", (double)dt);
        CHECK(t == (int32_t)(n % 4 == 1), "120: update %llu ticks %d", (unsigned long long)n, (int)t);
    }
}

/* A start time truncated to the nanosecond (3 units) that falls up to 3 units short of a tick boundary is the boundary: the tick is not seen an update late. */
static void test_boundary_within_a_nanosecond(void)
{
    P4DtClock c;
    float dt;
    int32_t t;
    uint64_t now = 3000000000ull;

    p4dtc_reset(&c, 144);
    p4dtc_begin(&c, now, &dt, &t); /* the first update is a tick */
    CHECK(t == 1, "first update is a tick");
    now += P4DT_TICK_UNITS - 3u; /* a whole tick later, 3 units short */
    p4dtc_begin(&c, now, &dt, &t);
    CHECK(t == 1, "a boundary 3 units short is a tick (acc %llu)", (unsigned long long)c.acc);
    CHECK(c.acc == 0, "the remainder of a short boundary is dropped, not wrapped: %llu", (unsigned long long)c.acc);
    now += P4DT_TICK_UNITS - 4u; /* 4 units short: not yet */
    p4dtc_begin(&c, now, &dt, &t);
    CHECK(t == 0, "a boundary 4 units short is not a tick");
}

/* A hitch, a load, a slow frame: never a step larger than a tick, and one tick (the game runs slow, as the PS2 does). */
static void test_gaps(void)
{
    P4DtClock c;
    float dt;
    int32_t t;
    uint64_t now = 3000000000ull;

    p4dtc_reset(&c, 60);
    p4dtc_begin(&c, now, &dt, &t); /* the first update: a tick, one nominal period */
    CHECK(dt == 1.0f && t == 1, "first update is a tick of dt 1: %.9g", (double)dt);
    now += 5 * P4DT_TICK_UNITS; /* five ticks of nothing */
    p4dtc_begin(&c, now, &dt, &t);
    CHECK(dt == 1.0f && t == 1, "five-tick gap: dt %.9g ticks %d", (double)dt, (int)t);
    now += P4DT_TICK_UNITS / 4u; /* 144-ish update after it */
    p4dtc_begin(&c, now, &dt, &t);
    CHECK(dt == 0.25f, "after the gap dt %.9g", (double)dt);
    /* a clock that did not move */
    p4dtc_begin(&c, now, &dt, &t);
    CHECK(dt == 0.5f, "a stopped clock takes one nominal period: %.9g", (double)dt);
    /* a slow frame of 1.5 ticks: one tick, the remainder is dropped (the accumulator keeps below a tick) */
    now += P4DT_TICK_UNITS * 3u / 2u;
    p4dtc_begin(&c, now, &dt, &t);
    CHECK(dt == 1.0f && t == 1, "slow frame: dt %.9g", (double)dt);
    CHECK(c.acc < P4DT_TICK_UNITS, "accumulator stays below a tick");
}

static void test_deadlines(void)
{
    P4DtClock c;
    uint64_t now = 5000000000ull, d, prev = 0;
    int i;

    p4dtc_reset(&c, 144);
    for (i = 1; i <= 288; i++) {
        d = p4dtc_deadline(&c, now);
        if (i == 1)
            CHECK(d == now + p4dtc_nominal(144, 1), "first deadline %llu", (unsigned long long)d);
        else
            CHECK(d > prev, "deadlines increase");
        prev = d;
        now = d; /* on time */
    }
    /* two seconds of 144 per second: the grid is origin + 288 periods = exactly 2 s (6e9 units) from the origin */
    CHECK(prev == 5000000000ull + 6000000000ull, "288 deadlines of 144 span two seconds: %llu", (unsigned long long)(prev - 5000000000ull));
    /* a slow frame by less than three periods keeps the grid (it catches up), a long stall restarts it */
    d = p4dtc_deadline(&c, prev + 2u * (3000000000ull / 144u));
    CHECK(d == 5000000000ull + p4dtc_nominal(144, 289), "within three periods: the grid goes on");
    now = d + 10u * (3000000000ull / 144u);
    d = p4dtc_deadline(&c, now);
    CHECK(d == now + p4dtc_nominal(144, 1), "a long stall restarts the grid at now: %llu", (unsigned long long)(d - now));
}

/* Every tick boundary is a deadline on a virtual clock, at any rate: the tick update starts exactly on the 30 Hz grid (what the scheduler completes before it is what a run at
 * 30 sees), and the update count is the rate's. */
static void test_aligned_grid(void)
{
    static const uint32_t rates[] = {30, 45, 60, 90, 100, 120, 144};
    size_t r;

    for (r = 0; r < sizeof rates / sizeof rates[0]; r++) {
        P4DtClock grid, meas;
        uint64_t origin = 7000000000ull, now = origin, due;
        uint64_t updates = 0, ticks = 0, first_tick = 0;
        float dt;
        int32_t t;

        p4dtc_reset(&grid, rates[r]);
        p4dtc_reset(&meas, rates[r]);
        while (now < origin + 3000000000ull * 20u) { /* twenty seconds */
            p4dtc_begin(&meas, now, &dt, &t);
            updates++;
            if (t != 0) {
                if (ticks == 0)
                    first_tick = now;
                CHECK((now - first_tick) % P4DT_TICK_UNITS == 0, "rate %u: tick %llu starts %llu units off the 30 Hz grid", (unsigned)rates[r], (unsigned long long)ticks,
                      (unsigned long long)((now - first_tick) % P4DT_TICK_UNITS));
                ticks++;
            }
            CHECK(dt > 0.0f && dt <= 1.0f, "rate %u: dt %.9g", (unsigned)rates[r], (double)dt);
            now = p4dtc_deadline_aligned(&grid, now);
        }
        CHECK(ticks >= 599 && ticks <= 601, "rate %u: %llu ticks in 20 s", (unsigned)rates[r], (unsigned long long)ticks);
        CHECK(updates + 3u >= 20ull * rates[r] && updates <= 20ull * rates[r] + 3u, "rate %u: %llu updates in 20 s", (unsigned)rates[r], (unsigned long long)updates);
        (void)due;
    }
}

/* The clocks of converted animations (the camera turn of 5 ticks, the CHECK icon's 16-tick loop): exact at 30 (the integer counter as a float), and at every
 * other rate the same total in the same number of ticks, ending exactly on the duration. */
static void test_animation_clocks(void)
{
    static const uint32_t rates[] = {30, 60, 90, 120, 144};
    size_t r;
    float t;
    int k;

    /* at dt = 1.0f: the retail counters */
    t = 0.0f;
    for (k = 1; k <= 5; k++) {
        t = p4dt_clock_step(t, 1.0f, 5.0f);
        CHECK(t == (float)k, "30: clock %g at step %d", (double)t, k);
    }
    t = 0.0f;
    for (k = 1; k <= 40; k++) {
        t = p4dt_phase_step(t, 1.0f, 16.0f);
        CHECK(t == (float)(k % 16), "30: phase %g at step %d", (double)t, k);
    }
    for (r = 0; r < sizeof rates / sizeof rates[0]; r++) {
        const uint32_t rate = rates[r];
        P4DtClock c;
        float dt, prev_sine = 0.0f, sum = 0.0f, phase = 0.0f, clock = 0.0f;
        int32_t ticks;
        uint64_t n, updates = 0, phase_ticks = 0;
        const float duration = 5.0f;
        const double half_pi = 1.5707963267948966;
        double first_ease = 0.0, last_ease = 0.0;

        p4dtc_reset(&c, rate);
        for (n = 1; n <= 3u * rate && clock < duration; n++) { /* the camera turn: sum of the eased steps = the whole ease, the last update lands on the duration */
            float sine;

            p4dtc_begin(&c, 3000000000ull + p4dtc_nominal(rate, n), &dt, &ticks);
            clock = p4dt_clock_step(clock, dt, duration);
            sine = (float)sin(half_pi * (double)clock / (double)duration);
            sum += sine - prev_sine;
            prev_sine = sine;
            updates++;
            if (n == 1)
                first_ease = (double)sine;
            last_ease = (double)sine;
        }
        CHECK(clock == duration, "rate %u: the turn ends exactly on its duration (%.9g)", (unsigned)rate, (double)clock);
        CHECK(updates + rate / 30u >= (uint64_t)duration * rate / 30u && updates <= (uint64_t)duration * rate / 30u + 1u, /* the first update carries a whole tick */
              "rate %u: the 5-tick turn took %llu updates", (unsigned)rate, (unsigned long long)updates);
        CHECK(fabs((double)sum - last_ease) < 1e-5 && fabs(last_ease - 1.0) < 1e-9, "rate %u: the eased steps sum to the whole turn (%.9g)", (unsigned)rate, (double)sum);
        CHECK(first_ease > 0.0 && (rate == 30 || first_ease < 0.5), "rate %u: the first step is a part of the turn (%.5g)", (unsigned)rate, first_ease);
        /* the CHECK icon: 16 ticks make one loop at any rate */
        p4dtc_reset(&c, rate);
        for (n = 1; n <= 4u * rate; n++) { /* four seconds = 120 ticks = 7.5 loops */
            p4dtc_begin(&c, 3000000000ull + p4dtc_nominal(rate, n), &dt, &ticks);
            phase = p4dt_phase_step(phase, dt, 16.0f);
            phase_ticks += (uint64_t)ticks;
            CHECK(phase >= 0.0f && phase < 16.0f, "rate %u: phase %g out of range", (unsigned)rate, (double)phase);
        }
        CHECK(phase_ticks == 120 && fabs((double)phase - (8.0 + 1.0 - 30.0 / (double)rate)) < 1e-2, /* the first update carries a whole tick */ "rate %u: 120 ticks leave the icon at phase 8 (%.5g)", (unsigned)rate, (double)phase);
    }
}

/* The game's task names: every name a delta-time run has printed (P4PC_DT_PROBE and P4PC_DT_LOG on the retail disc: field, dungeon, events, menus, shops,
 * title) plus the roster's own, each checked as a whole string in the retail ELF's data (a task name is a string the game passes to kwlnTaskCreate; the
 * task keeps its first 23 characters, 'delay model(RMD) destro' is the cut 'delay model(RMD) destroy'). A roster entry that is not here is a typo or a name
 * the task never has: the mode would never admit it. */
static const char *const kGameTaskNames[] = {
    "--- showraster ---", "L map", "panel pos", "read pict", "symbol pos", "46ShopDraw", "46ShopSystem", "ItemShopSprProc", "155_commu_open", "176_commu_open", "471_001A_TEST", "BootupCheckMemcard", "CalcMsgMng", "Calendar", "DayMonDraw",
    "DayMonMain", "IconEplDestroyDell", "ItemTblDataRead", "ListProc", "MsgAssist", "SceneManager Draw", "SceneManager Task", "WeaponShopSprProc", "YazySMapDraw", "YazySMapMaskDraw", "Y_SymbolDraw", "Y_OtherSymbolDraw", "Y_EneSymbolDraw", "y_spr_draw_proc", "draw position", "party ai", "traest proc", "enemy pop scheduler", "enemy ai", "enemy material anim", "supporter proc", "battle", "battle_draw_2d", "battle_draw_3d", "battle_encount_fade", "battle_panel",
    "WShopMaterialTalkProc", "WeaponShopTalkProc", "ItemShopTalkProc", "Y_FclShopDrawMainProc", "Y_FclShopMainProc", "YazyDrawBox", "automatic dungeon ", "btlTableReload", "bustup", "campSprRead", "cldDayChange",
    "cldDayChangeMonth", "cldTimeChange", "clear ot", "cmmActive", "cmmCardEffect", "cmmRankUp", "cmmRankUpSequence", "cmpCommuRaceCardDraw", "cmpMain", "cmpMiscPlayerPanelDraw", "cmpMiscSwapAnim", "cmpPartyPanelDraw",
    "collision controler", "collision update", "delay model(RMD) destro", "draw cylinder", "draw point", "draw scene(linkOt)", "draw spline",
    "effect_after", "effect_crossfade", "effect_epl", "epl(kosaka)", "evtEditLoad", "evtEvent", "evtFilter", "evtFog", "evtMDL_LOAD",
    "evtModelMotion", "evtPMFileReader", "evtStartScript", "f006_006_init", "f007_002_init", "f007_003_init", "f008_002_init", "f008_003_init",
    "f009_001_init", "f010_001_init", "f020_001_init", "fadeCalc", "fadeDraw", "fclBank", "field 2d panel", "field camera controler",
    "field camera rotation", "field event", "field filter", "field noise", "field root", "fontMan", "gameSequence", "initDataRead", "itfMsgEff",
    "loadingProc", "logoDrawProc", "logoTMX", "mainDraw(drawOt)", "mcProc", "nLine", "npc control", "player icon draw", "rain",
    "read mipmap textures", "read startup data", "renderTex for shadow", "rmd fade(kosaka)", "rotate pc", "save_point", "scnIcon",
    "script shutdown(kosaka)", "sdkSfdPlay", "sdkSndAfsSetProc", "sdl04_16_AM_A", "sdl04_18_AM_A", "sdl04_18_AM_B", "sdl04_18_PM_A", "sdl04_18_PM_B",
    "sdl04_18_PM_C", "sdlScheduler", "select_ng_horeru", "select_ng_kiku", "sequence observer", "setup field resource", "shadow map camera", "shdEPL",
    "shdFilter", "shdPersonaDispCtlDraw", "shdPersonaStatusDraw", "shdWNDProc", "smap_read_proc", "titleDrawProc", "upstair_myroom",
    NULL,
};

static int in_names(const char *const *table, const char *name)
{
    size_t i;

    for (i = 0; table[i] != NULL; i++)
        if (strcmp(table[i], name) == 0)
            return 1;
    return 0;
}

/* The roster is compared on the first 23 characters of a task name (the name field is 24 bytes with a NUL): an entry of 24 or more can never match, and an entry
 * that is not a name of the game never matches either. No name is in both lists. */
static void test_roster_names(void)
{
    const char *const *lists[2] = {p4dt_cont_names, p4dt_ok_names};
    size_t l, i, j;

    for (l = 0; l < 2; l++) {
        for (i = 0; lists[l][i] != NULL; i++) {
            const char *n = lists[l][i];

            CHECK(n[0] != '\0' && strlen(n) <= 23, "roster name '%s' is %zu characters (a task keeps 23)", n, strlen(n));
            CHECK(in_names(kGameTaskNames, n), "roster name '%s' is not a task name of the game", n);
            for (j = i + 1; lists[l][j] != NULL; j++)
                CHECK(strcmp(n, lists[l][j]) != 0, "roster name '%s' twice", n);
            if (l == 0)
                CHECK(!in_names(p4dt_ok_names, n), "roster name '%s' is in both lists", n);
        }
    }
    CHECK(in_names(p4dt_cont_names, "SceneManager Task") && in_names(p4dt_ok_names, "evtEvent"), "the roster tables are filled");
}

static void test_phase(void)
{
    static const uint32_t rates[] = {30, 60, 90, 120, 144};
    size_t r;

    /* The phase of a sub-tick update is how far into the tick it is: 0.5 at 60, 0.25/0.5/0.75 at 120; it is below 1 always, rises by dt between two
     * sub-tick updates and the tick update after the last one starts the next tick's count again. */
    for (r = 0; r < sizeof rates / sizeof rates[0]; r++) {
        P4DtClock c;
        uint64_t n, now = 1;
        float prev = 0.0f;
        uint32_t ticks_seen = 0;

        p4dtc_reset(&c, rates[r]);
        for (n = 0; n < (uint64_t)rates[r] * 10u; n++) {
            float dt, ph;
            int32_t ticks;

            now = 1u + p4dtc_nominal(rates[r], n) * 1u;
            p4dtc_begin(&c, now, &dt, &ticks);
            ph = p4dtc_phase(&c);
            CHECK(ph >= 0.0f && ph < 1.0f, "rate %u update %llu: phase %f outside [0,1)", rates[r], (unsigned long long)n, (double)ph);
            if (ticks == 0 && n > 0)
                CHECK(ph > prev - 1e-6f, "rate %u update %llu: phase %f fell below %f in the middle of a tick", rates[r], (unsigned long long)n, (double)ph, (double)prev);
            if (ticks != 0)
                ticks_seen++;
            prev = ph;
        }
        CHECK(ticks_seen >= rates[r] * 10u / rates[r] * 30u - 1u && ticks_seen <= 301u, "rate %u: %u ticks in ten seconds", rates[r], ticks_seen);
    }
    {
        P4DtClock c;
        float dt;
        int32_t ticks;

        p4dtc_reset(&c, 60);
        p4dtc_begin(&c, 1, &dt, &ticks); /* the first update after a reset is a tick (the clock starts at the end of one): phase 0 */
        CHECK(ticks == 1 && p4dtc_phase(&c) == 0.0f, "the first update at 60 is a tick: %f", (double)p4dtc_phase(&c));
        p4dtc_begin(&c, 1 + P4DT_TICK_UNITS / 2u, &dt, &ticks);
        CHECK(ticks == 0 && fabsf(p4dtc_phase(&c) - 0.5f) < 1e-6f, "the second update at 60 is half a tick in: %f", (double)p4dtc_phase(&c));
        p4dtc_begin(&c, 1 + P4DT_TICK_UNITS, &dt, &ticks);
        CHECK(ticks == 1 && p4dtc_phase(&c) == 0.0f, "the third update at 60 crosses the tick, phase back to 0: %f", (double)p4dtc_phase(&c));
    }
}

/* The look-at smoothing of a model's head (mdlUpdateHierarchyPose) keeps (1 - blend) of the remaining turn per tick: the updates of a tick keep the same share whatever
 * the rate, and the share is the pinned game's exactly at dt = 1.0f. */
static void test_look_keep(void)
{
    const float blends[] = {0.05f, 0.1f, 0.25f, 0.5f, 0.9f};
    const uint32_t rates[] = {30, 45, 60, 90, 120, 144};
    unsigned b, r;

    for (b = 0; b < sizeof blends / sizeof blends[0]; b++) {
        float keep = 1.0f - blends[b];

        CHECK(memcmp(&(float){p4dt_keep_step(keep, 1.0f)}, &keep, sizeof keep) == 0, "dt 1.0 keeps %g exactly", (double)keep);
        CHECK(p4dt_keep_step(0.0f, 0.5f) == 0.0f, "a zero keep stays zero");
        for (r = 0; r < sizeof rates / sizeof rates[0]; r++) {
            double remaining = 1.0, ticks = 30.0 / (double)rates[r];
            unsigned n;

            for (n = 0; n < rates[r]; n++)
                remaining *= (double)p4dt_keep_step(keep, (float)ticks);
            CHECK(fabs(remaining - pow((double)keep, 30.0)) < 1e-4 * pow((double)keep, 30.0) + 1e-12,
                  "blend %g at %u updates a second keeps %.9g of the turn in a second, 30 ticks keep %.9g", (double)blends[b], (unsigned)rates[r], remaining, pow((double)keep, 30.0));
        }
    }
}

/* CrossfadeAdvance increments after drawing, including on the last tick before release. */
static void test_camera_fade(void)
{
    CHECK(p4dt_fade_elapsed(0, 0, 0.5f) == 0.0f, "no frame drawn yet");
    for (int samples = 1; samples <= 4; ++samples) {
        for (unsigned tick = 0; tick < 5; ++tick) {
            CHECK(p4dt_fade_elapsed(tick, 1, 0.0f) == (float)tick, "original tick opacity");
            for (int sub = 1; sub < samples; ++sub) {
                float phase = (float)sub / samples;
                float frame = p4dt_fade_elapsed(tick + 1, 0, phase);
                CHECK(fabsf(frame - (tick + phase)) < 1e-5f, "fade frame at %d fps", samples * 30);
            }
        }
    }
}

/* The layers that run on the ticks only: a prop's (a scene object or a field resource model with a few nodes), never a character's. */
static void test_layer_ticks_only(void)
{
    CHECK(p4dt_layer_ticks_only(5u, 6) == 1, "layer rule");  /* the Midnight Channel's TV */
    CHECK(p4dt_layer_ticks_only(4u, 2) == 1, "layer rule");
    CHECK(p4dt_layer_ticks_only(5u, P4DT_PROP_NODES) == 1, "layer rule");
    CHECK(p4dt_layer_ticks_only(5u, P4DT_PROP_NODES + 1) == 0, "layer rule");
    CHECK(p4dt_layer_ticks_only(5u, 76) == 0, "layer rule"); /* an NPC */
    CHECK(p4dt_layer_ticks_only(9u, 1) == 0, "layer rule");  /* another class */
    CHECK(p4dt_layer_ticks_only(5u, 0) == 0, "layer rule");  /* no hierarchy */
}

/* The clock a logic read sees on a tick (p4dt_layer_clock_read replays this): the adds of the ticks since the clock was set, clamped at the end time of the clip. */
static void test_clock_replay(void)
{
    CHECK(p4dtc_clock_replay(0.5f, 0.25f, 0.0f, 0) == 0.5f, "no tick, no step");
    CHECK(p4dtc_clock_replay(0.5f, 0.25f, 0.0f, 3) == 1.25f, "three steps of a quarter");
    CHECK(p4dtc_clock_replay(0.5f, 0.25f, 1.0f, 3) == 1.0f, "the end time clamps");
    CHECK(p4dtc_clock_replay(0.5f, 0.25f, 1.0f, 1) == 0.75f, "short of the end time");
    CHECK(p4dtc_clock_replay(0.5f, 0.25f, 1.0f, 2) == 1.0f, "reaching the end time is the end time");
    CHECK(p4dtc_clock_replay(0.5f, 0.25f, 1.0f, 1000) == 1.0f, "a long run stays clamped");
    CHECK(p4dtc_clock_replay(1.0f, 0.0625f, 0.0f, 16) == 2.0f, "sixteen steps of a sixteenth");
}

/* ---- the stash: an entry is put back only while its owner is what it was (public issue 54's follow-up: the camera's stash was written into memory a battle or a floor change had freed) ---- */
#define W_CAMPTR 0x00764B70u
#define W_CAM 0x01500000u
#define W_FRAME 0x01501000u
#define W_TASK 0x01502000u
#define W_WORK 0x01503000u
#define W_SLOT (W_WORK + 0xCu)
#define W_FOLLOW 0x01504000u

typedef struct {
    uint32_t addr, val;
} FakeWord;
typedef struct {
    FakeWord w[16];
    int n;
    uint32_t task, work; /* the camera task that is on a list (0: none) */
} FakeWorld;

static void fake_set(FakeWorld *f, uint32_t addr, uint32_t val)
{
    int i;

    for (i = 0; i < f->n; i++)
        if (f->w[i].addr == addr) {
            f->w[i].val = val;
            return;
        }
    f->w[f->n].addr = addr;
    f->w[f->n].val = val;
    f->n++;
}

static uint32_t fake_word(void *user, uint32_t addr)
{
    FakeWorld *f = user;
    int i;

    for (i = 0; i < f->n; i++)
        if (f->w[i].addr == addr)
            return f->w[i].val;
    return 0; /* freed memory reads as whatever it holds; the test's worlds never rely on it */
}

static int fake_task_alive(void *user, uint32_t node, uint32_t work)
{
    FakeWorld *f = user;

    return f->task == node && f->work == work;
}

static void fake_world(FakeWorld *f)
{
    memset(f, 0, sizeof *f);
    fake_set(f, W_CAMPTR, W_CAM);
    fake_set(f, W_CAM + 4u, W_FRAME);
    fake_set(f, W_SLOT, W_FOLLOW);
    f->task = W_TASK;
    f->work = W_WORK;
}

static void stash_entry(P4DtStashEntry *e, uint8_t *buf, P4DtStashKind kind)
{
    memset(e, 0, sizeof *e);
    e->ptr = buf;
    e->len = P4DT_STASH_BYTES;
    memcpy(e->bytes, buf, P4DT_STASH_BYTES); /* the tick's bytes */
    e->owner.kind = kind;
    if (kind == P4DT_STASH_CAMFRAME) {
        e->owner.a = W_CAM;
        e->owner.b = W_FRAME;
    } else if (kind == P4DT_STASH_CAMTASK) {
        e->owner.a = W_TASK;
        e->owner.b = W_WORK;
        e->owner.c = W_SLOT;
        e->owner.d = W_FOLLOW;
    }
}

static void test_stash(void)
{
    static const uint8_t tick[8] = {1, 2, 3, 4, 5, 6, 7, 8}, shown[8] = {9, 9, 9, 9, 9, 9, 9, 9}, freed[8] = {0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD, 0xDD};
    FakeWorld f;
    P4DtStashWorld w = {fake_word, fake_task_alive, W_CAMPTR, &f};
    P4DtStashEntry e[3];
    uint8_t buf[3][8];
    int dropped, put;

    /* the owner is what it was: the tick's bytes come back over the shown ones (the old behaviour, unchanged) */
    fake_world(&f);
    memcpy(buf[0], tick, 8);
    stash_entry(&e[0], buf[0], P4DT_STASH_CAMFRAME);
    memcpy(buf[0], shown, 8);
    put = p4dt_stash_restore(e, 1, &w, 1, &dropped);
    CHECK(put == 1 && dropped == 0 && memcmp(buf[0], tick, 8) == 0, "a live camera frame is put back (put %d dropped %d)", put, dropped);
    memcpy(buf[0], tick, 8);
    stash_entry(&e[0], buf[0], P4DT_STASH_CAMTASK);
    memcpy(buf[0], shown, 8);
    put = p4dt_stash_restore(e, 1, &w, 1, &dropped);
    CHECK(put == 1 && dropped == 0 && memcmp(buf[0], tick, 8) == 0, "a live camera task's frame is put back (put %d dropped %d)", put, dropped);
    memcpy(buf[0], tick, 8);
    stash_entry(&e[0], buf[0], P4DT_STASH_ANY);
    memcpy(buf[0], shown, 8);
    put = p4dt_stash_restore(e, 1, &w, 1, &dropped);
    CHECK(put == 1 && dropped == 0 && memcmp(buf[0], tick, 8) == 0, "an entry without an owner is always put back");

    /* the engine camera is gone, or has another parent frame: the memory was freed (or is somebody else's): nothing is written into it */
    memcpy(buf[0], tick, 8);
    stash_entry(&e[0], buf[0], P4DT_STASH_CAMFRAME);
    memcpy(buf[0], freed, 8);
    fake_set(&f, W_CAMPTR, 0);
    put = p4dt_stash_restore(e, 1, &w, 1, &dropped);
    CHECK(put == 0 && dropped == 1 && memcmp(buf[0], freed, 8) == 0, "no current camera: the freed frame is left alone (put %d dropped %d)", put, dropped);
    fake_world(&f);
    fake_set(&f, W_CAMPTR, W_CAM + 0x100u);
    put = p4dt_stash_restore(e, 1, &w, 1, &dropped);
    CHECK(put == 0 && dropped == 1 && memcmp(buf[0], freed, 8) == 0, "another camera: the frame is left alone");
    fake_world(&f);
    fake_set(&f, W_CAM + 4u, W_FRAME + 0x100u);
    put = p4dt_stash_restore(e, 1, &w, 1, &dropped);
    CHECK(put == 0 && dropped == 1 && memcmp(buf[0], freed, 8) == 0, "another parent frame: the old frame is left alone");

    /* the camera task is gone, has another block, or no longer points at the frame or matrix */
    memcpy(buf[0], tick, 8);
    stash_entry(&e[0], buf[0], P4DT_STASH_CAMTASK);
    memcpy(buf[0], freed, 8);
    fake_world(&f);
    f.task = 0;
    put = p4dt_stash_restore(e, 1, &w, 1, &dropped);
    CHECK(put == 0 && dropped == 1 && memcmp(buf[0], freed, 8) == 0, "the camera task is gone: its block's frames are left alone (put %d dropped %d)", put, dropped);
    fake_world(&f);
    f.work = W_WORK + 0x40u;
    put = p4dt_stash_restore(e, 1, &w, 1, &dropped);
    CHECK(put == 0 && dropped == 1 && memcmp(buf[0], freed, 8) == 0, "a camera task of another block: left alone");
    fake_world(&f);
    fake_set(&f, W_SLOT, W_FOLLOW + 0x400u);
    put = p4dt_stash_restore(e, 1, &w, 1, &dropped);
    CHECK(put == 0 && dropped == 1 && memcmp(buf[0], freed, 8) == 0, "the follow target is another frame now: the old frame is left alone");

    /* a mixed batch (a floor change destroyed the camera task's frames, not a record without an owner), newest first: the first (the tick's) bytes of a field stashed twice win */
    fake_world(&f);
    f.task = 0;
    memcpy(buf[0], tick, 8);
    memcpy(buf[1], tick, 8);
    stash_entry(&e[0], buf[0], P4DT_STASH_CAMTASK);
    stash_entry(&e[1], buf[1], P4DT_STASH_ANY);
    memcpy(buf[0], freed, 8);
    memcpy(buf[1], shown, 8);
    put = p4dt_stash_restore(e, 2, &w, 1, &dropped);
    CHECK(put == 1 && dropped == 1 && memcmp(buf[0], freed, 8) == 0 && memcmp(buf[1], tick, 8) == 0, "a mixed batch: the dead owner's entry is dropped, the other is put back");
    fake_world(&f);
    memcpy(buf[2], tick, 8);
    stash_entry(&e[0], buf[2], P4DT_STASH_ANY);
    memcpy(buf[2], shown, 8);
    stash_entry(&e[1], buf[2], P4DT_STASH_ANY); /* stashed twice: the second entry holds the shown bytes */
    put = p4dt_stash_restore(e, 2, &w, 1, &dropped);
    CHECK(put == 2 && memcmp(buf[2], tick, 8) == 0, "a field stashed twice ends with its first bytes");

    /* the negative control (P4PC_DT_STASHCHECK=0): the old behaviour writes into the dead owner's memory, and counts it */
    fake_world(&f);
    f.task = 0;
    memcpy(buf[0], tick, 8);
    stash_entry(&e[0], buf[0], P4DT_STASH_CAMTASK);
    memcpy(buf[0], freed, 8);
    put = p4dt_stash_restore(e, 1, &w, 0, &dropped);
    CHECK(put == 1 && dropped == 1 && memcmp(buf[0], tick, 8) == 0, "without the check the dead owner's memory is written (put %d dropped %d)", put, dropped);
}

int main(void)
{
    test_look_keep();
    test_rate_settings();
    test_rate_limit();
    test_rates();
    test_exact_values();
    test_gaps();
    test_deadlines();
    test_boundary_within_a_nanosecond();
    test_aligned_grid();
    test_animation_clocks();
    test_phase();
    test_roster_names();
    test_camera_fade();
    test_scene_updates();
    test_layer_ticks_only();
    test_clock_replay();
    test_stash();
    if (failures != 0) {
        fprintf(stderr, "dt_test: %d failure(s)\n", failures);
        return 1;
    }
    printf("dt_test: ok\n");
    return 0;
}
