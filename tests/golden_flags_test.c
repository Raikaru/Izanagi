/* Golden mode's flag bank / script-value table beyond the PS2 arrays (src/platform/golden/golden_flags.c); synthetic memory only. */
#include "p4pc/golden_flags.h"
#include "p4pc/game_mode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

static P4GameMode mode = P4_GAME_MODE_GOLDEN;
P4GameMode p4_game_mode(void) { return mode; }

/* The retail memory model: 176 flag words, then the 0x80 script-value words, then the state that follows the table (a canary here). */
enum { FLAG_WORDS = 0xB0, VALUE_WORDS = 0x80, CANARY_WORDS = 0x80, BLOCK_WORDS = FLAG_WORDS + VALUE_WORDS + CANARY_WORDS };
#define CANARY 0xA5A5A5A5u
static uint32_t block[BLOCK_WORDS];
static uint32_t *const flags = block, *const values = block + FLAG_WORDS, *const canary = block + FLAG_WORDS + VALUE_WORDS;
static void reset(void)
{
    memset(block, 0, sizeof block);
    for (unsigned i = 0; i < CANARY_WORDS; ++i) canary[i] = CANARY;
    p4_golden_flags_clear_extension();
}
static int canary_intact(void)
{
    for (unsigned i = 0; i < CANARY_WORDS; ++i) if (canary[i] != CANARY) return 0;
    return 1;
}
static int values_zero(void)
{
    for (unsigned i = 0; i < VALUE_WORDS; ++i) if (values[i]) return 0;
    return 1;
}

static int test_aliasing_gone(void)
{
    reset();
    /* the retail accessor writes flag 5696 into the word 178 = script value 2 (bit 0): the aliasing this module removes */
    flags[5696 >> 5] |= 1u << (5696 & 31);
    CHECK(values[2] == 1);
    reset();
    p4_golden_flag_set(flags, 5696, 1);
    CHECK(values_zero() && canary_intact());                                  /* no alias: the retail table is untouched */
    CHECK(p4_golden_flag_get(flags, 5696) == 1 && p4_golden_flag_get(flags, 5697) == 0 && p4_golden_flag_get(flags, 5695) == 0);
    p4_golden_flag_set(flags, 6399, 1);
    CHECK(p4_golden_flag_get(flags, 6399) == 1 && values[23] == 0 && values_zero());
    p4_golden_flag_set(flags, 6562, 1);
    CHECK(p4_golden_flag_get(flags, 6562) == 1 && p4_golden_flag_get(flags, 6563) == 0);
    p4_golden_flag_set(flags, 5696, 0);
    CHECK(p4_golden_flag_get(flags, 5696) == 0 && p4_golden_flag_get(flags, 6399) == 1);   /* a clear touches only its bit */
    p4_golden_flag_set(flags, P4_FLAGS_GOLDEN - 1, 1);                         /* the last flag of Golden's bank */
    CHECK(p4_golden_flag_get(flags, 0x19FF) == 1);
    /* the retail range keeps using the caller's array, bit for bit */
    reset();
    p4_golden_flag_set(flags, 0x1576, 1); p4_golden_flag_set(flags, 0, 1); p4_golden_flag_set(flags, P4_FLAGS_RETAIL - 1, 1); p4_golden_flag_set(flags, 3393, 1);
    CHECK(flags[0x1576 >> 5] == 1u << (0x1576 & 31) && flags[0] == 1 && flags[FLAG_WORDS - 1] == 0x80000000u && flags[3393 >> 5] == 2);
    CHECK(p4_golden_flag_get(flags, 0x1576) == 1 && p4_golden_flag_get(flags, 3392) == 0 && p4_golden_flag_get(flags, 3393) == 1);
    CHECK(values_zero() && canary_intact());
    p4_golden_flag_set(flags, 3393, 0);
    CHECK(flags[3393 >> 5] == 0);
    return 0;
}
static int test_values_no_clobber(void)
{
    reset();
    for (int i = 0; i < P4_VALUES_GOLDEN; ++i) p4_golden_value_set(values, i, 0x1000u + (uint32_t)i);
    CHECK(canary_intact());                                                     /* table[128..255] no longer reach the state after the table */
    for (int i = 0; i < P4_VALUES_RETAIL; ++i) CHECK(values[i] == 0x1000u + (uint32_t)i);   /* retail range: the caller's table */
    for (int i = 0; i < P4_VALUES_GOLDEN; ++i) CHECK(p4_golden_value_get(values, i) == 0x1000u + (uint32_t)i);
    CHECK(p4_golden_value_get(values, 255) == 0x10FFu && p4_golden_value_get(values, 174) == 0x1000u + 174);
    /* the retail path would have written them behind the table */
    reset();
    for (int i = 0; i < P4_VALUES_GOLDEN; ++i) values[i] = 0x2000u + (uint32_t)i;   /* raw writes, like the retail setter beyond its assert */
    CHECK(!canary_intact());
    return 0;
}
static int test_out_of_range(void)
{
    reset();
    CHECK(p4_golden_flag_get(flags, -1) == 0 && p4_golden_flag_get(flags, P4_FLAGS_GOLDEN) == 0 && p4_golden_flag_get(flags, 100000) == 0);
    p4_golden_flag_set(flags, -5, 1); p4_golden_flag_set(flags, P4_FLAGS_GOLDEN, 1); p4_golden_flag_set(flags, 0x7FFFFFFF, 1);
    CHECK(p4_golden_flag_get(flags, P4_FLAGS_GOLDEN) == 0 && canary_intact() && values_zero());
    for (unsigned i = 0; i < FLAG_WORDS; ++i) CHECK(!flags[i]);
    CHECK(p4_golden_value_get(values, -1) == 0 && p4_golden_value_get(values, P4_VALUES_GOLDEN) == 0);
    p4_golden_value_set(values, -1, 7); p4_golden_value_set(values, P4_VALUES_GOLDEN, 7); p4_golden_value_set(values, 0x7FFFFFFF, 7);
    CHECK(values_zero() && canary_intact());
    return 0;
}
static int test_clears(void)
{
    reset();
    p4_golden_flag_set(flags, 6000, 1); p4_golden_value_set(values, 200, 9);
    p4_golden_flags_clear_flag_extension();
    CHECK(p4_golden_flag_get(flags, 6000) == 0 && p4_golden_value_get(values, 200) == 9);   /* the retail clears are separate: flags only */
    p4_golden_flag_set(flags, 6000, 1);
    p4_golden_flags_clear_value_extension();
    CHECK(p4_golden_flag_get(flags, 6000) == 1 && p4_golden_value_get(values, 200) == 0);
    p4_golden_flags_clear_extension();
    CHECK(p4_golden_flag_get(flags, 6000) == 0);
    return 0;
}
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static int test_save_round_trip(void)
{
    uint8_t payload[P4_FLAGS_SAVE_BYTES + 16];
    reset();
    p4_golden_flag_set(flags, 5656, 1); p4_golden_flag_set(flags, 6562, 1); p4_golden_flag_set(flags, 0x19FF, 1);
    p4_golden_value_set(values, 128, 0xDEADBEEFu); p4_golden_value_set(values, 186, 12345); p4_golden_value_set(values, 255, 1);
    memset(payload, 0xEE, sizeof payload);
    CHECK(p4_golden_flags_save_payload(payload) == P4_FLAGS_SAVE_BYTES && P4_FLAGS_SAVE_BYTES == 12 + 4 * (32 + 128));
    CHECK(rd32(payload) == 0x31584647u && !memcmp(payload, "GFX1", 4) && rd32(payload + 4) == 32 && rd32(payload + 8) == 128);
    CHECK(payload[P4_FLAGS_SAVE_BYTES] == 0xEE);                                /* nothing written past the payload */
    p4_golden_flags_clear_extension();
    CHECK(p4_golden_flag_get(flags, 6562) == 0 && p4_golden_value_get(values, 186) == 0);
    CHECK(p4_golden_flags_restore_payload(payload, P4_FLAGS_SAVE_BYTES) == 1);
    CHECK(p4_golden_flag_get(flags, 5656) == 1 && p4_golden_flag_get(flags, 6562) == 1 && p4_golden_flag_get(flags, 0x19FF) == 1 && p4_golden_flag_get(flags, 5657) == 0);
    CHECK(p4_golden_value_get(values, 128) == 0xDEADBEEFu && p4_golden_value_get(values, 186) == 12345 && p4_golden_value_get(values, 255) == 1 && p4_golden_value_get(values, 129) == 0);
    CHECK(canary_intact() && values_zero());
    /* an older, smaller layout (16 flag words, 64 value words) fills the prefix it has; everything else is zero */
    {
        uint8_t old[12 + 4 * (16 + 64)];
        memset(old, 0, sizeof old);
        wr32(old, 0x31584647u); wr32(old + 4, 16); wr32(old + 8, 64);
        wr32(old + 12 + 4 * 0, 0x4); wr32(old + 12 + 4 * 15, 0x80000000u);        /* flag words 0 and 15 of the extension: ids 5634 and 6143 */
        wr32(old + 12 + 4 * 16, 77); wr32(old + 12 + 4 * (16 + 63), 88);           /* values 128 and 191 */
        p4_golden_flag_set(flags, 6500, 1); p4_golden_value_set(values, 250, 5);   /* stale state: the restore replaces it */
        CHECK(p4_golden_flags_restore_payload(old, sizeof old) == 1);
        CHECK(p4_golden_flag_get(flags, 5634) == 1 && p4_golden_flag_get(flags, 6143) == 1 && p4_golden_flag_get(flags, 6500) == 0);
        CHECK(p4_golden_value_get(values, 128) == 77 && p4_golden_value_get(values, 191) == 88 && p4_golden_value_get(values, 250) == 0);
    }
    /* a larger (future) layout: the prefix this build knows is taken */
    {
        static uint8_t big[12 + 4 * (64 + 256)];
        memset(big, 0, sizeof big);
        wr32(big, 0x31584647u); wr32(big + 4, 64); wr32(big + 8, 256);
        wr32(big + 12 + 4 * 31, 0x1); wr32(big + 12 + 4 * 32, 0xFFFFFFFFu);       /* word 31 bit 0 = id 6624; word 32 is beyond this build's flags */
        wr32(big + 12 + 4 * 64, 5); wr32(big + 12 + 4 * (64 + 255), 6);           /* values 128 and 383 */
        CHECK(p4_golden_flags_restore_payload(big, sizeof big) == 1);
        CHECK(p4_golden_flag_get(flags, 6624) == 1 && p4_golden_value_get(values, 128) == 5 && p4_golden_value_get(values, 255) == 0);
    }
    /* anything that is not a section of this layout is ignored and leaves the extension as the caller cleared it */
    p4_golden_flags_clear_extension();
    p4_golden_flag_set(flags, 6000, 1);
    CHECK(p4_golden_flags_save_payload(payload) == P4_FLAGS_SAVE_BYTES);
    p4_golden_flags_clear_extension();
    uint8_t bad[P4_FLAGS_SAVE_BYTES];
    memcpy(bad, payload, sizeof bad); bad[0] = 'X';
    CHECK(p4_golden_flags_restore_payload(bad, sizeof bad) == 0 && p4_golden_flag_get(flags, 6000) == 0);               /* unknown magic */
    CHECK(p4_golden_flags_restore_payload(payload, P4_FLAGS_SAVE_BYTES - 4) == 0 && p4_golden_flag_get(flags, 6000) == 0);   /* length does not match the counts */
    CHECK(p4_golden_flags_restore_payload(payload, 8) == 0 && p4_golden_flags_restore_payload(NULL, 100) == 0);
    memcpy(bad, payload, sizeof bad); wr32(bad + 4, 0x7FFFFFFFu);
    CHECK(p4_golden_flags_restore_payload(bad, sizeof bad) == 0);                                                      /* absurd word counts */
    CHECK(p4_golden_flags_restore_payload(payload, P4_FLAGS_SAVE_BYTES) == 1 && p4_golden_flag_get(flags, 6000) == 1);
    return 0;
}
static int test_mode(void)
{
    mode = P4_GAME_MODE_PS2;
    CHECK(!p4_golden_flags_active());
    mode = P4_GAME_MODE_GOLDEN;
    CHECK(p4_golden_flags_active());
    return 0;
}
int main(void)
{
    if (test_aliasing_gone() || test_values_no_clobber() || test_out_of_range() || test_clears() || test_save_round_trip() || test_mode()) return 1;
    puts("golden_flags: ok");
    return 0;
}
