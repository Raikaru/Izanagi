/* SPDX-License-Identifier: LicenseRef-reconstructed */
/* The delta-time clock (src/platform/dt_core.c, include/p4pc/dt.h): whole ticks come out of display-rate updates exactly, a rate never drifts against the
 * 30 Hz tick, a long gap is never a step larger than the pinned one, and the deadline grid is fixed. Pure integer arithmetic: no host clock is read. */
#include "p4pc/dt.h"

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
    CHECK(fabs(dtsum - (double)ticks) < 1e-3 * (double)ticks + 1e-6, "rate %u: dt sums to %.6f for %llu ticks", (unsigned)rate, dtsum, (unsigned long long)ticks);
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

/* At 60 the pattern is sub, tick, sub, tick, and dt is exactly 0.5; at 30 every update is a tick and dt is exactly 1.0f: the pinned values. */
static void test_exact_values(void)
{
    P4DtClock c;
    float dt;
    int32_t t;
    uint64_t n;

    p4dtc_reset(&c, 60);
    for (n = 1; n <= 8; n++) {
        p4dtc_begin(&c, 3000000000ull + p4dtc_nominal(60, n), &dt, &t);
        CHECK(dt == 0.5f, "60: dt %.9g", (double)dt);
        CHECK(t == (int32_t)(n % 2 == 0), "60: update %llu ticks %d", (unsigned long long)n, (int)t);
    }
    p4dtc_reset(&c, 30);
    for (n = 1; n <= 8; n++) {
        p4dtc_begin(&c, 3000000000ull + p4dtc_nominal(30, n), &dt, &t);
        CHECK(dt == 1.0f && t == 1, "30: dt %.9g ticks %d", (double)dt, (int)t);
    }
    p4dtc_reset(&c, 120);
    for (n = 1; n <= 8; n++) {
        p4dtc_begin(&c, 3000000000ull + p4dtc_nominal(120, n), &dt, &t);
        CHECK(dt == 0.25f, "120: dt %.9g", (double)dt);
        CHECK(t == (int32_t)(n % 4 == 0), "120: update %llu ticks %d", (unsigned long long)n, (int)t);
    }
}

/* A hitch, a load, a slow frame: never a step larger than a tick, and one tick (the game runs slow, as the PS2 does). */
static void test_gaps(void)
{
    P4DtClock c;
    float dt;
    int32_t t;
    uint64_t now = 3000000000ull;

    p4dtc_reset(&c, 60);
    p4dtc_begin(&c, now, &dt, &t); /* the first update: one nominal period */
    CHECK(dt == 0.5f, "first update dt %.9g", (double)dt);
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
        CHECK(updates == (uint64_t)duration * rate / 30u || updates == (uint64_t)duration * rate / 30u + 1u,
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
        CHECK(phase_ticks == 120 && fabs((double)phase - 8.0) < 1e-2, "rate %u: 120 ticks leave the icon at phase 8 (%.5g)", (unsigned)rate, (double)phase);
    }
}

int main(void)
{
    test_rate_settings();
    test_rate_limit();
    test_rates();
    test_exact_values();
    test_gaps();
    test_deadlines();
    test_animation_clocks();
    if (failures != 0) {
        fprintf(stderr, "dt_test: %d failure(s)\n", failures);
        return 1;
    }
    printf("dt_test: ok\n");
    return 0;
}
