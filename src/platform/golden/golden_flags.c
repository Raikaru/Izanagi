/* Golden mode's flag bank and script-value table beyond the PS2 arrays (include/p4pc/golden_flags.h). */
#include "p4pc/golden_flags.h"
#include "p4pc/game_mode.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint32_t ext_flags[P4_FLAGS_EXT_WORDS];
static uint32_t ext_values[P4_VALUES_EXT_WORDS];
static int flag_warned, value_warned;

int p4_golden_flags_active(void) { return p4_game_mode() == P4_GAME_MODE_GOLDEN; }

/* P4PC_GOLDEN_FLAG_TRACE=1: the first accesses beyond the retail range (owner diagnostics for witness runs). */
static void trace(const char *what, int32_t id, uint32_t value)
{
    static int enabled = -1;
    static unsigned lines;
    if (enabled < 0) { const char *e = getenv("P4PC_GOLDEN_FLAG_TRACE"); enabled = e && *e && *e != '0'; }
    if (enabled && lines < 80) { ++lines; fprintf(stderr, "Golden flags: %s %d -> %u (extension)%c", what, (int)id, (unsigned)value, 10); }
}
static void warn_flag(int32_t id)
{
    if (flag_warned++) return;
    fprintf(stderr, "Golden flags: flag id %d is outside Golden's 0..0x%X bank (reads 0, the write is dropped; reported once)%c", (int)id, P4_FLAGS_GOLDEN - 1, 10);
}
static void warn_value(int32_t index)
{
    if (value_warned++) return;
    fprintf(stderr, "Golden flags: script value index %d is outside Golden's 0..0x%X table (reads 0, the write is dropped; reported once)%c", (int)index, P4_VALUES_GOLDEN - 1, 10);
}

uint32_t p4_golden_flag_get(const uint32_t *retail, int32_t id)
{
    if (id >= 0 && id < P4_FLAGS_RETAIL) return (retail[id >> 5] & (1u << (id & 31))) != 0;
    if (id >= P4_FLAGS_RETAIL && id < P4_FLAGS_GOLDEN) {
        uint32_t bit = (ext_flags[(id - P4_FLAGS_RETAIL) >> 5] & (1u << (id & 31))) != 0;
        trace("flag get", id, bit);
        return bit;
    }
    warn_flag(id);
    return 0;
}
void p4_golden_flag_set(uint32_t *retail, int32_t id, int enabled)
{
    if (id >= 0 && id < P4_FLAGS_RETAIL) {
        if (enabled) retail[id >> 5] |= 1u << (id & 31); else retail[id >> 5] &= ~(1u << (id & 31));
        return;
    }
    if (id >= P4_FLAGS_RETAIL && id < P4_FLAGS_GOLDEN) {
        uint32_t *word = &ext_flags[(id - P4_FLAGS_RETAIL) >> 5];
        if (enabled) *word |= 1u << (id & 31); else *word &= ~(1u << (id & 31));
        trace("flag set", id, enabled != 0);
        return;
    }
    warn_flag(id);
}
uint32_t p4_golden_value_get(const uint32_t *retail, int32_t index)
{
    if (index >= 0 && index < P4_VALUES_RETAIL) return retail[index];
    if (index >= P4_VALUES_RETAIL && index < P4_VALUES_GOLDEN) {
        uint32_t value = ext_values[index - P4_VALUES_RETAIL];
        trace("value get", index, value);
        return value;
    }
    warn_value(index);
    return 0;
}
void p4_golden_value_set(uint32_t *retail, int32_t index, uint32_t value)
{
    if (index >= 0 && index < P4_VALUES_RETAIL) { retail[index] = value; return; }
    if (index >= P4_VALUES_RETAIL && index < P4_VALUES_GOLDEN) {
        ext_values[index - P4_VALUES_RETAIL] = value;
        trace("value set", index, value);
        return;
    }
    warn_value(index);
}

void p4_golden_flags_clear_flag_extension(void) { memset(ext_flags, 0, sizeof ext_flags); }
void p4_golden_flags_clear_value_extension(void) { memset(ext_values, 0, sizeof ext_values); }
void p4_golden_flags_clear_extension(void)
{
    p4_golden_flags_clear_flag_extension();
    p4_golden_flags_clear_value_extension();
}

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static uint32_t get32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }

size_t p4_golden_flags_save_payload(uint8_t *payload)
{
    put32(payload, P4_FLAGS_SAVE_MAGIC);
    put32(payload + 4, P4_FLAGS_EXT_WORDS);
    put32(payload + 8, P4_VALUES_EXT_WORDS);
    for (unsigned i = 0; i < P4_FLAGS_EXT_WORDS; ++i) put32(payload + P4_FLAGS_SAVE_HEADER + 4 * i, ext_flags[i]);
    for (unsigned i = 0; i < P4_VALUES_EXT_WORDS; ++i) put32(payload + P4_FLAGS_SAVE_HEADER + 4 * (P4_FLAGS_EXT_WORDS + i), ext_values[i]);
    return P4_FLAGS_SAVE_BYTES;
}

int p4_golden_flags_restore_payload(const uint8_t *payload, uint32_t length)
{
    if (!payload || length < P4_FLAGS_SAVE_HEADER || get32(payload) != P4_FLAGS_SAVE_MAGIC) return 0;
    uint32_t flag_words = get32(payload + 4), value_words = get32(payload + 8);
    if (flag_words > 0x10000u || value_words > 0x10000u || length != P4_FLAGS_SAVE_HEADER + 4u * (flag_words + value_words)) return 0;
    p4_golden_flags_clear_extension();
    for (uint32_t i = 0; i < flag_words && i < P4_FLAGS_EXT_WORDS; ++i) ext_flags[i] = get32(payload + P4_FLAGS_SAVE_HEADER + 4 * i);
    for (uint32_t i = 0; i < value_words && i < P4_VALUES_EXT_WORDS; ++i) ext_values[i] = get32(payload + P4_FLAGS_SAVE_HEADER + 4 * (flag_words + i));
    return 1;
}
