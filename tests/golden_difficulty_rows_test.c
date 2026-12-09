/* The in-game difficulty change as Config rows (src/platform/golden/golden_difficulty_rows.c): offered only while the clear flags are set and the table is there, one row per column
 * with the values of the table, the Difficulty row stepping through the presets, every change leaving the word the custom page would store. */
#include "p4pc/golden_difficulty_rows.h"
#include "golden_difficulty_fixture.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

static uint32_t bank[256];
static uint32_t get_flag(void *user, int32_t id) { (void)user; return id >= 0 && id < 256 * 32 ? (bank[id >> 5] >> (id & 31)) & 1u : 0; }
static void set_flag(void *user, int32_t id, int enabled) { (void)user; if (enabled) bank[id >> 5] |= 1u << (id & 31); else bank[id >> 5] &= ~(1u << (id & 31)); }
static const P4GoldenModeFlags io = {get_flag, set_flag, NULL};
static P4GoldenModeTable table;
static int have_table = 1, allowed, word_cell;
static const P4GoldenModeTable *the_table(void) { return have_table ? &table : NULL; }
static int is_allowed(void) { return allowed; }
static int the_word(void) { return word_cell; }
static void store_word(int word) { word_cell = word; }
static const char *name_of(unsigned preset) { static const char *const names[5] = {"VERY EASY", "EASY", "NORMAL", "HARD", "VERY HARD"}; return preset < 5 ? names[preset] : NULL; }
static const P4GoldenModeRowsEnv env = {the_table, &io, is_allowed, the_word, store_word, name_of};

static void value(unsigned row, char *text) { p4_golden_mode_rows_value(&env, row, text, 64); }
int main(void)
{
    static uint8_t blob[4096];
    char text[64];
    size_t n = build(blob, 0);
    CHECK(p4_golden_mode_table_parse(blob, n, &table, NULL, 0) == 0);
    /* offered only with the clear flags and the table */
    allowed = 0;
    CHECK(!p4_golden_mode_rows_available(&env));
    allowed = 1;
    CHECK(p4_golden_mode_rows_available(&env));
    have_table = 0;
    CHECK(!p4_golden_mode_rows_available(&env));
    have_table = 1;
    CHECK(!p4_golden_mode_rows_available(NULL));
    /* labels: the table's names, then Difficulty */
    p4_golden_mode_rows_label(&env, 0, text, sizeof text); CHECK(!strcmp(text, "Damage taken"));
    p4_golden_mode_rows_label(&env, 4, text, sizeof text); CHECK(!strcmp(text, "Retries in dungeons"));
    p4_golden_mode_rows_label(&env, P4_MODE_ROW_DIFFICULTY, text, sizeof text); CHECK(!strcmp(text, "Difficulty"));
    /* Normal: every column in the middle (or off), the difficulty row says so */
    memset(bank, 0, sizeof bank); word_cell = 3;
    value(0, text); CHECK(!strcmp(text, "Normal"));
    value(3, text); CHECK(!strcmp(text, "Normal"));
    value(4, text); CHECK(!strcmp(text, "Use"));      /* dungeon retries are on while flag 4108 is clear */
    value(5, text); CHECK(!strcmp(text, "Don't use"));     /* battle retries are off while flag 4109 is clear */
    value(P4_MODE_ROW_DIFFICULTY, text); CHECK(!strcmp(text, "NORMAL"));
    CHECK(p4_golden_mode_rows_word(&env) == 3);
    /* a column steps through its options in the table's order and the word follows: Great (flag 4100) -> Normal wraps the other way */
    p4_golden_mode_rows_adjust(&env, 0, -1);                      /* option 1 -> 0: the flag option */
    value(0, text); CHECK(!strcmp(text, "Great") && get_flag(NULL, 4100) && !get_flag(NULL, 4101) && word_cell == 0);
    value(P4_MODE_ROW_DIFFICULTY, text); CHECK(!strcmp(text, "Custom"));
    p4_golden_mode_rows_adjust(&env, 0, 1);                       /* back to the middle: Normal again */
    value(0, text); CHECK(!strcmp(text, "Normal") && !get_flag(NULL, 4100) && word_cell == 3);
    p4_golden_mode_rows_adjust(&env, 0, 1);                       /* option 2: the second flag */
    value(0, text); CHECK(!strcmp(text, "Small") && get_flag(NULL, 4101) && !get_flag(NULL, 4100));
    p4_golden_mode_rows_adjust(&env, 0, 1);                       /* wraps to option 0 */
    value(0, text); CHECK(!strcmp(text, "Great"));
    p4_golden_mode_rows_adjust(&env, 0, 0);                       /* 0 does nothing */
    value(0, text); CHECK(!strcmp(text, "Great"));
    /* the two-option columns */
    p4_golden_mode_rows_adjust(&env, 4, 1);                       /* dungeon retries: On (option 0, no flag) -> Off (option 1, flag 4108) */
    value(4, text); CHECK(!strcmp(text, "Don't use") && get_flag(NULL, 4108));
    p4_golden_mode_rows_adjust(&env, 5, 1);                       /* battle retries: Off is option 1 (no flag), On option 0 (flag 4109) */
    value(5, text); CHECK(!strcmp(text, "Use") && get_flag(NULL, 4109));
    p4_golden_mode_rows_adjust(&env, 5, 1);
    value(5, text); CHECK(!strcmp(text, "Don't use") && !get_flag(NULL, 4109));
    /* the Difficulty row steps through the presets from wherever the columns are: custom -> Very Easy (Right) / Very Hard (Left), then around */
    CHECK(p4_golden_mode_rows_word(&env) == 0);
    p4_golden_mode_rows_adjust(&env, P4_MODE_ROW_DIFFICULTY, 1);
    value(P4_MODE_ROW_DIFFICULTY, text); CHECK(!strcmp(text, "VERY EASY") && word_cell == 1 && get_flag(NULL, 4101) && get_flag(NULL, 4109) && !get_flag(NULL, 4100));
    value(0, text); CHECK(!strcmp(text, "Small"));
    value(5, text); CHECK(!strcmp(text, "Use"));                       /* Very Easy: battle retries on */
    value(4, text); CHECK(!strcmp(text, "Use"));                       /* and dungeon retries still on */
    for (int expect = 2; expect <= 5; ++expect) {
        p4_golden_mode_rows_adjust(&env, P4_MODE_ROW_DIFFICULTY, 1);
        CHECK(word_cell == expect && p4_golden_mode_rows_word(&env) == expect);
    }
    CHECK(get_flag(NULL, 4108) && get_flag(NULL, 4100) && get_flag(NULL, 4103) && !get_flag(NULL, 4109));      /* Very Hard */
    p4_golden_mode_rows_adjust(&env, P4_MODE_ROW_DIFFICULTY, 1);                                                 /* wraps to Very Easy */
    CHECK(word_cell == 1);
    p4_golden_mode_rows_adjust(&env, P4_MODE_ROW_DIFFICULTY, -1);                                                /* and back to Very Hard */
    CHECK(word_cell == 5);
    /* a column changed from a preset makes it custom, and Left from custom goes to Very Hard */
    p4_golden_mode_rows_adjust(&env, 2, 1);
    CHECK(word_cell == 0);
    p4_golden_mode_rows_adjust(&env, P4_MODE_ROW_DIFFICULTY, -1);
    CHECK(word_cell == 5);
    /* the executable's own words by label id (a running retail P4G.exe's string table, ids 0..8) */
    CHECK(!strcmp(p4_golden_mode_option_word(0), "Normal") && !strcmp(p4_golden_mode_option_word(1), "Use") && !strcmp(p4_golden_mode_option_word(2), "Don't use"));
    CHECK(!strcmp(p4_golden_mode_option_word(5), "Great") && !strcmp(p4_golden_mode_option_word(6), "Small"));
    CHECK(!strcmp(p4_golden_mode_option_word(7), "More") && !strcmp(p4_golden_mode_option_word(8), "Less") && !strcmp(p4_golden_mode_option_word(9), "?"));
    puts("golden_difficulty_rows_test: ok");
    return 0;
}
