/* The clock hold decision (include/p4pc/clock_hold.h): a phone whose flips take 4 to 8 ms never spins; one whose flips are close to the tick starts within
 * a few frames and holds through a short rest; a quiet ten seconds ends it. */
#include <stdio.h>

#include "p4pc/clock_hold.h"

static int bad;

#define CHECK(cond) \
    do { \
        if (!(cond)) { \
            printf("clock_hold_test: line %d: %s\n", __LINE__, #cond); \
            bad = 1; \
        } \
    } while (0)

#define MS 1000000ull

int main(void)
{
    P4ClockHold h = {{0}, 0, 0, 0, 0};
    unsigned flip = 0, i, held = 0, started = 0;

    /* light play (4 to 8 ms, with an odd 12 ms flip) never holds */
    for (i = 0; i < 3000; i++) {
        held += p4_clock_hold_flip(&h, ++flip, (i % 97 == 0 ? 12u : 4u + i % 5u) * MS);
    }
    CHECK(held == 0);

    /* every other flip at 13 ms: the hold starts within the first dozen heavy flips and stays on */
    for (i = 0; i < 200 && !started; i++) {
        started = (unsigned)p4_clock_hold_flip(&h, ++flip, (i % 2 ? 13u : 6u) * MS) ? i + 1u : 0u;
    }
    CHECK(started != 0 && started <= 12);
    for (i = 0; i < 600; i++) {
        CHECK(p4_clock_hold_flip(&h, ++flip, (i % 2 ? 13u : 6u) * MS));
    }

    /* the clock being held makes the work shorter (6 ms flips): the hold stays for the rest of the ten seconds and ends after them */
    for (i = 0; i < 200; i++) {
        CHECK(p4_clock_hold_flip(&h, ++flip, 6 * MS));
    }
    for (i = 0; i < 200; i++) {
        p4_clock_hold_flip(&h, ++flip, 6 * MS);
    }
    CHECK(!p4_clock_hold_flip(&h, ++flip, 6 * MS));

    /* a hold that was ended starts again at the next heavy stretch */
    for (i = 0; i < 12; i++) {
        p4_clock_hold_flip(&h, ++flip, 14 * MS);
    }
    CHECK(h.hold);

    if (!bad) {
        puts("clock_hold_test: ok");
    }
    return bad;
}
