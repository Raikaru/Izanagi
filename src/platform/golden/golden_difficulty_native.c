/* Golden's difficulty over the guest's play data (include/p4pc/golden_difficulty_native.h). */
#include "p4pc/golden_difficulty_native.h"
#include "p4pc/game_mode.h"
#include "p4pc/gmem.h"
#include <stdio.h>
#include <stdlib.h>

#define FLAG_ARRAY 0x0079B1CCu     /* the retail flag array: 176 words */
#define VALUE_ARRAY 0x0079B48Cu    /* the retail script values: 128 words */

int p4_golden_difficulty_active(void) { return p4_game_mode() == P4_GAME_MODE_GOLDEN; }
static volatile uint32_t *flag_word(unsigned flag) { return (volatile uint32_t *)P4_GPTR(uint32_t, FLAG_ARRAY + 4u * (flag >> 5)); }
/* Witness diagnostics (hidden runs): P4PC_GOLDEN_DIFFICULTY_FORCE_BITS=<hex> writes a custom set of flags (word 0), P4PC_GOLDEN_DIFFICULTY_FORCE=1..5 writes that preset's flags and word into the play data whenever the effects read them (the table of the owner's
 * modeTable.bin, checked by tests/golden_difficulty_test.c), so a fixed save can be fought at every difficulty; P4PC_GOLDEN_DIFFICULTY_TRACE=1 prints one line per
 * hit, reward and retry decision. Neither exists without its variable. */
static int env_number(const char *name)
{
    const char *value = getenv(name);
    return value && *value ? atoi(value) : 0;
}
static int tracing(void)
{
    static int enabled = -1;
    if (enabled < 0) enabled = env_number("P4PC_GOLDEN_DIFFICULTY_TRACE") != 0;
    return enabled;
}
static void force_preset(void)
{
    /* SAFETY, EASY, NORMAL, HARD, RISKY: the flag ids of the columns' options (bit i = flag 4100 + i) */
    static const uint32_t preset_bits[P4_GOLDEN_MODE_PRESETS] = {
        1u << 1 | 1u << 2 | 1u << 4 | 1u << 6 | 1u << 9, 1u << 1 | 1u << 2, 0, 1u << 0 | 1u << 3, 1u << 0 | 1u << 3 | 1u << 5 | 1u << 7 | 1u << 8};
    int preset;
    uint32_t want;
    const char *raw = getenv("P4PC_GOLDEN_DIFFICULTY_FORCE_BITS");
    preset = env_number("P4PC_GOLDEN_DIFFICULTY_FORCE");
    if (raw && *raw) {   /* a custom set: the hex bits (bit i = flag 4100 + i), word 0 = custom */
        want = (uint32_t)strtoul(raw, NULL, 16) & ((1u << P4_GOLDEN_MODE_FLAG_COUNT) - 1u);
        preset = 0;
    } else {
        if (preset < 1 || preset > P4_GOLDEN_MODE_PRESETS) return;
        want = preset_bits[preset - 1];
    }
    for (unsigned i = 0; i < P4_GOLDEN_MODE_FLAG_COUNT; ++i) {
        const unsigned flag = P4_GOLDEN_MODE_FLAG_FIRST + i;
        if (want & (1u << i)) *flag_word(flag) |= 1u << (flag & 31);
        else *flag_word(flag) &= ~(1u << (flag & 31));
    }
    *(volatile uint32_t *)P4_GPTR(uint32_t, VALUE_ARRAY + 4u * P4_GOLDEN_VALUE_DIFFICULTY) = (uint32_t)preset;
}
P4GoldenModeBits p4_golden_difficulty_bits(void)
{
    P4GoldenModeBits bits = 0;
    if (!p4_golden_difficulty_active()) return 0;
    force_preset();
    for (unsigned i = 0; i < P4_GOLDEN_MODE_FLAG_COUNT; ++i) {
        const unsigned flag = P4_GOLDEN_MODE_FLAG_FIRST + i;
        if (*flag_word(flag) & (1u << (flag & 31))) bits |= 1u << i;
    }
    return bits;
}
float p4_golden_difficulty_native_damage(int enemy_source)
{
    return p4_golden_difficulty_active() ? p4_golden_difficulty_damage_factor(p4_golden_difficulty_bits(), enemy_source) : 1.0f;
}
static uint32_t amount(uint32_t base, float factor)
{
    const int32_t scaled = p4_golden_difficulty_scale((int32_t)base, factor);
    return scaled < 0 ? 0u : scaled > 0xFFFF ? 0xFFFFu : (uint32_t)scaled;
}
unsigned int p4_golden_difficulty_native_exp(unsigned int base)
{
    uint32_t result = base;
    if (p4_golden_difficulty_active()) {
        const float factor = p4_golden_difficulty_exp(p4_golden_difficulty_bits());
        result = amount(base, factor);
        if (tracing()) fprintf(stderr, "GDIFF exp base=%u factor=%g paid=%u%c", (unsigned)base, (double)factor, (unsigned)result, 10);
    }
    return result;
}
unsigned int p4_golden_difficulty_native_money(unsigned int base)
{
    uint32_t result = base;
    if (p4_golden_difficulty_active()) {
        const float factor = p4_golden_difficulty_money(p4_golden_difficulty_bits());
        result = amount(base, factor);
        if (tracing()) fprintf(stderr, "GDIFF money base=%u factor=%g paid=%u%c", (unsigned)base, (double)factor, (unsigned)result, 10);
    }
    return result;
}
int p4_golden_difficulty_native_battle_retry(void)
{
    int retry;
    if (!p4_golden_difficulty_active()) return 0;
    retry = p4_golden_difficulty_battle_retry(p4_golden_difficulty_bits());
    if (tracing()) fprintf(stderr, "GDIFF battle-retry %d bits=%03x%c", retry, (unsigned)p4_golden_difficulty_bits(), 10);
    return retry;
}
void p4_golden_difficulty_trace_hit(int enemy_source, int base, float attack, float defense, float status, float passive, int work, int damage)
{
    if (!tracing()) return;
    fprintf(stderr, "GDIFF hit enemy-source=%d bits=%03x base=%d attack=%g defense=%g status=%g passive=%g work=%d damage=%d%c", enemy_source, (unsigned)p4_golden_difficulty_bits(),
        (int)base, (double)attack, (double)defense, (double)status, (double)passive, (int)work, (int)damage, 10);
}

static volatile uint32_t *word_cell(void) { return (volatile uint32_t *)P4_GPTR(uint32_t, VALUE_ARRAY + 4u * P4_GOLDEN_VALUE_DIFFICULTY); }
void p4_golden_difficulty_set_word(int word)
{
    if (p4_golden_difficulty_active() && word >= 0 && word <= P4_GOLDEN_DIFFICULTY_VERY_HARD) *word_cell() = (uint32_t)word;
}
int p4_golden_difficulty_word(void)
{
    uint32_t word;
    if (!p4_golden_difficulty_active()) return P4_GOLDEN_DIFFICULTY_NORMAL;
    word = *word_cell();
    if (word > P4_GOLDEN_DIFFICULTY_VERY_HARD) return P4_GOLDEN_DIFFICULTY_CUSTOM;
    if (word == P4_GOLDEN_DIFFICULTY_CUSTOM && p4_golden_difficulty_bits() == 0) {
        *word_cell() = P4_GOLDEN_DIFFICULTY_NORMAL;      /* every column at its middle option is Normal: an older save without the word */
        return P4_GOLDEN_DIFFICULTY_NORMAL;
    }
    return (int)word;
}
void p4_golden_difficulty_choose_normal(void)
{
    if (!p4_golden_difficulty_active()) return;
    for (unsigned i = 0; i < P4_GOLDEN_MODE_FLAG_COUNT; ++i) {
        const unsigned flag = P4_GOLDEN_MODE_FLAG_FIRST + i;
        *flag_word(flag) &= ~(1u << (flag & 31));
    }
    *word_cell() = P4_GOLDEN_DIFFICULTY_NORMAL;
}

static uint32_t io_get(void *user, int32_t id)
{
    (void)user;
    return id >= 0 && id < 0x1600 ? (*flag_word((unsigned)id) >> (id & 31)) & 1u : 0;
}
static void io_set(void *user, int32_t id, int enabled)
{
    (void)user;
    if (id < 0 || id >= 0x1600) return;
    if (enabled) *flag_word((unsigned)id) |= 1u << (id & 31);
    else *flag_word((unsigned)id) &= ~(1u << (id & 31));
}
static const P4GoldenModeFlags flag_io = {io_get, io_set, NULL};
const P4GoldenModeFlags *p4_golden_difficulty_flag_io(void) { return &flag_io; }
int p4_golden_difficulty_change_allowed(void)
{
    if (!p4_golden_difficulty_active()) return 0;
    if (env_number("P4PC_GOLDEN_DIFFICULTY_UNLOCK")) return 1;
    return (*flag_word(2048) & 3u) != 0;   /* flags 2048 and 2049 are bits 0 and 1 of word 64 */
}
int p4_golden_difficulty_apply_preset(const P4GoldenModeTable *table, unsigned preset)
{
    int word;
    if (!p4_golden_difficulty_active()) return -1;
    word = p4_golden_mode_apply_preset(table, &flag_io, preset);
    if (word > 0) *word_cell() = (uint32_t)word;
    return word;
}
