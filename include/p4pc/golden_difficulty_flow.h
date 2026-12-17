/* The new-game difficulty flow of Golden (the `mode_init` task, P4G.exe 0x719920), as a pure state machine over pad presses: no memory, no files, no drawing.
 *
 * The task, read in the 2020 build: it loads the arc, then (state 2) either shows the first-time explanation windows (clear flag 2048 clear) or the clear-data question
 * (clear flag 2048 set, the new-game-plus path; the port has no clear data), then the list of five difficulties with the cursor on Normal (index 2), a help text per row
 * (`mode_init_help.bmd`), Cross on a row opens the confirmation messages (`MODE_OK` / `MODE_OK_ROUND` page 0 "you cannot change ..." / "you can change it from the System
 * menu", page 1 "Start at <difficulty>?" with the Yes/No window `YESNO_SEL`): Yes applies the preset (0x719780) and the task fades out, No returns to the list with the
 * cursor kept. The two explanation / clear-data window groups (windows 0x21..0x26 of the exe's own message table) are not part of this machine. */
#ifndef P4PC_GOLDEN_DIFFICULTY_FLOW_H
#define P4PC_GOLDEN_DIFFICULTY_FLOW_H
#ifdef __cplusplus
extern "C" {
#endif

enum { P4_MODE_PHASE_INTRO = 0, P4_MODE_PHASE_LIST, P4_MODE_PHASE_CONFIRM, P4_MODE_PHASE_DONE };
enum { P4_MODE_PRESS_UP = 1, P4_MODE_PRESS_DOWN = 2, P4_MODE_PRESS_CONFIRM = 4, P4_MODE_PRESS_CANCEL = 8 };
enum { P4_MODE_EVENT_NONE = 0, P4_MODE_EVENT_MOVED, P4_MODE_EVENT_PAGE, P4_MODE_EVENT_OPEN_CONFIRM, P4_MODE_EVENT_APPLY, P4_MODE_EVENT_DECLINE };
enum { P4_MODE_INTRO_PAGES = 2, P4_MODE_CONFIRM_PAGES = 2, P4_MODE_ROWS = 5, P4_MODE_DEFAULT_ROW = 2 };

typedef struct P4GoldenModeFlow {
    int phase;       /* P4_MODE_PHASE_* */
    int page;        /* the message page shown (INTRO: 0..1, CONFIRM: 0..1) */
    int cursor;      /* the list row, 0..4: Very Easy, Easy, Normal, Hard, Very Hard */
    int yes;         /* CONFIRM page 1: 1 = the cursor is on Yes (the first answer, the default) */
    int chosen;      /* the applied row once DONE */
    int round;       /* new game plus: the MODE_OK_ROUND text */
} P4GoldenModeFlow;

void p4_golden_mode_flow_init(P4GoldenModeFlow *flow, int round);
/* One frame's presses; returns a P4_MODE_EVENT_*. DONE ignores input. */
int p4_golden_mode_flow_step(P4GoldenModeFlow *flow, unsigned pressed);

#ifdef __cplusplus
}
#endif
#endif
