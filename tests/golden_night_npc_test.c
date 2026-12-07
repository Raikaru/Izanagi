/* Golden's night NPC table / script names (src/platform/golden/golden_night_npc.c); synthetic names only. */
#include "p4pc/golden_night_npc.h"
#include "p4pc/game_mode.h"
#include <stdio.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

static P4GameMode mode = P4_GAME_MODE_GOLDEN;
P4GameMode p4_game_mode(void) { return mode; }

static int rewrite(const char *in, unsigned slot, size_t capacity, char *out, size_t out_size)
{
    memset(out, 0x7E, out_size);
    strcpy(out, in);
    return p4_golden_night_npc_name(out, capacity, slot);
}
int main(void)
{
    char buffer[128];
    mode = P4_GAME_MODE_GOLDEN;
    CHECK(p4_golden_night_npc_active(5) && p4_golden_night_npc_active(0x105) && !p4_golden_night_npc_active(4) && !p4_golden_night_npc_active(6) && !p4_golden_night_npc_active(0));
    /* the four engine names at slot 5: the disc table and script, the pack lookups */
    CHECK(rewrite("field/table/n008_002.bin", 5, sizeof buffer, buffer, sizeof buffer) == 1 && !strcmp(buffer, "field/table/n008_002_yoru.bin"));
    CHECK(rewrite("field/script/n008_002.bf", 5, sizeof buffer, buffer, sizeof buffer) == 1 && !strcmp(buffer, "field/script/n008_002_yoru.bf"));
    CHECK(rewrite("field/pack/n010_002.bin", 5, sizeof buffer, buffer, sizeof buffer) == 1 && !strcmp(buffer, "field/pack/n010_002_yoru.bin"));
    CHECK(rewrite("field/pack/n007_001.bf", 5, sizeof buffer, buffer, sizeof buffer) == 1 && !strcmp(buffer, "field/pack/n007_001_yoru.bf"));
    CHECK(rewrite("n008_011.bf", 5, sizeof buffer, buffer, sizeof buffer) == 1 && !strcmp(buffer, "n008_011_yoru.bf"));       /* Golden's own member form, no directory */
    CHECK(rewrite("n008_011.bin", 0x205, sizeof buffer, buffer, sizeof buffer) == 1 && !strcmp(buffer, "n008_011_yoru.bin"));
    /* every other slot keeps the plain names */
    for (unsigned slot = 0; slot < 8; ++slot) {
        if (slot == 5) continue;
        CHECK(rewrite("field/table/n008_002.bin", slot, sizeof buffer, buffer, sizeof buffer) == 0 && !strcmp(buffer, "field/table/n008_002.bin"));
    }
    /* names of any other shape are left alone */
    CHECK(rewrite("field/table/comutbl.bin", 5, sizeof buffer, buffer, sizeof buffer) == 0 && !strcmp(buffer, "field/table/comutbl.bin"));
    CHECK(rewrite("field/pack/f008_002.arc", 5, sizeof buffer, buffer, sizeof buffer) == 0 && !strcmp(buffer, "field/pack/f008_002.arc"));
    CHECK(rewrite("field/table/h008_002.bin", 5, sizeof buffer, buffer, sizeof buffer) == 0 && !strcmp(buffer, "field/table/h008_002.bin"));
    CHECK(rewrite("field/pack/n008_002.rws", 5, sizeof buffer, buffer, sizeof buffer) == 0 && !strcmp(buffer, "field/pack/n008_002.rws"));
    CHECK(rewrite("field/pack/n08_002.bin", 5, sizeof buffer, buffer, sizeof buffer) == 0 && !strcmp(buffer, "field/pack/n08_002.bin"));
    CHECK(rewrite("field/pack/n008_002_yoru.bin", 5, sizeof buffer, buffer, sizeof buffer) == 0 && !strcmp(buffer, "field/pack/n008_002_yoru.bin"));   /* idempotent */
    CHECK(rewrite("", 5, sizeof buffer, buffer, sizeof buffer) == 0 && p4_golden_night_npc_name(NULL, 10, 5) == 0);
    /* a buffer without room for the longer name is not touched (and nothing is written past it) */
    {
        char tight[24 + 6];
        memset(tight, 0x7E, sizeof tight);
        strcpy(tight, "field/table/n008_002.bin");                            /* 24 chars + NUL = 25 */
        CHECK(p4_golden_night_npc_name(tight, 29, 5) == 0 && !strcmp(tight, "field/table/n008_002.bin"));   /* needs 30 */
        CHECK(p4_golden_night_npc_name(tight, 30, 5) == 1 && !strcmp(tight, "field/table/n008_002_yoru.bin") && tight[29] == 0);
    }
    /* PS2 mode: never */
    mode = P4_GAME_MODE_PS2;
    CHECK(!p4_golden_night_npc_active(5));
    CHECK(rewrite("field/table/n008_002.bin", 5, sizeof buffer, buffer, sizeof buffer) == 0 && !strcmp(buffer, "field/table/n008_002.bin"));
    puts("golden_night_npc: ok");
    return 0;
}
