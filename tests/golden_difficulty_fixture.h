/* A synthetic modeTable.bin in the real layout (the owner's file has exactly these flags and labels; golden_difficulty_test.c checks that), shared by the difficulty tests. */
#ifndef P4PC_TESTS_GOLDEN_DIFFICULTY_FIXTURE_H
#define P4PC_TESTS_GOLDEN_DIFFICULTY_FIXTURE_H
#include <stddef.h>
#include <stdint.h>
#include <string.h>

static void put32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static void put16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }

/* The real layout: u32 count, then {name[32], u32 size, payload}. Flags per option as in the owner's file (4100..4109 = 0x1004..0x100D). */
static const unsigned col_count[6] = {3, 3, 3, 3, 2, 2};
static const uint32_t col_label[6][3] = {{5, 0, 6}, {5, 0, 6}, {7, 0, 8}, {7, 0, 8}, {1, 2, 0}, {1, 2, 0}};
static const uint32_t col_flag[6][3] = {{0x1004, 0, 0x1005}, {0x1006, 0, 0x1007}, {0x1008, 0, 0x1009}, {0x100a, 0, 0x100b}, {0, 0x100c, 0}, {0x100d, 0, 0}};
static const uint32_t preset_flag[5][6] = {{0x1005, 0x1006, 0x1008, 0x100a, 0, 0x100d}, {0x1005, 0x1006, 0, 0, 0, 0}, {0, 0, 0, 0, 0, 0},
                                           {0x1004, 0x1007, 0, 0, 0, 0}, {0x1004, 0x1007, 0x1009, 0x100b, 0x100c, 0}};
static size_t record(uint8_t *out, const char *name, const uint8_t *payload, size_t length)
{
    memset(out, 0, 36);
    memcpy(out, name, strlen(name));
    put32(out + 32, (uint32_t)length);
    memcpy(out + 36, payload, length);
    return 36 + length;
}
static size_t build(uint8_t *blob, int variant)
{
    uint8_t body[512];
    size_t at = 4;
    put32(blob, 8);
    memset(body, 0, sizeof body); put32(body, 0x20); put32(body + 4, 0x20); memcpy(body + 16, "Select a difficulty.", 20);   /* the real record: {0x20, 0x20, 0, 0} then the string */
    at += record(blob + at, "modeInitTitleName.dat", body, 0x40);
    memset(body, 0, sizeof body); put32(body, 0x20); put32(body + 4, 0x20); memcpy(body + 16, "Select a setting.", 17);
    at += record(blob + at, "modeCustomTitleName.dat", body, 0x40);
    {
        static const char *const labels[6] = {"Damage taken", "Damage given", "EXP won", "Money won", "Retries in dungeons", "Retries in battles"};
        memset(body, 0, sizeof body);
        put32(body, 360); put32(body + 4, 6);
        for (unsigned c = 0; c < 6; ++c) {
            uint8_t *col = body + 16 + 60 * c;
            memcpy(col, labels[c], strlen(labels[c]));
            put16(col + 32, col_count[c]); put16(col + 34, c);
            for (unsigned j = 0; j < col_count[c]; ++j) { put32(col + 36 + 8 * j, col_label[c][j]); put32(col + 40 + 8 * j, col_flag[c][j]); }
        }
        at += record(blob + at, "modeListTable.dat", body, 0x180);
    }
    {
        static const char *const names[5] = {"modePresetTable_SAFETY.dat", "modePresetTable_EASY.dat", "modePresetTable_NORMAL.dat", "modePresetTable_HARD.dat", "modePresetTable_RISKY.dat"};
        for (unsigned k = 0; k < 5; ++k) {
            memset(body, 0, sizeof body);
            put32(body, 0x18); put32(body + 4, 6);
            for (unsigned c = 0; c < 6; ++c) put32(body + 16 + 4 * c, preset_flag[k][c]);
            if (variant == 1 && k == 2) put32(body + 16, 0x2000);   /* a flag outside the column: refused */
            at += record(blob + at, names[k], body, 0x40);
        }
    }
    return at;
}


#endif
