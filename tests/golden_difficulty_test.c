/* Golden's difficulty, the pure part (src/platform/golden/golden_difficulty.c): the factors against the exe's constants, the table parser over a synthetic modeTable.bin
 * built in the real layout (and over the real file when P4PC_GOLDEN_MODETABLE names it), the preset applier, the option selection and the word. */
#include "p4pc/golden_difficulty.h"
#include "golden_difficulty_fixture.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

static uint32_t bank[256];
static uint32_t get_flag(void *user, int32_t id) { (void)user; return id >= 0 && id < 256 * 32 ? (bank[id >> 5] >> (id & 31)) & 1u : 0; }
static void set_flag(void *user, int32_t id, int enabled) { (void)user; if (enabled) bank[id >> 5] |= 1u << (id & 31); else bank[id >> 5] &= ~(1u << (id & 31)); }
static const P4GoldenModeFlags io = {get_flag, set_flag, NULL};
static P4GoldenModeBits bits(void)
{
    P4GoldenModeBits b = 0;
    for (unsigned i = 0; i < 10; ++i) if (get_flag(NULL, 4100 + (int)i)) b |= 1u << i;
    return b;
}

static int check_table(const P4GoldenModeTable *t)
{
    int selection[6], word;
    CHECK(t->columns == 6 && t->column[0].count == 3 && t->column[4].count == 2 && t->column[5].count == 2);
    CHECK(t->column[0].flag[0] == 4100 && t->column[0].flag[2] == 4101 && t->column[3].flag[2] == 4107 && t->column[4].flag[1] == 4108 && t->column[5].flag[0] == 4109);
    CHECK(t->preset[0][0] == 4101 && t->preset[0][5] == 4109 && t->preset[2][0] == 0 && t->preset[4][4] == 4108 && t->preset[4][5] == 0);
    /* every preset: the applier sets exactly the preset's flags, clears the rest of 4100..4109 and returns preset + 1 */
    for (unsigned k = 0; k < 5; ++k) {
        memset(bank, 0, sizeof bank);
        for (unsigned i = 0; i < 10; ++i) set_flag(NULL, 4100 + (int)i, 1);   /* a custom state first: every column flag set */
        set_flag(NULL, 4099, 1); set_flag(NULL, 4110, 1);                     /* neighbours are not column flags: untouched */
        CHECK(p4_golden_mode_apply_preset(t, &io, k) == (int)k + 1);
        {
            uint32_t want = 0;
            for (unsigned c = 0; c < 6; ++c) if (t->preset[k][c]) want |= 1u << (t->preset[k][c] - 4100);
            CHECK(bits() == want);
        }
        CHECK(get_flag(NULL, 4099) == 1 && get_flag(NULL, 4110) == 1);
        p4_golden_mode_selection(t, &io, selection);
        word = p4_golden_mode_word_for(t, selection);
        CHECK(word == (int)k + 1);
    }
    CHECK(p4_golden_mode_apply_preset(t, &io, 5) == -1);
    /* custom: one column changed away from NORMAL gives word 0; setting it back gives 3 again */
    memset(bank, 0, sizeof bank);
    p4_golden_mode_selection(t, &io, selection);
    CHECK(p4_golden_mode_word_for(t, selection) == P4_GOLDEN_DIFFICULTY_NORMAL);   /* all flags clear = NORMAL */
    p4_golden_mode_apply_option(t, &io, 2, 0);                                     /* EXP up */
    CHECK(get_flag(NULL, 4104) == 1 && get_flag(NULL, 4105) == 0);
    p4_golden_mode_selection(t, &io, selection);
    CHECK(selection[2] == 0 && selection[0] == 1 && p4_golden_mode_word_for(t, selection) == P4_GOLDEN_DIFFICULTY_CUSTOM);
    p4_golden_mode_apply_option(t, &io, 2, 1);
    CHECK(bits() == 0);
    p4_golden_mode_selection(t, &io, selection);
    CHECK(p4_golden_mode_word_for(t, selection) == P4_GOLDEN_DIFFICULTY_NORMAL);
    /* options of a 2-option column: selection 1 sets its flag; 0 clears it */
    p4_golden_mode_apply_option(t, &io, 4, 1);
    CHECK(get_flag(NULL, 4108) == 1);
    p4_golden_mode_selection(t, &io, selection);
    CHECK(selection[4] == 1 && p4_golden_mode_word_for(t, selection) == 0);
    p4_golden_mode_apply_option(t, &io, 4, 0);
    CHECK(get_flag(NULL, 4108) == 0);
    /* Very Hard needs 4108 and no 4109; Very Easy the reverse */
    memset(bank, 0, sizeof bank);
    p4_golden_mode_apply_preset(t, &io, 4);
    CHECK(get_flag(NULL, 4108) == 1 && get_flag(NULL, 4109) == 0);
    p4_golden_mode_apply_preset(t, &io, 0);
    CHECK(get_flag(NULL, 4108) == 0 && get_flag(NULL, 4109) == 1);
    return 0;
}

static int test_factors(void)
{
    /* the exe's accessors, flag by flag */
    CHECK(p4_golden_difficulty_damage_taken(0) == 1.0f && p4_golden_difficulty_damage_given(0) == 1.0f && p4_golden_difficulty_exp(0) == 1.0f && p4_golden_difficulty_money(0) == 1.0f);
    CHECK(p4_golden_difficulty_damage_taken(1u << 0) == 1.6f && p4_golden_difficulty_damage_taken(1u << 1) == 0.5f && p4_golden_difficulty_damage_taken(3u) == 1.6f);
    CHECK(p4_golden_difficulty_damage_given(1u << 2) == 2.0f && p4_golden_difficulty_damage_given(1u << 3) == 0.8f && p4_golden_difficulty_damage_given(12u) == 0.8f);
    CHECK(p4_golden_difficulty_exp(1u << 4) == 3.0f && p4_golden_difficulty_exp(1u << 5) == 0.4f && p4_golden_difficulty_exp(48u) == 0.4f);
    CHECK(p4_golden_difficulty_money(1u << 6) == 5.0f && p4_golden_difficulty_money(1u << 7) == 0.4f && p4_golden_difficulty_money(192u) == 0.4f);
    CHECK(!p4_golden_difficulty_battle_retry(0) && p4_golden_difficulty_battle_retry(1u << 9) && p4_golden_difficulty_dungeon_retry(1u << 9) && !p4_golden_difficulty_dungeon_retry(1u << 8) && p4_golden_difficulty_dungeon_retry(0));
    CHECK(p4_golden_difficulty_damage_factor(1u << 0, 1) == 1.6f && p4_golden_difficulty_damage_factor(1u << 0, 0) == 1.0f && p4_golden_difficulty_damage_factor(1u << 2, 0) == 2.0f && p4_golden_difficulty_damage_factor(1u << 2, 1) == 1.0f);
    /* amounts truncate toward zero after one float multiply */
    CHECK(p4_golden_difficulty_scale(100, 0.4f) == 40 && p4_golden_difficulty_scale(15, 0.4f) == 6 && p4_golden_difficulty_scale(7, 0.4f) == 2 && p4_golden_difficulty_scale(3, 0.4f) == 1);
    CHECK(p4_golden_difficulty_scale(1, 0.4f) == 0 && p4_golden_difficulty_scale(65535, 5.0f) == 327675 && p4_golden_difficulty_scale(999, 3.0f) == 2997 && p4_golden_difficulty_scale(10, 1.0f) == 10);
    for (int n = 0; n <= 70000; ++n) {   /* never below the exact product of the decimal factor: 0.4f > 0.4 and 1.6f > 1.6 */
        CHECK(p4_golden_difficulty_scale(n, 0.4f) >= (n * 4) / 10 && p4_golden_difficulty_scale(n, 0.4f) <= (n * 4) / 10 + 1);
        CHECK(p4_golden_difficulty_scale(n, 3.0f) == n * 3 && p4_golden_difficulty_scale(n, 5.0f) == n * 5);
    }
    return 0;
}

static int test_table(void)
{
    static uint8_t blob[4096];
    P4GoldenModeTable t;
    char reason[160];
    size_t n = build(blob, 0);
    CHECK(p4_golden_mode_table_parse(blob, n, &t, reason, sizeof reason) == 0);
    CHECK(!strcmp(t.init_title, "Select a difficulty.") && !strcmp(t.custom_title, "Select a setting.") && !strcmp(t.column[3].name, "Money won"));
    if (check_table(&t)) return 1;
    /* refusals */
    CHECK(p4_golden_mode_table_parse(blob, n - 1, &t, reason, sizeof reason) == -1);
    CHECK(p4_golden_mode_table_parse(blob, 3, &t, reason, sizeof reason) == -1);
    put32(blob, 9);
    CHECK(p4_golden_mode_table_parse(blob, n, &t, reason, sizeof reason) == -1);
    put32(blob, 8);
    {
        static uint8_t bad[4096];
        size_t m = build(bad, 1);
        CHECK(p4_golden_mode_table_parse(bad, m, &t, reason, sizeof reason) == -1);
        memcpy(bad, blob, n);
        memcpy(bad + 4 + 36 + 0x40 + 4 + 0, "X", 1);   /* damage a record name */
        CHECK(p4_golden_mode_table_parse(bad, n, &t, reason, sizeof reason) == -1);
    }
    return 0;
}

static int test_real(void)
{
    const char *path = getenv("P4PC_GOLDEN_MODETABLE");
    static uint8_t blob[8192];
    P4GoldenModeTable t;
    char reason[160];
    FILE *f;
    size_t n;
    if (!path || !*path) { fprintf(stderr, "no P4PC_GOLDEN_MODETABLE: real-file check skipped\n"); return 0; }
    f = fopen(path, "rb");
    CHECK(f != NULL);
    n = fread(blob, 1, sizeof blob, f);
    fclose(f);
    CHECK(n > 0 && n < sizeof blob);
    if (p4_golden_mode_table_parse(blob, n, &t, reason, sizeof reason)) { fprintf(stderr, "real table refused: %s\n", reason); return 1; }
    /* the owner's file has exactly the flags of the synthetic one */
    for (unsigned c = 0; c < 6; ++c) {
        CHECK(t.column[c].count == col_count[c]);
        for (unsigned j = 0; j < col_count[c]; ++j) CHECK(t.column[c].flag[j] == col_flag[c][j] - 0x1004u + 4100u && t.column[c].label[j] == col_label[c][j]);
        for (unsigned k = 0; k < 5; ++k) CHECK(t.preset[k][c] == (preset_flag[k][c] ? preset_flag[k][c] - 0x1004u + 4100u : 0));
    }
    return check_table(&t);
}

int main(void)
{
    if (test_factors() || test_table() || test_real()) return 1;
    puts("golden_difficulty_test: ok");
    return 0;
}
