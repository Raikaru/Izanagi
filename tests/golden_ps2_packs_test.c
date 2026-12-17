/* Golden boot-time packs -> PS2 files (src/platform/golden/golden_ps2_packs.c); synthetic data only. */
#include "../src/platform/golden/golden_ps2_packs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "FAIL %d: %s\n", __LINE__, #x); return 1; } } while (0)

static void w16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void w32(uint8_t *p, uint32_t v) { w16(p, v); w16(p + 2, v >> 16); }
static unsigned rd16_(const uint8_t *p) { return (unsigned)(p[0] | p[1] << 8); }
static uint32_t r32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
typedef struct Mem { const char *name; const uint8_t *bytes; size_t size; } Mem;
static size_t pak2(uint8_t *out, const Mem *m, unsigned n)
{
    size_t at = 4;
    w32(out, n);
    for (unsigned i = 0; i < n; ++i) {
        memset(out + at, 0, 32);
        strcpy((char *)out + at, m[i].name);
        w32(out + at + 32, (uint32_t)m[i].size);
        memcpy(out + at + 36, m[i].bytes, m[i].size);
        at += 36 + m[i].size;
    }
    return at;
}
/* The model of H_Cdvd_ParseArchive kind 1. */
static unsigned walk(const uint8_t *a, size_t size, const char **names, const uint8_t **payload, uint32_t *sizes, size_t *end)
{
    size_t off = 0;
    unsigned n = 0;
    while (off + 0x100 <= size && a[off]) {
        names[n] = (const char *)a + off;
        sizes[n] = r32(a + off + 0xFC);
        payload[n] = a + off + 0x100;
        off += 0x100 + (sizes[n] + 0x3F) / 0x40 * 0x40;
        ++n;
    }
    *end = off + 0x100;
    return n;
}
/* An EPL file: root 0x90 with no part, or with one non-clone part whose descriptor has the given EP version and kind 1. */
static size_t epl(uint8_t *p, int parts, unsigned version)
{
    memset(p, 0, 0x2A0);
    if (!parts) { w32(p + 0x80, 0); w32(p + 0x88, 0x90); return 0x90; }
    w32(p + 0x80, 1);
    w32(p + 0x88, 0x90);
    w32(p + 0x90 + 0x90, 0x150);
    w32(p + 0x90 + 0x98, 0);
    w32(p + 0x150, version);
    w16(p + 0x154, 1);
    return 0x150 + 0x2C;
}
static int test_icon(void)
{
    static uint8_t pak[1 << 16], bufs[26][0x2A0];
    static char nm[26][16];
    const char *names[64]; const uint8_t *payload[64]; uint32_t sizes[64]; size_t end;
    uint8_t *out; size_t out_size, total; char reason[200]; unsigned replaced; Mem m[26];
    for (unsigned i = 0; i < 26; ++i) {
        snprintf(nm[i], sizeof nm[i], "_ICON%u.EPL", i + 1);
        m[i] = (Mem){nm[i], bufs[i], epl(bufs[i], 0, 210)};
    }
    m[3].size = epl(bufs[3], 1, 220);            /* _ICON4: EP version 220 -> replaced by the empty effect */
    m[5].size = epl(bufs[5], 1, 210);            /* _ICON6: builds, carried byte for byte */
    total = pak2(pak, m, 26);
    CHECK(!p4_golden_icon_to_ps2(pak, total, &out, &out_size, &replaced, reason, sizeof reason) && replaced == 1);
    CHECK(walk(out, out_size, names, payload, sizes, &end) == 26 && end == out_size && !strcmp(names[0], "_ICON1.EPL") && !strcmp(names[25], "_ICON26.EPL"));
    CHECK(sizes[3] == 0x90 && r32(payload[3] + 0x80) == 0 && r32(payload[3] + 0x88) == 0x90 && r32(payload[3] + 0x8C) == 0);
    CHECK(sizes[5] == 0x150 + 0x2C && !memcmp(payload[5], bufs[5], sizes[5]));
    free(out);
    m[7].name = "_ICON8.EPX";
    total = pak2(pak, m, 26);
    CHECK(p4_golden_icon_to_ps2(pak, total, &out, &out_size, &replaced, reason, sizeof reason) && !out && strstr(reason, "in order"));
    m[7].name = nm[7];
    bufs[9][0x80] = bufs[9][0x81] = bufs[9][0x82] = bufs[9][0x83] = 0xFF;      /* negative part count: malformed */
    total = pak2(pak, m, 26);
    CHECK(p4_golden_icon_to_ps2(pak, total, &out, &out_size, &replaced, reason, sizeof reason) && strstr(reason, "malformed"));
    return 0;
}
static int test_datmsg(void)
{
    static const char *const nine[9] = {"datWeaponHelp.bmd", "datArmorHelp.bmd", "datAccessoryHelp.bmd", "datAddEffectHelp.bmd", "datItemHelp.bmd",
                                        "datEventItemHelp.bmd", "datSkillHelp.bmd", "datMaterialHelp.bmd", "datQuestHelp.bmd"};
    static uint8_t pak[1 << 14], bank[64], bad[64];
    const char *names[64]; const uint8_t *payload[64]; uint32_t sizes[64]; size_t end;
    uint8_t *out; size_t out_size, total; char reason[200]; Mem m[11];
    bank[0] = 7;
    memcpy(bank + 8, "MSG1", 4);
    for (unsigned i = 0; i < 4; ++i) m[i] = (Mem){nine[i], bank, sizeof bank};
    m[4] = (Mem){"datSkillCardHelp.bmd", bank, sizeof bank};
    for (unsigned i = 4; i < 9; ++i) m[i + 1] = (Mem){nine[i], bank, sizeof bank};
    m[10] = (Mem){"datDressHelp.bmd", bank, sizeof bank};
    total = pak2(pak, m, 11);
    CHECK(!p4_golden_datmsg_to_ps2(pak, total, &out, &out_size, reason, sizeof reason));
    CHECK(walk(out, out_size, names, payload, sizes, &end) == 9 && end == out_size && !strcmp(names[4], "datItemHelp.bmd"));
    free(out);
    m[2].bytes = bad;
    total = pak2(pak, m, 11);
    CHECK(p4_golden_datmsg_to_ps2(pak, total, &out, &out_size, reason, sizeof reason) && strstr(reason, "MSG1"));
    total = pak2(pak, m + 3, 5);
    CHECK(p4_golden_datmsg_to_ps2(pak, total, &out, &out_size, reason, sizeof reason) && strstr(reason, "missing"));
    return 0;
}
static int test_panel(void)
{
    static const char *const gold[10] = {"b_p_k01x2.spr", "b_p_k02x2.spr", "b_p_k03x2.spr", "b_p_k04x2.spr", "dummy.dat", "b_p_k06x2.spr",
                                         "b_p_k07x2.spr", "b_p_k08x2.spr", "b_badsta01x2.spr", "p4p_com01x2.spr"};
    static const uint8_t tiny[4] = {1, 2, 3, 4};
    static uint8_t pak[1 << 10];
    const char *names[64]; const uint8_t *payload[64]; uint32_t sizes[64]; size_t end;
    uint8_t *out; size_t out_size, total; char reason[200]; Mem m[10];
    for (unsigned i = 0; i < 10; ++i) m[i] = (Mem){gold[i], tiny, sizeof tiny};
    total = pak2(pak, m, 10);
    CHECK(!p4_golden_btlpanel_to_ps2(pak, total, 0, &out, &out_size, reason, sizeof reason));
    CHECK(walk(out, out_size, names, payload, sizes, &end) == 12 && end == out_size);
    CHECK(!strcmp(names[0], "b_p_k01.spr") && !strcmp(names[4], "dummy.dat") && sizes[4] == 8 && !strcmp(names[11], "b_badsta01.spr"));
    const uint8_t *spr = payload[8];                       /* battle_01.spr: 4 textures, 15 sprites */
    CHECK(!memcmp(spr + 8, "SPR0", 4) && spr[0x14] == 4 && spr[0x16] == 15 && r32(spr + 0x10) == sizes[8] - 4);
    uint32_t tex = r32(spr + 0x20 + 4);
    CHECK(!memcmp(spr + tex + 8, "TMX0", 4) && spr[tex] == 2 && r32(spr + tex + 4) == 0x40 + 0x40 + 128 && spr[tex + 0x16] == 0x14);
    uint32_t sprite = r32(spr + 0x20 + 8 * 4 + 4);
    CHECK(r32(spr + sprite + 0x18) == 4 && r32(spr + sprite + 0x5C) == 1 && spr[sprite + 0x64] == 0x80);
    free(out);
    CHECK(p4_golden_btlpanel_to_ps2(pak, total, 1, &out, &out_size, reason, sizeof reason) && strstr(reason, "known members"));
    m[0].name = "b_p_k01_op.spr";
    total = pak2(pak, m, 10);
    CHECK(!p4_golden_btlpanel_to_ps2(pak, total, 1, &out, &out_size, reason, sizeof reason));
    walk(out, out_size, names, payload, sizes, &end);
    CHECK(!strcmp(names[0], "b_p_k01_op.spr"));
    free(out);
    return 0;
}
static const uint8_t palette[64] = {0, 0, 0, 0, 0x10, 0x10, 0x10, 0x80, 0x20, 0x20, 0x20, 0x80, 0x30, 0x30, 0x30, 0x80, 0x40, 0x40, 0x40, 0x80,
    0x50, 0x50, 0x50, 0x80, 0x60, 0x60, 0x60, 0x80, 0x70, 0x70, 0x70, 0x80, 0x80, 0x80, 0x80, 0x80, 0x90, 0x90, 0x90, 0x80, 0xA0, 0xA0, 0xA0, 0x80,
    0xB0, 0xB0, 0xB0, 0x80, 0xC0, 0xC0, 0xC0, 0x80, 0xD0, 0xD0, 0xD0, 0x80, 0xE0, 0xE0, 0xE0, 0x80, 0xF0, 0xF0, 0xF0, 0x80};
enum { COUNT = 506 };
static size_t golden_font(uint8_t *font)
{
    size_t metrics = COUNT * 2, tree = 511 * 6, stream = (size_t)COUNT * 2048, pos = (COUNT + 1) * 4, at;
    memset(font, 0, 16u << 20);
    w32(font, 32);
    font[8] = 1; font[9] = 1; font[10] = 1;
    w16(font + 14, COUNT); w16(font + 16, 64); w16(font + 18, 64); w16(font + 20, 2048);
    font[22] = 1;
    memcpy(font + 32, palette, 64);
    at = 96;
    w32(font + at, (uint32_t)metrics);
    at += 4;
    for (unsigned g = 0; g < COUNT; ++g) {
        font[at + 2 * g] = (uint8_t)(int8_t)(g == 1 ? -3 : 4);
        font[at + 2 * g + 1] = (uint8_t)(int8_t)(g == 1 ? -4 : 7);
    }
    at += metrics;
    w32(font + at, 0);
    at += 4 + (size_t)COUNT * 4;
    w32(font + at, 32); w32(font + at + 4, (uint32_t)tree); w32(font + at + 8, (uint32_t)stream); w32(font + at + 12, (uint32_t)(stream * 8));
    w32(font + at + 16, 2048); w32(font + at + 20, COUNT + 1); w32(font + at + 24, (uint32_t)pos); w32(font + at + 28, COUNT * 2048);
    at += 32;
    for (unsigned n = 0; n < 255; ++n) { w16(font + at + 6 * n + 2, 2 * n + 1); w16(font + at + 6 * n + 4, 2 * n + 2); }
    for (unsigned s = 0; s < 256; ++s) w16(font + at + 6 * (255 + s) + 4, s);
    at += tree;
    for (unsigned g = 0; g <= COUNT; ++g) w32(font + at + 4 * g, g * 2048 * 8);
    at += pos;
    for (unsigned g = 0; g < COUNT; ++g)
        for (unsigned i = 0; i < 2048; ++i) {
            uint8_t sym = g == 0 ? 0xFF : 0x11;           /* glyph 0: every pixel 15; the others: every pixel 1 (the background) */
            for (unsigned k = 0; k < 8; ++k) {
                size_t bit = ((size_t)g * 2048 + i) * 8 + k;
                if ((sym >> (7 - k)) & 1) font[at + (bit >> 3)] |= (uint8_t)(1u << (bit & 7));
            }
        }
    return at + stream;
}
static int test_font(void)
{
    static uint8_t font[16u << 20];
    uint8_t *out; size_t out_size, size = golden_font(font); char reason[200];
    CHECK(!p4_golden_font_adapter_bound());                                     /* nothing served yet: raw text stays refused */
    CHECK(!p4_golden_fnt_to_ps2(font, size, &out, &out_size, reason, sizeof reason));
    CHECK(p4_golden_font_adapter_bound());                                      /* the PS2-shaped adapter font is the bound font */
    CHECK(r32(out) == 32 && out[10] == 1 && out[22] == 1 && out[14] == (504 & 255) && out[15] == (504 >> 8) && out[16] == 32 && out[18] == 32 && out[20] == 0 && out[21] == 2);
    /* the PS2 loader's arithmetic (0x2716B0): data after the palette block, metrics, aux, map, then the compression section at 3128 */
    size_t base = r32(out) + (size_t)out[10] * 64, mlen = r32(out + base);
    size_t aux = base + 4 + mlen, map = aux + 4 + r32(out + aux), comp = map + 504 * 4;
    CHECK(mlen == 1008 && comp == 3128 && r32(out + comp) == 32 && r32(out + comp + 4) == 511 * 6 && r32(out + comp + 16) == 512 && r32(out + comp + 20) == 505);
    CHECK((int8_t)out[base + 4] == 2 && (int8_t)out[base + 5] == 4 && (int8_t)out[base + 6] == -2 && (int8_t)out[base + 7] == -2);   /* floor halving */
    const uint8_t *tr = out + comp + 32, *ps = tr + 511 * 6, *bits = ps + 505 * 4;
    for (unsigned g = 0; g < 2; ++g) {                 /* decode through the flat tree: glyph 0 -> every pixel 15, glyph 1 (background) -> 0 */
        uint32_t from = r32(ps + 4 * g), to = r32(ps + 4 * (g + 1)), node = 0, n = 0;
        for (uint32_t bit = from; bit < to; ++bit) {
            unsigned b = (bits[bit >> 3] >> (bit & 7)) & 1;
            node = (unsigned)tr[6 * node + 2 + 2 * b] | (unsigned)tr[6 * node + 3 + 2 * b] << 8;
            if (!(tr[6 * node + 2] | tr[6 * node + 3])) {
                CHECK(tr[6 * node + 4] == (g == 0 ? 0xFF : 0x00));
                node = 0;
                ++n;
            }
        }
        CHECK(n == 512 && node == 0);
    }
    free(out);
    font[96 + 4 + 2 * COUNT + 4 + 4 * COUNT + 4] = 1;                          /* corrupt the compression tree length */
    CHECK(p4_golden_fnt_to_ps2(font, size, &out, &out_size, reason, sizeof reason) && strstr(reason, "font"));
    CHECK(p4_golden_fnt_to_ps2(font, 50, &out, &out_size, reason, sizeof reason) && strstr(reason, "header"));
    return 0;
}
/* ---- second wave ---------------------------------------------------------------------------------------------------- */
static size_t kind1(uint8_t *out, const Mem *m, unsigned n)
{
    size_t at = 0;
    for (unsigned i = 0; i < n; ++i) {
        memset(out + at, 0, 0x100);
        strcpy((char *)out + at, m[i].name);
        w32(out + at + 0xFC, (uint32_t)m[i].size);
        size_t padded = (m[i].size + 0x3F) / 0x40 * 0x40;
        memset(out + at + 0x100, 0, padded);
        memcpy(out + at + 0x100, m[i].bytes, m[i].size);
        at += 0x100 + padded;
    }
    memset(out + at, 0, 0x100);
    return at + 0x100;
}
static int test_ps_model(void)
{
    static uint8_t in[16576 + 96];
    uint8_t *out; size_t out_size; char reason[200];
    memset(in, 0, sizeof in);
    for (unsigned i = 32; i < 16576; ++i) in[i] = (uint8_t)(i * 7);
    w32(in, 256); w32(in + 4, 5); w32(in + 16, 256); w32(in + 20, 5);
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned r = 0; r < 256; ++r) {
            uint8_t *row = in + 32 + bank * 8272 + r * 32;
            w16(row + 6, r % 16); w16(row + 18, (uint32_t)((int)(r % 6) - 1) & 0xFFFF);
        }
    in[16576] = 0x5A;
    CHECK(!p4_golden_ps_model_to_ps2(in, sizeof in, &out, &out_size, reason, sizeof reason));
    CHECK(out_size == 16576 && !memcmp(out, in, 16576));
    free(out);
    CHECK(!p4_golden_ps_model_to_ps2(in, 16576, &out, &out_size, reason, sizeof reason) && out_size == 16576);
    free(out);
    CHECK(p4_golden_ps_model_to_ps2(in, 16577, &out, &out_size, reason, sizeof reason) && strstr(reason, "size"));
    w32(in + 4, 6);
    CHECK(p4_golden_ps_model_to_ps2(in, sizeof in, &out, &out_size, reason, sizeof reason) && strstr(reason, "counts"));
    w32(in + 4, 5);
    w16(in + 32 + 18, 5);
    CHECK(p4_golden_ps_model_to_ps2(in, sizeof in, &out, &out_size, reason, sizeof reason) && strstr(reason, "light"));
    w16(in + 32 + 18, 0); w16(in + 32 + 6, 16);
    CHECK(p4_golden_ps_model_to_ps2(in, sizeof in, &out, &out_size, reason, sizeof reason) && strstr(reason, "motion"));
    return 0;
}
static int test_itemtbl(void)
{
    static uint8_t in[16 + 2560 * 68 + 16 + 2560 * 24];
    uint8_t *out; size_t out_size; char reason[200];
    memset(in, 0, sizeof in);
    w32(in, 2560); w32(in + 4, 1); w32(in + 8, 256); w32(in + 12, 1);
    for (unsigned i = 16; i < 16 + 2560 * 68; ++i) in[i] = (uint8_t)(i * 13);
    size_t end0 = 16 + 2560 * 68;
    w32(in + end0, 2560); w32(in + end0 + 4, 1); w32(in + end0 + 8, 256); w32(in + end0 + 12, 1);
    CHECK(!p4_golden_itemtbl_to_ps2(in, sizeof in, &out, &out_size, reason, sizeof reason));
    CHECK(out_size == 16 + 1536 * 68 && r32(out) == 1536 && r32(out + 4) == 1 && r32(out + 8) == 256 && r32(out + 12) == 1 && !memcmp(out + 16, in + 16, 1536 * 68));
    free(out);
    CHECK(p4_golden_itemtbl_to_ps2(in, end0, &out, &out_size, reason, sizeof reason) && strstr(reason, "names"));
    w32(in, 2000);
    CHECK(p4_golden_itemtbl_to_ps2(in, sizeof in, &out, &out_size, reason, sizeof reason) && strstr(reason, "row count"));
    return 0;
}
static int test_community_fishing(void)
{
    static uint8_t pack[1 << 18], bufs[15][0x2A0], tmx[0x60], bmd[0x40], tail[16], sprs[64], epl_bad[0x2A0];
    static const char *const gn[15] = {"CMY01_02.EPL", "CMY02_01.EPL", "CMY04_06.EPL", "CMY05_05.EPL", "c_card_gra.tmx", "com_rank01x2.spr", "msg_RANKUP.bmd",
                                       "P_GET3.EPL", "E_KIRA.EPL", "E_KIRA2.EPL", "CARD_30.EPL", "CARD_EF04.EPL", "CARD_EF06.EPL", "CARD_EF07.EPL", "TAROT_01.tmx"};
    static const char *const fn[15] = {"SPRAY_02.EPL", "SPRAY_01.EPL", "FLOAT_01.EPL", "WAVE_01.EPL", "WAVE_02.EPL", "WAVE_03.EPL", "WAVE_04.EPL", "WAVE_05.EPL",
                                       "WAVE_06.EPL", "fish_game01.spr", "SPRAY_03.EPL", "SPRAY_04.EPL", "FLOAT_WV.EPL", "msg_FishingTutorial.bmd", "fishing.spr"};
    const char *names[64]; const uint8_t *payload[64]; uint32_t sizes[64]; size_t end;
    uint8_t *out; size_t out_size, total; char reason[200]; Mem m[15];
    memset(tmx, 0, sizeof tmx); tmx[0] = 2; memcpy(tmx + 8, "TMX0", 4); w32(tmx + 4, sizeof tmx);
    memset(bmd, 0, sizeof bmd); w32(bmd, 7); w32(bmd + 4, sizeof bmd); memcpy(bmd + 8, "MSG1", 4);
    size_t good = epl(bufs[0], 1, 210);
    for (unsigned i = 1; i < 15; ++i) memcpy(bufs[i], bufs[0], sizeof bufs[0]);
    epl(epl_bad, 1, 220);
    memset(sprs, 7, sizeof sprs); memset(tail, 3, sizeof tail);
    for (unsigned i = 0; i < 15; ++i) {
        m[i] = (Mem){gn[i], bufs[i], good};
        if (i == 4) m[i] = (Mem){gn[i], tmx, sizeof tmx};
        else if (i == 6) m[i] = (Mem){gn[i], bmd, sizeof bmd};
        else if (i == 5) m[i] = (Mem){gn[i], sprs, sizeof sprs};
        else if (i == 9) m[i] = (Mem){gn[i], epl_bad, good};            /* E_KIRA2 has a part the PS2 builder cannot build: replaced by the empty effect */
        else if (i >= 10) m[i] = (Mem){gn[i], tail, sizeof tail};
    }
    total = kind1(pack, m, 15);
    CHECK(!p4_golden_community_to_ps2(pack, total, &out, &out_size, reason, sizeof reason));
    unsigned n = walk(out, out_size, names, payload, sizes, &end);
    CHECK(n == 10 && end == out_size);
    CHECK(!strcmp(names[0], "CMY01_02.EPL") && sizes[0] == good && !strcmp(names[5], "rank_up01.spr") && !strcmp(names[6], "msg_RANKUP.bmd") && !strcmp(names[9], "E_KIRA2.EPL"));
    CHECK(sizes[4] == sizeof tmx && sizes[6] == sizeof bmd && !memcmp(payload[5] + 8, "SPR0", 4) && payload[5][0x14] == 4 && payload[5][0x16] == 48);
    CHECK(sizes[9] == 0x90 && r32(payload[9] + 0x80) == 0 && r32(payload[9] + 0x88) == 0x90 && sizes[8] == good);
    free(out);
    /* a wrong order or count is refused */
    m[0].name = "CMY02_01.EPL";
    total = kind1(pack, m, 15);
    CHECK(p4_golden_community_to_ps2(pack, total, &out, &out_size, reason, sizeof reason) && strstr(reason, "in order"));
    total = kind1(pack, m, 14);
    CHECK(p4_golden_community_to_ps2(pack, total, &out, &out_size, reason, sizeof reason) && strstr(reason, "fifteen"));
    /* fishing */
    for (unsigned i = 0; i < 15; ++i) m[i] = (Mem){fn[i], bufs[i], good};
    total = pak2(pack, m, 15);
    CHECK(!p4_golden_fishing_to_ps2(pack, total, &out, &out_size, reason, sizeof reason));
    n = walk(out, out_size, names, payload, sizes, &end);
    CHECK(n == 6 && !strcmp(names[0], "TURI_HIT.EPL") && !strcmp(names[4], "TURI_H.EPL") && !strcmp(names[5], "fish_game01.spr"));
    for (unsigned i = 0; i < 5; ++i) CHECK(sizes[i] == 0x90 && r32(payload[i] + 0x80) == 0 && r32(payload[i] + 0x88) == 0x90);
    CHECK(payload[5][0x14] == 6 && payload[5][0x16] == 20);
    free(out);
    m[3].name = "WAVE_09.EPL";
    total = pak2(pack, m, 15);
    CHECK(p4_golden_fishing_to_ps2(pack, total, &out, &out_size, reason, sizeof reason) && strstr(reason, "in order"));
    return 0;
}
static int test_generated(void)
{
    static const struct { const char *key; size_t size; } want[] = {{"SPU/COMSE.HD", 5428}, {"SPU/COMSE.BD", 32}, {"SPU/COMSE.SQ", 1976},
                                                                    {"spu/bse.hd", 13514}, {"SPU/BSE.BD", 32}, {"SPU/BSE.SQ", 2264}};
    const char *names[64]; const uint8_t *payload[64]; uint32_t sizes[64]; size_t end;
    uint8_t *out; size_t out_size; char reason[200];
    for (unsigned i = 0; i < sizeof want / sizeof want[0]; ++i) {
        CHECK(!p4_golden_generated_boot_file(want[i].key, &out, &out_size, reason, sizeof reason));
        CHECK(out_size == want[i].size && (!memcmp(out, "IECS", 4) || want[i].size == 32));
        free(out);
    }
    CHECK(!p4_golden_generated_boot_file("SPU/COMSE.HD", &out, &out_size, reason, sizeof reason) && !memcmp(out + 4, "sreV", 4) && r32(out + 0x1C) == 5428 && r32(out + 0x20) == 32 && r32(out + 0x30) == 0x50);
    free(out);
    CHECK(!p4_golden_generated_boot_file("CAMP/ICON.BIN", &out, &out_size, reason, sizeof reason));
    unsigned n = walk(out, out_size, names, payload, sizes, &end);
    CHECK(n == 1 && !strcmp(names[0], "icon.ico") && sizes[0] == 136 && r32(payload[0]) == 0x10000 && end == out_size);
    free(out);
    CHECK(p4_golden_generated_boot_file("INIT/CAMP.BIN", &out, &out_size, reason, sizeof reason) == 1);   /* not generated: filled from Golden's camp sheet (test_init_camp) */
    n = 0;
    out = NULL;
    CHECK(!p4_golden_generated_boot_file("TITLE/LOGO.BIN", &out, &out_size, reason, sizeof reason));
    n = walk(out, out_size, names, payload, sizes, &end);
    CHECK(out_size == 295936 && n == 2 && !strcmp(names[0], "atlus_logo01.tmx") && !strcmp(names[1], "cri_logo01.tmx") && sizes[0] == 32896 && sizes[1] == 262272);
    CHECK(payload[1][0] == 2 && !memcmp(payload[1] + 8, "TMX0", 4) && payload[1][0x12] == 0 && payload[1][0x13] == 4 && payload[1][0x14] == 0 && payload[1][0x15] == 2 && payload[1][0x16] == 0x14);
    free(out);
    {   /* the facility / party sprite shells: the PS2 texture and sprite counts of the owner's disc (METAL_001 and 46SHOP_SPR01 are filled from Golden's shop sheets, test_shop_sheets) */
        static const struct { const char *key; unsigned tex, sprites; } shells[] = {
            {"CAMP/PARTY/FLD_KAO03.SPR", 1, 1}, {"FACILITY/I_JMES_B07.SPR", 1, 2}, {"FONT/WEATHER_NEWS.SPR", 4, 23}};
        for (unsigned i = 0; i < sizeof shells / sizeof shells[0]; ++i) {
            CHECK(!p4_golden_generated_boot_file(shells[i].key, &out, &out_size, reason, sizeof reason) && !memcmp(out + 8, "SPR0", 4) && out[0x14] == shells[i].tex && out[0x16] == (shells[i].sprites & 255u) && out[0x17] == (shells[i].sprites >> 8));
            free(out);
            out = NULL;
        }
    }
    CHECK(p4_golden_generated_boot_file("EVENT/ICON.BIN", &out, &out_size, reason, sizeof reason) == 1 && !out);
    CHECK(p4_golden_generated_boot_file("SPU/TEST.HD", &out, &out_size, reason, sizeof reason) == 1 && !out);
    return 0;
}
static int test_btleff(void)
{
    static uint8_t bed[0x630 + 0x540], pack[1 << 16], dummy[8];
    static char nm[49][16];
    Mem m[49];
    const char *names[64]; const uint8_t *payload[64]; uint32_t sizes[64]; size_t end;
    uint8_t *out; size_t out_size, total; char reason[200]; unsigned dropped = 9;
    memset(bed, 0, sizeof bed);
    memcpy(bed, "BED400", 6);
    w16(bed + 8 + 8, 2);                                           /* bank 0: two live slots */
    for (unsigned i = 0; i < 2; ++i) { uint8_t *slot = bed + 8 + 0x14 + 0x18 * i; slot[0] = 7; w32(slot + 4, 0x630 + 0x2A0 * i); }
    epl(bed + 0x630, 1, 210);                                      /* slot 0 builds */
    epl(bed + 0x630 + 0x2A0, 1, 220);                              /* slot 1 does not */
    memcpy(dummy, "BED400", 6);
    for (unsigned i = 0; i < 49; ++i) {
        snprintf(nm[i], sizeof nm[i], i == 48 ? "R_BLOCK.BED" : "E%02u.BED", i);
        m[i] = (Mem){nm[i], i == 0 ? bed : dummy, i == 0 ? sizeof bed : sizeof dummy};
    }
    total = pak2(pack, m, 49);
    CHECK(!p4_golden_btleff_to_ps2(pack, total, &out, &out_size, &dropped, reason, sizeof reason));
    unsigned n = walk(out, out_size, names, payload, sizes, &end);
    CHECK(n == 48 && dropped == 1 && !strcmp(names[0], "E00.BED") && !strcmp(names[47], "E47.BED") && sizes[0] == sizeof bed && sizes[1] == 8);
    CHECK(payload[0][8 + 8] == 1 && payload[0][8 + 0x14] == 7 && r32(payload[0] + 8 + 0x14 + 4) == 0x630 && payload[0][8 + 0x14 + 0x18] == 0xFE);
    CHECK(payload[0][8 + 0x14 + 0x18 * 31] == 0xFE && !memcmp(payload[0] + 0x630, bed + 0x630, 0x540));
    free(out);
    m[48].name = "OTHER.BED";
    total = pak2(pack, m, 49);
    CHECK(p4_golden_btleff_to_ps2(pack, total, &out, &out_size, NULL, reason, sizeof reason) && strstr(reason, "R_BLOCK"));
    m[48].name = "R_BLOCK.BED";
    bed[8 + 0x14] = 9;                                             /* a live slot that is not a direct EPL slot */
    total = pak2(pack, m, 49);
    CHECK(p4_golden_btleff_to_ps2(pack, total, &out, &out_size, NULL, reason, sizeof reason) && strstr(reason, "direct EPL"));
    return 0;
}
/* ---- third wave ---------------------------------------------------------------------------------------------------- */
static size_t tmx4(uint8_t *p, unsigned w, unsigned h, unsigned flag)
{
    size_t total = 0x40 + 0x40 + (size_t)w * h / 2;
    memset(p, 0, total);
    w16(p, 2); w16(p + 2, flag); w32(p + 4, (uint32_t)total); memcpy(p + 8, "TMX0", 4);
    w16(p + 0x10, 1); w16(p + 0x12, w); w16(p + 0x14, h); w16(p + 0x16, 0x14);
    for (size_t i = 0; i < (size_t)w * h / 2; ++i) p[0x80 + i] = (uint8_t)(i * 7 + w);
    return total;
}
static int test_title(void)
{
    static const char *const gold[14] = {"fc001_title01.AMD", "fc002_title01.AMD", "fc003_title01.AMD", "fc004_title01.AMD", "fc005_title01.AMD", "fc006_title01.AMD",
        "fc007_title01.AMD", "fc008_title01.AMD", "PERSONA4theGOLDENmoji.tmx", "PRESS_ANY_BUTTONmoji.tmx", "P4Glogo.tmx", "Index_Corporationlogo.tmx", "title.plg", "p4g_menu01spr.spr"};
    static const uint8_t magic[18] = {'C', 'H', 'N', 'K', 1, 0, 0, 0, 'M', 'O', 'D', 'E', 'L', '_', 'D', 'A', 'T', 'A'};
    static uint8_t amd[8][64], base[64], other[16], pack[1 << 14];
    const char *names[64]; const uint8_t *payload[64]; uint32_t sizes[64]; size_t end;
    uint8_t *out; size_t out_size, total; char reason[200]; Mem m[14];
    for (unsigned i = 0; i < 8; ++i) { memcpy(amd[i], magic, 18); memset(amd[i] + 18, (int)i + 1, 46); m[i] = (Mem){gold[i], amd[i], sizeof amd[i]}; }
    memcpy(base, magic, 18); memset(base + 18, 0x77, 46);
    for (unsigned i = 8; i < 14; ++i) m[i] = (Mem){gold[i], other, sizeof other};
    total = kind1(pack, m, 14);
    CHECK(!p4_golden_title_to_ps2(pack, total, base, sizeof base, 1, &out, &out_size, reason, sizeof reason));
    CHECK(walk(out, out_size, names, payload, sizes, &end) == 18 && end == out_size && !strcmp(names[0], "p4_tittle01.spr") && !strcmp(names[1], "tittle_bg01.spr"));
    CHECK(!strcmp(names[2], "tc01.RMD") && !strcmp(names[9], "tc08.RMD") && !strcmp(names[10], "tc01s.RMD") && !strcmp(names[16], "tc07s.RMD") && !strcmp(names[17], "TITLE_S.ADX"));
    CHECK(payload[0][0x14] == 8 && payload[0][0x16] == 16 && payload[1][0x14] == 1 && payload[1][0x16] == 1 && !memcmp(payload[0] + 8, "SPR0", 4));
    for (unsigned i = 2; i < 17; ++i) CHECK(sizes[i] == sizeof base && !memcmp(payload[i], base, sizeof base));   /* inert: every model is the field base model */
    CHECK(sizes[17] == 261094 && payload[17][0] == 0x80 && payload[17][3] == 0x24 && payload[17][0x28] == 0 && payload[17][261094 - 18] == 0x80 && payload[17][261094 - 17] == 1);
    CHECK(out_size < 2552320);                                                     /* the read buffer is sized from the PS2 volume entry */
    free(out);
    CHECK(!p4_golden_title_to_ps2(pack, total, base, sizeof base, 0, &out, &out_size, reason, sizeof reason));
    walk(out, out_size, names, payload, sizes, &end);
    CHECK(!memcmp(payload[2], amd[0], 64) && !memcmp(payload[9], amd[7], 64) && !memcmp(payload[10], base, 64));   /* golden mode: characters real, shadows base */
    free(out);
    Mem swapped[14];
    memcpy(swapped, m, sizeof m);
    swapped[3] = m[4]; swapped[4] = m[3];                                          /* members out of order */
    total = kind1(pack, swapped, 14);
    CHECK(p4_golden_title_to_ps2(pack, total, base, sizeof base, 1, &out, &out_size, reason, sizeof reason) && !out && strstr(reason, "in order"));
    memset(amd[2] + 8, 'X', 4);                                                    /* not an AMD */
    total = kind1(pack, m, 14);
    CHECK(p4_golden_title_to_ps2(pack, total, base, sizeof base, 1, &out, &out_size, reason, sizeof reason) && strstr(reason, "AMD"));
    memcpy(amd[2], magic, 18);
    total = kind1(pack, m, 14);
    CHECK(p4_golden_title_to_ps2(pack, total, other, sizeof other, 1, &out, &out_size, reason, sizeof reason) && strstr(reason, "base model"));
    return 0;
}
static int test_field_data(void)
{
    static const char *const smap[30] = {"smap01.tmx", "smap02.tmx", "smap02_01.tmx", "smap02_02.tmx", "smap03.tmx", "smap04.tmx", "smap05.tmx", "smap06.tmx", "smap07.tmx", "smap08.tmx",
        "smap09.tmx", "smap09_01.tmx", "smap09_02.tmx", "smap10.tmx", "smap10_01.tmx", "smap10_02.tmx", "smap11.tmx", "smap11_01.tmx", "smap11_02.tmx", "smap12.tmx", "smap12_01.tmx",
        "smap12_02.tmx", "smap13.tmx", "smap13_01.tmx", "smap13_02.tmx", "smap13_03.tmx", "smap14.tmx", "smap14_01.tmx", "smap14_02.tmx", "smap14_03.tmx"};
    static uint8_t tex[30][0x80 + 1024], pak[1 << 16];
    const char *names[64]; const uint8_t *payload[64]; uint32_t sizes[64]; size_t end;
    uint8_t *out; size_t out_size, total; char reason[200]; Mem m[30];
    for (unsigned i = 0; i < 30; ++i) m[i] = (Mem){smap[i], tex[i], tmx4(tex[i], i & 1 ? 64 : 32, 32, 0)};
    total = pak2(pak, m, 30);
    CHECK(!p4_golden_fld_smap_to_ps2(pak, total, &out, &out_size, reason, sizeof reason));
    CHECK(walk(out, out_size, names, payload, sizes, &end) == 30 && end == out_size);
    for (unsigned i = 0; i < 30; ++i) CHECK(!strcmp(names[i], smap[i]) && sizes[i] == m[i].size && !memcmp(payload[i], tex[i], sizes[i]));
    free(out);
    tex[5][2] = 1;                                                                 /* a doubled-flag member is not a plain TMX0 */
    total = pak2(pak, m, 30);
    CHECK(p4_golden_fld_smap_to_ps2(pak, total, &out, &out_size, reason, sizeof reason) && strstr(reason, "plain"));
    tex[5][2] = 0;
    total = pak2(pak, m + 1, 29);
    CHECK(p4_golden_fld_smap_to_ps2(pak, total, &out, &out_size, reason, sizeof reason) && strstr(reason, "30"));
    /* FLD_EFFECT.BIN: the first two members, byte for byte */
    static uint8_t a[300], b[200], c[100], pack[1 << 12];
    memset(a, 1, sizeof a); memset(b, 2, sizeof b); memset(c, 3, sizeof c);
    Mem e[3] = {{"ENCONT_N.EPL", a, sizeof a}, {"F_HAKEN.EPL", b, sizeof b}, {"P_HAKEN.EPL", c, sizeof c}};
    total = kind1(pack, e, 3);
    CHECK(!p4_golden_fld_effect_to_ps2(pack, total, &out, &out_size, reason, sizeof reason));
    CHECK(walk(out, out_size, names, payload, sizes, &end) == 2 && end == out_size && !strcmp(names[1], "F_HAKEN.EPL") && sizes[0] == 300 && sizes[1] == 200 && !memcmp(payload[0], a, 300));
    free(out);
    total = kind1(pack, e, 2);
    CHECK(p4_golden_fld_effect_to_ps2(pack, total, &out, &out_size, reason, sizeof reason) && strstr(reason, "three"));
    return 0;
}
/* a one-texture SPR0 with an 8-bit doubled texture (w x h pixels, flag 1) and `sprites` entries */
static size_t doubled_spr(uint8_t *p, unsigned w, unsigned h, unsigned sprites)
{
    size_t sprites_at = 0x20 + 8u * (1 + sprites), pos = (sprites_at + 0x80u * sprites + 63) / 64 * 64, tsize = 0x40 + 0x400 + (size_t)w * h;
    memset(p, 0, pos + tsize);
    memcpy(p + 8, "SPR0", 4); w32(p, 1); w32(p + 0x0C, 0x20); w32(p + 0x10, (uint32_t)(pos + tsize - 4));
    w16(p + 0x14, 1); w16(p + 0x16, sprites); w32(p + 0x18, 0x20); w32(p + 0x1C, 0x28);
    w32(p + 0x24, (uint32_t)pos);
    uint8_t *t = p + pos;
    w16(t, 2); w16(t + 2, 1); w32(t + 4, (uint32_t)tsize); memcpy(t + 8, "TMX0", 4); w16(t + 0x10, 1); w16(t + 0x12, w); w16(t + 0x14, h); w16(t + 0x16, 0x13);
    for (unsigned y = 0; y < h; ++y) for (unsigned x = 0; x < w; ++x) t[0x440 + (size_t)y * w + x] = (uint8_t)(x * 7 + y);
    for (unsigned i = 0; i < sprites; ++i) {
        size_t e = sprites_at + 0x80u * i;
        w32(p + 0x28 + 8u * i + 4, (uint32_t)e);
        w32(p + e + 0x14, 0); w32(p + e + 0x18, 4 + i); w32(p + e + 0x54, 1); w32(p + e + 0x58, 2 + i); w32(p + e + 0x5C, 15); w32(p + e + 0x60, 14);
    }
    return pos + tsize;
}
static int test_maps(void)
{
    static const char *const area[6] = {"l_map_s_dou.spr", "l_map_s_inaba.spr", "l_map_s_jyu.spr", "l_map_s_same.spr", "l_map_s_yaso.spr", "l_map_s_okina.spr"};
    static uint8_t spr[6][4096], pak[1 << 15];
    const char *names[64]; const uint8_t *payload[64]; uint32_t sizes[64]; size_t end;
    uint8_t *out; size_t out_size, total; char reason[200]; Mem m[6];
    for (unsigned i = 0; i < 6; ++i) m[i] = (Mem){area[i], spr[i], doubled_spr(spr[i], 16, 16, 2)};
    total = pak2(pak, m + 0, 6);
    CHECK(!p4_golden_lmap_area_to_ps2(pak, total, &out, &out_size, reason, sizeof reason));
    CHECK(walk(out, out_size, names, payload, sizes, &end) == 5 && end == out_size && !strcmp(names[0], "l_map_s_dou.spr") && !strcmp(names[4], "l_map_s_yaso.spr"));
    const uint8_t *o = payload[0];
    uint32_t at = r32(o + 0x24);
    CHECK(!memcmp(o + 8, "SPR0", 4) && o[0x14] == 1 && o[0x16] == 2 && at % 64 == 0 && sizes[0] == at + 0x40 + 0x400 + 64 && r32(o + 0x10) == sizes[0] - 4);
    CHECK(o[at + 2] == 0 && o[at + 3] == 0 && r32(o + at + 4) == 0x40 + 0x400 + 64 && o[at + 0x12] == 8 && o[at + 0x14] == 8 && o[at + 0x16] == 0x13);
    CHECK(o[at + 0x440] == 0 && o[at + 0x441] == 14 && o[at + 0x448] == 2 && o[at + 0x449] == 16);     /* every other pixel of every other row */
    uint32_t e1 = r32(o + 0x28 + 8 + 4);
    CHECK(r32(o + e1 + 0x18) == 5 && r32(o + e1 + 0x5C) == 15);                    /* the sprite entries are Golden's, unchanged */
    free(out);
    spr[1][2 + (r32(spr[1] + 0x24))] = 0;                                          /* the texture of one member is not doubled */
    total = pak2(pak, m, 6);
    CHECK(p4_golden_lmap_area_to_ps2(pak, total, &out, &out_size, reason, sizeof reason) && strstr(reason, "doubled"));
    total = pak2(pak, m + 1, 5);
    CHECK(p4_golden_lmap_area_to_ps2(pak, total, &out, &out_size, reason, sizeof reason) && strstr(reason, "missing"));
    /* the mini map shell: PS2 table shape, 17,648 bytes, the PS2 sprite rectangles */
    CHECK(!p4_golden_minimap_shell(&out, &out_size));
    CHECK(out_size == 17648 && !memcmp(out + 8, "SPR0", 4) && out[0x14] == 3 && out[0x16] == 14 && r32(out + 0x10) == out_size - 4);
    uint32_t sp = r32(out + 0x20 + 8 * (3 + 5) + 4);
    CHECK(r32(out + sp + 0x14) == 1 && r32(out + sp + 0x18) == 4 && r32(out + sp + 0x54) == 44 && r32(out + sp + 0x58) == 42 && r32(out + sp + 0x5C) == 63 && r32(out + sp + 0x60) == 59);
    uint32_t t1 = r32(out + 0x20 + 8 + 4);
    CHECK(out[t1] == 2 && !memcmp(out + t1 + 8, "TMX0", 4) && out[t1 + 0x12] == 64 && out[t1 + 0x16] == 0x13 && r32(out + t1 + 4) == 0x40 + 0x400 + 4096);
    free(out);
    return 0;
}
/* PCM -> PS2 ADX (BGM): an independent reference decoder (the ADX predictor formula of src/cri/cri_glue.c) round-trips synthetic tones. */
#include <math.h>
static uint32_t be32r(const uint8_t *p) { return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3]; }
static int adx_ref_decode(const uint8_t *adx, size_t size, int16_t *pcm, uint32_t frames, unsigned channels, unsigned rate)
{
    float s2 = sqrtf(2.0f), a = s2 - cosf(((float)500 * 0x1.921fb4p+2f) / (float)rate), k = s2 - 1.0f, b = (a - sqrtf((a + k) * (a - k))) / k;
    int c1 = (int16_t)(int32_t)((b + b) * 4096.0f), c2 = (int16_t)(int32_t)(-b * b * 4096.0f);
    size_t head = (size_t)(adx[2] << 8 | adx[3]) + 4;
    uint32_t blocks = (frames + 31) / 32;
    if (size < head + (size_t)blocks * 18 * channels) return -1;
    for (unsigned ch = 0; ch < channels; ++ch) {
        int s1 = 0, s0, sp2 = 0;
        for (uint32_t bl = 0; bl < blocks; ++bl) {
            const uint8_t *f = adx + head + ((size_t)bl * channels + ch) * 18;
            int scale = f[0] << 8 | f[1];
            for (unsigned i = 0; i < 32; ++i) {
                int nib = (f[2 + i / 2] >> (i & 1 ? 0 : 4)) & 15;
                if (nib > 7) nib -= 16;
                s0 = nib * scale + ((c1 * s1 + c2 * sp2) >> 12);
                s0 = s0 < -32768 ? -32768 : s0 > 32767 ? 32767 : s0;
                sp2 = s1; s1 = s0;
                if (bl * 32 + i < frames) pcm[(size_t)(bl * 32 + i) * channels + ch] = (int16_t)s0;
            }
        }
    }
    return 0;
}
static int test_adx(void)
{
    enum { N = 48000, RATE = 48000 };
    static int16_t src[N * 2], dec[N * 2];
    uint8_t *out = NULL; size_t out_size = 0; char reason[160];
    for (int i = 0; i < N; ++i) {
        src[i * 2] = (int16_t)(12000.0 * sin(2 * 3.14159265358979 * 440.0 * i / RATE) + 3000.0 * sin(2 * 3.14159265358979 * 3300.0 * i / RATE));
        src[i * 2 + 1] = (int16_t)(9000.0 * sin(2 * 3.14159265358979 * 220.0 * i / RATE));
    }
    CHECK(!p4_golden_pcm_to_adx(src, N, RATE, 2, 1, 1000, 40000, &out, &out_size, reason, sizeof reason));
    CHECK(out[0] == 0x80 && out[1] == 0 && out[4] == 3 && out[5] == 18 && out[6] == 4 && out[7] == 2 && be32r(out + 8) == RATE && be32r(out + 12) == N && out[18] == 4);
    size_t head = (size_t)(out[2] << 8 | out[3]) + 4;
    CHECK(head == 0x40 && !memcmp(out + head - 6, "(c)CRI", 6));
    CHECK(out[34] == 0 && out[35] == 1 && be32r(out + 40) == 992 && be32r(out + 48) == 40000);         /* loop block, frame aligned */
    CHECK(be32r(out + 44) == head + 31 * 36 && be32r(out + 52) == head + 1250 * 36);
    CHECK(out_size >= head + 1500u * 36 && out[head + 1500 * 36] == 0x80 && out[head + 1500 * 36 + 1] == 1);          /* end marker */
    CHECK(!adx_ref_decode(out, out_size, dec, N, 2, RATE));
    double sig = 0, err = 0;
    for (int i = 2000; i < N * 2; ++i) { double d = (double)dec[i] - src[i]; sig += (double)src[i] * src[i]; err += d * d; }
    CHECK(sig / err > 300.0);                                                      /* SNR above 25 dB on a tone with a high partial */
    free(out);
    /* the incremental encoder gives the same bytes whatever the chunking; a short input is padded with silence */
    {
        uint8_t *whole = NULL, *parts = NULL; size_t whole_size = 0, parts_size = 0;
        CHECK(!p4_golden_pcm_to_adx(src, N, RATE, 2, 1, 1000, 40000, &whole, &whole_size, reason, sizeof reason));
        P4GoldenAdxEnc *enc = p4_golden_adx_enc_begin(N, RATE, 2, 1, 1000, 40000, reason, sizeof reason);
        CHECK(enc != NULL);
        for (uint32_t at = 0, step = 1; at < N; ) { uint32_t n = N - at < step ? N - at : step; CHECK(!p4_golden_adx_enc_push(enc, src + (size_t)at * 2, n)); at += n; step = step * 3 + 1; if (step > 4999) step = 7; }
        CHECK(!p4_golden_adx_enc_end(enc, &parts, &parts_size));
        CHECK(parts_size == whole_size && !memcmp(parts, whole, whole_size));
        enc = p4_golden_adx_enc_begin(N, RATE, 2, 0, 0, 0, reason, sizeof reason);
        CHECK(enc && !p4_golden_adx_enc_push(enc, src, 100) && !p4_golden_adx_enc_end(enc, &out, &out_size) && out_size == whole_size);
        CHECK(out[0x40 + 40 * 36] == 0 && out[0x40 + 40 * 36 + 1] == 0);   /* frames after the input are silent (scale 0) */
        CHECK(p4_golden_adx_enc_push(NULL, src, 1) && !p4_golden_adx_enc_begin(N, RATE, 3, 0, 0, 0, reason, sizeof reason));
        free(whole); free(parts); free(out);
    }
    /* mono, silence, a clipped square, bad input */
    static int16_t mono[4000];
    CHECK(!p4_golden_pcm_to_adx(mono, 4000, 24000, 1, 0, 0, 0, &out, &out_size, reason, sizeof reason) && out[7] == 1 && out[head + 18] == 0 && out[head + 19] == 0);
    free(out);
    for (int i = 0; i < 4000; ++i) mono[i] = (i / 50) & 1 ? 32767 : -32768;
    CHECK(!p4_golden_pcm_to_adx(mono, 4000, 24000, 1, 0, 0, 0, &out, &out_size, reason, sizeof reason));
    CHECK(!adx_ref_decode(out, out_size, dec, 4000, 1, 24000));
    for (int i = 100; i < 4000; ++i) if (abs(dec[i] - mono[i]) > 20000) { CHECK(0); }
    free(out);
    CHECK(p4_golden_pcm_to_adx(src, N, 100, 2, 0, 0, 0, &out, &out_size, reason, sizeof reason) && out == NULL);
    CHECK(p4_golden_pcm_to_adx(src, N, RATE, 2, 1, 500, 500, &out, &out_size, reason, sizeof reason) && strstr(reason, "loop"));
    return 0;
}
/* The field route: ENV/CMR converters, the P00 pack (member lookup by name, the +900 ENV alias), the empty P01 stand-in and the PM safe-as-is check; synthetic data only. */
static void be_put(uint8_t *p, uint32_t v) { w32(p, v); }
static uint8_t *make_env(size_t size, uint32_t version, uint8_t tag)
{
    uint8_t *e = calloc(1, size);
    w32(e, 0x23456789); w32(e + 4, version);
    for (size_t i = 8; i < size; ++i) e[i] = (uint8_t)(tag + i);
    return e;
}
static const uint8_t *kind1_find(const uint8_t *pack, size_t size, const char *name, size_t *member_size)
{
    size_t at = 0;
    while (at + 0x100 <= size && pack[at]) {
        uint32_t n = r32(pack + at + 0xFC);
        if (!strcmp((const char *)pack + at, name)) { *member_size = n; return pack + at + 0x100; }
        at += 0x100 + (n + 63) / 64 * 64;
    }
    return NULL;
}
static uint8_t *pm_file(int kind, uint32_t variant, uint32_t code, uint32_t esize, uint32_t count, size_t size)
{
    uint8_t *f = calloc(1, size);
    memcpy(f + 8, kind == 1 ? "PMD1" : kind == 2 ? "PMD2" : "PMD3", 4);
    w32(f + 4, (uint32_t)size); w32(f + 0x10, 1); w32(f + 0x14, variant);
    w32(f + 0x20, code); w32(f + 0x24, esize); w32(f + 0x28, count); w32(f + 0x2C, 0x30);
    return f;
}
static int test_field(void)
{
    char reason[200];
    uint8_t out[1024], *pack = NULL;
    size_t pack_size = 0, msize = 0;
    unsigned converted = 0;
    /* ENV: bytes 0..0x293 and 0x374..0x37B kept, version 0x10008, the PS2 fog block zero, the rest dropped */
    uint8_t *env = make_env(1504, 0x10014, 1);
    CHECK(!p4_golden_env_to_ps2(env, 1504, out, reason, sizeof reason));
    CHECK(r32(out) == 0x23456789 && r32(out + 4) == 0x10008 && !memcmp(out + 8, env + 8, 0x294 - 8) && !memcmp(out + 0x374, env + 0x374, 8));
    for (unsigned i = 0x294; i < 0x374; ++i) CHECK(out[i] == 0);
    for (unsigned i = 0x37C; i < 1024; ++i) CHECK(out[i] == 0);
    env[0] ^= 1;
    CHECK(p4_golden_env_to_ps2(env, 1504, out, reason, sizeof reason) && strstr(reason, "magic"));
    env[0] ^= 1; w32(env + 4, 0x10015);
    CHECK(p4_golden_env_to_ps2(env, 1504, out, reason, sizeof reason));
    CHECK(p4_golden_env_to_ps2(env, 0x37B, out, reason, sizeof reason) && strstr(reason, "shorter"));
    /* CMR: the first 0x250 bytes, padded to 1,024 */
    uint8_t cmr[608];
    memset(cmr, 7, sizeof cmr); w32(cmr, 0x34567890); w32(cmr + 4, 0x10002);
    CHECK(!p4_golden_cmr_to_ps2(cmr, sizeof cmr, out, reason, sizeof reason) && !memcmp(out, cmr, 0x250) && out[0x250] == 0 && out[1023] == 0);
    w32(cmr + 4, 0x10003);
    CHECK(p4_golden_cmr_to_ps2(cmr, sizeof cmr, out, reason, sizeof reason));
    w32(cmr + 4, 0x10002);
    /* P00 of field 8_003: ENV states 3 and 803 (no 903), a CMR, an FBN and the script by name; Golden-only members stay */
    uint8_t *env3 = make_env(1504, 0x10014, 3), *env803 = make_env(1504, 0x10014, 9);
    uint8_t fbn[512], script[300], bad_env[64] = {0};
    memset(fbn, 4, sizeof fbn); memset(script, 5, sizeof script);
    Mem m[] = {{"f008.bf", script, sizeof script}, {"f008_003.CMR", cmr, sizeof cmr}, {"f008_003.ENV", env3, 1504}, {"f008_803.ENV", env803, 1504},
               {"f008_003_000.FBN", fbn, sizeof fbn}, {"h008_003.bin", fbn, 64}, {"f008_999.ENV", bad_env, sizeof bad_env}};
    uint8_t arc[8192];
    size_t arc_size = pak2(arc, m, 7);
    CHECK(!p4_golden_field_pack_to_ps2(arc, arc_size, 8, 3, &pack, &pack_size, &converted, reason, sizeof reason));
    CHECK(converted == 2 && pack_size % 64 == 0);
    const uint8_t *g = kind1_find(pack, pack_size, "f008_003.ENV", &msize);
    CHECK(g && msize == 1024 && r32(g + 4) == 0x10008 && g[0x294] == 0 && g[0x373] == 0 && g[0x20] == env3[0x20]);
    g = kind1_find(pack, pack_size, "f008_803.ENV", &msize);
    CHECK(g && msize == 1024 && g[0x294] == 0 && g[0x20] == env803[0x20]);
    g = kind1_find(pack, pack_size, "f008_903.ENV", &msize);
    CHECK(g && msize == 1024 && g[0x20] == env3[0x20]);                                /* +900 = the BASE state (Golden's resolver keeps it there; it ships no +900 member) */
    g = kind1_find(pack, pack_size, "f008_903.ENV", &msize);
    CHECK(g && !kind1_find(pack, pack_size, "f008_1003.ENV", &msize));
    CHECK(!kind1_find(pack, pack_size, "f008_103.ENV", &msize) && !kind1_find(pack, pack_size, "f008_999.ENV", &msize));
    g = kind1_find(pack, pack_size, "f008_003.CMR", &msize);
    CHECK(g && msize == 1024 && !memcmp(g, cmr, 0x250));
    g = kind1_find(pack, pack_size, "f008_003_000.FBN", &msize);
    CHECK(g && msize == 512 && !memcmp(g, fbn, 512));
    g = kind1_find(pack, pack_size, "f008.bf", &msize);
    CHECK(g && msize == 300 && g[0] == 5 && kind1_find(pack, pack_size, "h008_003.bin", &msize) && msize == 64);
    free(pack);
    /* a pack with an exact +900 member keeps it; without any ENV nothing is added */
    Mem only[] = {{"f008_003.CMR", cmr, sizeof cmr}};
    arc_size = pak2(arc, only, 1);
    CHECK(!p4_golden_field_pack_to_ps2(arc, arc_size, 8, 3, &pack, &pack_size, &converted, reason, sizeof reason) && converted == 0 && !kind1_find(pack, pack_size, "f008_903.ENV", &msize));
    free(pack);
    free(env3); free(env803); free(env);
    /* P01: one kind-1 member with the 12-byte empty extension chunk */
    CHECK(!p4_golden_p01_stand_in(8, 3, &pack, &pack_size, reason, sizeof reason));
    g = kind1_find(pack, pack_size, "f008_003.rws", &msize);
    g = kind1_find(pack, pack_size, "f008_003.rws", &msize);
    CHECK(g && msize == 12 && r32(g) == 3 && r32(g + 4) == 0 && r32(g + 8) == 0x1C020037);
    CHECK(pack_size == 0x100 + 0x40 + 0x100);
    free(pack);
    /* P01 with the camera spline: chunk 0x0C (header 0x28 bytes: n at +0x20, kind 1 at +0x24, then n x 3 floats) before the extension chunk */
    {
        static const float keys[3][3] = {{1530.25f, 546.5f, 1572.0f}, {680.0f, 482.75f, -11.5f}, {634.75f, 197.875f, -5346.5f}};
        CHECK(!p4_golden_p01_stand_in_camera(8, 2, keys, 3, &pack, &pack_size, reason, sizeof reason));
        g = kind1_find(pack, pack_size, "f008_002.rws", &msize);
        CHECK(g && msize == 12 + 0x28 + 36 + 12 && r32(g) == 0x0C && r32(g + 4) == 0x28 + 36 && r32(g + 8) == 0x1C020037);
        CHECK(r32(g + 12 + 0x20) == 3 && r32(g + 12 + 0x24) == 1 && !memcmp(g + 12 + 0x28, keys, sizeof keys));
        for (unsigned i = 0; i < 0x20; ++i) CHECK(g[12 + i] == 0);
        CHECK(r32(g + 12 + 0x28 + 36) == 3 && r32(g + 12 + 0x28 + 36 + 4) == 0 && r32(g + 12 + 0x28 + 36 + 8) == 0x1C020037);
        free(pack);
        CHECK(p4_golden_p01_stand_in_camera(8, 2, keys, 33, &pack, &pack_size, reason, sizeof reason) && strstr(reason, "32"));
        { float out_keys[32][3]; unsigned out_count = 7; CHECK(p4_golden_spline_from_amd((const uint8_t *)"CHNKnope", 8, out_keys, 32, &out_count, reason, sizeof reason) && out_count == 7); }   /* not an AMD: refused, nothing written */
    }
    /* P01 of a dungeon floor: one empty stream per part number 1..14 (band A: the floor's own parts; band B: the parts of major - 20) plus the member of its own name */
    CHECK(!p4_golden_p01_stand_in(48, 0, &pack, &pack_size, reason, sizeof reason));
    for (unsigned part = 1; part <= 14; ++part) {
        char nm[32];
        snprintf(nm, sizeof nm, "f048_%03u.rws", part);
        g = kind1_find(pack, pack_size, nm, &msize);
        CHECK(g && msize == 12 && r32(g) == 3);
    }
    CHECK(kind1_find(pack, pack_size, "f048_000.rws", &msize));
    free(pack);
    CHECK(!p4_golden_p01_stand_in(68, 1, &pack, &pack_size, reason, sizeof reason));
    CHECK(kind1_find(pack, pack_size, "f048_014.rws", &msize) && kind1_find(pack, pack_size, "f068_001.rws", &msize) && !kind1_find(pack, pack_size, "f068_002.rws", &msize));
    free(pack);
    /* PM: safe files pass; a wrong magic, variant, unknown code, element size and a block past the end are refused by name */
    uint8_t *pm = pm_file(1, 3, 1, 32, 2, 0x100);
    CHECK(!p4_golden_pm_check(1, pm, 0x100, reason, sizeof reason));
    CHECK(p4_golden_pm_check(2, pm, 0x100, reason, sizeof reason) && strstr(reason, "magic"));
    w32(pm + 0x14, 4);
    CHECK(p4_golden_pm_check(1, pm, 0x100, reason, sizeof reason) && strstr(reason, "variant"));
    w32(pm + 0x14, 3); w32(pm + 0x20, 99);
    CHECK(p4_golden_pm_check(1, pm, 0x100, reason, sizeof reason) && strstr(reason, "vocabulary"));
    w32(pm + 0x20, 1); w32(pm + 0x24, 31);
    CHECK(p4_golden_pm_check(1, pm, 0x100, reason, sizeof reason) && strstr(reason, "element size"));
    w32(pm + 0x24, 32); w32(pm + 0x28, 100);
    CHECK(p4_golden_pm_check(1, pm, 0x100, reason, sizeof reason) && strstr(reason, "past the end"));
    w32(pm + 0x28, 2); w32(pm + 0x10, 1000);
    CHECK(p4_golden_pm_check(1, pm, 0x100, reason, sizeof reason) && strstr(reason, "table"));
    CHECK(p4_golden_pm_check(1, pm, 0x10, reason, sizeof reason) && p4_golden_pm_check(4, pm, 0x100, reason, sizeof reason));
    free(pm);
    uint8_t *pm3 = pm_file(3, 12, 4, 60, 1, 0x100);
    CHECK(!p4_golden_pm_check(3, pm3, 0x100, reason, sizeof reason));
    free(pm3);
    return 0;
}
/* Golden's ENV state resolver (golden_env_state of the field ENV/CMR spec, section 7): spot vectors from the spec text and a hash over the whole input domain
 * that the pure-Python reference (golden_env_state in tests/golden_field_convert.py of the RE entry) computes (949,440 inputs, FNV-1a over the int32 results). */
static int test_env_state(void)
{
    /* base state, then the period offsets; conditions 5 and 7 are Golden's own; flag 0x8A keeps the base state for conditions 1/3/4 (no +900) */
    CHECK(p4_golden_env_state(8, 3, 0, 4, 0, 0, 0, -1) == 3);
    CHECK(p4_golden_env_state(2, 3, 0, 4, 0, 0, 0, -1) == 103 && p4_golden_env_state(2, 3, 0, 5, 0, 0, 0, -1) == 203);
    CHECK(p4_golden_env_state(2, 3, 1, 0, 0, 0, 0, -1) == 603 && p4_golden_env_state(2, 3, 1, 5, 0, 0, 0, -1) == 703);
    CHECK(p4_golden_env_state(2, 3, 2, 0, 0, 0, 0, -1) == 403 && p4_golden_env_state(2, 3, 2, 5, 0, 0, 0, -1) == 503);
    CHECK(p4_golden_env_state(2, 3, 2, 0, 0, 1, 0, -1) == 653 && p4_golden_env_state(2, 3, 2, 5, 0, 1, 0, -1) == 753);
    CHECK(p4_golden_env_state(2, 3, 3, 0, 0, 0, 0, -1) == 653);
    CHECK(p4_golden_env_state(2, 3, 5, 3, 0, 0, 0, -1) == 453);
    CHECK(p4_golden_env_state(2, 3, 7, 0, 0, 0, 0, -1) == 153 && p4_golden_env_state(2, 3, 7, 5, 0, 0, 0, -1) == 253);
    CHECK(p4_golden_env_state(2, 3, 0, 0, 1, 0, 0, -1) == 803 && p4_golden_env_state(2, 3, 2, 5, 1, 0, 0, -1) == 813);
    CHECK(p4_golden_env_state(2, 3, 1, 0, 1, 0, 0, -1) == 3 && p4_golden_env_state(2, 3, 4, 0, 1, 0, 0, -1) == 3);
    /* kind 8 state 5, winter renames, kind 0x1C, the 0x14..0x27 band, a room band */
    CHECK(p4_golden_env_state(8, 5, 0, 0, 0, 0, 0, -1) == 5 && p4_golden_env_state(8, 5, 0, 5, 0, 0, 0, -1) == 205);
    CHECK(p4_golden_env_state(8, 5, 0, 0, 0, 1, 0, -1) == 655 && p4_golden_env_state(8, 5, 0, 5, 0, 1, 0, -1) == 755);
    CHECK(p4_golden_env_state(1, 2, 0, 4, 0, 1, 0, -1) == 101 && p4_golden_env_state(1, 2, 0, 4, 0, 0, 0, -1) == 102);
    CHECK(p4_golden_env_state(0x1C, 2, 0, 0, 0, 0, 0, -1) == 2 && p4_golden_env_state(0x1C, 2, 0, 0, 0, 0, 1, -1) == 3);
    CHECK(p4_golden_env_state(0x14, 7, 1, 5, 0, 0, 0, 55) == 7 && p4_golden_env_state(2, 3, 1, 5, 0, 0, 0, 55) == 55);
    uint32_t h = 0x811C9DC5u;
    unsigned long n = 0;
    for (int kind = 0; kind < 0x2A + 1; ++kind)
        for (int state = 0; state < 0x17; ++state)
            for (int cond = -1; cond < 9; ++cond)
                for (int period = 0; period < 6; ++period)
                    for (int f = 0; f < 8; ++f)
                        for (int band = 0; band < 2; ++band) {
                            int32_t v = p4_golden_env_state(kind == 0x2A ? 100 : kind, state, cond, period, f >> 2 & 1, f >> 1 & 1, f & 1, band ? 77 : -1);
                            for (int b = 0; b < 4; ++b) h = (h ^ ((uint32_t)v >> (8 * b) & 0xFF)) * 0x01000193u;
                            ++n;
                        }
    CHECK(n == 949440 && h == 0x9075d569u);
    return 0;
}
/* model/pack/NAME.pac: Golden's PAK v2 {sound, AMD} -> the PS2 kind-1 archive {AMD, empty sound bank} */
static int test_pac(void)
{
    static uint8_t se[300], amd[500], pak[1 << 12];
    const char *names[64]; const uint8_t *payload[64]; uint32_t sizes[64]; size_t end;
    uint8_t *out; size_t out_size, total; char reason[200];
    memset(se, 7, sizeof se); memset(amd, 9, sizeof amd); memcpy(amd, "CHNK", 4);
    Mem m[2] = {{"bc001.se", se, sizeof se}, {"bc001.AMD", amd, sizeof amd}};
    total = pak2(pak, m, 2);
    CHECK(!p4_golden_pac_to_ps2(pak, total, &out, &out_size, reason, sizeof reason));
    CHECK(walk(out, out_size, names, payload, sizes, &end) == 2 && end == out_size);
    CHECK(!strcmp(names[0], "bc001.AMD") && sizes[0] == sizeof amd && !memcmp(payload[0], amd, sizeof amd));
    CHECK(sizes[1] == 3 * 0x100);                                                  /* three empty bank headers (size 0 at +0xFC) */
    for (unsigned i = 0; i < 3 * 0x100; ++i) CHECK(!payload[1][i]);
    free(out);
    Mem only[1] = {{"bc005.AMD", amd, sizeof amd}};                                /* bc005.pac holds only the AMD */
    total = pak2(pak, only, 1);
    CHECK(!p4_golden_pac_to_ps2(pak, total, &out, &out_size, reason, sizeof reason));
    CHECK(walk(out, out_size, names, payload, sizes, &end) == 2 && sizes[0] == sizeof amd);
    free(out);
    Mem none[1] = {{"bc001.se", se, sizeof se}};
    total = pak2(pak, none, 1);
    CHECK(p4_golden_pac_to_ps2(pak, total, &out, &out_size, reason, sizeof reason) && strstr(reason, "AMD"));
    {   /* BR_MSG.BIN: the two message banks of simple_w.arc, in order */
        static uint8_t spr[200], b0[100], b1[60];
        memset(b0, 4, sizeof b0); memset(b1, 5, sizeof b1);
        Mem r[4] = {{"result01x2.spr", spr, sizeof spr}, {"chara_rslt_wntrx2.spr", spr, sizeof spr}, {"sysmsg0_br.bmd", b0, sizeof b0}, {"sysmsg1_br.bmd", b1, sizeof b1}};
        total = pak2(pak, r, 4);
        CHECK(!p4_golden_br_msg_to_ps2(pak, total, &out, &out_size, reason, sizeof reason));
        CHECK(walk(out, out_size, names, payload, sizes, &end) == 2 && !strcmp(names[0], "sysmsg0_br.bmd") && sizes[0] == 100 && sizes[1] == 60 && !memcmp(payload[1], b1, 60));
        free(out);
        total = pak2(pak, r, 3);
        CHECK(p4_golden_br_msg_to_ps2(pak, total, &out, &out_size, reason, sizeof reason) && strstr(reason, "two"));
    }
    amd[0] = 'X';
    total = pak2(pak, m, 2);
    CHECK(p4_golden_pac_to_ps2(pak, total, &out, &out_size, reason, sizeof reason) && strstr(reason, "Golden model"));
    return 0;
}
/* A Golden-style SPR0: one 4-bit TMX0 (tw x th, doubled flag 1, white palette with an alpha ramp) and `sprites` records whose rectangles (words +0x54..+0x60, half-resolution units) are given; plane = one nibble per pixel. */
static size_t gold_spr(uint8_t *out, uint32_t tw, uint32_t th, unsigned sprites, const uint32_t (*rects)[4], const uint8_t *plane)
{
    size_t sprites_at = 0x20 + 8u * (1 + sprites), pos = (sprites_at + 0x80u * sprites + 15) / 16 * 16, tmx = 0x40 + 0x40 + (size_t)tw * th / 2;
    memset(out, 0, pos + tmx);
    memcpy(out + 8, "SPR0", 4);
    w16(out + 0x14, 1); w16(out + 0x16, sprites);
    w32(out + 0x24, (uint32_t)pos);
    for (unsigned i = 0; i < sprites; ++i) {
        size_t at = sprites_at + 0x80u * i;
        w32(out + 0x20 + 8 * (1 + i) + 4, (uint32_t)at);
        for (unsigned k = 0; k < 4; ++k) w32(out + at + 0x54 + 4 * k, rects[i][k]);
    }
    uint8_t *t = out + pos;
    t[0] = 2; w16(t + 2, 1); w32(t + 4, (uint32_t)tmx); memcpy(t + 8, "TMX0", 4);
    w16(t + 0x10, 1); w16(t + 0x12, tw); w16(t + 0x14, th); w16(t + 0x16, 0x14);
    for (unsigned i = 0; i < 16; ++i) { t[0x40 + 4 * i] = t[0x41 + 4 * i] = t[0x42 + 4 * i] = 0xFF; t[0x43 + 4 * i] = (uint8_t)((i * 128 + 7) / 15); }
    for (size_t i = 0; i < (size_t)tw * th / 2; ++i) t[0x80 + i] = (uint8_t)(plane[2 * i] | plane[2 * i + 1] << 4);
    return pos + tmx;
}
/* the nibble at (x, y) of the 256-wide 4-bit texture of a PS2 SPR0 member */
static unsigned ps2_nibble(const uint8_t *spr, unsigned x, unsigned y)
{
    const uint8_t *t = spr + r32(spr + 0x24);
    uint8_t b = t[0x80 + ((size_t)y * 256 + x) / 2];
    return x & 1 ? b >> 4 : b & 15;
}
/* BATTLE/RESULT/SIMPLE_W.BIN / SIMPLE_S.BIN from Golden's simple_w/s.arc: the PS2 shapes with Golden's alpha resampled into the PS2 rectangles */
static int test_result_simple(void)
{
    static uint8_t plane0[512 * 512], plane1[1024 * 1024], s0[512 * 512 / 2 + 0x2000], s1[1024 * 1024 / 2 + 0x2000], pak[1 << 20], bmd[8];
    static const uint32_t rects0[24][4] = {{0}, {2, 2, 76, 76}, {78, 2, 152, 76}, {154, 2, 228, 76}, {0}, {2, 78, 77, 102}, {2, 110, 140, 134}, {86, 78, 176, 101}, {0}, {192, 157, 248, 177},
                                           {192, 179, 250, 199}, {0}, {178, 78, 248, 112}, {178, 113, 224, 153}, {0}, {0, 0, 586, 544}, {0, 0, 44, 544}, {0}, {0, 0, 4, 544}, {0, 0, 6, 544},
                                           {0, 0, 8, 544}, {0, 0, 750, 754}, {0}, {1, 157, 191, 189}};
    static const uint32_t rects1[2][4] = {{0, 0, 334, 508}, {434, 154, 512, 510}};
    const char *names[64]; const uint8_t *payload[64]; uint32_t sizes[64]; size_t end;
    uint8_t *out; size_t out_size, total; char reason[200];
    memset(plane0, 0, sizeof plane0); memset(plane1, 0, sizeof plane1);
    for (unsigned y = 220; y < 268; ++y) for (unsigned x = 4; x < 280; ++x) plane0[y * 512 + x] = 15;      /* Golden sprite 6 (MONEY) fully opaque */
    for (unsigned y = 0; y < 1016; ++y) for (unsigned x = 0; x < 668; ++x) plane1[y * 1024 + x] = 15;   /* chara_rslt sprite 0 (the portrait) fully opaque */
    for (unsigned y = 878; y < 1020; ++y) for (unsigned x = 868; x < 1024; ++x) plane1[y * 1024 + x] = 15; /* the bottom 20 percent of the vertical 'Result' */
    size_t n0 = gold_spr(s0, 512, 512, 24, rects0, plane0), n1 = gold_spr(s1, 1024, 1024, 2, rects1, plane1);
    Mem m[4] = {{"result01x2.spr", s0, n0}, {"chara_rslt_wntrx2.spr", s1, n1}, {"sysmsg0_br.bmd", bmd, sizeof bmd}, {"sysmsg1_br.bmd", bmd, sizeof bmd}};
    total = pak2(pak, m, 4);
    CHECK(!p4_golden_result_simple_to_ps2(pak, total, 0, &out, &out_size, reason, sizeof reason));
    CHECK(out_size == 105024 && walk(out, out_size, names, payload, sizes, &end) == 3 && end == out_size);                 /* the PS2 file's size */
    CHECK(!strcmp(names[0], "reslt1.spr") && !strcmp(names[1], "reslt02.spr") && !strcmp(names[2], "reslt03.spr") && sizes[0] == 20096 && sizes[1] == 16832 && sizes[2] == 67072);
    CHECK(payload[0][0x14] == 1 && payload[0][0x16] == 26 && payload[1][0x16] == 2 && payload[2][0x16] == 10 && r32(payload[0] + 0x10) == 20096 - 4);
    uint32_t sprite24 = r32(payload[0] + 0x20 + 8 * (1 + 24) + 4), sprite12 = r32(payload[0] + 0x20 + 8 * (1 + 12) + 4);
    CHECK(r32(payload[0] + sprite24 + 0x18) == 4 && r32(payload[0] + sprite24 + 0x54) == 113 && r32(payload[0] + sprite24 + 0x5C) == 253 && r32(payload[0] + sprite24 + 0x60) == 55);
    CHECK(r32(payload[0] + sprite12 + 0x18) == 12 && r32(payload[0] + sprite12 + 0x5C) == 415 && r32(payload[0] + sprite12 + 0x60) == 448 && payload[0][sprite12 + 0x64] == 0x80);
    const uint8_t *tmx = payload[0] + r32(payload[0] + 0x24);
    CHECK(!memcmp(tmx + 8, "TMX0", 4) && tmx[0] == 2 && r32(tmx + 4) == 0x40 + 0x40 + 256 * 128 / 2 && tmx[0x12] == 0 && tmx[0x13] == 1 && tmx[0x14] == 128 && tmx[0x16] == 0x14);
    CHECK(tmx[0x40] == 0xFF && tmx[0x43] == 0 && tmx[0x40 + 60] == 0xFF && tmx[0x40 + 63] == 0x80 && tmx[0x40 + 4 * 8 + 3] == 0x44);   /* white, alpha ramp 0..0x80 */
    CHECK(ps2_nibble(payload[0], 1, 1) == 15 && ps2_nibble(payload[0], 96, 19) == 15 && ps2_nibble(payload[0], 60, 5) == 15);   /* MONEY rectangle (1,1,97,20): all opaque */
    CHECK(ps2_nibble(payload[0], 10, 25) == 0 && ps2_nibble(payload[0], 100, 5) == 0);                                       /* EXP rectangle (Golden sprite 5 clear) and outside stay clear */
    CHECK(ps2_nibble(payload[1], 2, 20) == 15 && ps2_nibble(payload[1], 100, 20) == 0 && ps2_nibble(payload[1], 200, 20) == 0);   /* 'Res': the vertical text's bottom turns to the left */
    CHECK(ps2_nibble(payload[1], 10, 90) == 0 && ps2_nibble(payload[1], 100, 90) == 0);                                      /* 'ult' (the top of the vertical text) is clear */
    CHECK(r32(payload[2] + 0x20 + 8 * (1 + 0) + 4) > 0 && ps2_nibble(payload[2], 100, 200) == 15 && ps2_nibble(payload[2], 100, 450) == 0 && ps2_nibble(payload[2], 0, 200) == 0);   /* the portrait fills (1,1,256,427) */
    free(out);
    CHECK(!p4_golden_result_simple_to_ps2(pak, total, 1, &out, &out_size, reason, sizeof reason) && out_size == 105024);
    walk(out, out_size, names, payload, sizes, &end);
    CHECK(!strcmp(names[2], "reslt04.spr"));
    free(out);
    total = pak2(pak, m + 1, 3);                                                      /* result01x2.spr missing */
    CHECK(p4_golden_result_simple_to_ps2(pak, total, 0, &out, &out_size, reason, sizeof reason) && strstr(reason, "missing") && !out);
    {   /* a texture that is not a TMX0, or not 4-bit, is refused */
        uint8_t keep = s0[r32(s0 + 0x24) + 8];
        s0[r32(s0 + 0x24) + 8] = 'X';
        total = pak2(pak, m, 4);
        CHECK(p4_golden_result_simple_to_ps2(pak, total, 0, &out, &out_size, reason, sizeof reason) && strstr(reason, "TMX0"));
        s0[r32(s0 + 0x24) + 8] = keep;
        w16(s0 + r32(s0 + 0x24) + 0x16, 0x13);
        total = pak2(pak, m, 4);
        CHECK(p4_golden_result_simple_to_ps2(pak, total, 0, &out, &out_size, reason, sizeof reason) && strstr(reason, "4-bit"));
    }
    return 0;
}
/* Shuffle Time: battle/result/shuffle.arc -> SHUFFLE_W/S.BIN (16 members by position), psc_basic.bin -> ten PS2-shaped members, SF_TIME00.SPR */
static int test_shuffle(void)
{
    static uint8_t arc[1 << 18], goodepl[0x2A0], badepl[0x2A0], bmd[3][64], psc[8 + 8 + 66624], member[0x2A0];
    static const char *const bmd_names[3] = {"btlShuffleMsg.bmd", "btlShuffleHelp.bmd", "btlShuffleHelp0.bmd"};
    const char *names[64]; const uint8_t *payload[64]; uint32_t sizes[64]; size_t end;
    uint8_t *out; size_t out_size, total, n_good, n_bad;
    unsigned empty = 0;
    char reason[200];
    n_good = epl(goodepl, 0, 210);
    n_bad = epl(badepl, 1, 211);                                                   /* a version the PS2 effect builder cannot build */
    for (unsigned i = 0; i < 3; ++i) { memset(bmd[i], 0, sizeof bmd[i]); w32(bmd[i], 7); w32(bmd[i] + 4, 40 + i); memcpy(bmd[i] + 8, "MSG1", 4); }   /* sizes 40, 41, 42 in a 64-byte member: Golden pads its banks */
    memset(psc, 0, sizeof psc);
    w32(psc, 100); w16(psc + 4, 1); w32(psc + 8, 16); w32(psc + 12, 66624);
    psc[16] = 2; w32(psc + 20, 66624); memcpy(psc + 24, "TMX0", 4); w16(psc + 16 + 0x10, 1); w16(psc + 16 + 0x12, 256); w16(psc + 16 + 0x14, 256); w16(psc + 16 + 0x16, 0x13); psc[16 + 0x40 + 0x400 + 5] = 77;
    (void)member;
    Mem m[14] = {{"SHUFF_01.EPL", goodepl, n_good}, {"SHUFF_02.EPL", badepl, n_bad}, {"SHUFF_03.EPL", goodepl, n_good}, {"SHUFF_04.EPL", goodepl, n_good}, {"SHUFF_05.EPL", goodepl, n_good}, {"SHUFF_06.EPL", goodepl, n_good},
                 {"SHUFF_09.EPL", goodepl, n_good}, {"sf_time01x2.spr", member, 16}, {bmd_names[0], bmd[0], sizeof bmd[0]}, {bmd_names[1], bmd[1], sizeof bmd[1]}, {bmd_names[2], bmd[2], sizeof bmd[2]},
                 {"psc_basic.bin", psc, sizeof psc}};
    total = pak2(arc, m, 12);
    CHECK(!p4_golden_shuffle_to_ps2(arc, total, &out, &out_size, &empty, reason, sizeof reason));
    CHECK(walk(out, out_size, names, payload, sizes, &end) == 16 && end == out_size);
    CHECK(empty == 3);                                                             /* SHU_02 (unbuildable), SHU_07 and SHU_08 (no Golden counterpart) */
    CHECK(strstr(names[0], "SHU_01.EPL") && sizes[0] == n_good && sizes[1] == 0x90 && sizes[6] == 0x90 && sizes[7] == 0x90);
    CHECK(!memcmp(payload[0], goodepl, n_good) && !memcmp(payload[8], goodepl, n_good));
    CHECK(strstr(names[9], "sf_time01.spr") && !memcmp(payload[9] + 8, "SPR0", 4) && payload[9][0x14] == 8 && payload[9][0x16] == 66);
    CHECK(payload[10][0x14] == 2 && payload[10][0x16] == 2 && payload[11][0x14] == 1 && payload[11][0x16] == 1);
    CHECK(sizes[12] == 40 && sizes[13] == 41 && sizes[14] == 42);                  /* the banks are cut to their record size */
    CHECK(strstr(names[15], "psc_basic.bin") && r32(payload[15]) == 100 && payload[15][4] == 10);
    {   /* psc_basic: slot 0 is Golden's member (the 256 x 256 8-bit shape matches), slot 2 (64 x 128) is a transparent shell */
        uint32_t off0 = r32(payload[15] + 8), off2 = r32(payload[15] + 8 + 16);
        CHECK(r32(payload[15] + 12) == 66624 && payload[15][off0 + 0x40 + 0x400 + 5] == 77);
        CHECK(r32(payload[15] + 12 + 16) == 9280 && payload[15][off2 + 0x16] == 0x13 && payload[15][off2 + 0x40 + 3] == 0);
    }
    free(out);
    CHECK(p4_golden_shuffle_to_ps2(arc, pak2(arc, m, 8), &out, &out_size, &empty, reason, sizeof reason) && strstr(reason, "message bank"));
    {   /* the card table needs the 100/<count> header */
        uint8_t bad[32] = {0};
        CHECK(p4_golden_psc_basic_to_ps2(bad, sizeof bad, &out, &out_size, reason, sizeof reason) && strstr(reason, "member table"));
    }
    CHECK(!p4_golden_sf_time00_to_ps2(&out, &out_size) && !memcmp(out + 8, "SPR0", 4) && out[0x14] == 1 && out[0x16] == 3);
    free(out);
    return 0;
}
/* Velvet Room: the community request bank rebuilt from a synthetic Golden bank, and the generated stand-in textures. */
static size_t synth_bank(uint8_t *b, const char *const *labels, unsigned count)
{
    /* disc form: header, directory, speaker header (no speakers), records {label[24], pages = 1, speaker, one page pointer, buffer length, text}, relocation stream */
    size_t at = 32 + 8 * (size_t)count + 16;
    memset(b, 0, 4096);
    w32(b, 7); memcpy(b + 8, "MSG1", 4); w32(b + 24, count); w16(b + 30, 2);
    for (unsigned i = 0; i < count; ++i) {
        uint8_t *r = b + at;
        w32(b + 32 + 8 * i, 0); w32(b + 32 + 8 * i + 4, (uint32_t)(at - 32));
        strcpy((char *)r, labels[i]);
        w16(r + 24, 1); w16(r + 26, 1);
        w32(r + 28, (uint32_t)(at + 36 - 32));               /* the page starts after the pointer table (1 word) and the buffer length word */
        w32(r + 32, 4);
        memcpy(r + 36, "AB\xF1\x21", 4);
        at += 40;
    }
    w32(b + 4, (uint32_t)at);
    return at;
}
static int test_velvet(void)
{
    static const char *const labels[9] = {"cmb_cmm_quest02", "cmb_cmm_quest03", "cmb_cmm_quest04", "cmb_cmm_quest05", "cmb_cmm_quest06", "cmb_cmm_quest07", "cmb_cmm_quest08", "cmb_cmm_quest09", "cmb_cmm_quest10"};
    static uint8_t src[4096];
    size_t n = synth_bank(src, labels, 9), out_size = 0;
    uint8_t *out = NULL;
    char reason[200];
    unsigned subs = 9;
    CHECK(!p4_golden_combine_msg_to_ps2(1, src, n, NULL, 0, &out, &out_size, &subs, reason, sizeof reason) && out && subs == 0);
    CHECK(r32(out) == 7 && !memcmp(out + 8, "MSG1", 4) && r32(out + 4) == out_size && r32(out + 24) == 9 && out[28] == 0 && out[30] == 2);
    /* the relocation stream names exactly the directory pointers, the speaker header pointer, the nine page pointers and the one speaker table entry */
    {
        uint32_t at = r32(out + 16), size = r32(out + 20), word = 0, pointers[64], found = 0;
        for (uint32_t i = 0; i < size;) {
            uint8_t code = out[at + i++];
            CHECK(!(code & 1));
            word += code >> 1;
            pointers[found++] = word;
        }
        CHECK(found == 9 + 1 + 9 + 1);
        for (unsigned i = 0; i < 9; ++i) CHECK(pointers[i] == 2 * i + 1);
        CHECK(pointers[9] == 18);
        for (unsigned i = 0; i < 9; ++i) {
            uint32_t record = r32(out + 32 + 8 * i + 4);
            CHECK(!strcmp((const char *)out + 32 + record, labels[i]) && r32(out + 32 + record + 24) == 1);     /* pages = 1, speaker 0 (the PS2 index of Margaret in this bank) */
            CHECK(pointers[10 + i] == (record + 28) / 4);
            CHECK(!memcmp(out + 32 + r32(out + 32 + record + 28), "AB\xF1\x21", 4));
        }
        CHECK(r32(out + 32 + 8 * 9 + 4) == 1 && !strcmp((const char *)out + 32 + r32(out + 32 + r32(out + 32 + 8 * 9)), "Margaret"));
    }
    free(out);
    /* a label Golden lacks refuses by name */
    CHECK(p4_golden_combine_msg_to_ps2(1, src, 40, NULL, 0, &out, &out_size, NULL, reason, sizeof reason) && !out && strstr(reason, "cmb_cmm_quest02"));
    {
        size_t sz = 0;
        uint8_t *dot = p4_golden_combine_standin_tmx("facility/dot.tmx", &sz);
        CHECK(dot && sz == 640 && !memcmp(dot + 8, "TMX0", 4) && dot[0x16] == 0x14 && rd16_(dot + 0x12) == 32 && dot[0x40 + 3] == 0 && dot[0x40 + 4 * 15 + 3] == 0x80);
        CHECK(dot[0x80 + (16 * 32 + 16) / 2] != 0);              /* the middle of the dot is opaque, the corner is not */
        CHECK(dot[0x80] == 0);
        free(dot);
        uint8_t *num = p4_golden_combine_standin_tmx("FACILITY/NUM01.TMX", &sz);
        CHECK(num && sz == 4224);
        free(num);
        CHECK(!p4_golden_combine_standin_tmx("FACILITY/OTHER.TMX", &sz));
    }
    return 0;
}
/* The shops: the four PS2 banks rebuilt by label in the PS2 record order from synthetic Golden banks (the real labels of msg_item.bmd and msg_weapon.bmd), with the PS2 speaker tables. */
static int test_shop(void)
{
    static const char *const item_labels[] = {"ISHOP_MSG_EITHER", "ISHOP_BUY_MSG2", "ISHOP_SELL_MSG", "ISHOP_ADDNEW", "ISHOP_HELLO", "SPECIAL_SELL", "ISHOP_TALK001", "ISHOP_TALK002", "ISHOP_TALK034"};
    static const char *const weapon_labels[] = {"Y_FCL_DIALOG_MSG_EITHER", "Y_FCLSHOP_BUY_MSG", "Y_FCLSHOP_SELL_MSG", "Y_FCLSHOP_ADD_LIST", "Y_FCLSHOP_EQUIP", "Y_FCLSHOP_TRADE", "Y_FCLSHOP_ALLSELL",
                                                "Y_FCLSHOP_ADD_MES", "Y_FCLSHOP_ADD_MES_RARE", "Y_FCLSHOP_ADD_MES2", "Y_FCLSHOP_ADD_MES3", "Y_FCLSHOP_HELP", "WSHOP_HELLO", "WSHOP_HELLO_RAIN"};
    static uint8_t item[4096], weapon[4096];
    size_t item_size = synth_bank(item, item_labels, 9), weapon_size = synth_bank(weapon, weapon_labels, 14), out_size = 0;
    uint8_t *out = NULL;
    char reason[200];
    /* ISHOP_MESSAGE.BMD: five records in the PS2 order, the PS2 ISHOP_BUY_MSG is Golden's ISHOP_BUY_MSG2, the speaker is the PS2 index (65535 for the buy line), one speaker name */
    CHECK(!p4_golden_shop_msg_to_ps2(P4_GOLDEN_SHOP_MSG, item, item_size, &out, &out_size, reason, sizeof reason) && out && r32(out + 24) == 5 && r32(out + 4) == out_size);
    {
        const char *want[5] = {"ISHOP_MSG_EITHER", "ISHOP_BUY_MSG2", "ISHOP_ADDNEW", "SPECIAL_SELL", "ISHOP_HELLO"};
        unsigned spk[5] = {0, 0xFFFF, 0, 0, 0};
        for (unsigned i = 0; i < 5; ++i) {
            uint32_t record = r32(out + 32 + 8 * i + 4);
            CHECK(!strcmp((const char *)out + 32 + record, want[i]));
            if (i) CHECK(rd16_(out + 32 + record + 24) == 1 && rd16_(out + 32 + record + 26) == spk[i]);
        }
        CHECK(r32(out + 32 + 8 * 5 + 4) == 1 && !strcmp((const char *)out + 32 + r32(out + 32 + r32(out + 32 + 8 * 5)), "Old Lady Shiroku"));
    }
    free(out);
    /* FCL_DIALOG_MSG.BMD: fourteen records, two speaker names (Daidara and a blank) */
    CHECK(!p4_golden_shop_msg_to_ps2(P4_GOLDEN_SHOP_DIALOG, weapon, weapon_size, &out, &out_size, reason, sizeof reason) && out && r32(out + 24) == 14);
    CHECK(r32(out + 32 + 8 * 14 + 4) == 2 && !strcmp((const char *)out + 32 + r32(out + 32 + r32(out + 32 + 8 * 14)), "Old Man Daidara"));
    CHECK(!strcmp((const char *)out + 32 + r32(out + 32 + 8 * 13 + 4), "WSHOP_HELLO_RAIN"));
    free(out);
    /* a label Golden lacks refuses by name (the talks need msg_item's ISHOP_TALK003.. which the synthetic bank lacks) */
    CHECK(p4_golden_shop_msg_to_ps2(P4_GOLDEN_SHOP_ITALK, item, item_size, &out, &out_size, reason, sizeof reason) && !out && strstr(reason, "ISHOP_TALK003"));
    CHECK(p4_golden_shop_msg_to_ps2(9, item, item_size, &out, &out_size, reason, sizeof reason) && !out);
    return 0;
}
/* A Golden-style SPR0 sheet (as the x2 sheets are): textures {w, h, kind (0 RGBA32, 0x13, 0x14), doubled}, sprites {texture, rectangle in the units of its texture}. The textures are filled by `pixel`. */
typedef struct GTex { unsigned w, h, kind, doubled; } GTex;
typedef struct GSpr { int tex; int rect[4]; } GSpr;
static size_t gold_sheet_spr(uint8_t *out, const GTex *tex, unsigned nt, const GSpr *spr, unsigned ns, uint32_t (*pixel)(unsigned t, unsigned x, unsigned y))
{
    size_t table = 0x20 + 8 * (size_t)(nt + ns), at = table + 0x80 * (size_t)ns;
    memset(out, 0, 1 << 22);
    w32(out, 1); memcpy(out + 8, "SPR0", 4); w16(out + 0x14, nt); w16(out + 0x16, ns);
    for (unsigned i = 0; i < ns; ++i) {
        uint8_t *r = out + table + 0x80 * (size_t)i;
        w32(out + 0x20 + 8 * (size_t)(nt + i) + 4, (uint32_t)(table + 0x80 * (size_t)i));
        w32(r + 0x14, (uint32_t)spr[i].tex); w32(r + 0x18, 4);
        for (unsigned k = 0; k < 4; ++k) w32(r + 0x54 + 4 * k, (uint32_t)spr[i].rect[k]);
    }
    at = (at + 15) / 16 * 16;
    for (unsigned t = 0; t < nt; ++t) {
        uint8_t *x = out + at;
        size_t pal = tex[t].kind == 0 ? 0 : tex[t].kind == 0x13 ? 1024 : 64, pix = tex[t].kind == 0 ? (size_t)tex[t].w * tex[t].h * 4 : tex[t].kind == 0x13 ? (size_t)tex[t].w * tex[t].h : (size_t)tex[t].w * tex[t].h / 2;
        w32(out + 0x20 + 8 * (size_t)t + 4, (uint32_t)at);
        x[0] = 2; w16(x + 2, tex[t].doubled); w32(x + 4, (uint32_t)(0x40 + pal + pix)); memcpy(x + 8, "TMX0", 4);
        x[0x10] = tex[t].kind == 0 ? 0 : 1; w16(x + 0x12, tex[t].w); w16(x + 0x14, tex[t].h); x[0x16] = (uint8_t)tex[t].kind;
        if (tex[t].kind == 0) {
            for (unsigned y = 0; y < tex[t].h; ++y) for (unsigned xx = 0; xx < tex[t].w; ++xx) w32(x + 0x40 + 4 * ((size_t)y * tex[t].w + xx), pixel(t, xx, y));
        } else if (tex[t].kind == 0x14) {
            for (unsigned i = 0; i < 16; ++i) w32(x + 0x40 + 4 * i, 0x00FFFFFFu | ((uint32_t)(i * 8) << 24));
            for (size_t i = 0; i < pix; ++i) x[0x80 + i] = 0xFF;
        }
        at += (0x40 + pal + pix + 15) / 16 * 16;
    }
    return at;
}
static uint32_t px_red(unsigned t, unsigned x, unsigned y) { (void)t; (void)x; (void)y; return 0x800000FFu; }        /* opaque red (alpha 0x80) */
static uint32_t px_half(unsigned t, unsigned x, unsigned y) { (void)t; (void)y; return x < 512 ? 0x800000FFu : 0x00000000u; }
static int test_velvet_art(void)
{
    static uint8_t sheet[1 << 22];
    uint8_t *out = NULL;
    size_t out_size = 0;
    char reason[200];
    {   /* Margaret's portrait: the bounding box of Golden's picture fills the PS2 portrait's, in an 8-bit 256 x 512 texture */
        static const GTex tex[1] = {{1024, 1024, 0, 1}};
        static const GSpr spr[2] = {{-1, {0, 0, 0, 0}}, {0, {2, 2, 510, 510}}};
        size_t n = gold_sheet_spr(sheet, tex, 1, spr, 2, px_half);
        CHECK(!p4_golden_gattai_to_ps2(sheet, n, &out, &out_size, reason, sizeof reason) && out);
        CHECK(!memcmp(out + 8, "SPR0", 4) && rd16_(out + 0x14) == 1 && rd16_(out + 0x16) == 2);
        uint32_t t = r32(out + 0x24), s1 = r32(out + 0x34), s1r = s1 + 0x54;
        CHECK(!memcmp(out + t + 8, "TMX0", 4) && rd16_(out + t + 0x12) == 256 && rd16_(out + t + 0x14) == 512 && out[t + 0x16] == 0x13);
        CHECK(r32(out + s1r) == 1 && r32(out + s1r + 4) == 1 && r32(out + s1r + 8) == 255 && r32(out + s1r + 12) == 511);
        free(out); out = NULL;
        CHECK(p4_golden_gattai_to_ps2(sheet, 16, &out, &out_size, reason, sizeof reason) && !out);                         /* not an SPR0 */
    }
    {   /* the town map: three textures, 21 sprites; the five common files come out with the PS2 table shapes */
        static const GTex tex[3] = {{256, 512, 0x14, 0}, {256, 512, 0x14, 0}, {1024, 256, 0, 1}};
        GSpr spr[21];
        for (unsigned i = 0; i < 21; ++i) spr[i] = (GSpr){i < 3 ? 0 : i < 8 ? 1 : 2, {2, 2, 90, 30}};
        size_t n = gold_sheet_spr(sheet, tex, 3, spr, 21, px_red);
        unsigned filled = 0;
        CHECK(!p4_golden_lmap_common_to_ps2(sheet, n, &out, &out_size, &filled, reason, sizeof reason) && out && filled == 22);   /* 17 resampled rectangles + the five generated boards */
        const char *names[5]; const uint8_t *payload[5]; uint32_t sizes[5]; size_t end;
        CHECK(walk(out, out_size, names, payload, sizes, &end) == 5 && !strcmp(names[1], "l_map_font.spr") && !strcmp(names[4], "l_map_telop.spr") && end == out_size);
        CHECK(payload[1][0x14] == 1 && payload[1][0x16] == 13 && payload[4][0x16] == 9 && payload[3][0x14] == 2);
        {   /* the first place name fills its PS2 rectangle: the middle pixel of l_map_font sprite 7 is opaque in the alpha ramp */
            const uint8_t *spr7 = payload[1] + r32(payload[1] + 0x20 + 8 * (1 + 7) + 4);
            uint32_t x0 = r32(spr7 + 0x54), y0 = r32(spr7 + 0x58), x1 = r32(spr7 + 0x5C), y1 = r32(spr7 + 0x60);
            CHECK(x0 == 1 && y0 == 1 && x1 == 207 && y1 == 24);
            const uint8_t *tmx = payload[1] + r32(payload[1] + 0x24);
            unsigned mx = (x0 + x1) / 2, my = (y0 + y1) / 2;
            uint8_t cell = tmx[0x80 + ((size_t)my * 256 + mx) / 2];
            CHECK(((mx & 1) ? cell >> 4 : cell & 15) == 15);
        }
        free(out); out = NULL;
    }
    return 0;
}
static int test_velvet_sheet(void)
{
    /* every Golden sprite the Velvet table names exists in one synthetic sheet (900 sprites of one 256 x 256 doubled RGBA texture, opaque red); the font is the synthetic 64 x 64 font */
    static uint8_t sheet[1 << 22], font[16u << 20];
    static GSpr spr[900];
    static const GTex tex[1] = {{256, 256, 0, 1}};
    uint8_t *out = NULL;
    size_t out_size = 0, n, font_size = golden_font(font);
    char reason[200];
    unsigned filled = 0;
    for (unsigned i = 0; i < 900; ++i) spr[i] = (GSpr){0, {2, 2, 30, 30}};
    n = gold_sheet_spr(sheet, tex, 1, spr, 900, px_red);
    const uint8_t *sheets[6] = {sheet, sheet, sheet, sheet, sheet, sheet};
    const size_t sizes[6] = {n, n, n, n, n, n};
    CHECK(!p4_golden_velvet_spr_to_ps2(sheets, sizes, font, font_size, &out, &out_size, &filled, reason, sizeof reason) && out);
    CHECK(!memcmp(out + 8, "SPR0", 4) && rd16_(out + 0x14) == 26 && rd16_(out + 0x16) == 489 && filled > 300);
    {   /* sprite 28 (Fool, texture 6, an alpha-ramp 4-bit texture) is filled: its rectangle holds opaque pixels; sprite 146 ("Main Menu", a caption of the font) is filled too */
        uint32_t t6 = r32(out + 0x20 + 8 * 6 + 4), s28 = r32(out + 0x20 + 8 * (26 + 28) + 4);
        uint32_t x0 = r32(out + s28 + 0x54), y0 = r32(out + s28 + 0x58), x1 = r32(out + s28 + 0x5C), y1 = r32(out + s28 + 0x60);
        unsigned opaque = 0;
        CHECK(out[t6 + 0x16] == 0x14);
        for (uint32_t y = y0; y < y1; ++y) for (uint32_t x = x0; x < x1; ++x) {
            uint8_t cell = out[t6 + 0x80 + ((size_t)y * rd16_(out + t6 + 0x12) + x) / 2];
            if (((x & 1) ? cell >> 4 : cell & 15) == 15) ++opaque;
        }
        CHECK(opaque > 100);
    }
    free(out); out = NULL;
    CHECK(p4_golden_velvet_spr_to_ps2(sheets, sizes, font, 50, &out, &out_size, &filled, reason, sizeof reason) && !out && strstr(reason, "font"));          /* no usable font */
    {   const uint8_t *bad[6] = {sheet, sheet, sheet, sheet, sheet, font};
        CHECK(p4_golden_velvet_spr_to_ps2(bad, sizes, font, font_size, &out, &out_size, &filled, reason, sizeof reason) && !out && strstr(reason, "SPR0")); }   /* a sheet that is not an SPR0 */
    return 0;
}
static int test_shop_sheets(void)
{
    /* the Shiroku and Daidara sprite files from synthetic Golden sheets (every named sprite exists: 900 sprites of one 256 x 256 doubled RGBA texture, opaque red) and the synthetic font */
    static uint8_t sheet[1 << 22], font[16u << 20];
    static GSpr spr[900];
    static const GTex tex[1] = {{256, 256, 0, 1}};
    uint8_t *out = NULL;
    size_t out_size = 0, n, font_size = golden_font(font);
    char reason[200];
    unsigned filled = 0;
    for (unsigned i = 0; i < 900; ++i) spr[i] = (GSpr){0, {2, 2, 30, 30}};
    n = gold_sheet_spr(sheet, tex, 1, spr, 900, px_red);
    const uint8_t *sheets[3] = {sheet, sheet, sheet};
    const size_t sizes[3] = {n, n, n};
    CHECK(!p4_golden_shop46_spr_to_ps2(sheets, sizes, font, font_size, &out, &out_size, &filled, reason, sizeof reason) && out);
    CHECK(!memcmp(out + 8, "SPR0", 4) && rd16_(out + 0x14) == 20 && rd16_(out + 0x16) == 90 && filled == 102);
    {   /* the PS2 table shapes are kept: sprite 0 (the logo) is texture 0, rectangle (1, 1, 179, 178); sprite 37 (the first rainbow quarter) is drawn geometry: opaque pale yellow at its rectangle's bottom right */
        uint32_t s0 = r32(out + 0x20 + 8 * (20 + 0) + 4), s37 = r32(out + 0x20 + 8 * (20 + 37) + 4);
        CHECK(r32(out + s0 + 0x14) == 0 && r32(out + s0 + 0x54) == 1 && r32(out + s0 + 0x5C) == 179 && r32(out + s0 + 0x60) == 178);
        CHECK(r32(out + s37 + 0x14) == 4 && r32(out + s37 + 0x5C) == 230 && r32(out + s37 + 0x60) == 230);
        uint32_t t4 = r32(out + 0x20 + 8 * 4 + 4);
        CHECK(out[t4 + 0x16] == 0x14);
        uint8_t cell = out[t4 + 0x80 + ((size_t)229 * 256 + 229) / 2];
        CHECK((((229 & 1) ? cell >> 4 : cell & 15)) != 0);
    }
    free(out); out = NULL;
    CHECK(p4_golden_shop46_spr_to_ps2(sheets, sizes, font, 50, &out, &out_size, &filled, reason, sizeof reason) && !out && strstr(reason, "font"));
    CHECK(!p4_golden_metal_spr_to_ps2(sheets, sizes, font, font_size, &out, &out_size, &filled, reason, sizeof reason) && out);
    CHECK(!memcmp(out + 8, "SPR0", 4) && rd16_(out + 0x14) == 14 && rd16_(out + 0x16) == 144 && filled == 128);
    free(out); out = NULL;
    {   const uint8_t *bad[3] = {sheet, font, sheet};
        CHECK(p4_golden_metal_spr_to_ps2(bad, sizes, font, font_size, &out, &out_size, &filled, reason, sizeof reason) && !out && strstr(reason, "SPR0")); }
    return 0;
}
static int test_init_camp(void)
{
    /* INIT/CAMP.BIN: the six members in PS2 order; c_top_01 (4 textures, 76 sprites) has its money glyphs (yen 25, digits 14..23, separator 24) filled from one synthetic camp sheet (900 sprites, opaque red) */
    static uint8_t sheet[1 << 22];
    static GSpr spr[900];
    static const GTex tex[1] = {{256, 256, 0, 1}};
    uint8_t *out = NULL;
    size_t out_size = 0, n;
    char reason[200];
    const char *names[6]; const uint8_t *payload[6]; uint32_t sizes[6]; size_t end;
    for (unsigned i = 0; i < 900; ++i) spr[i] = (GSpr){0, {2, 2, 30, 30}};
    n = gold_sheet_spr(sheet, tex, 1, spr, 900, px_red);
    CHECK(!p4_golden_init_camp_to_ps2(sheet, n, &out, &out_size, reason, sizeof reason) && out);
    CHECK(walk(out, out_size, names, payload, sizes, &end) == 6 && !strcmp(names[3], "c_top_01.spr") && !strcmp(names[5], "noiz.spr") && end == out_size);
    CHECK(rd16_(payload[3] + 0x14) == 4 && rd16_(payload[3] + 0x16) == 76 && rd16_(payload[0] + 0x16) == 98);
    for (unsigned k = 14; k <= 25; ++k) {   /* every glyph rectangle holds ink in its texture */
        const uint8_t *sp = payload[3] + r32(payload[3] + 0x20 + 8 * (4 + k) + 4);
        uint32_t t = r32(sp + 0x14), x0 = r32(sp + 0x54), y0 = r32(sp + 0x58), x1 = r32(sp + 0x5C), y1 = r32(sp + 0x60);
        const uint8_t *tx = payload[3] + r32(payload[3] + 0x20 + 8 * t + 4);
        unsigned w = rd16_(tx + 0x12), ink = 0;
        for (uint32_t y = y0; y < y1; ++y) for (uint32_t x = x0; x < x1; ++x) {
            uint8_t cell = tx[0x80 + ((size_t)y * w + x) / 2];
            if (((x & 1) ? cell >> 4 : cell & 15) != 0) ++ink;
        }
        CHECK(ink > 20);
    }
    /* the field HUD (fld_01.spr: 11 textures, 38 sprites): every slot with a Golden counterpart (weekdays, digits, time words, rainbows, icon base and weather) holds ink; the gradient plate (37) stays clear */
    CHECK(rd16_(payload[4] + 0x14) == 11 && rd16_(payload[4] + 0x16) == 38);
    for (unsigned k = 0; k < 38; ++k) {
        if (k == 8 || k == 37) continue;
        const uint8_t *sp = payload[4] + r32(payload[4] + 0x20 + 8 * (11 + k) + 4);
        uint32_t t = r32(sp + 0x14), x0 = r32(sp + 0x54), y0 = r32(sp + 0x58), x1 = r32(sp + 0x5C), y1 = r32(sp + 0x60);
        const uint8_t *tx = payload[4] + r32(payload[4] + 0x20 + 8 * t + 4);
        unsigned w = rd16_(tx + 0x12), ink = 0;
        for (uint32_t y = y0; y < y1; ++y) for (uint32_t x = x0; x < x1; ++x) {
            uint8_t cell = tx[0x80 + ((size_t)y * w + x) / 2];
            if (((x & 1) ? cell >> 4 : cell & 15) != 0) ++ink;
        }
        CHECK(ink > 10);
    }
    free(out); out = NULL;
    CHECK(p4_golden_init_camp_to_ps2(NULL, 0, &out, &out_size, reason, sizeof reason) && !out && strstr(reason, "SPR0"));
    return 0;
}
int main(void)
{
    if (test_result_simple() || test_icon() || test_datmsg() || test_panel() || test_font() || test_ps_model() || test_itemtbl() || test_community_fishing() || test_generated() || test_btleff() || test_title() || test_field_data() || test_maps() || test_adx() || test_field() || test_env_state() || test_pac() || test_shuffle() || test_velvet() || test_shop() || test_velvet_art() || test_velvet_sheet() || test_shop_sheets() || test_init_camp()) return 1;
    puts("golden_ps2_packs: ok");
    return 0;
}
