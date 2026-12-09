/* The new-game difficulty flow (src/platform/golden/golden_difficulty_flow.c): the intro pages, the list with the cursor on Normal, the confirmation (Yes applies, No and Circle return to
 * the list with the cursor kept), no wrap at the ends, DONE ignores input. */
#include "p4pc/golden_difficulty_flow.h"
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)
#define UP P4_MODE_PRESS_UP
#define DOWN P4_MODE_PRESS_DOWN
#define OK P4_MODE_PRESS_CONFIRM
#define NO P4_MODE_PRESS_CANCEL

static int to_list(P4GoldenModeFlow *f)
{
    p4_golden_mode_flow_init(f, 0);
    CHECK(f->phase == P4_MODE_PHASE_INTRO && f->page == 0 && f->cursor == 2);
    CHECK(p4_golden_mode_flow_step(f, UP | DOWN | NO) == P4_MODE_EVENT_NONE && f->page == 0);          /* only Cross turns an intro page */
    CHECK(p4_golden_mode_flow_step(f, OK) == P4_MODE_EVENT_PAGE && f->phase == P4_MODE_PHASE_INTRO && f->page == 1);
    CHECK(p4_golden_mode_flow_step(f, OK) == P4_MODE_EVENT_PAGE && f->phase == P4_MODE_PHASE_LIST && f->cursor == P4_MODE_DEFAULT_ROW);
    return 0;
}
int main(void)
{
    P4GoldenModeFlow f;
    if (to_list(&f)) return 1;
    /* the cursor starts on Normal, moves, does not wrap */
    CHECK(p4_golden_mode_flow_step(&f, NO) == P4_MODE_EVENT_NONE);
    CHECK(p4_golden_mode_flow_step(&f, UP) == P4_MODE_EVENT_MOVED && f.cursor == 1);
    CHECK(p4_golden_mode_flow_step(&f, UP) == P4_MODE_EVENT_MOVED && f.cursor == 0);
    CHECK(p4_golden_mode_flow_step(&f, UP) == P4_MODE_EVENT_NONE && f.cursor == 0);
    for (int i = 1; i <= 4; ++i) CHECK(p4_golden_mode_flow_step(&f, DOWN) == P4_MODE_EVENT_MOVED && f.cursor == i);
    CHECK(p4_golden_mode_flow_step(&f, DOWN) == P4_MODE_EVENT_NONE && f.cursor == 4);
    /* Cross opens the confirmation on its first page; the second page asks with Yes first */
    CHECK(p4_golden_mode_flow_step(&f, OK) == P4_MODE_EVENT_OPEN_CONFIRM && f.phase == P4_MODE_PHASE_CONFIRM && f.page == 0 && f.cursor == 4);
    CHECK(p4_golden_mode_flow_step(&f, DOWN | UP) == P4_MODE_EVENT_NONE && f.page == 0);
    CHECK(p4_golden_mode_flow_step(&f, OK) == P4_MODE_EVENT_PAGE && f.page == 1 && f.yes == 1);
    /* No (the second answer) returns to the list, the cursor kept */
    CHECK(p4_golden_mode_flow_step(&f, DOWN) == P4_MODE_EVENT_MOVED && f.yes == 0);
    CHECK(p4_golden_mode_flow_step(&f, DOWN) == P4_MODE_EVENT_NONE && f.yes == 0);
    CHECK(p4_golden_mode_flow_step(&f, OK) == P4_MODE_EVENT_DECLINE && f.phase == P4_MODE_PHASE_LIST && f.cursor == 4 && f.chosen == -1);
    /* Circle answers No too; the next confirmation starts on Yes again and Yes applies the row under the cursor */
    CHECK(p4_golden_mode_flow_step(&f, UP) == P4_MODE_EVENT_MOVED && f.cursor == 3);
    CHECK(p4_golden_mode_flow_step(&f, OK) == P4_MODE_EVENT_OPEN_CONFIRM && p4_golden_mode_flow_step(&f, OK) == P4_MODE_EVENT_PAGE);
    CHECK(p4_golden_mode_flow_step(&f, NO) == P4_MODE_EVENT_DECLINE && f.phase == P4_MODE_PHASE_LIST && f.cursor == 3);
    CHECK(p4_golden_mode_flow_step(&f, OK) == P4_MODE_EVENT_OPEN_CONFIRM && p4_golden_mode_flow_step(&f, OK) == P4_MODE_EVENT_PAGE && f.yes == 1);
    CHECK(p4_golden_mode_flow_step(&f, OK) == P4_MODE_EVENT_APPLY && f.phase == P4_MODE_PHASE_DONE && f.chosen == 3);
    CHECK(p4_golden_mode_flow_step(&f, OK | UP | DOWN | NO) == P4_MODE_EVENT_NONE && f.chosen == 3 && f.phase == P4_MODE_PHASE_DONE);
    /* the straight way: Normal is the default, Cross, Cross, Cross */
    if (to_list(&f)) return 1;
    CHECK(p4_golden_mode_flow_step(&f, OK) == P4_MODE_EVENT_OPEN_CONFIRM && p4_golden_mode_flow_step(&f, OK) == P4_MODE_EVENT_PAGE && p4_golden_mode_flow_step(&f, OK) == P4_MODE_EVENT_APPLY && f.chosen == 2);
    p4_golden_mode_flow_init(&f, 1);
    CHECK(f.round == 1);
    puts("golden_difficulty_flow_test: ok");
    return 0;
}
