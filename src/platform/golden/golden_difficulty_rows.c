/* The in-game difficulty change as Config rows (include/p4pc/golden_difficulty_rows.h). */
#include "p4pc/golden_difficulty_rows.h"
#include <stdio.h>

/* Golden's option words: the runtime string table of the executable (read from a running retail P4G.exe: ids 0..8 of the table behind [0xDC66A0]) that the label ids of
 * modeListTable.dat index (0x71C14B: string = table + 8 + label * 32): Normal, Use, Don't use, Use, Don't use, Great, Small, More, Less. */
static const char *const option_word[9] = {"Normal", "Use", "Don't use", "Use", "Don't use", "Great", "Small", "More", "Less"};
const char *p4_golden_mode_option_word(unsigned label) { return label < 9 ? option_word[label] : "?"; }

int p4_golden_mode_rows_available(const P4GoldenModeRowsEnv *env)
{
    return env && env->table && env->flags && env->allowed && env->allowed() && env->table() != NULL;
}
void p4_golden_mode_rows_label(const P4GoldenModeRowsEnv *env, unsigned row, char *text, size_t capacity)
{
    const P4GoldenModeTable *table = env && env->table ? env->table() : NULL;
    if (row == P4_MODE_ROW_DIFFICULTY) snprintf(text, capacity, "Difficulty");
    else if (table && row < table->columns) snprintf(text, capacity, "%s", table->column[row].name);
    else snprintf(text, capacity, "?");
}
int p4_golden_mode_rows_word(const P4GoldenModeRowsEnv *env)
{
    const P4GoldenModeTable *table = env && env->table ? env->table() : NULL;
    int selection[P4_GOLDEN_MODE_COLUMNS];
    if (!table || !env->flags) return 0;
    p4_golden_mode_selection(table, env->flags, selection);
    return p4_golden_mode_word_for(table, selection);
}
void p4_golden_mode_rows_value(const P4GoldenModeRowsEnv *env, unsigned row, char *text, size_t capacity)
{
    const P4GoldenModeTable *table = env && env->table ? env->table() : NULL;
    if (!table) { snprintf(text, capacity, "-"); return; }
    if (row == P4_MODE_ROW_DIFFICULTY) {
        const int word = p4_golden_mode_rows_word(env);
        const char *name = word >= 1 && word <= P4_GOLDEN_MODE_PRESETS && env->name ? env->name((unsigned)word - 1u) : NULL;
        snprintf(text, capacity, "%s", word == 0 ? "Custom" : name ? name : "?");
    } else if (row < table->columns) {
        int selection[P4_GOLDEN_MODE_COLUMNS];
        const P4GoldenModeColumn *column = &table->column[row];
        p4_golden_mode_selection(table, env->flags, selection);
        if (selection[row] < 0) snprintf(text, capacity, "?");
        else snprintf(text, capacity, "%s", p4_golden_mode_option_word(column->label[selection[row]]));
    } else {
        snprintf(text, capacity, "?");
    }
}
void p4_golden_mode_rows_adjust(const P4GoldenModeRowsEnv *env, unsigned row, int direction)
{
    const P4GoldenModeTable *table = env && env->table ? env->table() : NULL;
    int selection[P4_GOLDEN_MODE_COLUMNS];
    if (!table || !env->flags || !direction) return;
    if (row == P4_MODE_ROW_DIFFICULTY) {
        const int word = p4_golden_mode_rows_word(env);
        const int count = P4_GOLDEN_MODE_PRESETS;
        /* from a custom setting the first step goes to the nearest end: Right to Very Easy, Left to Very Hard */
        const int current = word ? word - 1 : (direction > 0 ? -1 : count);
        const int next = ((current + (direction > 0 ? 1 : -1)) % count + count) % count;
        const int stored = p4_golden_mode_apply_preset(table, env->flags, (unsigned)next);
        if (stored > 0 && env->set_word) env->set_word(stored);
        return;
    }
    if (row >= table->columns) return;
    p4_golden_mode_selection(table, env->flags, selection);
    if (selection[row] < 0) return;
    {
        const int count = (int)table->column[row].count;
        const int next = ((selection[row] + (direction > 0 ? 1 : -1)) % count + count) % count;
        p4_golden_mode_apply_option(table, env->flags, row, (unsigned)next);
    }
    if (env->set_word) env->set_word(p4_golden_mode_rows_word(env));
}
