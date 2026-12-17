/* Golden's difficulty over the guest's play data (src/platform/golden/golden_difficulty_native.c): the ten flags in the retail flag array, the word in script value 127,
 * the neutral answers in PS2 mode, the amount rounding and clamp, the new-game default. Guest memory at the retail addresses. */
#include "guest_test.h"
#include "p4pc/game_mode.h"
#include "p4pc/golden_difficulty_native.h"
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { fprintf(stderr, "golden_difficulty_native: FAIL line %d: %s\n", __LINE__, #x); failures++; } } while (0)
static int failures;
static P4GameMode game_mode = P4_GAME_MODE_GOLDEN;
P4GameMode p4_game_mode(void) { return game_mode; }

#define FLAGS 0x0079B1CCu
#define VALUES 0x0079B48Cu
static uint32_t *flags(void) { return (uint32_t *)P4_G2H(FLAGS); }
static uint32_t *values(void) { return (uint32_t *)P4_G2H(VALUES); }
static void flag(unsigned id, int on) { if (on) flags()[id >> 5] |= 1u << (id & 31); else flags()[id >> 5] &= ~(1u << (id & 31)); }
static void clear(void) { memset(P4_G2H(0x0079B000u), 0, 0x1000u); }

int main(void)
{
    if (p4t_guest_map(0x0079B000u, 0x1000u)) return 77;
    /* the guest layout the module relies on: flag 4100 is bit 4 of word 128, script value 127 sits right below the money word 0x0079B68C */
    CHECK(FLAGS + 4u * 128u == 0x0079B3CCu && VALUES + 4u * 127u == 0x0079B688u);
    game_mode = P4_GAME_MODE_PS2;
    clear();
    flag(4100, 1); flag(4104, 1); flag(4106, 1); flag(4109, 1);
    CHECK(!p4_golden_difficulty_active() && p4_golden_difficulty_bits() == 0);
    CHECK(p4_golden_difficulty_native_damage(1) == 1.0f && p4_golden_difficulty_native_damage(0) == 1.0f);
    CHECK(p4_golden_difficulty_native_exp(100) == 100u && p4_golden_difficulty_native_money(100) == 100u && !p4_golden_difficulty_native_battle_retry());
    values()[127] = 0;
    p4_golden_difficulty_choose_normal(); p4_golden_difficulty_set_word(4);
    CHECK(values()[127] == 0 && (flags()[128] & 0x3ff0u) != 0 && p4_golden_difficulty_word() == P4_GOLDEN_DIFFICULTY_NORMAL);

    game_mode = P4_GAME_MODE_GOLDEN;
    clear();
    CHECK(p4_golden_difficulty_active() && p4_golden_difficulty_bits() == 0);
    CHECK(p4_golden_difficulty_native_damage(1) == 1.0f && p4_golden_difficulty_native_exp(100) == 100u && p4_golden_difficulty_native_money(7) == 7u);
    /* a save without the word (0 with every flag clear) is Normal, and the play data keeps the derived word */
    CHECK(values()[127] == 0 && p4_golden_difficulty_word() == P4_GOLDEN_DIFFICULTY_NORMAL && values()[127] == 3);
    /* each flag, alone, as the exe reads it */
    flag(4100, 1);
    CHECK(p4_golden_difficulty_bits() == 1u && p4_golden_difficulty_native_damage(1) == 1.6f && p4_golden_difficulty_native_damage(0) == 1.0f);
    flag(4100, 0); flag(4101, 1);
    CHECK(p4_golden_difficulty_native_damage(1) == 0.5f && p4_golden_difficulty_native_damage(0) == 1.0f);
    flag(4101, 0); flag(4102, 1);
    CHECK(p4_golden_difficulty_native_damage(0) == 2.0f && p4_golden_difficulty_native_damage(1) == 1.0f);
    flag(4102, 0); flag(4103, 1);
    CHECK(p4_golden_difficulty_native_damage(0) == 0.8f);
    flag(4103, 0); flag(4104, 1);
    CHECK(p4_golden_difficulty_native_exp(100) == 300u && p4_golden_difficulty_native_exp(65535) == 0xFFFFu && p4_golden_difficulty_native_money(100) == 100u);
    flag(4104, 0); flag(4105, 1);
    CHECK(p4_golden_difficulty_native_exp(100) == 40u && p4_golden_difficulty_native_exp(3) == 1u && p4_golden_difficulty_native_exp(2) == 0u);
    flag(4105, 0); flag(4106, 1);
    CHECK(p4_golden_difficulty_native_money(100) == 500u && p4_golden_difficulty_native_money(20000) == 0xFFFFu);
    flag(4106, 0); flag(4107, 1);
    CHECK(p4_golden_difficulty_native_money(100) == 40u);
    flag(4107, 0);
    CHECK(!p4_golden_difficulty_native_battle_retry());
    flag(4108, 1);
    CHECK(!p4_golden_difficulty_native_battle_retry() && !p4_golden_difficulty_dungeon_retry(p4_golden_difficulty_bits()));   /* 4108 set: no Continue */
    flag(4108, 0); flag(4109, 1);
    CHECK(p4_golden_difficulty_native_battle_retry());
    /* flags next to the ten do not count */
    flag(4109, 0); flag(4099, 1); flag(4110, 1); flag(4111, 1);
    CHECK(p4_golden_difficulty_bits() == 0 && !p4_golden_difficulty_native_battle_retry());
    /* the word */
    values()[127] = 5;
    CHECK(p4_golden_difficulty_word() == 5);
    values()[127] = 9;
    CHECK(p4_golden_difficulty_word() == P4_GOLDEN_DIFFICULTY_CUSTOM);
    values()[127] = 0; flag(4100, 1);
    CHECK(p4_golden_difficulty_word() == P4_GOLDEN_DIFFICULTY_CUSTOM && values()[127] == 0);   /* flags without a word: custom until the page says otherwise */
    p4_golden_difficulty_set_word(4);
    CHECK(values()[127] == 4 && p4_golden_difficulty_word() == 4);
    p4_golden_difficulty_set_word(6); p4_golden_difficulty_set_word(-1);
    CHECK(values()[127] == 4);
    /* the default clears exactly the ten flags and sets Normal */
    for (unsigned id = 4096; id < 4128; ++id) flag(id, 1);
    p4_golden_difficulty_choose_normal();
    CHECK((flags()[128] & 0x3ff0u) == 0 && (flags()[128] & ~0x3ff0u) == (0xFFFFFFFFu & ~0x3ff0u) && values()[127] == 3 && p4_golden_difficulty_bits() == 0);
    CHECK(values()[126] == 0 && values()[0] == 0);
    /* the witness force: each preset writes exactly its flags (the owner's table, tests/golden_difficulty_test.c) and its word, and the effects follow */
    {
        static const unsigned preset_flags[5][6] = {{4101, 4102, 4104, 4106, 0, 4109}, {4101, 4102, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0}, {4100, 4103, 0, 0, 0, 0}, {4100, 4103, 4105, 4107, 4108, 0}};
        static const float taken[5] = {0.5f, 0.5f, 1.0f, 1.6f, 1.6f}, given[5] = {2.0f, 2.0f, 1.0f, 0.8f, 0.8f}, exp[5] = {3.0f, 1.0f, 1.0f, 1.0f, 0.4f}, money[5] = {5.0f, 1.0f, 1.0f, 1.0f, 0.4f};
        for (int preset = 1; preset <= 5; ++preset) {
            char value[8];
            uint32_t want = 0;
            snprintf(value, sizeof value, "%d", preset);
            clear();
            for (unsigned id = 4096; id < 4128; ++id) flag(id, 1);   /* every flag set first: the force clears what the preset does not set */
#ifdef _WIN32
            _putenv_s("P4PC_GOLDEN_DIFFICULTY_FORCE", value);
#else
            setenv("P4PC_GOLDEN_DIFFICULTY_FORCE", value, 1);
#endif
            for (unsigned c = 0; c < 6; ++c) if (preset_flags[preset - 1][c]) want |= 1u << (preset_flags[preset - 1][c] - 4100);
            CHECK(p4_golden_difficulty_bits() == want && values()[127] == (uint32_t)preset && p4_golden_difficulty_word() == preset);
            CHECK(p4_golden_difficulty_native_damage(1) == taken[preset - 1] && p4_golden_difficulty_native_damage(0) == given[preset - 1]);
            CHECK(p4_golden_difficulty_native_exp(100) == (uint32_t)(100.0f * exp[preset - 1]) && p4_golden_difficulty_native_money(100) == (uint32_t)(100.0f * money[preset - 1]));
            CHECK(p4_golden_difficulty_native_battle_retry() == (preset == 1) && p4_golden_difficulty_dungeon_retry(p4_golden_difficulty_bits()) == (preset != 5));
            CHECK((flags()[128] & ~0x3ff0u) == (0xFFFFFFFFu & ~0x3ff0u));   /* the neighbours of the ten are untouched */
        }
#ifdef _WIN32
        _putenv_s("P4PC_GOLDEN_DIFFICULTY_FORCE", "");
#else
        unsetenv("P4PC_GOLDEN_DIFFICULTY_FORCE");
#endif
    }
    if (failures) return 1;
    puts("golden_difficulty_native: ok");
    return 0;
}
