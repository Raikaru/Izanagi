/* The in-game difficulty change as Config rows (Golden mode). Golden's Camp lists a "Difficulty" page (the `mode_custom` task, P4G.exe 0x71CEE0) in its System menu only while the
 * clear flags (flag dword +0x100 & 3, flags 2048 / 2049) are set; the page edits the six columns of modeTable.bin and recomputes the difficulty word (0x71CCC0). The port's
 * Camp shows the PS2 System page, whose Config list takes rows from the settings registry, so the page is presented as seven rows there, offered under the same condition:
 * one row per column (its options in the table's order: Great / Normal / Small for the two damage columns, More / Normal / Less for EXP and money, Use / Don't use for the two retry columns: the words of the executable's own string table) and a Difficulty row that shows the
 * current setting and steps through the five presets (0x719780). Changing a row applies it at once (Golden asks "Change to this setting?" first; labelled deviation).
 * Pure over the table and the flag access it is given: no memory, no files, no drawing. */
#ifndef P4PC_GOLDEN_DIFFICULTY_ROWS_H
#define P4PC_GOLDEN_DIFFICULTY_ROWS_H
#include <stddef.h>
#include "p4pc/golden_difficulty.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { P4_MODE_ROW_COLUMNS = P4_GOLDEN_MODE_COLUMNS, P4_MODE_ROW_DIFFICULTY = P4_GOLDEN_MODE_COLUMNS, P4_MODE_ROW_COUNT = P4_GOLDEN_MODE_COLUMNS + 1 };

typedef struct P4GoldenModeRowsEnv {
    const P4GoldenModeTable *(*table)(void);          /* the parsed modeTable.bin, NULL while it cannot be read */
    const P4GoldenModeFlags *flags;                   /* the play data's flags */
    int (*allowed)(void);                             /* the clear flags: nonzero while the change is offered */
    int (*word)(void);                                /* the difficulty word (0 = custom) */
    void (*set_word)(int word);
    const char *(*name)(unsigned preset);             /* the display name of preset 0..4, NULL when unknown */
} P4GoldenModeRowsEnv;

/* Golden's word for an option label id of modeListTable.dat (0 Normal, 1 / 3 Use, 2 / 4 Don't use, 5 Great, 6 Small, 7 More, 8 Less); "?" for another id. */
const char *p4_golden_mode_option_word(unsigned label);
/* 1 while the rows are offered (allowed and the table is there). */
int p4_golden_mode_rows_available(const P4GoldenModeRowsEnv *env);
/* The row's label ("Damage taken" .. from the table; "Difficulty") and value text. */
void p4_golden_mode_rows_label(const P4GoldenModeRowsEnv *env, unsigned row, char *text, size_t capacity);
void p4_golden_mode_rows_value(const P4GoldenModeRowsEnv *env, unsigned row, char *text, size_t capacity);
/* Left / Right (-1 / +1) on a row; 0 does nothing. Stores the word again. */
void p4_golden_mode_rows_adjust(const P4GoldenModeRowsEnv *env, unsigned row, int direction);
/* The word the six columns show now (what 0x71CCC0 would store). */
int p4_golden_mode_rows_word(const P4GoldenModeRowsEnv *env);

#ifdef __cplusplus
}
#endif
#endif
