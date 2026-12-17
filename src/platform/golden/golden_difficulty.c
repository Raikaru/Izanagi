/* Golden's difficulty: the pure part (include/p4pc/golden_difficulty.h). */
#include "p4pc/golden_difficulty.h"
#include <stdio.h>
#include <string.h>

#define BIT(flag) (1u << ((flag) - P4_GOLDEN_MODE_FLAG_FIRST))

/* The constants are the exe's own floats (P4G.exe 0x99A898 1.6, 0x99A6E8 0.5, 0x99A764 0.8, 0x99A974 2.0, 0x99A6C0 0.4, 0x99AA60 3.0, 0x99AB58 5.0, 0x99A7BC 1.0). */
float p4_golden_difficulty_damage_taken(P4GoldenModeBits bits)
{
    if (bits & BIT(P4_GOLDEN_FLAG_TAKEN_UP)) return 1.6f;
    if (bits & BIT(P4_GOLDEN_FLAG_TAKEN_DOWN)) return 0.5f;
    return 1.0f;
}
float p4_golden_difficulty_damage_given(P4GoldenModeBits bits)
{
    if (bits & BIT(P4_GOLDEN_FLAG_GIVEN_DOWN)) return 0.8f;
    if (bits & BIT(P4_GOLDEN_FLAG_GIVEN_UP)) return 2.0f;
    return 1.0f;
}
float p4_golden_difficulty_exp(P4GoldenModeBits bits)
{
    if (bits & BIT(P4_GOLDEN_FLAG_EXP_DOWN)) return 0.4f;
    if (bits & BIT(P4_GOLDEN_FLAG_EXP_UP)) return 3.0f;
    return 1.0f;
}
float p4_golden_difficulty_money(P4GoldenModeBits bits)
{
    if (bits & BIT(P4_GOLDEN_FLAG_MONEY_DOWN)) return 0.4f;
    if (bits & BIT(P4_GOLDEN_FLAG_MONEY_UP)) return 5.0f;
    return 1.0f;
}
int p4_golden_difficulty_battle_retry(P4GoldenModeBits bits) { return (bits & BIT(P4_GOLDEN_FLAG_BATTLE_RETRY)) != 0; }
int p4_golden_difficulty_dungeon_retry(P4GoldenModeBits bits) { return (bits & BIT(P4_GOLDEN_FLAG_DUNGEON_RETRY_OFF)) == 0; }
float p4_golden_difficulty_damage_factor(P4GoldenModeBits bits, int enemy_source)
{
    return enemy_source ? p4_golden_difficulty_damage_taken(bits) : p4_golden_difficulty_damage_given(bits);
}
int32_t p4_golden_difficulty_scale(int32_t base, float factor)
{
    volatile float scaled = (float)base * factor;   /* one single-precision multiply, as the exe's mulss */
    return (int32_t)scaled;
}

/* ---- modeTable.bin ----------------------------------------------------------------------------------------------------------------------------------------------------------- */
static uint32_t u32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static uint32_t u16(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8; }
static int fail(char *reason, size_t capacity, const char *text)
{
    if (reason && capacity) snprintf(reason, capacity, "%s", text);
    return -1;
}
static int same(const uint8_t *name, const char *want)
{
    size_t n = strlen(want);
    return !memcmp(name, want, n) && !name[n];
}
static int copy_string(char *out, const uint8_t *payload, size_t size)
{
    size_t n = 0;
    if (size < P4_GOLDEN_MODE_NAME - 1) return -1;
    while (n < P4_GOLDEN_MODE_NAME - 1 && payload[n]) {
        if (payload[n] < 0x20 || payload[n] > 0x7e) return -1;
        out[n] = (char)payload[n];
        ++n;
    }
    out[n] = 0;
    return 0;
}
int p4_golden_mode_table_parse(const uint8_t *blob, size_t size, P4GoldenModeTable *out, char *reason, size_t capacity)
{
    static const char *const names[8] = {
        "modeInitTitleName.dat", "modeCustomTitleName.dat", "modeListTable.dat", "modePresetTable_SAFETY.dat", "modePresetTable_EASY.dat",
        "modePresetTable_NORMAL.dat", "modePresetTable_HARD.dat", "modePresetTable_RISKY.dat"
    };
    const uint8_t *payload[8] = {0};
    size_t payload_size[8] = {0};
    P4GoldenModeTable table;
    size_t pos = 4;
    uint32_t count;
    if (!blob || !out || size < 8) return fail(reason, capacity, "modeTable.bin is too small");
    count = u32(blob);
    if (count != 8) return fail(reason, capacity, "modeTable.bin does not hold eight records");
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t length;
        if (size - pos < 36) return fail(reason, capacity, "modeTable.bin record header is truncated");
        length = u32(blob + pos + 32);
        if (length > size - pos - 36) return fail(reason, capacity, "modeTable.bin record is truncated");
        for (unsigned k = 0; k < 8; ++k) {
            if (!same(blob + pos, names[k])) continue;
            if (payload[k]) return fail(reason, capacity, "modeTable.bin names a record twice");
            payload[k] = blob + pos + 36; payload_size[k] = length;
        }
        pos += 36 + (size_t)length;
    }
    for (unsigned k = 0; k < 8; ++k)
        if (!payload[k]) return fail(reason, capacity, "modeTable.bin lacks a record");
    memset(&table, 0, sizeof table);
    if (payload_size[0] < 16 || payload_size[1] < 16 || copy_string(table.init_title, payload[0] + 16, payload_size[0] - 16) || copy_string(table.custom_title, payload[1] + 16, payload_size[1] - 16))
        return fail(reason, capacity, "modeTable.bin title record is not text");
    {
        const uint8_t *list = payload[2];
        size_t length = payload_size[2], at = 16;
        if (length < 16 + 60 * P4_GOLDEN_MODE_COLUMNS || u32(list + 4) != P4_GOLDEN_MODE_COLUMNS || u32(list) != 60 * P4_GOLDEN_MODE_COLUMNS)
            return fail(reason, capacity, "modeListTable.dat header");
        table.columns = u32(list + 4);
        for (unsigned c = 0; c < table.columns; ++c) {
            P4GoldenModeColumn *column = &table.column[c];
            unsigned n;
            if (length - at < 32 + 4) return fail(reason, capacity, "modeListTable.dat column is truncated");
            if (copy_string(column->name, list + at, 32)) return fail(reason, capacity, "modeListTable.dat column name");
            n = u16(list + at + 32);
            if (u16(list + at + 34) != c || n < 2 || n > P4_GOLDEN_MODE_OPTIONS || length - at < 36 + (size_t)8 * n)
                return fail(reason, capacity, "modeListTable.dat column layout");
            column->count = n;
            for (unsigned j = 0; j < n; ++j) {
                column->label[j] = u32(list + at + 36 + 8 * j);
                column->flag[j] = u32(list + at + 40 + 8 * j);
                if (column->flag[j] && (column->flag[j] < P4_GOLDEN_MODE_FLAG_FIRST || column->flag[j] >= P4_GOLDEN_MODE_FLAG_FIRST + P4_GOLDEN_MODE_FLAG_COUNT))
                    return fail(reason, capacity, "modeListTable.dat option flag outside 4100..4109");
            }
            at += 60;
        }
    }
    for (unsigned k = 0; k < P4_GOLDEN_MODE_PRESETS; ++k) {
        const uint8_t *body = payload[3 + k];
        if (payload_size[3 + k] < 16 + 4 * P4_GOLDEN_MODE_COLUMNS || u32(body + 4) != P4_GOLDEN_MODE_COLUMNS)
            return fail(reason, capacity, "modePresetTable layout");
        for (unsigned c = 0; c < P4_GOLDEN_MODE_COLUMNS; ++c) {
            uint32_t flag = u32(body + 16 + 4 * c);
            int known = flag == 0;
            for (unsigned j = 0; j < table.column[c].count; ++j) known |= table.column[c].flag[j] == flag;
            if (!known) return fail(reason, capacity, "modePresetTable flag is not an option of its column");
            table.preset[k][c] = flag;
        }
    }
    *out = table;
    if (reason && capacity) reason[0] = 0;
    return 0;
}

static void set(const P4GoldenModeFlags *flags, uint32_t id, int enabled) { if (id) flags->set(flags->user, (int32_t)id, enabled); }
void p4_golden_mode_apply_option(const P4GoldenModeTable *table, const P4GoldenModeFlags *flags, unsigned column, unsigned option)
{
    const P4GoldenModeColumn *c;
    if (!table || !flags || column >= table->columns) return;
    c = &table->column[column];
    for (unsigned j = 0; j < c->count; ++j) set(flags, c->flag[j], j == option);
}
int p4_golden_mode_apply_preset(const P4GoldenModeTable *table, const P4GoldenModeFlags *flags, unsigned preset)
{
    if (!table || !flags || preset >= P4_GOLDEN_MODE_PRESETS) return -1;
    for (unsigned c = 0; c < table->columns; ++c) {
        for (unsigned j = 0; j < table->column[c].count; ++j) set(flags, table->column[c].flag[j], 0);
        set(flags, table->preset[preset][c], 1);
    }
    return (int)preset + 1;
}
void p4_golden_mode_selection(const P4GoldenModeTable *table, const P4GoldenModeFlags *flags, int selection[P4_GOLDEN_MODE_COLUMNS])
{
    for (unsigned c = 0; c < P4_GOLDEN_MODE_COLUMNS; ++c) selection[c] = -1;
    if (!table || !flags) return;
    for (unsigned c = 0; c < table->columns; ++c) {
        const P4GoldenModeColumn *column = &table->column[c];
        for (unsigned j = 0; j < column->count && selection[c] < 0; ++j)
            if (column->flag[j] && flags->get(flags->user, (int32_t)column->flag[j])) selection[c] = (int)j;
        for (unsigned j = 0; j < column->count && selection[c] < 0; ++j)
            if (!column->flag[j]) selection[c] = (int)j;
    }
}
int p4_golden_mode_word_for(const P4GoldenModeTable *table, const int selection[P4_GOLDEN_MODE_COLUMNS])
{
    if (!table || !selection) return 0;
    for (unsigned k = 0; k < P4_GOLDEN_MODE_PRESETS; ++k) {
        unsigned matched = 0;
        for (unsigned c = 0; c < table->columns; ++c) {
            const P4GoldenModeColumn *column = &table->column[c];
            for (unsigned j = 0; j < column->count; ++j) {
                if (column->flag[j] != table->preset[k][c]) continue;
                if (selection[c] == (int)j) ++matched;
                break;   /* the first option that carries the preset's flag, as the exe's loop */
            }
        }
        if (matched == table->columns) return (int)k + 1;
    }
    return 0;
}
