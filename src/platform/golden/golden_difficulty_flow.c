/* The new-game difficulty flow (include/p4pc/golden_difficulty_flow.h). */
#include "p4pc/golden_difficulty_flow.h"

void p4_golden_mode_flow_init(P4GoldenModeFlow *flow, int round)
{
    flow->phase = P4_MODE_PHASE_INTRO;
    flow->page = 0;
    flow->cursor = P4_MODE_DEFAULT_ROW;
    flow->yes = 1;
    flow->chosen = -1;
    flow->round = round != 0;
}

int p4_golden_mode_flow_step(P4GoldenModeFlow *flow, unsigned pressed)
{
    switch (flow->phase) {
    case P4_MODE_PHASE_INTRO:
        if (!(pressed & P4_MODE_PRESS_CONFIRM)) return P4_MODE_EVENT_NONE;
        if (++flow->page < P4_MODE_INTRO_PAGES) return P4_MODE_EVENT_PAGE;
        flow->phase = P4_MODE_PHASE_LIST;
        flow->page = 0;
        return P4_MODE_EVENT_PAGE;
    case P4_MODE_PHASE_LIST:
        if (pressed & P4_MODE_PRESS_CONFIRM) {
            flow->phase = P4_MODE_PHASE_CONFIRM;
            flow->page = 0;
            flow->yes = 1;
            return P4_MODE_EVENT_OPEN_CONFIRM;
        }
        if ((pressed & P4_MODE_PRESS_UP) && flow->cursor > 0) { --flow->cursor; return P4_MODE_EVENT_MOVED; }
        if ((pressed & P4_MODE_PRESS_DOWN) && flow->cursor < P4_MODE_ROWS - 1) { ++flow->cursor; return P4_MODE_EVENT_MOVED; }
        return P4_MODE_EVENT_NONE;
    case P4_MODE_PHASE_CONFIRM:
        if (flow->page == 0) {
            if (!(pressed & P4_MODE_PRESS_CONFIRM)) return P4_MODE_EVENT_NONE;
            flow->page = 1;
            return P4_MODE_EVENT_PAGE;
        }
        if ((pressed & P4_MODE_PRESS_UP) && !flow->yes) { flow->yes = 1; return P4_MODE_EVENT_MOVED; }
        if ((pressed & P4_MODE_PRESS_DOWN) && flow->yes) { flow->yes = 0; return P4_MODE_EVENT_MOVED; }
        if (pressed & P4_MODE_PRESS_CONFIRM) {
            if (flow->yes) { flow->phase = P4_MODE_PHASE_DONE; flow->chosen = flow->cursor; return P4_MODE_EVENT_APPLY; }
            flow->phase = P4_MODE_PHASE_LIST;
            flow->page = 0;
            return P4_MODE_EVENT_DECLINE;
        }
        if (pressed & P4_MODE_PRESS_CANCEL) {   /* Circle answers No */
            flow->phase = P4_MODE_PHASE_LIST;
            flow->page = 0;
            return P4_MODE_EVENT_DECLINE;
        }
        return P4_MODE_EVENT_NONE;
    default:
        return P4_MODE_EVENT_NONE;
    }
}
