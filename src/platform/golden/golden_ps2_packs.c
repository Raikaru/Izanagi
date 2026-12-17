#include "golden_ps2_packs.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

enum { ENTRY = 0x100, NAMEFIELD = 0xFC, ALIGN = 0x40, PAK_MAX = 256 };

static uint16_t rd16(const uint8_t *p) { return (uint16_t)(p[0] | p[1] << 8); }
static uint32_t rd32(const uint8_t *p) { return (uint32_t)p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static void wr16(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); }
static void wr32(uint8_t *p, uint32_t v) { p[0] = (uint8_t)v; p[1] = (uint8_t)(v >> 8); p[2] = (uint8_t)(v >> 16); p[3] = (uint8_t)(v >> 24); }
static int refuse(char *reason, size_t capacity, const char *text)
{
    if (reason && capacity) snprintf(reason, capacity, "%s", text);
    return -1;
}

/* ---- containers ------------------------------------------------------------------------ */

typedef struct Member { char name[33]; const uint8_t *bytes; size_t size; } Member;
/* PAK v2: u32 count, then count x {char name[32]; u32 size; payload}; no padding, no terminator; consumed exactly. */
static int parse_pak2(const uint8_t *data, size_t size, Member *members, unsigned *count, char *reason, size_t capacity)
{
    if (!data || size < 4) return refuse(reason, capacity, "pack missing or truncated");
    uint32_t n = rd32(data);
    size_t off = 4;
    if (!n || n > PAK_MAX) return refuse(reason, capacity, "pack member count out of range");
    for (uint32_t i = 0; i < n; ++i) {
        if (size - off < 36) return refuse(reason, capacity, "pack member header truncated");
        uint32_t z = rd32(data + off + 32);
        if (z > size - off - 36) return refuse(reason, capacity, "pack member runs past the end");
        memcpy(members[i].name, data + off, 32); members[i].name[32] = 0;
        members[i].bytes = data + off + 36; members[i].size = z;
        off += 36 + z;
    }
    if (off != size) return refuse(reason, capacity, "trailing bytes after the last pack member");
    *count = n;
    return 0;
}
typedef struct Piece { const char *name; const uint8_t *bytes; size_t size; } Piece;
static size_t padded(size_t n) { return (n + ALIGN - 1) / ALIGN * ALIGN; }
static int write_archive(const Piece *pieces, unsigned count, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    size_t total = ENTRY;
    for (unsigned i = 0; i < count; ++i) {
        if (strlen(pieces[i].name) >= NAMEFIELD) return refuse(reason, capacity, "member name too long");
        total += ENTRY + padded(pieces[i].size);
    }
    uint8_t *pack = calloc(1, total);
    if (!pack) return refuse(reason, capacity, "out of memory");
    size_t at = 0;
    for (unsigned i = 0; i < count; ++i) {
        memcpy(pack + at, pieces[i].name, strlen(pieces[i].name));
        wr32(pack + at + NAMEFIELD, (uint32_t)pieces[i].size);
        if (pieces[i].size) memcpy(pack + at + ENTRY, pieces[i].bytes, pieces[i].size);
        at += ENTRY + padded(pieces[i].size);
    }
    *out = pack; *out_size = total;
    return 0;
}
static int ieq(const char *a, const char *b)
{
    for (; *a && *b; ++a, ++b) {
        char x = *a >= 'a' && *a <= 'z' ? (char)(*a - 32) : *a, y = *b >= 'a' && *b <= 'z' ? (char)(*b - 32) : *b;
        if (x != y) return 0;
    }
    return !*a && !*b;
}

/* ---- event/icon.bin ---------------------------------------------------------------------- */

enum { EPL_ROOT = 0x90, EPL_PART = 0xC0, EPL_MAX_VERSION = 210, EPL_MAX_KIND = 32 };
/* Checked decode of the EPL file form plus the builder rules of 0x484BB0 (event-icon-bin-golden-vs-ps2.md section 5).
 * Returns 0 = builds, 1 = a part the builder cannot build, -1 = malformed file. */
static int epl_verdict(const uint8_t *epl, size_t size)
{
    if (size < EPL_ROOT) return -1;
    int32_t count = (int32_t)rd32(epl + 0x80);
    uint32_t array = rd32(epl + 0x88), first = rd32(epl + 0x8C);
    if (count < 0 || first != 0 || (uint64_t)array + (uint64_t)count * EPL_PART > size) return -1;
    int unbuildable = 0;
    for (int32_t i = 0; i < count; ++i) {
        size_t base = array + (size_t)i * EPL_PART;
        uint32_t flags = rd32(epl + base + 0x98), ref = rd32(epl + base + 0x90);
        if (flags & 1) { if (ref >= (uint32_t)i) return -1; continue; }
        if ((uint64_t)ref + 0x2C > size) return -1;
        const uint8_t *d = epl + ref;
        uint32_t version = rd32(d), kind = rd16(d + 4), po = rd32(d + 16), pl = rd32(d + 20), akind = rd16(d + 28), ao = rd32(d + 32), al = rd32(d + 36);
        if ((po && (uint64_t)ref + po + pl > size) || (ao && (uint64_t)ref + ao + al > size)) return -1;
        const uint8_t *adjunct = ao ? epl + ref + ao : NULL;
        if (kind > EPL_MAX_KIND || version > EPL_MAX_VERSION) unbuildable = 1;
        else if (akind == 3 && !(al >= 4 && adjunct && adjunct[0] == 0xF0 && adjunct[1] == 0x00 && adjunct[2] == 0xF0 && adjunct[3] == 0xF0)) unbuildable = 1;
        else if (akind == 5 || akind == 6) unbuildable = 1;
    }
    return unbuildable;
}

int p4_golden_icon_to_ps2(const uint8_t *pak2, size_t size, uint8_t **out, size_t *out_size, unsigned *replaced, char *reason, size_t capacity)
{
    Member members[PAK_MAX];
    Piece pieces[26];
    uint8_t *empty[26] = {0};
    unsigned count = 0, swapped = 0;
    int result = -1;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (replaced) *replaced = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    if (parse_pak2(pak2, size, members, &count, reason, capacity)) return -1;
    if (count != 26) return refuse(reason, capacity, "icon pack: not 26 members");
    static char names[26][16];
    for (unsigned i = 0; i < 26; ++i) {
        snprintf(names[i], sizeof names[i], "_ICON%u.EPL", i + 1);
        if (strcmp(members[i].name, names[i])) return refuse(reason, capacity, "icon pack: members are not _ICON1.EPL .. _ICON26.EPL in order");
    }
    for (unsigned i = 0; i < 26; ++i) {
        int verdict = epl_verdict(members[i].bytes, members[i].size);
        if (verdict < 0) { refuse(reason, capacity, "icon pack: malformed EPL member"); goto done; }
        pieces[i] = (Piece){names[i], members[i].bytes, members[i].size};
        if (verdict) {
            empty[i] = calloc(1, EPL_ROOT);
            if (!empty[i]) { refuse(reason, capacity, "out of memory"); goto done; }
            memcpy(empty[i], members[i].bytes, EPL_ROOT);      /* the member's own root: part count 0, array offset 0x90, no list head */
            wr32(empty[i] + 0x80, 0); wr32(empty[i] + 0x88, EPL_ROOT); wr32(empty[i] + 0x8C, 0);
            pieces[i].bytes = empty[i]; pieces[i].size = EPL_ROOT;
            ++swapped;
        }
    }
    result = write_archive(pieces, 26, out, out_size, reason, capacity);
    if (!result && replaced) *replaced = swapped;
done:
    for (unsigned i = 0; i < 26; ++i) free(empty[i]);
    return result;
}

/* ---- init/datMsg.pak ---------------------------------------------------------------------- */

int p4_golden_datmsg_to_ps2(const uint8_t *pak2, size_t size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    static const char *const wanted[9] = {"datWeaponHelp.bmd", "datArmorHelp.bmd", "datAccessoryHelp.bmd", "datAddEffectHelp.bmd", "datItemHelp.bmd",
                                          "datEventItemHelp.bmd", "datSkillHelp.bmd", "datMaterialHelp.bmd", "datQuestHelp.bmd"};
    Member members[PAK_MAX];
    Piece pieces[9];
    unsigned count = 0, kept = 0, seen = 0;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    if (parse_pak2(pak2, size, members, &count, reason, capacity)) return -1;
    for (unsigned i = 0; i < count; ++i) {
        for (unsigned w = 0; w < 9; ++w) {
            if (!ieq(members[i].name, wanted[w])) continue;
            const uint8_t *b = members[i].bytes;
            if (members[i].size < 32 || b[0] != 7 || memcmp(b + 8, "MSG1", 4)) return refuse(reason, capacity, "help bank is not an MSG1 member");
            pieces[kept++] = (Piece){members[i].name, b, members[i].size};
            seen |= 1u << w;
        }
    }
    if (seen != 0x1FF || kept != 9) return refuse(reason, capacity, "help pack: one of the nine PS2 help banks is missing");
    return write_archive(pieces, 9, out, out_size, reason, capacity);
}

/* ---- battle/panel packs: blank SPR shells ------------------------------------------------- */

enum { SPR_HEADER = 0x20, SPRITE_BYTES = 0x80, TMX_HEADER = 0x40, BLANK_TEX = 16 };
static size_t blank_tmx_size(void) { return TMX_HEADER + 0x40 + (BLANK_TEX * BLANK_TEX) / 2; }
static void blank_tmx(uint8_t *p)
{
    size_t total = blank_tmx_size();
    memset(p, 0, total);
    wr16(p, 2); wr16(p + 2, 0); wr32(p + 4, (uint32_t)total);
    memcpy(p + 8, "TMX0", 4);
    wr16(p + 0x10, 1); wr16(p + 0x12, BLANK_TEX); wr16(p + 0x14, BLANK_TEX); wr16(p + 0x16, 0x14);
}
/* A valid SPR0 with the PS2 table shape: tex_count transparent 16 x 16 4-bit textures, sprite_count 1 x 1 sprites on texture 0. */
static uint8_t *blank_spr(unsigned tex_count, unsigned sprite_count, size_t *size)
{
    size_t sprites_at = SPR_HEADER + 8u * (tex_count + sprite_count);
    size_t pos = (sprites_at + (size_t)SPRITE_BYTES * sprite_count + 15) / 16 * 16, tmx = blank_tmx_size();
    size_t first = pos, total = pos;
    for (unsigned i = 0; i < tex_count; ++i) total = (total + tmx + 15) / 16 * 16;
    uint8_t *spr = calloc(1, total);
    if (!spr) return NULL;
    memcpy(spr + 8, "SPR0", 4);
    wr32(spr, 1); wr32(spr + 4, 0);
    wr32(spr + 0x0C, SPR_HEADER);
    wr32(spr + 0x10, (uint32_t)(total - 4));
    wr16(spr + 0x14, tex_count); wr16(spr + 0x16, sprite_count);
    wr32(spr + 0x18, SPR_HEADER); wr32(spr + 0x1C, SPR_HEADER + 8u * tex_count);
    pos = first;
    for (unsigned i = 0; i < tex_count; ++i) {
        wr32(spr + SPR_HEADER + 8u * i, 0); wr32(spr + SPR_HEADER + 8u * i + 4, (uint32_t)pos);
        blank_tmx(spr + pos);
        pos = (pos + tmx + 15) / 16 * 16;
    }
    for (unsigned i = 0; i < sprite_count; ++i) {
        size_t at = sprites_at + (size_t)SPRITE_BYTES * i;
        wr32(spr + SPR_HEADER + 8u * (tex_count + i), 0); wr32(spr + SPR_HEADER + 8u * (tex_count + i) + 4, (uint32_t)at);
        wr32(spr + at + 0x14, 0); wr32(spr + at + 0x18, 4);
        wr32(spr + at + 0x54, 0); wr32(spr + at + 0x58, 0); wr32(spr + at + 0x5C, 1); wr32(spr + at + 0x60, 1);
        memset(spr + at + 0x64, 0x80, 16);
    }
    *size = total;
    return spr;
}
int p4_golden_btlpanel_to_ps2(const uint8_t *pak2, size_t size, int opening, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    static const char *const ps2_names[12] = {"b_p_k01.spr", "b_p_k02.spr", "b_p_k03.spr", "b_p_k04.spr", "dummy.dat", "b_p_k06.spr",
                                              "b_p_k07.spr", "b_p_k08.spr", "battle_01.spr", "b_cammand01.spr", "corsol_01.spr", "b_badsta01.spr"};
    static const unsigned shapes[12][2] = {{2, 2}, {2, 2}, {2, 2}, {2, 2}, {0, 0}, {2, 2}, {2, 2}, {2, 2}, {4, 15}, {14, 85}, {11, 90}, {4, 29}};
    static const char *const golden_names[10] = {"b_p_k01x2.spr", "b_p_k02x2.spr", "b_p_k03x2.spr", "b_p_k04x2.spr", "dummy.dat", "b_p_k06x2.spr",
                                                 "b_p_k07x2.spr", "b_p_k08x2.spr", "b_badsta01x2.spr", "p4p_com01x2.spr"};
    Member members[PAK_MAX];
    Piece pieces[12];
    uint8_t *made[12] = {0};
    static const uint8_t dummy[8];
    unsigned count = 0;
    int result = -1;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    if (parse_pak2(pak2, size, members, &count, reason, capacity)) return -1;
    if (count != 10) return refuse(reason, capacity, "panel pack: not the ten known members");
    for (unsigned i = 0; i < 10; ++i) {
        const char *want = i == 0 && opening ? "b_p_k01_op.spr" : golden_names[i];
        if (strcmp(members[i].name, want)) return refuse(reason, capacity, "panel pack: members are not the ten known members in order");
    }
    for (unsigned i = 0; i < 12; ++i) {
        if (i == 4) { pieces[i] = (Piece){ps2_names[i], dummy, sizeof dummy}; continue; }
        size_t n = 0;
        made[i] = blank_spr(shapes[i][0], shapes[i][1], &n);
        if (!made[i]) { refuse(reason, capacity, "out of memory"); goto done; }
        pieces[i] = (Piece){i == 0 && opening ? "b_p_k01_op.spr" : ps2_names[i], made[i], n};
    }
    result = write_archive(pieces, 12, out, out_size, reason, capacity);
done:
    for (unsigned i = 0; i < 12; ++i) free(made[i]);
    return result;
}

/* ---- system/font/font0.fnt ---------------------------------------------------------------- */

enum { FNT_PS2_SPACE = 0x1F6, FNT_GLYPHS = 504, FNT_CELL = 32, FNT_PACKED = 512, FNT_SRC_CELL = 64, FNT_SRC_PACKED = 2048 };
static const uint8_t fnt_palette[64] = {
    0x00, 0x00, 0x00, 0x00, 0x10, 0x10, 0x10, 0x80, 0x20, 0x20, 0x20, 0x80, 0x30, 0x30, 0x30, 0x80, 0x40, 0x40, 0x40, 0x80, 0x50, 0x50, 0x50, 0x80,
    0x60, 0x60, 0x60, 0x80, 0x70, 0x70, 0x70, 0x80, 0x80, 0x80, 0x80, 0x80, 0x90, 0x90, 0x90, 0x80, 0xA0, 0xA0, 0xA0, 0x80, 0xB0, 0xB0, 0xB0, 0x80,
    0xC0, 0xC0, 0xC0, 0x80, 0xD0, 0xD0, 0xD0, 0x80, 0xE0, 0xE0, 0xE0, 0x80, 0xF0, 0xF0, 0xF0, 0x80};
typedef struct Fnt {
    uint32_t count;
    const uint8_t *metrics; uint32_t metrics_bytes;
    const uint8_t *tree; uint32_t tree_records;
    const uint8_t *positions, *bits; uint32_t bits_bytes;
} Fnt;
static int parse_fnt(const uint8_t *b, size_t size, Fnt *f, char *reason, size_t capacity)
{
    if (size < 100 || rd32(b) != 32) return refuse(reason, capacity, "font: header");
    uint32_t count = rd16(b + 14), w = rd16(b + 16), h = rd16(b + 18), packed = rd16(b + 20);
    if (!count || w != FNT_SRC_CELL || h != FNT_SRC_CELL || packed != FNT_SRC_PACKED || b[10] != 1 || b[22] != 1) return refuse(reason, capacity, "font: not a 64 x 64 cell font");
    if (count < FNT_GLYPHS) return refuse(reason, capacity, "font: fewer than 504 glyphs");
    if (memcmp(b + 32, fnt_palette, 64)) return refuse(reason, capacity, "font: palette is not the PS2 palette");
    size_t p = 96;
    uint32_t n = rd32(b + p);
    p += 4;
    if (n < count * 2 || p + n > size) return refuse(reason, capacity, "font: metrics span");
    f->metrics = b + p; f->metrics_bytes = n;
    p += n;
    if (p + 4 > size) return refuse(reason, capacity, "font: aux span");
    n = rd32(b + p);
    p += 4 + (size_t)n;
    p += (size_t)count * 4;
    if (p + 32 > size) return refuse(reason, capacity, "font: compression header span");
    uint32_t hdr = rd32(b + p), tree = rd32(b + p + 4), bits = rd32(b + p + 8), ps = rd32(b + p + 16), npos = rd32(b + p + 20), pos_bytes = rd32(b + p + 24), total = rd32(b + p + 28);
    if (hdr != 32 || tree < 6 || tree % 6 || ps != packed || pos_bytes != (count + 1) * 4 || total != count * packed || npos != count + 1)
        return refuse(reason, capacity, "font: compression header");
    p += 32;
    if (tree > size - p) return refuse(reason, capacity, "font: tree span");
    f->tree = b + p; f->tree_records = tree / 6;
    p += tree;
    if (pos_bytes > size - p) return refuse(reason, capacity, "font: positions span");
    f->positions = b + p;
    p += pos_bytes;
    if (bits > size - p) return refuse(reason, capacity, "font: bitstream span");
    f->bits = b + p; f->bits_bytes = bits;
    uint32_t prev = rd32(f->positions);
    if (prev != 0) return refuse(reason, capacity, "font: positions");
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t next = rd32(f->positions + 4 * (i + 1));
        if (next <= prev) return refuse(reason, capacity, "font: positions");
        prev = next;
    }
    if (prev > (uint64_t)bits * 8) return refuse(reason, capacity, "font: positions");
    for (uint32_t i = 0; i < f->tree_records; ++i) {
        uint32_t a = rd16(f->tree + 6 * i + 2), c = rd16(f->tree + 6 * i + 4);
        if (a && (a >= f->tree_records || c >= f->tree_records)) return refuse(reason, capacity, "font: tree branch");
    }
    f->count = count;
    return 0;
}
/* 0x26E1E0: walk the tree per bit (LSB first); a record whose word at +2 is 0 is a leaf, the byte at +4 the symbol. */
static int decode_glyph(const Fnt *f, uint32_t g, uint8_t *out)
{
    uint32_t node = 0, n = 0;
    uint32_t from = rd32(f->positions + 4 * g), to = rd32(f->positions + 4 * (g + 1));
    for (uint32_t bit = from; bit < to; ++bit) {
        unsigned branch = (f->bits[bit >> 3] >> (bit & 7)) & 1;
        node = rd16(f->tree + 6 * node + 2 + 2 * branch);
        if (rd16(f->tree + 6 * node + 2) == 0) {
            if (n >= FNT_SRC_PACKED) return -1;
            out[n++] = (uint8_t)(rd16(f->tree + 6 * node + 4) & 255);
            node = 0;
        }
    }
    return node == 0 && n == FNT_SRC_PACKED ? 0 : -1;
}
static int floor_div2(int v) { return v >= 0 ? v / 2 : -((-v + 1) / 2); }
/* 64 x 64 -> 32 x 32: average each 2 x 2 block of ink (value - 1, floor 0), rescale 0..14 -> 0..15; packed low nibble first. */
static void downscale_glyph(const uint8_t *src, uint8_t *dst)
{
    uint8_t px[FNT_SRC_CELL * FNT_SRC_CELL];
    for (unsigned i = 0; i < FNT_SRC_PACKED; ++i) { px[2 * i] = src[i] & 15; px[2 * i + 1] = src[i] >> 4; }
    uint8_t small[FNT_CELL * FNT_CELL];
    for (unsigned y = 0; y < FNT_SRC_CELL; y += 2)
        for (unsigned x = 0; x < FNT_SRC_CELL; x += 2) {
            unsigned s = 0;
            for (unsigned dy = 0; dy < 2; ++dy) for (unsigned dx = 0; dx < 2; ++dx) { int v = px[(y + dy) * FNT_SRC_CELL + x + dx] - 1; s += v > 0 ? (unsigned)v : 0; }
            unsigned v = (s * 15 + 2 * 14) / (4 * 14);
            small[(y / 2) * FNT_CELL + x / 2] = (uint8_t)(v > 15 ? 15 : v);
        }
    for (unsigned i = 0; i < FNT_PACKED; ++i) dst[i] = (uint8_t)(small[2 * i] | small[2 * i + 1] << 4);
}
static int font_adapter_bound;
int p4_golden_font_adapter_bound(void) { return font_adapter_bound; }
int p4_golden_fnt_to_ps2(const uint8_t *fnt, size_t size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    Fnt f;
    uint8_t glyph[FNT_SRC_PACKED];
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!out || !out_size || !fnt) return refuse(reason, capacity, "no input or output");
    if (parse_fnt(fnt, size, &f, reason, capacity)) return -1;
    const uint32_t count = FNT_GLYPHS;
    const size_t stream_bytes = (size_t)count * FNT_PACKED;            /* one 8-bit code per byte of the packed glyph */
    const size_t tree_bytes = 511 * 6, positions_bytes = (count + 1) * 4, metrics_bytes = count * 2;
    const size_t file = 32 + 64 + 4 + metrics_bytes + 4 + (size_t)count * 4 + 32 + tree_bytes + positions_bytes + stream_bytes;
    uint8_t *b = calloc(1, file);
    if (!b) return refuse(reason, capacity, "out of memory");
    wr32(b, 32);
    wr32(b + 4, (uint32_t)(file - metrics_bytes - 7));
    b[8] = 1; b[9] = 1; b[10] = 1; b[11] = 0;
    wr16(b + 14, count); wr16(b + 16, FNT_CELL); wr16(b + 18, FNT_CELL); wr16(b + 20, FNT_PACKED);
    b[22] = 1;
    memcpy(b + 32, fnt_palette, 64);
    size_t p = 96;
    wr32(b + p, (uint32_t)metrics_bytes); p += 4;
    /* The PS2 text engine draws a space (0x20) as glyph 0x1F6 = 502 (a blank cell in the PS2 font); in Golden's font index 502 is a CJK glyph.
     * Cell 502 of the adapter is therefore a blank cell with the PS2 file's metrics (L, R = 0x0B, 0x15; Golden's glyph 0 would give a 25-pixel space). */
    for (uint32_t g = 0; g < count; ++g) {
        int8_t left = (int8_t)f.metrics[2 * g], right = (int8_t)f.metrics[2 * g + 1];
        b[p + 2 * g] = (uint8_t)(int8_t)floor_div2(left);
        b[p + 2 * g + 1] = (uint8_t)(int8_t)floor_div2(right + 1);
        if (g == FNT_PS2_SPACE) { b[p + 2 * g] = 0x0B; b[p + 2 * g + 1] = 0x15; }       /* the PS2 file's own metrics for its space cell */
    }
    p += metrics_bytes;
    wr32(b + p, 0); p += 4;
    p += (size_t)count * 4;                                           /* the zero map */
    wr32(b + p, 32); wr32(b + p + 4, (uint32_t)tree_bytes); wr32(b + p + 8, (uint32_t)stream_bytes); wr32(b + p + 12, (uint32_t)(stream_bytes * 8));
    wr32(b + p + 16, FNT_PACKED); wr32(b + p + 20, count + 1); wr32(b + p + 24, (uint32_t)positions_bytes); wr32(b + p + 28, count * FNT_PACKED);
    p += 32;
    /* flat tree: 255 internal nodes breadth first, 256 leaves in symbol order; internal record = {0, left, right}, leaf = {0, 0, symbol} */
    for (unsigned node = 0; node < 255; ++node) { wr16(b + p + 6 * node, 0); wr16(b + p + 6 * node + 2, 2 * node + 1); wr16(b + p + 6 * node + 4, 2 * node + 2); }
    for (unsigned sym = 0; sym < 256; ++sym) { wr16(b + p + 6 * (255 + sym), 0); wr16(b + p + 6 * (255 + sym) + 2, 0); wr16(b + p + 6 * (255 + sym) + 4, sym); }
    p += tree_bytes;
    for (uint32_t g = 0; g <= count; ++g) wr32(b + p + 4 * g, g * FNT_PACKED * 8);
    p += positions_bytes;
    for (uint32_t g = 0; g < count; ++g) {
        uint8_t packed[FNT_PACKED];
        if (g == FNT_PS2_SPACE) memset(glyph, 0, sizeof glyph);
        else if (decode_glyph(&f, g, glyph)) { free(b); return refuse(reason, capacity, "font: a glyph does not decode to 2048 bytes"); }
        downscale_glyph(glyph, packed);
        for (unsigned i = 0; i < FNT_PACKED; ++i)                       /* 8-bit symbol, most significant bit first, bitstream LSB first */
            for (unsigned k = 0; k < 8; ++k) {
                size_t bit = ((size_t)g * FNT_PACKED + i) * 8 + k;
                if ((packed[i] >> (7 - k)) & 1) b[p + (bit >> 3)] |= (uint8_t)(1u << (bit & 7));
            }
    }
    *out = b; *out_size = file;
    font_adapter_bound = 1;
    return 0;
}

/* ---- boot-chain files, second wave (specs: ps-model-bin, camp-bins, community-bin, fishing-bin, itemtbl-bin, spu-se-banks) ------ */

/* PS2 kind-1 archive: entries {name[0xFC], u32 size, payload padded to 0x40}, ended by an entry whose first name byte is 0. */
static int parse_kind1(const uint8_t *data, size_t size, Member *members, unsigned *count, char *reason, size_t capacity)
{
    size_t off = 0;
    unsigned n = 0;
    if (!data) return refuse(reason, capacity, "archive missing");
    while (off + ENTRY <= size && data[off]) {
        if (n >= PAK_MAX) return refuse(reason, capacity, "archive has too many members");
        size_t length = strnlen((const char *)data + off, NAMEFIELD);
        uint32_t z = rd32(data + off + NAMEFIELD);
        if (length >= 33) return refuse(reason, capacity, "archive member name too long");
        if (z > size - off - ENTRY) return refuse(reason, capacity, "archive member runs past the end");
        memcpy(members[n].name, data + off, length); members[n].name[length] = 0;
        members[n].bytes = data + off + ENTRY; members[n].size = z;
        ++n;
        off += ENTRY + padded(z);
    }
    *count = n;
    return 0;
}

/* facility/cmbroot.arc::ps_model.bin -> FACILITY/PS_MODEL.BIN: the PS2 persona model parameter table (two banks of 256 x 32-byte rows
 * and 5 x 16-byte light rows behind two 16-byte bank headers). Golden's member is the same table plus a 96-byte tail the PS2 loader never
 * reads; the first 16,576 bytes are served after the shape checks. */
enum { PSM_HEAD = 32, PSM_ROW = 32, PSM_LIGHT = 16, PSM_ROWS = 256, PSM_LIGHTS = 5, PSM_BANK = PSM_ROWS * PSM_ROW + PSM_LIGHTS * PSM_LIGHT,
       PSM_SIZE = PSM_HEAD + 2 * PSM_BANK, PSM_TAIL = 96 };
int p4_golden_ps_model_to_ps2(const uint8_t *in, size_t size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!in || !out || !out_size) return refuse(reason, capacity, "no input");
    if (size != PSM_SIZE && size != PSM_SIZE + PSM_TAIL) return refuse(reason, capacity, "ps_model: size is neither the PS2 size nor the PS2 size plus the measured 96-byte tail");
    if (rd32(in) != PSM_ROWS || rd32(in + 4) != PSM_LIGHTS || rd32(in + 16) != PSM_ROWS || rd32(in + 20) != PSM_LIGHTS)
        return refuse(reason, capacity, "ps_model: the row or light counts differ from the PS2 table shape");
    for (unsigned bank = 0; bank < 2; ++bank)
        for (unsigned i = 0; i < PSM_ROWS; ++i) {
            const uint8_t *row = in + PSM_HEAD + (size_t)bank * PSM_BANK + (size_t)i * PSM_ROW;
            int motion = (int16_t)rd16(row + 6), light = (int16_t)rd16(row + 18);
            if (motion < 0 || motion >= 16) return refuse(reason, capacity, "ps_model: a motion index is outside 0..15");
            if (light < -1 || light >= PSM_LIGHTS) return refuse(reason, capacity, "ps_model: a light row index is outside -1..4");
        }
    uint8_t *copy = malloc(PSM_SIZE);
    if (!copy) return refuse(reason, capacity, "out of memory");
    memcpy(copy, in, PSM_SIZE);
    *out = copy; *out_size = PSM_SIZE;
    return 0;
}

/* init/itemtbl.bin (section 0 = header {2560,1,256,1} + 2560 x 68-byte item rows, section 1 = names) -> INIT/ITEMTBL.BIN: header
 * {1536,1,256,1} + the first 1536 rows. The PS2 copies the file over its static table unclamped, so a larger file would overrun it. */
enum { ITEM_ROW = 68, ITEM_HEAD = 16, ITEM_PS2_ROWS = 1536, ITEM_GOLDEN_ROWS = 2560 };
int p4_golden_itemtbl_to_ps2(const uint8_t *in, size_t size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!in || !out || !out_size) return refuse(reason, capacity, "no input");
    if (size < ITEM_HEAD || rd32(in + 4) != 1 || rd32(in + 8) != 256 || rd32(in + 12) != 1) return refuse(reason, capacity, "itemtbl: section 0 header words");
    uint32_t rows = rd32(in);
    if (rows != ITEM_GOLDEN_ROWS) return refuse(reason, capacity, "itemtbl: the row count is not the measured Golden domain");
    size_t end0 = ITEM_HEAD + (size_t)rows * ITEM_ROW;
    if (end0 + ITEM_HEAD > size) return refuse(reason, capacity, "itemtbl: the names section is missing");
    if (rd32(in + end0) != rows || rd32(in + end0 + 4) != 1 || rd32(in + end0 + 8) != 256 || rd32(in + end0 + 12) != 1)
        return refuse(reason, capacity, "itemtbl: section 1 header");
    size_t rest = size - end0 - ITEM_HEAD;
    if (rest % rows || rest / rows < 16 || rest / rows > 32) return refuse(reason, capacity, "itemtbl: the names section shape");
    size_t total = ITEM_HEAD + (size_t)ITEM_PS2_ROWS * ITEM_ROW;
    uint8_t *file = malloc(total);
    if (!file) return refuse(reason, capacity, "out of memory");
    memcpy(file, in, total);
    wr32(file, ITEM_PS2_ROWS);
    *out = file; *out_size = total;
    return 0;
}

/* Effects and members the stand-ins are built from. */
static uint8_t *empty_epl(size_t *size)
{
    uint8_t *root = calloc(1, EPL_ROOT);
    if (root) { wr32(root + 0x88, EPL_ROOT); *size = EPL_ROOT; }
    return root;
}
uint8_t *p4_golden_empty_epl(size_t *size) { return empty_epl(size); }
static int check_tmx(const Member *m)
{
    return m->size >= TMX_HEADER && m->bytes[0] == 2 && m->bytes[1] == 0 && !memcmp(m->bytes + 8, "TMX", 3) && rd32(m->bytes + 4) == m->size;
}
static int check_bmd(const Member *m)
{
    return m->size >= 0x20 && !memcmp(m->bytes + 8, "MSG1", 4) && rd32(m->bytes + 4) == m->size;
}

/* event_data/community.bin (kind-1 archive, 15 members) -> EVENT_DATA/COMMUNITY.BIN: the ten members the PS2 rank-up code looks up by name.
 * Effects the PS2 builder accepts, c_card_gra.tmx and msg_RANKUP.bmd are carried; rank_up01.spr is a blank 4-texture/48-sprite shell; the
 * five Golden-only members are dropped. */
int p4_golden_community_to_ps2(const uint8_t *in, size_t size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    static const char *const ps2[10] = {"CMY01_02.EPL", "CMY02_01.EPL", "CMY04_06.EPL", "CMY05_05.EPL", "c_card_gra.tmx", "rank_up01.spr", "msg_RANKUP.bmd",
                                        "P_GET3.EPL", "E_KIRA.EPL", "E_KIRA2.EPL"};
    static const char *const golden[15] = {"CMY01_02.EPL", "CMY02_01.EPL", "CMY04_06.EPL", "CMY05_05.EPL", "c_card_gra.tmx", "com_rank01x2.spr", "msg_RANKUP.bmd",
                                           "P_GET3.EPL", "E_KIRA.EPL", "E_KIRA2.EPL", "CARD_30.EPL", "CARD_EF04.EPL", "CARD_EF06.EPL", "CARD_EF07.EPL", "TAROT_01.tmx"};
    Member members[PAK_MAX];
    Piece pieces[10];
    uint8_t *made[10] = {0};
    unsigned count = 0;
    int result = -1;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    if (parse_kind1(in, size, members, &count, reason, capacity)) return -1;
    if (count != 15) return refuse(reason, capacity, "community pack: not the fifteen known members");
    for (unsigned i = 0; i < 15; ++i)
        if (strcmp(members[i].name, golden[i])) return refuse(reason, capacity, "community pack: members are not the fifteen known members in order");
    for (unsigned i = 0; i < 10; ++i) {
        const Member *m = &members[i];
        pieces[i] = (Piece){ps2[i], m->bytes, m->size};
        if (i == 5) {
            size_t n = 0;
            made[i] = blank_spr(4, 48, &n);
            if (!made[i]) { refuse(reason, capacity, "out of memory"); goto done; }
            pieces[i].bytes = made[i]; pieces[i].size = n;
        } else if (strstr(ps2[i], ".EPL")) {
            int verdict = epl_verdict(m->bytes, m->size);
            if (verdict < 0) { refuse(reason, capacity, "community pack: malformed EPL member"); goto done; }
            if (verdict) {
                size_t n = 0;
                made[i] = empty_epl(&n);
                if (!made[i]) { refuse(reason, capacity, "out of memory"); goto done; }
                pieces[i].bytes = made[i]; pieces[i].size = n;
            }
        } else if (i == 4) {
            if (!check_tmx(m)) { refuse(reason, capacity, "community pack: c_card_gra.tmx is not a TMX0 member"); goto done; }
        } else if (!check_bmd(m)) {
            refuse(reason, capacity, "community pack: msg_RANKUP.bmd is not an MSG1 bank");
            goto done;
        }
    }
    result = write_archive(pieces, 10, out, out_size, reason, capacity);
done:
    for (unsigned i = 0; i < 10; ++i) free(made[i]);
    return result;
}

/* event/fishing.bin (PAK v2, 15 members, a different fishing implementation) -> EVENT/FISHING.BIN: the five TURI_*.EPL names are empty
 * effects and fish_game01.spr a blank 6-texture/20-sprite shell (stage-A stand-in; Golden's fishing uses its own members). */
int p4_golden_fishing_to_ps2(const uint8_t *in, size_t size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    static const char *const ps2[6] = {"TURI_HIT.EPL", "TURI_HR.EPL", "TURI_IN.EPL", "TURI_UKI.EPL", "TURI_H.EPL", "fish_game01.spr"};
    static const char *const golden[15] = {"SPRAY_02.EPL", "SPRAY_01.EPL", "FLOAT_01.EPL", "WAVE_01.EPL", "WAVE_02.EPL", "WAVE_03.EPL", "WAVE_04.EPL", "WAVE_05.EPL",
                                           "WAVE_06.EPL", "fish_game01.spr", "SPRAY_03.EPL", "SPRAY_04.EPL", "FLOAT_WV.EPL", "msg_FishingTutorial.bmd", "fishing.spr"};
    Member members[PAK_MAX];
    Piece pieces[6];
    uint8_t *made[6] = {0};
    unsigned count = 0;
    int result = -1;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    if (parse_pak2(in, size, members, &count, reason, capacity)) return -1;
    if (count != 15) return refuse(reason, capacity, "fishing pack: not the fifteen known members");
    for (unsigned i = 0; i < 15; ++i)
        if (strcmp(members[i].name, golden[i])) return refuse(reason, capacity, "fishing pack: members are not the fifteen known members in order");
    for (unsigned i = 0; i < 6; ++i) {
        size_t n = 0;
        made[i] = i == 5 ? blank_spr(6, 20, &n) : empty_epl(&n);
        if (!made[i]) { refuse(reason, capacity, "out of memory"); goto done; }
        pieces[i] = (Piece){ps2[i], made[i], n};
    }
    result = write_archive(pieces, 6, out, out_size, reason, capacity);
done:
    for (unsigned i = 0; i < 6; ++i) free(made[i]);
    return result;
}

/* ---- generated stage-A stand-ins (Golden has no counterpart; each one is listed in golden-stage-a-deviations.md) --------------- */

/* CAMP/ICON.BIN: the PS2 save-icon archive with the one member icon.ico, a minimal valid icon (one shape, one triangle, one frame, a solid
 * opaque black 128 x 128 texture in one run). */
static size_t minimal_icon(uint8_t *p)
{
    size_t at = 0;
    wr32(p, 0x10000); wr32(p + 4, 1); wr32(p + 8, 0xF); wr32(p + 12, 0x3F800000u); wr32(p + 16, 3); at = 20;
    for (unsigned v = 0; v < 3; ++v) {
        memset(p + at, 0, 24);
        wr16(p + at + 12, 0x1000);
        p[at + 20] = 128; p[at + 21] = 128; p[at + 22] = 128; p[at + 23] = 255;
        at += 24;
    }
    wr32(p + at, 1); wr32(p + at + 4, 101); wr32(p + at + 8, 0x3F800000u); wr32(p + at + 12, 1); wr32(p + at + 16, 1); at += 20;
    wr32(p + at, 0); wr32(p + at + 4, 1); wr32(p + at + 8, 0x3F800000u); wr32(p + at + 12, 0x3F800000u); at += 16;
    wr32(p + at, 4); at += 4;
    wr16(p + at, 128 * 128); wr16(p + at + 2, 0x8000); at += 4;
    return at;
}
static int gen_camp_icon(uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    uint8_t icon[160];
    memset(icon, 0, sizeof icon);
    size_t n = minimal_icon(icon);
    Piece piece = {"icon.ico", icon, n};
    return write_archive(&piece, 1, out, out_size, reason, capacity);
}
/* BATTLE/RESULT/SIMPLE_W.BIN and SIMPLE_S.BIN (the victory result screen, btlResultSimple.c): the PS2 task reads archive entries 0..2 BY POSITION as sprite packs and draws sprite records by index
 * (entry 0 up to record 24, entry 1 up to 1, entry 2 up to 7). Golden's simple_w/s.arc (PAK v2) hold the same glyph sheets re-laid out at twice the resolution (docs/golden_mode/golden-stage-a-deviations.md,
 * `result art` row): the PS2 sprite tables (rectangles and mode words, structure facts of the PS2 file shapes: 26 / 2 / 10 records on 256x128, 256x128 and 256x512 4-bit textures) are kept and every mapped
 * rectangle is filled by box-resampling the matching Golden sprite rectangle (Golden rectangles are in half-resolution units of a doubled texture: pixel = 2 x unit). Palette: white with the PS2 16-level alpha
 * ramp 0..0x80 (the sheets are white-on-clear and tinted by vertex colour), so only Golden's alpha survives. */
typedef struct ResultRec { uint16_t x0, y0, x1, y1; uint8_t mode; } ResultRec;
static const ResultRec result_reslt1[26] = {
    {1, 1, 97, 20, 4}, {1, 20, 60, 37, 4}, {1, 37, 72, 56, 4}, {1, 56, 56, 109, 4}, {57, 56, 112, 109, 4}, {113, 56, 168, 109, 4}, {71, 20, 110, 33, 4}, {71, 33, 111, 46, 4},
    {98, 1, 140, 20, 4}, {0, 0, 0, 0, 4}, {0, 0, 0, 0, 4}, {0, 0, 0, 0, 4}, {0, 0, 415, 448, 12}, {0, 0, 11, 448, 12}, {0, 0, 640, 448, 12}, {0, 0, 0, 0, 4},
    {0, 0, 640, 448, 12}, {0, 0, 0, 0, 4}, {0, 0, 2, 448, 12}, {0, 0, 3, 448, 12}, {0, 0, 4, 448, 12}, {0, 0, 0, 0, 4}, {0, 0, 254, 500, 12}, {0, 0, 0, 0, 4},
    {113, 34, 253, 55, 4}, {0, 0, 0, 0, 4}};
static const ResultRec result_reslt02[2] = {{1, 1, 221, 65, 4}, {1, 63, 153, 127, 4}};
static const ResultRec result_reslt03[10] = {{1, 1, 256, 427, 4}, {0, 0, 0, 0, 4}, {1, 468, 227, 507, 4}, {1, 428, 66, 467, 4}, {0, 0, 0, 0, 4}, {0, 0, 865, 55, 12},
                                             {0, 0, 477, 30, 12}, {0, 0, 607, 27, 12}, {0, 0, 0, 0, 4}, {0, 0, 0, 0, 4}};
/* PS2 sprite of reslt1.spr -> sprite of Golden's result01x2.spr: MONEY, EXP, ITEM, the three icon tiles, small EXP, small YEN, P+Lv, the NONE banner */
static const struct { uint8_t ps2, golden; } result_map0[] = {{0, 6}, {1, 5}, {2, 7}, {3, 1}, {4, 2}, {5, 3}, {6, 9}, {7, 10}, {8, 12}, {24, 23}};

typedef struct GoldSheet { uint8_t *alpha; uint32_t w, h, unit; const uint8_t *spr; size_t size; unsigned sprites, textures; } GoldSheet;
/* One Golden SPR0 member: texture 0 must be a 4-bit TMX0; its alpha (palette alpha x 2, clamped) is decoded to one byte per pixel. */
static int gold_sheet(const uint8_t *spr, size_t size, GoldSheet *g, char *reason, size_t capacity)
{
    memset(g, 0, sizeof *g);
    if (size < SPR_HEADER + 16 || memcmp(spr + 8, "SPR0", 4)) return refuse(reason, capacity, "result sheet: not an SPR0 member");
    g->textures = rd16(spr + 0x14); g->sprites = rd16(spr + 0x16);
    if (!g->textures || SPR_HEADER + 8u * (g->textures + g->sprites) > size) return refuse(reason, capacity, "result sheet: table outside the member");
    uint32_t at = rd32(spr + SPR_HEADER + 4);
    if (at > size || size - at < TMX_HEADER + 0x40 || spr[at] != 2 || memcmp(spr + at + 8, "TMX0", 4)) return refuse(reason, capacity, "result sheet: texture 0 is not a TMX0");
    uint32_t w = rd16(spr + at + 0x12), h = rd16(spr + at + 0x14);
    if (rd16(spr + at + 0x16) != 0x14 || !w || !h || (w & 1) || size - at < (size_t)TMX_HEADER + 0x40 + (size_t)w * h / 2) return refuse(reason, capacity, "result sheet: texture 0 is not a whole 4-bit image");
    g->alpha = malloc((size_t)w * h);
    if (!g->alpha) return refuse(reason, capacity, "out of memory");
    const uint8_t *pal = spr + at + TMX_HEADER, *pix = pal + 0x40;
    uint8_t a8[16];
    for (unsigned i = 0; i < 16; ++i) { unsigned a = pal[i * 4 + 3] * 2u; a8[i] = (uint8_t)(a > 255 ? 255 : a); }
    for (size_t i = 0; i < (size_t)w * h / 2; ++i) { g->alpha[2 * i] = a8[pix[i] & 15]; g->alpha[2 * i + 1] = a8[pix[i] >> 4]; }
    g->w = w; g->h = h; g->spr = spr; g->size = size;
    g->unit = rd16(spr + at + 2) == 1 ? 2 : 1;                 /* halfword +2 = 1: a doubled texture, sprite rectangles in half-resolution units */
    return 0;
}
/* Pixel rectangle of Golden sprite `i` (rectangle words +0x54..+0x60 times the doubling), clamped to the texture. */
static int gold_rect(const GoldSheet *g, unsigned i, uint32_t r[4], char *reason, size_t capacity)
{
    if (i >= g->sprites) return refuse(reason, capacity, "result sheet: sprite index beyond the table");
    uint32_t at = rd32(g->spr + SPR_HEADER + 8u * (g->textures + i) + 4);
    if (at > g->size || g->size - at < SPRITE_BYTES) return refuse(reason, capacity, "result sheet: sprite outside the member");
    for (unsigned k = 0; k < 4; ++k) r[k] = rd32(g->spr + at + 0x54 + 4 * k) * g->unit;
    if (r[2] > g->w) r[2] = g->w;
    if (r[3] > g->h) r[3] = g->h;
    if (r[0] >= r[2] || r[1] >= r[3]) return refuse(reason, capacity, "result sheet: empty sprite rectangle");
    return 0;
}
/* Box-filter the pixel rectangle r of the alpha plane into dst (ow x oh), optionally turned 90 degrees clockwise first. */
static void gold_resample(const GoldSheet *g, const uint32_t r[4], int rotate, uint32_t ow, uint32_t oh, uint8_t *dst)
{
    uint32_t cw = r[2] - r[0], ch = r[3] - r[1], rw = rotate ? ch : cw, rh = rotate ? cw : ch;
    for (uint32_t oy = 0; oy < oh; ++oy) {
        uint32_t y0 = oy * rh / oh, y1 = (oy + 1) * rh / oh;
        if (y1 <= y0) y1 = y0 + 1;
        for (uint32_t ox = 0; ox < ow; ++ox) {
            uint32_t x0 = ox * rw / ow, x1 = (ox + 1) * rw / ow;
            uint32_t total = 0, n = 0;
            if (x1 <= x0) x1 = x0 + 1;
            for (uint32_t y = y0; y < y1 && y < rh; ++y)
                for (uint32_t x = x0; x < x1 && x < rw; ++x) {
                    /* rotated pixel (x, y) is the source pixel (sx = y, sy = ch - 1 - x) of a clockwise turn */
                    uint32_t sx = rotate ? y : x, sy = rotate ? ch - 1 - x : y;
                    total += g->alpha[(size_t)(r[1] + sy) * g->w + r[0] + sx];
                    ++n;
                }
            dst[(size_t)oy * ow + ox] = (uint8_t)(n ? total / n : 0);
        }
    }
}
static void blit_plane(uint8_t *canvas, uint32_t canvas_w, const ResultRec *rec, const uint8_t *plane)
{
    uint32_t w = (uint32_t)rec->x1 - rec->x0, h = (uint32_t)rec->y1 - rec->y0;
    for (uint32_t y = 0; y < h; ++y) memcpy(canvas + (size_t)(rec->y0 + y) * canvas_w + rec->x0, plane + (size_t)y * w, w);
}
/* A PS2 SPR0: header, one texture entry, the sprite entries, then the 4-bit TMX0 (white palette with the PS2 alpha ramp, pixels from the alpha canvas). */
static uint8_t *result_spr(uint32_t tw, uint32_t th, const ResultRec *recs, unsigned count, const uint8_t *canvas, size_t *size)
{
    size_t sprites_at = SPR_HEADER + 8u * (1 + count), tmx = TMX_HEADER + 0x40 + (size_t)tw * th / 2;
    size_t pos = (sprites_at + (size_t)SPRITE_BYTES * count + 15) / 16 * 16, total = (pos + tmx + 15) / 16 * 16;
    uint8_t *spr = calloc(1, total);
    if (!spr) return NULL;
    memcpy(spr + 8, "SPR0", 4);
    wr32(spr, 1); wr32(spr + 4, 0);
    wr32(spr + 0x0C, SPR_HEADER);
    wr32(spr + 0x10, (uint32_t)(total - 4));
    wr16(spr + 0x14, 1); wr16(spr + 0x16, count);
    wr32(spr + 0x18, SPR_HEADER); wr32(spr + 0x1C, SPR_HEADER + 8);
    wr32(spr + SPR_HEADER, 0); wr32(spr + SPR_HEADER + 4, (uint32_t)pos);
    for (unsigned i = 0; i < count; ++i) {
        size_t at = sprites_at + (size_t)SPRITE_BYTES * i;
        wr32(spr + SPR_HEADER + 8u * (1 + i), 0); wr32(spr + SPR_HEADER + 8u * (1 + i) + 4, (uint32_t)at);
        wr32(spr + at + 0x14, 0); wr32(spr + at + 0x18, recs[i].mode);
        wr32(spr + at + 0x54, recs[i].x0); wr32(spr + at + 0x58, recs[i].y0); wr32(spr + at + 0x5C, recs[i].x1); wr32(spr + at + 0x60, recs[i].y1);
        memset(spr + at + 0x64, 0x80, 16);
    }
    uint8_t *t = spr + pos;
    wr16(t, 2); wr16(t + 2, 0); wr32(t + 4, (uint32_t)tmx);
    memcpy(t + 8, "TMX0", 4);
    wr16(t + 0x10, 1); wr16(t + 0x12, tw); wr16(t + 0x14, th); wr16(t + 0x16, 0x14);
    for (unsigned i = 0; i < 16; ++i) {
        uint8_t *e = t + TMX_HEADER + 4 * i;
        e[0] = e[1] = e[2] = 0xFF; e[3] = (uint8_t)((i * 128u + 7) / 15);
    }
    uint8_t *pix = t + TMX_HEADER + 0x40;
    for (size_t i = 0; i < (size_t)tw * th / 2; ++i) {
        unsigned lo = (canvas[2 * i] * 15u + 127) / 255, hi = (canvas[2 * i + 1] * 15u + 127) / 255;
        pix[i] = (uint8_t)(lo | hi << 4);
    }
    *size = total;
    return spr;
}
int p4_golden_result_simple_to_ps2(const uint8_t *pak2, size_t size, int summer, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    Member *members = calloc(PAK_MAX, sizeof *members);
    GoldSheet result = {0}, chara = {0};
    uint8_t *canvas = NULL, *plane = NULL, *made[3] = {0};
    size_t made_size[3] = {0};
    unsigned count = 0;
    int rc = -1;
    const Member *res = NULL, *chr = NULL;
    uint32_t r[4];
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!members) return refuse(reason, capacity, "out of memory");
    if (!out || !out_size) { free(members); return refuse(reason, capacity, "no output"); }
    if (parse_pak2(pak2, size, members, &count, reason, capacity)) goto done;
    for (unsigned i = 0; i < count; ++i) {
        size_t n = strlen(members[i].name);
        if (!strcmp(members[i].name, "result01x2.spr")) res = &members[i];
        else if (!strncmp(members[i].name, "chara_rslt", 10) && n > 4 && ieq(members[i].name + n - 4, ".spr")) chr = &members[i];
    }
    if (!res || !chr) { refuse(reason, capacity, "result pack: result01x2.spr or chara_rslt*.spr missing"); goto done; }
    if (gold_sheet(res->bytes, res->size, &result, reason, capacity) || gold_sheet(chr->bytes, chr->size, &chara, reason, capacity)) goto done;
    canvas = malloc((size_t)256 * 512);
    plane = malloc((size_t)256 * 512);
    if (!canvas || !plane) { refuse(reason, capacity, "out of memory"); goto done; }
    /* entry 0: reslt1.spr */
    memset(canvas, 0, (size_t)256 * 128);
    for (unsigned k = 0; k < sizeof result_map0 / sizeof result_map0[0]; ++k) {
        const ResultRec *rec = &result_reslt1[result_map0[k].ps2];
        if (gold_rect(&result, result_map0[k].golden, r, reason, capacity)) goto done;
        gold_resample(&result, r, 0, (uint32_t)rec->x1 - rec->x0, (uint32_t)rec->y1 - rec->y0, plane);
        blit_plane(canvas, 256, rec, plane);
    }
    made[0] = result_spr(256, 128, result_reslt1, 26, canvas, &made_size[0]);
    /* entry 1: reslt02.spr = Golden's vertical 'Result' (chara_rslt sprite 1) turned clockwise and cut into 'Res' | 'ult' */
    memset(canvas, 0, (size_t)256 * 128);
    if (gold_rect(&chara, 1, r, reason, capacity)) goto done;
    {
        uint32_t full = r[3] - r[1], cut = full * 221 / 373;                       /* the pieces' widths after the turn */
        for (unsigned k = 0; k < 2; ++k) {
            const ResultRec *rec = &result_reslt02[k];
            uint32_t a = k ? cut : 0, b = k ? full : cut, sub[4] = {r[0], r[1] + (full - b), r[2], r[1] + (full - a)};
            gold_resample(&chara, sub, 1, (uint32_t)rec->x1 - rec->x0, (uint32_t)rec->y1 - rec->y0, plane);
            blit_plane(canvas, 256, rec, plane);
        }
    }
    made[1] = result_spr(256, 128, result_reslt02, 2, canvas, &made_size[1]);
    /* entry 2: reslt03.spr (summer: reslt04.spr) = the protagonist art (chara_rslt sprite 0); the PENALTY text halves have no Golden twin and stay clear */
    memset(canvas, 0, (size_t)256 * 512);
    if (gold_rect(&chara, 0, r, reason, capacity)) goto done;
    gold_resample(&chara, r, 0, (uint32_t)result_reslt03[0].x1 - result_reslt03[0].x0, (uint32_t)result_reslt03[0].y1 - result_reslt03[0].y0, plane);
    blit_plane(canvas, 256, &result_reslt03[0], plane);
    made[2] = result_spr(256, 512, result_reslt03, 10, canvas, &made_size[2]);
    if (!made[0] || !made[1] || !made[2]) { refuse(reason, capacity, "out of memory"); goto done; }
    {
        Piece pieces[3] = {{"reslt1.spr", made[0], made_size[0]}, {"reslt02.spr", made[1], made_size[1]}, {summer ? "reslt04.spr" : "reslt03.spr", made[2], made_size[2]}};
        rc = write_archive(pieces, 3, out, out_size, reason, capacity);
    }
done:
    free(result.alpha); free(chara.alpha); free(canvas); free(plane);
    for (unsigned i = 0; i < 3; ++i) free(made[i]);
    free(members);
    return rc;
}

/* SPU/COMSE and SPU/BSE: structurally valid, silent sound banks with the PS2 shapes (counts only). Chunk ids are the four-character names
 * with every 32-bit word byte-reversed ("IECS" + reversed type). */
enum { SPU_TONE = 50, SPU_MAX = 16384 };
static void put_id(uint8_t *p, const char *type) { memcpy(p, "IECS", 4); p[4] = (uint8_t)type[3]; p[5] = (uint8_t)type[2]; p[6] = (uint8_t)type[1]; p[7] = (uint8_t)type[0]; }
static size_t make_hd(uint8_t *out, unsigned vags, const unsigned *tones, unsigned nsets, uint32_t body)
{
    size_t vagi_size = 0x10 + 12u * vags, table = 0x14, pos = table + 4 + 4u * nsets, blobs = 0;
    for (unsigned s = 0; s < nsets; ++s) blobs += 2 + (size_t)SPU_TONE * tones[s];
    size_t setb_size = pos + blobs, vagi_off = 0x50, setb_off = vagi_off + vagi_size, total = setb_off + setb_size;
    memset(out, 0, total);
    memcpy(out, "IECS", 4); memcpy(out + 4, "sreV", 4); wr32(out + 8, 0x10); wr32(out + 12, 0x20000);
    uint8_t *head = out + 0x10;
    put_id(head, "Head"); wr32(head + 8, 0x40); wr32(head + 12, (uint32_t)total); wr32(head + 16, body);
    wr32(head + 20, 0xFFFFFFFFu); wr32(head + 24, 0xFFFFFFFFu); wr32(head + 28, 0xFFFFFFFFu);
    wr32(head + 0x20, (uint32_t)vagi_off); wr32(head + 0x24, (uint32_t)setb_off);
    uint8_t *vagi = out + vagi_off;
    put_id(vagi, "Vagi"); wr32(vagi + 8, (uint32_t)vagi_size); wr32(vagi + 12, vags - 1);
    for (unsigned i = 0; i < vags; ++i) wr32(vagi + 0x10 + 4u * i, 0x10 + 4u * vags + 8u * i);
    for (unsigned i = 0; i < vags; ++i) { uint8_t *e = vagi + 0x10 + 4u * vags + 8u * i; wr32(e, 0); wr16(e + 4, 22050); e[6] = 0; e[7] = 0xFF; }
    uint8_t *setb = out + setb_off;
    put_id(setb, "Setb"); wr32(setb + 8, (uint32_t)setb_size); wr32(setb + 12, 0); wr32(setb + 16, (uint32_t)table); wr32(setb + 0x14, nsets - 1);
    size_t at = pos;
    for (unsigned s = 0; s < nsets; ++s) {
        wr32(setb + 0x18 + 4u * s, (uint32_t)at);
        at += 2;
        for (unsigned t = 0; t < tones[s]; ++t) { uint8_t *tone = setb + at; tone[9] = 0x64; tone[10] = 0x40; tone[19] = 3; at += SPU_TONE; }
    }
    return total;
}
static size_t make_sq(uint8_t *out, const unsigned *seqs, unsigned nsets)
{
    size_t base = 0x30, pos = 0x20 + 4u * nsets;
    uint8_t *sesq = out + base;
    memset(out, 0, SPU_MAX);
    for (unsigned s = 0; s < nsets; ++s) {
        size_t so = pos, hdr = 0x10 + 4u * seqs[s], seq_pos = so + hdr;
        uint8_t *set = sesq + so;
        wr32(sesq + 0x20 + 4u * s, (uint32_t)so);
        wr32(set, seqs[s] - 1); wr32(set + 4, 0x0C); set[8] = 0x78; set[9] = 0x40; wr16(set + 10, 1000); wr32(set + 12, 0xFFFFFFFFu);
        for (unsigned k = 0; k < seqs[s]; ++k) {
            size_t at = seq_pos + 20u * k;
            wr32(set + 0x10 + 4u * k, (uint32_t)at);
            uint8_t *q = sesq + at;
            wr32(q, 0x10); q[4] = 0x5A; q[5] = 0x40; wr16(q + 6, 1000); wr32(q + 8, 2); wr32(q + 12, 0); q[16] = 0; q[17] = 0xFF;
        }
        pos = so + hdr + 20u * seqs[s];
    }
    size_t total = base + pos;
    memcpy(out, "IECS", 4); memcpy(out + 4, "sreV", 4); wr32(out + 8, 0x10); wr32(out + 12, 0x20000);
    uint8_t *sequ = out + 0x10;
    put_id(sequ, "Sequ"); wr32(sequ + 8, 0x20); wr32(sequ + 12, (uint32_t)total); wr32(sequ + 16, 0xFFFFFFFFu); wr32(sequ + 20, 0xFFFFFFFFu);
    wr32(sequ + 24, (uint32_t)base); wr32(sequ + 28, 0xFFFFFFFFu);
    put_id(sesq, "Sesq"); wr32(sesq + 8, (uint32_t)pos); wr32(sesq + 12, nsets - 1); wr32(sesq + 16, 0x10); sesq[20] = 0x7F; sesq[21] = 0x40;
    wr16(sesq + 22, 1000); wr32(sesq + 24, 0xFFFFFFFFu); wr32(sesq + 28, 0xFFFFFFFFu);
    return total;
}
static int gen_spu(const char *name, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    static const unsigned comse_tones[] = {95}, comse_seqs[] = {11, 28, 28, 2, 4, 1}, bse_tones[] = {128, 125}, bse_seqs[] = {15, 16, 27, 6, 7, 15};
    int bse = !strncmp(name, "BSE.", 4);
    const char *ext = name + (bse ? 4 : 6);
    uint8_t *buffer = calloc(1, SPU_MAX);
    size_t n = 0;
    if (!buffer) return refuse(reason, capacity, "out of memory");
    if (!strcmp(ext, "HD")) n = bse ? make_hd(buffer, 61, bse_tones, 2, 32) : make_hd(buffer, 46, comse_tones, 1, 32);
    else if (!strcmp(ext, "SQ")) n = bse ? make_sq(buffer, bse_seqs, 6) : make_sq(buffer, comse_seqs, 6);
    else if (!strcmp(ext, "BD")) { buffer[17] = 1; n = 32; }   /* one silent ADPCM block (16 zero bytes), then an end block (flag 1) */
    else { free(buffer); return refuse(reason, capacity, "no such generated SPU file"); }
    *out = buffer; *out_size = n;
    return 0;
}

/* TITLE/LOGO.BIN: the PS2 archive with the two logo textures looked up by name (atlus_logo01.tmx 512x128, cri_logo01.tmx 1024x512, 4-bit),
 * each fully transparent. Golden's logos have other names and sizes (stage-A stand-in: a blank logo screen for the PS2 duration). */
static uint8_t *transparent_tmx(unsigned w, unsigned h, size_t *size)
{
    size_t total = TMX_HEADER + 0x40 + (size_t)w * h / 2;
    uint8_t *p = calloc(1, total);
    if (!p) return NULL;
    wr16(p, 2); wr16(p + 2, 0); wr32(p + 4, (uint32_t)total);
    memcpy(p + 8, "TMX0", 4);
    wr16(p + 0x10, 1); wr16(p + 0x12, w); wr16(p + 0x14, h); wr16(p + 0x16, 0x14);
    *size = total;
    return p;
}
/* BUSTUP/<name>.BIN: the PS2 archive (b<name>.tmx 512 x 256 and m<name>.tmx 512 x 64, 8-bit, 838 of the 844 PS2 files) with both textures fully
 * transparent. Golden's portraits are 1024 x 1024 RGBA with other names (34 names in common) and are not converted yet (stage-A stand-in: dialogs
 * show no portrait). */
static uint8_t *transparent_tmx8(unsigned w, unsigned h, size_t *size)
{
    size_t total = TMX_HEADER + 0x400 + (size_t)w * h;
    uint8_t *p = calloc(1, total);
    if (!p) return NULL;
    wr16(p, 2); wr16(p + 2, 0); wr32(p + 4, (uint32_t)total);
    memcpy(p + 8, "TMX0", 4);
    wr16(p + 0x10, 1); wr16(p + 0x12, w); wr16(p + 0x14, h); wr16(p + 0x16, 0x13);
    *size = total;
    return p;
}
int p4_golden_bustup_shell(const char *file_name, uint8_t **out, size_t *out_size)
{
    /* file_name is "B33_1_0.BIN": members "b33_1_0.tmx" and "m33_1_0.tmx" (the PS2 loader looks them up by name) */
    char base[64], bname[72], mname[72];
    size_t n = strlen(file_name);
    if (n < 5 || n - 4 >= sizeof base || !file_name[0]) return -1;
    memcpy(base, file_name + 1, n - 5);
    base[n - 5] = 0;
    snprintf(bname, sizeof bname, "b%s.tmx", base);
    snprintf(mname, sizeof mname, "m%s.tmx", base);
    for (char *c = bname; *c; ++c) if (*c >= 'A' && *c <= 'Z') *c = (char)(*c + 32);
    for (char *c = mname; *c; ++c) if (*c >= 'A' && *c <= 'Z') *c = (char)(*c + 32);
    size_t sizes[2] = {0, 0};
    uint8_t *made[2] = {transparent_tmx8(512, 256, &sizes[0]), transparent_tmx8(512, 64, &sizes[1])};
    char reason[64];
    int result = -1;
    if (made[0] && made[1]) {
        Piece pieces[2] = {{bname, made[0], sizes[0]}, {mname, made[1], sizes[1]}};
        result = write_archive(pieces, 2, out, out_size, reason, sizeof reason);
    }
    free(made[0]); free(made[1]);
    return result;
}
static int gen_logo(uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    static const char *const names[2] = {"atlus_logo01.tmx", "cri_logo01.tmx"};
    static const unsigned dims[2][2] = {{512, 128}, {1024, 512}};
    Piece pieces[2];
    uint8_t *made[2] = {0};
    int result = -1;
    for (unsigned i = 0; i < 2; ++i) {
        size_t n = 0;
        made[i] = transparent_tmx(dims[i][0], dims[i][1], &n);
        if (!made[i]) { refuse(reason, capacity, "out of memory"); goto done; }
        pieces[i] = (Piece){names[i], made[i], n};
    }
    result = write_archive(pieces, 2, out, out_size, reason, capacity);
done:
    for (unsigned i = 0; i < 2; ++i) free(made[i]);
    return result;
}

static uint8_t *silent_adx(size_t *size);
uint8_t *p4_golden_silent_adx(size_t *size) { return silent_adx(size); }
int p4_golden_generated_boot_file(const char *key, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    static const char *const spu[] = {"COMSE.HD", "COMSE.BD", "COMSE.SQ", "BSE.HD", "BSE.BD", "BSE.SQ"};
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!key || !out || !out_size) return refuse(reason, capacity, "no output");
    if (ieq(key, "CAMP/ICON.BIN")) return gen_camp_icon(out, out_size, reason, capacity);
    if (ieq(key, "MEMCARD/SAVE_LOAD.SPR")) {
        /* the save / load screen's sprites (the PS2 memory card UI; Golden's memcard/mcpanel.arc is another file and no save is offered in stage A): a blank SPR0 of 4 textures and 256 records
         * (labelled stage-A deviation: the screen draws no art) */
        *out = blank_spr(4, 256, out_size);
        return *out ? 0 : refuse(reason, capacity, "out of memory");
    }
    {   /* the other PS2 sprite files Golden has no counterpart of (the facility menus, the weather news, the party face icons: the table shapes of the owner's disc, `golden-first-bosses-map.json`
         * ps2_spr_files); a blank SPR0 of that texture / sprite count (labelled stage-A deviation: those screens draw no art; a missing file made the facility event retry its load every frame) */
        static const struct { const char *key; unsigned tex, sprites; } shells[] = {
            {"FONT/GAME_HELP02.SPR", 1, 9}, {"FONT/WEATHER_NEWS.SPR", 4, 23}, {"CAMP/PARTY/FLD_KAO_ITEM01.SPR", 2, 3}, {"FACILITY/I_JMES01.SPR", 1, 2},
            {"FACILITY/BONUS_EXP01.SPR", 2, 13}};
        for (size_t i = 0; i < sizeof shells / sizeof shells[0]; ++i)
            if (ieq(key, shells[i].key)) {
                *out = blank_spr(shells[i].tex, shells[i].sprites, out_size);
                return *out ? 0 : refuse(reason, capacity, "out of memory");
            }
        if ((!strncmp(key, "CAMP/PARTY/FLD_KAO0", 19) && strlen(key) == 24 && ieq(key + 20, ".SPR") && key[19] >= '0' && key[19] <= '9') ||
            (!strncmp(key, "CAMP/PARTY/FLD_KAO", 18) && strlen(key) == 24 && ieq(key + 20, ".SPR"))) {
            *out = blank_spr(1, 1, out_size);
            return *out ? 0 : refuse(reason, capacity, "out of memory");
        }
        if (!strncmp(key, "FACILITY/I_JMES_B", 17) && strlen(key) == 23 && ieq(key + 19, ".SPR")) {
            *out = blank_spr(1, 2, out_size);
            return *out ? 0 : refuse(reason, capacity, "out of memory");
        }
    }
    if (strlen(key) > 14 && !strncmp(key, "FONT/JYOU_", 10) && ieq(key + strlen(key) - 4, ".SPR") && !strchr(key + 5, '/')) {
        /* the facility message assist sprites (FONT/JYOU_01.SPR, JYOU_nn_A/B.SPR; fclMisc MsgAssist): Golden's font sprites are other files; a blank SPR0 of 64 records (labelled stage-A deviation: the
         * assist art draws nothing) */
        *out = blank_spr(1, 64, out_size);
        return *out ? 0 : refuse(reason, capacity, "out of memory");
    }
    if (!strncmp(key, "FACILITY/EFFECT/GL0", 19) && key[19] >= '2' && key[19] <= '6' && ieq(key + 20, ".EPL")) {
        /* the Velvet Room card-grow flashes (see the Velvet Room stand-in textures): the empty effect */
        *out = p4_golden_empty_epl(out_size);
        return *out ? 0 : refuse(reason, capacity, "out of memory");
    }
    {
        uint8_t *standin = p4_golden_combine_standin_tmx(key, out_size);
        if (standin) { *out = standin; return 0; }
    }
    if (ieq(key, "TITLE/LOGO.BIN")) return gen_logo(out, out_size, reason, capacity);
    if (ieq(key, "DICT/P4_NAMEENT01.SPR")) {
        /* the name entry screen's sprite file (PS2: 5 textures, 183 sprites): a blank shell of that table shape (Golden's p4p_nameent01x2.spr is a 2x file of another
         * layout; stage-A stand-in: the screen draws no art, its text and input run through the PS2 code) */
        *out = blank_spr(5, 183, out_size);
        return *out ? 0 : refuse(reason, capacity, "out of memory");
    }
    if (strlen(key) > 17 && !strncmp(key, "SOUND/BATTLE/", 13) && (ieq(key + strlen(key) - 4, ".AHX") || ieq(key + strlen(key) - 4, ".ADX")) && !strchr(key + 13, '/')) {
        /* the battle voices (and the .ADX streams without a Golden cue, BOKO / EM109_END; the others are routed to their cue by golden_cpk_vfs.c) (SOUND/BATTLE/EMnnn_END.AHX and the like, one-shot streams): Golden's battle voices are cue-sheet waves of other names; the silent ADX of the BGM stand-in
         * (labelled stage-A deviation: those battle voices are silent) */
        size_t adx_size = 0;
        *out = silent_adx(&adx_size);
        if (!*out) return refuse(reason, capacity, "out of memory");
        *out_size = adx_size;
        return 0;
    }
    if (strlen(key) > 16 && !strncmp(key, "MODEL/PLAYER/", 13) && ieq(key + strlen(key) - 4, ".ACX") && !strchr(key + 13, '/')) {
        /* the party member's battle voice bank as a field-started battle asks for it (mdlAppBindObjectRecord "%splayer/bc%03X.acx" with the main volume's "model/" prefix): the same silent bank
         * (labelled stage-A deviation) */
        return p4_golden_generated_boot_file("MODEL_BTL/PLAYER/BC001.ACX", out, out_size, reason, capacity);
    }
    if (strlen(key) > 16 && !strncmp(key, "MODEL_BTL/", 10) && ieq(key + strlen(key) - 4, ".ACX") && (!strncmp(key + 10, "ENEMY/", 6) || !strncmp(key + 10, "PLAYER/", 7))) {
        /* the battle voice banks (MODEL_BTL/ENEMY/EMnnn.ACX, PLAYER/BCnnn[_cN].ACX; CRI ACX: big-endian {reserved, count}, then {offset, size} per ADX file): Golden's battle voices are cue-sheet
         * waves of other names; a bank of 32 files that are all the silent ADX (labelled stage-A deviation: those battle voices are silent) */
        enum { ACX_FILES = 32 };
        size_t adx_size = 0;
        uint8_t *adx = silent_adx(&adx_size);
        if (!adx) return refuse(reason, capacity, "out of memory");
        const size_t first = (8 + 8 * (size_t)ACX_FILES + 0x1F) / 0x20 * 0x20, total = first + adx_size;
        uint8_t *acx = calloc(1, total);
        if (!acx) { free(adx); return refuse(reason, capacity, "out of memory"); }
        acx[7] = ACX_FILES;
        for (unsigned i = 0; i < ACX_FILES; ++i) {
            uint8_t *e = acx + 8 + 8u * i;
            e[0] = (uint8_t)(first >> 24); e[1] = (uint8_t)(first >> 16); e[2] = (uint8_t)(first >> 8); e[3] = (uint8_t)first;
            e[4] = (uint8_t)(adx_size >> 24); e[5] = (uint8_t)(adx_size >> 16); e[6] = (uint8_t)(adx_size >> 8); e[7] = (uint8_t)adx_size;
        }
        memcpy(acx + first, adx, adx_size);
        free(adx);
        *out = acx; *out_size = total;
        return 0;
    }
    if (!strncmp(key, "BGM/", 4)) {
        /* the PS2 BGM volume holds one ADX file per track (01.ADX..115.ADX); Golden's music is ACB cue waves with another numbering, so every track is the
         * silent stand-in of the title music (labelled stage-A deviation: no music) */
        const char *name = key + 4;
        unsigned n = 0, digits = 0;
        while (name[digits] >= '0' && name[digits] <= '9' && digits < 4) n = n * 10 + (unsigned)(name[digits++] - '0');
        if ((digits == 2 || digits == 3) && n >= 1 && n <= 115 && (!strcmp(name + digits, ".ADX") || !strcmp(name + digits, ".adx"))) {
            size_t adx_size = 0;
            *out = silent_adx(&adx_size);
            if (!*out) return refuse(reason, capacity, "out of memory");
            *out_size = adx_size;
            return 0;
        }
        return 1;
    }
    if (!strncmp(key, "ENV_", 4) || !strncmp(key, "env_", 4)) {
        /* an environment sound without a single-wave cue: the silent ADX of the BGM stand-in */
        const char *name = key + 4;
        if (name[0] >= '0' && name[0] <= '9' && name[1] >= '0' && name[1] <= '9' && name[2] >= '0' && name[2] <= '9' && (!strcmp(name + 3, ".ADX") || !strcmp(name + 3, ".adx"))) {
            size_t adx_size = 0;
            *out = silent_adx(&adx_size);
            if (!*out) return refuse(reason, capacity, "out of memory");
            *out_size = adx_size;
            return 0;
        }
        return 1;
    }
    if (!strncmp(key, "SOUND/EVENT/EVE_", 16) || !strncmp(key, "sound/event/eve_", 16)) {
        /* an event sound without a single-wave Golden cue (or on an install without the music bank): the silent ADX of the BGM stand-in */
        const char *name = key + 16;
        if (name[0] >= '0' && name[0] <= '9' && name[1] >= '0' && name[1] <= '9' && name[2] >= '0' && name[2] <= '9' && (!strcmp(name + 3, ".ADX") || !strcmp(name + 3, ".adx"))) {
            size_t adx_size = 0;
            *out = silent_adx(&adx_size);
            if (!*out) return refuse(reason, capacity, "out of memory");
            *out_size = adx_size;
            return 0;
        }
        return 1;
    }
    if (ieq(key, "SMAP/I_MINI_MAP01.SPR")) return p4_golden_minimap_shell(out, out_size) ? refuse(reason, capacity, "out of memory") : 0;
    if (!strncmp(key, "SPU/", 4) || !strncmp(key, "spu/", 4))
        for (unsigned i = 0; i < sizeof spu / sizeof spu[0]; ++i)
            if (ieq(key + 4, spu[i])) return gen_spu(spu[i], out, out_size, reason, capacity);
    return 1;                                                           /* not a generated file */
}

/* ---- battle/btleff.bin (docs/golden_mode/specs/re/btleff-bin-golden-vs-ps2.md) --------------------------------------------- */

enum { BED_PREFIX = 0x630, BED_BANK = 0x314, BED_SLOT = 0x18, BED_SLOT_FE = 0xFE, BED_SLOTS = 32, BTLEFF_ENTRIES = 48, BTL_EPL_DEPTH = 4 };
/* The reasons the PS2 builder cannot take the EPL graph at buf[base..]: 1 = at least one part it cannot build (kind above 32, version above
 * 210, a kind-3 adjunct that is not a PS2 model resource, a nested EP/EPL with the same problems), 0 = builds, -1 = malformed. */
static int btl_epl_bad(const uint8_t *buf, size_t size, size_t base, unsigned depth)
{
    int bad = 0;
    if (base > size || size - base < EPL_ROOT) return -1;
    int32_t count = (int32_t)rd32(buf + base + 0x80);
    uint32_t array = rd32(buf + base + 0x88);
    if (count < 0 || (uint64_t)base + array + (uint64_t)count * EPL_PART > size) return -1;
    for (int32_t i = 0; i < count; ++i) {
        size_t p = base + array + (size_t)i * EPL_PART;
        uint32_t flags = rd32(buf + p + 0x98), ref = rd32(buf + p + 0x90);
        if (flags & 1) continue;
        size_t e = base + ref;
        if (e > size || size - e < 0x2C) return -1;
        uint32_t version = rd32(buf + e), kind = rd16(buf + e + 4), akind = rd16(buf + e + 28), ao = rd32(buf + e + 32), al = rd32(buf + e + 36);
        if (ao && (uint64_t)e + ao + al > size) return -1;
        const uint8_t *adj = ao ? buf + e + ao : buf;
        size_t adj_size = ao ? al : 0;
        if (kind > EPL_MAX_KIND || version > EPL_MAX_VERSION) bad = 1;
        if (akind == 3 && !(adj_size >= 4 && ((adj[0] == 0xF0 && adj[1] == 0x00 && adj[2] == 0xF0 && adj[3] == 0xF0) ||
                                              (adj[0] == 0x10 && adj[1] == 0x00 && adj[2] == 0x00 && adj[3] == 0x00)))) bad = 1;
        if (akind == 6 && depth < BTL_EPL_DEPTH) {
            int nested = btl_epl_bad(adj, adj_size, 0, depth + 1);
            if (nested < 0) return -1;
            if (nested) bad = 1;
        }
        if (akind == 5 && depth < BTL_EPL_DEPTH) {
            if (adj_size < 6) return -1;
            if (rd16(adj + 4) > EPL_MAX_KIND || rd32(adj) > EPL_MAX_VERSION) bad = 1;
        }
    }
    return bad;
}
/* Drops the live slots the builder cannot take: per bank the survivors are compacted to a live prefix, the freed slots become FE, the live
 * count is rewritten; every EPL byte stays. A dummy member (8 bytes) passes unchanged. */
static int prune_bed(const uint8_t *bed, size_t size, uint8_t **out, size_t *out_size, unsigned *dropped, char *reason, size_t capacity)
{
    *out = NULL;
    if (size == 8) {
        *out = malloc(8);
        if (!*out) return refuse(reason, capacity, "out of memory");
        memcpy(*out, bed, 8); *out_size = 8;
        return 0;
    }
    if (size < BED_PREFIX || memcmp(bed, "BED400\0\0", 8)) return refuse(reason, capacity, "btleff: a member is not a BED400");
    uint8_t *copy = malloc(size);
    if (!copy) return refuse(reason, capacity, "out of memory");
    memcpy(copy, bed, size);
    for (unsigned b = 0; b < 2; ++b) {
        size_t head = 8 + (size_t)b * BED_BANK;
        unsigned count = rd16(bed + head + 8), kept = 0;
        uint8_t keep[BED_SLOTS][BED_SLOT];
        if (count > BED_SLOTS) { free(copy); return refuse(reason, capacity, "btleff: live slot count above 32"); }
        for (unsigned i = 0; i < count; ++i) {
            const uint8_t *slot = bed + head + 0x14 + (size_t)i * BED_SLOT;
            if (slot[0] != 7) { free(copy); return refuse(reason, capacity, "btleff: a live slot is not a direct EPL slot"); }
            int bad = btl_epl_bad(bed, size, rd32(slot + 4), 0);
            if (bad < 0) { free(copy); return refuse(reason, capacity, "btleff: malformed EPL in a slot"); }
            if (bad) { if (dropped) ++*dropped; }
            else memcpy(keep[kept++], slot, BED_SLOT);
        }
        for (unsigned i = 0; i < BED_SLOTS; ++i) {
            uint8_t *slot = copy + head + 0x14 + (size_t)i * BED_SLOT;
            if (i < kept) memcpy(slot, keep[i], BED_SLOT);
            else { memset(slot, 0, BED_SLOT); slot[0] = BED_SLOT_FE; }
        }
        wr16(copy + head + 8, kept);
    }
    *out = copy; *out_size = size;
    return 0;
}

/* battle/btleff.bin (PAK v2, 49 members: the 48 PS2 effect banks in order, then R_BLOCK.BED) -> BATTLE/EFFECT/BTLEFF.BIN: the first 48 members in
 * order (the PS2 reads them by index) with the unbuildable slots pruned; R_BLOCK.BED is dropped. */
int p4_golden_btleff_to_ps2(const uint8_t *pak2, size_t size, uint8_t **out, size_t *out_size, unsigned *dropped, char *reason, size_t capacity)
{
    Member members[PAK_MAX];
    Piece pieces[BTLEFF_ENTRIES];
    uint8_t *made[BTLEFF_ENTRIES] = {0};
    unsigned count = 0;
    int result = -1;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (dropped) *dropped = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    if (parse_pak2(pak2, size, members, &count, reason, capacity)) return -1;
    if (count != BTLEFF_ENTRIES + 1 || !ieq(members[BTLEFF_ENTRIES].name, "R_BLOCK.BED"))
        return refuse(reason, capacity, "btleff pack: not 48 effect banks followed by R_BLOCK.BED");
    for (unsigned i = 0; i < BTLEFF_ENTRIES; ++i) {
        size_t n = 0;
        if (prune_bed(members[i].bytes, members[i].size, &made[i], &n, dropped, reason, capacity)) goto done;
        pieces[i] = (Piece){members[i].name, made[i], n};
    }
    result = write_archive(pieces, BTLEFF_ENTRIES, out, out_size, reason, capacity);
done:
    for (unsigned i = 0; i < BTLEFF_ENTRIES; ++i) free(made[i]);
    return result;
}

/* ---- third wave: title archive, field data task files, field map sprites (docs/golden_mode/specs/re/title-bin-golden-vs-ps2.md,
 * fld-data-task-golden-vs-ps2.md, minimap-spr-golden-vs-ps2.md, boot-chain-survey-b10.md) ------------------------------------ */

enum { TITLE_GOLDEN_MEMBERS = 14, TITLE_PS2_MEMBERS = 18, ADX_FRAMES = 7251, ADX_HEAD = 0x28 };
static const char *const title_golden_names[TITLE_GOLDEN_MEMBERS] = {
    "fc001_title01.AMD", "fc002_title01.AMD", "fc003_title01.AMD", "fc004_title01.AMD", "fc005_title01.AMD", "fc006_title01.AMD",
    "fc007_title01.AMD", "fc008_title01.AMD", "PERSONA4theGOLDENmoji.tmx", "PRESS_ANY_BUTTONmoji.tmx", "P4Glogo.tmx",
    "Index_Corporationlogo.tmx", "title.plg", "p4g_menu01spr.spr"};
/* the PS2 member order: two sprite lists, the eight character models, the seven shadow models, the BGM */
static const char *const title_ps2_names[TITLE_PS2_MEMBERS] = {
    "p4_tittle01.spr", "tittle_bg01.spr", "tc01.RMD", "tc02.RMD", "tc03.RMD", "tc04.RMD", "tc05.RMD", "tc06.RMD", "tc07.RMD", "tc08.RMD",
    "tc01s.RMD", "tc02s.RMD", "tc03s.RMD", "tc04s.RMD", "tc05s.RMD", "tc06s.RMD", "tc07s.RMD", "TITLE_S.ADX"};
static const uint8_t adx_header[ADX_HEAD] = {
    0x80, 0x00, 0x00, 0x24, 0x03, 0x12, 0x04, 0x02, 0x00, 0x00, 0x5d, 0xc0, 0x00, 0x03, 0x8a, 0x58, 0x01, 0xf4, 0x04, 0x00, 0x00, 0x00, 0x00, 0x00,
    0x00, 0x16, 0x00, 0x16, 0x00, 0x16, 0x00, 0x16, 0x00, 0x00, 0x28, 0x63, 0x29, 0x43, 0x52, 0x49};
static const uint8_t amd_magic[18] = {'C', 'H', 'N', 'K', 1, 0, 0, 0, 'M', 'O', 'D', 'E', 'L', '_', 'D', 'A', 'T', 'A'};
/* TITLE_S.ADX stand-in: the PS2 header, 7,251 all-zero 2-channel frames (scale 0: silence) and the end frame; 261,094 bytes like the PS2 file. */
static uint8_t *silent_adx(size_t *size)
{
    size_t total = ADX_HEAD + 36u * ADX_FRAMES + 18;
    uint8_t *adx = calloc(1, total);
    if (!adx) return NULL;
    memcpy(adx, adx_header, ADX_HEAD);
    adx[total - 18] = 0x80; adx[total - 17] = 0x01; adx[total - 16] = 0x00; adx[total - 15] = 0x0e;
    *size = total;
    return adx;
}
/* Golden title/title.bin (kind-1 archive, 14 members) -> the PS2 archive with its 17 names in PS2 order: blank SPR shells of the PS2 table shapes,
 * the silent BGM, and fifteen model members that carry AMD payloads (Golden mode refuses the PS2 RMD layout): inert = Golden's field/base.AMD for all
 * fifteen (the qualified source the model-memory seam already admits); otherwise tc01..tc08.RMD carry the eight Golden title AMDs. */
static int p4_golden_title_to_ps2_impl(Member *members, const uint8_t *in, size_t size, const uint8_t *base_amd, size_t base_size, int inert, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    Piece pieces[TITLE_PS2_MEMBERS];
    uint8_t *made[TITLE_PS2_MEMBERS] = {0};
    unsigned count = 0;
    int result = -1;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    if (parse_kind1(in, size, members, &count, reason, capacity)) return -1;
    if (count != TITLE_GOLDEN_MEMBERS) return refuse(reason, capacity, "title archive: not the fourteen known Golden members");
    for (unsigned i = 0; i < count; ++i)
        if (strcmp(members[i].name, title_golden_names[i])) return refuse(reason, capacity, "title archive: Golden members are not the six known groups in order");
    for (unsigned i = 0; i < 8; ++i)
        if (members[i].size < sizeof amd_magic || memcmp(members[i].bytes, amd_magic, sizeof amd_magic))
            return refuse(reason, capacity, "title archive: a title model is not an AMD (CHNK MODEL_DATA)");
    if (!base_amd || base_size < sizeof amd_magic || memcmp(base_amd, amd_magic, sizeof amd_magic)) return refuse(reason, capacity, "title archive: the base model is not an AMD");
    for (unsigned i = 0; i < TITLE_PS2_MEMBERS; ++i) {
        const char *name = title_ps2_names[i];
        size_t n = 0;
        if (i < 2) {
            made[i] = i == 0 ? blank_spr(8, 16, &n) : blank_spr(1, 1, &n);
            pieces[i] = (Piece){name, made[i], n};
            if (!made[i]) { refuse(reason, capacity, "out of memory"); goto done; }
        } else if (i == TITLE_PS2_MEMBERS - 1) {
            made[i] = silent_adx(&n);
            pieces[i] = (Piece){name, made[i], n};
            if (!made[i]) { refuse(reason, capacity, "out of memory"); goto done; }
        } else if (!inert && i < 10) {
            pieces[i] = (Piece){name, members[i - 2].bytes, members[i - 2].size};
        } else {
            pieces[i] = (Piece){name, base_amd, base_size};
        }
    }
    result = write_archive(pieces, TITLE_PS2_MEMBERS, out, out_size, reason, capacity);
done:
    for (unsigned i = 0; i < TITLE_PS2_MEMBERS; ++i) free(made[i]);
    return result;
}
int p4_golden_title_to_ps2(const uint8_t *in, size_t size, const uint8_t *base_amd, size_t base_size, int inert, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    /* the member table is on the heap: the caller can be a guest coroutine with a 64 KiB stack */
    Member *members = calloc(PAK_MAX, sizeof *members);
    if (!members) return refuse(reason, capacity, "out of memory");
    int result = p4_golden_title_to_ps2_impl(members, in, size, base_amd, base_size, inert, out, out_size, reason, capacity);
    free(members);
    return result;
}

/* field/fld_smap.bin (PAK v2, 30 members) -> FIELD/FLD_SMAP.BIN: the same names and payloads in the PS2 kind-1 container. */
static const char *const smap_names[30] = {
    "smap01.tmx", "smap02.tmx", "smap02_01.tmx", "smap02_02.tmx", "smap03.tmx", "smap04.tmx", "smap05.tmx", "smap06.tmx", "smap07.tmx", "smap08.tmx",
    "smap09.tmx", "smap09_01.tmx", "smap09_02.tmx", "smap10.tmx", "smap10_01.tmx", "smap10_02.tmx", "smap11.tmx", "smap11_01.tmx", "smap11_02.tmx",
    "smap12.tmx", "smap12_01.tmx", "smap12_02.tmx", "smap13.tmx", "smap13_01.tmx", "smap13_02.tmx", "smap13_03.tmx", "smap14.tmx", "smap14_01.tmx",
    "smap14_02.tmx", "smap14_03.tmx"};
/* A plain 4-bit TMX0 (flag 0) whose size matches its header: the checks of the PS2 TMX parser, which accepts nothing else the title and map code use. */
static int plain_tmx4(const uint8_t *t, size_t size)
{
    if (size < TMX_HEADER || t[0] != 2 || t[1] != 0 || memcmp(t + 8, "TMX", 3)) return 0;
    uint32_t total = rd32(t + 4);
    unsigned w = rd16(t + 0x12), h = rd16(t + 0x14), psm = rd16(t + 0x16);
    return rd16(t + 2) == 0 && psm == 0x14 && total == size && total == TMX_HEADER + 0x40 + (size_t)w * h / 2;
}
static int p4_golden_fld_smap_to_ps2_impl(Member *members, const uint8_t *pak2, size_t size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    Piece pieces[30];
    unsigned count = 0;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    if (parse_pak2(pak2, size, members, &count, reason, capacity)) return -1;
    if (count != 30) return refuse(reason, capacity, "field map textures: not the 30 table names");
    for (unsigned i = 0; i < 30; ++i) {
        if (strcmp(members[i].name, smap_names[i])) return refuse(reason, capacity, "field map textures: Golden members are not the 30 table names in order");
        if (!plain_tmx4(members[i].bytes, members[i].size)) return refuse(reason, capacity, "field map textures: a member is not a plain 4-bit TMX0");
        pieces[i] = (Piece){members[i].name, members[i].bytes, members[i].size};
    }
    return write_archive(pieces, 30, out, out_size, reason, capacity);
}
int p4_golden_fld_smap_to_ps2(const uint8_t *pak2, size_t size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    /* the member table is on the heap: the caller can be a guest coroutine with a 64 KiB stack */
    Member *members = calloc(PAK_MAX, sizeof *members);
    if (!members) return refuse(reason, capacity, "out of memory");
    int result = p4_golden_fld_smap_to_ps2_impl(members, pak2, size, out, out_size, reason, capacity);
    free(members);
    return result;
}

/* model/pack/<name>.pac (Golden: PAK v2 with the members {<name>.se, <name>.AMD}) -> MODEL/PACK/<NAME>.PAC: the PS2 kind-1 archive mdlCreateModelObjectFromResource reads through H_Cdvd_GetArchiveEntry:
 * entry 0 = the model (the pointer and size that become the model memory pair), entry 1 = the model's sound bank (mdlSeRequestLoad). Golden stores the sound member first; the archive carries the AMD first.
 * The sound bank is the PS2 shape with nothing in it: three bank headers (0x100 bytes each, u32 size 0 at +0xFC; a type-2 enemy model splits the entry into three header-prefixed chunks, a type-1 party
 * model copies the entry), so model-bound sounds are silent (labelled stage-A deviation). A pac with no sound member (bc005.pac) gets the same empty bank. */
static P4GoldenPacSeBuilder pack_se_builder;
void p4_golden_ps2_packs_set_se_builder(P4GoldenPacSeBuilder builder) { pack_se_builder = builder; }
static int p4_golden_pac_to_ps2_impl(Member *members, const uint8_t *pak2, size_t size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    unsigned count = 0;
    int model = -1;
    static const uint8_t no_sound[3 * ENTRY];
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    if (parse_pak2(pak2, size, members, &count, reason, capacity)) return -1;
    for (unsigned i = 0; i < count; ++i) {
        size_t n = strlen(members[i].name);
        if (n > 4 && ieq(members[i].name + n - 4, ".AMD")) { if (model >= 0) return refuse(reason, capacity, "model pack: two AMD members"); model = (int)i; }
    }
    if (model < 0) return refuse(reason, capacity, "model pack: no AMD member");
    if (members[model].size < 16 || memcmp(members[model].bytes, "CHNK", 4)) return refuse(reason, capacity, "model pack: the AMD member is not a Golden model");
    Piece pieces[2] = {{members[model].name, members[model].bytes, members[model].size}, {"se", no_sound, sizeof no_sound}};
    /* The sound member (Golden's ACB of the model's sounds): with the enemy sound builder registered the PS2 sound bank entry is {.hd, .bd, .sq} filled with Golden's cues (golden_enemy_se.h);
     * a model without a playable cue, or a failure, keeps the empty bank. */
    uint8_t *hd = NULL, *bd = NULL, *sq = NULL, *bank = NULL;
    size_t hd_size = 0, bd_size = 0, sq_size = 0, bank_size = 0;
    if (pack_se_builder) {
        for (unsigned i = 0; i < count; ++i) {
            size_t n = strlen(members[i].name);
            if (n <= 3 || !ieq(members[i].name + n - 3, ".SE")) continue;
            char base[40], why[160] = "";
            snprintf(base, sizeof base, "%.*s", (int)(n - 3), members[i].name);
            int built = pack_se_builder(members[i].bytes, members[i].size, base, &hd, &hd_size, &bd, &bd_size, &sq, &sq_size, why, sizeof why);
            if (!built) {
                char hd_name[48], bd_name[48], sq_name[48];
                snprintf(hd_name, sizeof hd_name, "%s.hd", base); snprintf(bd_name, sizeof bd_name, "%s.bd", base); snprintf(sq_name, sizeof sq_name, "%s.sq", base);
                Piece bank_pieces[3] = {{hd_name, hd, hd_size}, {bd_name, bd, bd_size}, {sq_name, sq, sq_size}};
                char again[160] = "";
                if (!write_archive(bank_pieces, 3, &bank, &bank_size, again, sizeof again)) { pieces[1].name = "se"; pieces[1].bytes = bank; pieces[1].size = bank_size; }
                else { fprintf(stderr, "Golden enemy sounds %s: the bank archive could not be written (%s); the model stays silent%c", base, again, 10); bank = NULL; }
            } else if (built < 0) fprintf(stderr, "Golden enemy sounds %s: %s; the model stays silent%c", base, why[0] ? why : "refused", 10);
            break;
        }
    }
    int written = write_archive(pieces, 2, out, out_size, reason, capacity);
    free(hd); free(bd); free(sq); free(bank);
    return written;
}
int p4_golden_pac_to_ps2(const uint8_t *pak2, size_t size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    Member *members = calloc(PAK_MAX, sizeof *members);
    if (!members) return refuse(reason, capacity, "out of memory");
    int result = p4_golden_pac_to_ps2_impl(members, pak2, size, out, out_size, reason, capacity);
    free(members);
    return result;
}

/* BATTLE/RESULT/BR_MSG.BIN (the victory screen's message banks, btlResultSimple.c reads entry 0 as a message record): Golden keeps the two banks of the result screen as the members sysmsg0_br.bmd and
 * sysmsg1_br.bmd of battle/result/simple_w.arc (PAK v2; the same two in simple_s.arc); the PS2 archive carries them in that order. The BMD record is the PS2 message record. */
int p4_golden_br_msg_to_ps2(const uint8_t *pak2, size_t size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    Member *members = calloc(PAK_MAX, sizeof *members);
    unsigned count = 0;
    int result;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!members) return refuse(reason, capacity, "out of memory");
    if (!out || !out_size) { free(members); return refuse(reason, capacity, "no output"); }
    if (parse_pak2(pak2, size, members, &count, reason, capacity)) { free(members); return -1; }
    Piece pieces[2] = {{0}};
    unsigned found = 0;
    for (unsigned i = 0; i < count && found < 2; ++i) {
        size_t n = strlen(members[i].name);
        if (n > 4 && ieq(members[i].name + n - 4, ".BMD")) pieces[found++] = (Piece){members[i].name, members[i].bytes, members[i].size};
    }
    result = found == 2 ? write_archive(pieces, 2, out, out_size, reason, capacity) : refuse(reason, capacity, "result pack: not two message banks");
    free(members);
    return result;
}

/* field/fld_effect.bin (kind-1, ENCONT_N.EPL, F_HAKEN.EPL, P_HAKEN.EPL) -> the PS2 file: the first two members, byte-identical to the PS2 file. */
static int p4_golden_fld_effect_to_ps2_impl(Member *members, const uint8_t *in, size_t size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    static const char *const names[3] = {"ENCONT_N.EPL", "F_HAKEN.EPL", "P_HAKEN.EPL"};
    Piece pieces[2];
    unsigned count = 0;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    if (parse_kind1(in, size, members, &count, reason, capacity)) return -1;
    if (count != 3) return refuse(reason, capacity, "field effect archive: not the three known members");
    for (unsigned i = 0; i < 3; ++i)
        if (strcmp(members[i].name, names[i])) return refuse(reason, capacity, "field effect archive: Golden members are not the three known ones in order");
    for (unsigned i = 0; i < 2; ++i) pieces[i] = (Piece){members[i].name, members[i].bytes, members[i].size};
    return write_archive(pieces, 2, out, out_size, reason, capacity);
}
int p4_golden_fld_effect_to_ps2(const uint8_t *in, size_t size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    /* the member table is on the heap: the caller can be a guest coroutine with a 64 KiB stack */
    Member *members = calloc(PAK_MAX, sizeof *members);
    if (!members) return refuse(reason, capacity, "out of memory");
    int result = p4_golden_fld_effect_to_ps2_impl(members, in, size, out, out_size, reason, capacity);
    free(members);
    return result;
}

/* field/lmap_spr/l_map_NN.arc (PAK v2, 10 members) -> FIELD/FLD_LMAP(NN+1).BIN: the five PS2 area sprites, each the Golden SPR (identical sprite entries) with its
 * doubled 8-bit texture decimated 2 x 2 and the doubled flag cleared; the member sizes equal the PS2's. */
static int one_texture_spr(const uint8_t *spr, size_t size, const uint8_t **tex, size_t *tex_size, unsigned *sprites)
{
    if (size < SPR_HEADER || memcmp(spr + 8, "SPR0", 4) || rd16(spr + 0x14) != 1) return -1;
    unsigned sc = rd16(spr + 0x16);
    if (SPR_HEADER + 8u * (1 + sc) > size) return -1;
    uint32_t off = rd32(spr + SPR_HEADER + 4);
    if (off > size || size - off < TMX_HEADER) return -1;
    uint32_t t = rd32(spr + off + 4);
    if (t > size - off) return -1;
    for (unsigned i = 0; i < sc; ++i) {
        uint32_t e = rd32(spr + SPR_HEADER + 8u * (1 + i) + 4);
        if (e > size || size - e < SPRITE_BYTES) return -1;
    }
    *tex = spr + off; *tex_size = t; *sprites = sc;
    return 0;
}
static int lmap_member(const uint8_t *spr, size_t size, uint8_t **out, size_t *out_size)
{
    const uint8_t *tex;
    size_t tsize;
    unsigned sc;
    if (one_texture_spr(spr, size, &tex, &tsize, &sc)) return -1;
    unsigned w = rd16(tex + 0x12), h = rd16(tex + 0x14);
    if (tsize < TMX_HEADER + 0x400 || tex[0] != 2 || tex[1] || memcmp(tex + 8, "TMX", 3) || rd16(tex + 2) != 1 || rd16(tex + 0x16) != 0x13 || ((w | h) & 1) ||
        rd32(tex + 4) != tsize || tsize != TMX_HEADER + 0x400 + (size_t)w * h) return -1;
    size_t ntex = TMX_HEADER + 0x400 + (size_t)(w / 2) * (h / 2);
    size_t sprites_at = SPR_HEADER + 8u * (1 + sc), pos = (sprites_at + (size_t)SPRITE_BYTES * sc + 63) / 64 * 64;
    uint8_t *o = calloc(1, pos + ntex);
    if (!o) return -1;
    memcpy(o + 8, "SPR0", 4);
    wr32(o, 1); wr32(o + 4, 0); wr32(o + 0x0C, SPR_HEADER); wr32(o + 0x10, (uint32_t)(pos + ntex - 4));
    wr16(o + 0x14, 1); wr16(o + 0x16, sc); wr32(o + 0x18, SPR_HEADER); wr32(o + 0x1C, SPR_HEADER + 8);
    wr32(o + SPR_HEADER, 0); wr32(o + SPR_HEADER + 4, (uint32_t)pos);
    memcpy(o + pos, tex, TMX_HEADER + 0x400);
    wr16(o + pos + 2, 0); wr32(o + pos + 4, (uint32_t)ntex); wr16(o + pos + 0x12, w / 2); wr16(o + pos + 0x14, h / 2);
    const uint8_t *pix = tex + TMX_HEADER + 0x400;
    uint8_t *dst = o + pos + TMX_HEADER + 0x400;
    for (unsigned y = 0; y < h; y += 2)
        for (unsigned x = 0; x < w; x += 2) *dst++ = pix[(size_t)y * w + x];
    for (unsigned i = 0; i < sc; ++i) {
        uint32_t e = rd32(spr + SPR_HEADER + 8u * (1 + i) + 4);
        wr32(o + SPR_HEADER + 8u * (1 + i), 0); wr32(o + SPR_HEADER + 8u * (1 + i) + 4, (uint32_t)(sprites_at + (size_t)SPRITE_BYTES * i));
        memcpy(o + sprites_at + (size_t)SPRITE_BYTES * i, spr + e, SPRITE_BYTES);
    }
    *out = o; *out_size = pos + ntex;
    return 0;
}
static int p4_golden_lmap_area_to_ps2_impl(Member *members, const uint8_t *pak2, size_t size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    static const char *const names[5] = {"l_map_s_dou.spr", "l_map_s_inaba.spr", "l_map_s_jyu.spr", "l_map_s_same.spr", "l_map_s_yaso.spr"};
    Piece pieces[5];
    uint8_t *made[5] = {0};
    unsigned count = 0;
    int result = -1;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    if (parse_pak2(pak2, size, members, &count, reason, capacity)) return -1;
    for (unsigned k = 0; k < 5; ++k) {
        unsigned found = count;
        size_t n = 0;
        for (unsigned i = 0; i < count; ++i) if (!strcmp(members[i].name, names[k])) { found = i; break; }
        if (found == count) { refuse(reason, capacity, "area map: a PS2 sprite is missing from the Golden pack"); goto done; }
        if (lmap_member(members[found].bytes, members[found].size, &made[k], &n)) { refuse(reason, capacity, "area map: not a doubled 8-bit one-texture SPR0"); goto done; }
        pieces[k] = (Piece){names[k], made[k], n};
    }
    result = write_archive(pieces, 5, out, out_size, reason, capacity);
done:
    for (unsigned i = 0; i < 5; ++i) free(made[i]);
    return result;
}
int p4_golden_lmap_area_to_ps2(const uint8_t *pak2, size_t size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    /* the member table is on the heap: the caller can be a guest coroutine with a 64 KiB stack */
    Member *members = calloc(PAK_MAX, sizeof *members);
    if (!members) return refuse(reason, capacity, "out of memory");
    int result = p4_golden_lmap_area_to_ps2_impl(members, pak2, size, out, out_size, reason, capacity);
    free(members);
    return result;
}

/* SMAP/I_MINI_MAP01.SPR: Golden's mini map is re-authored (one 192 x 192 frame, doubled textures), so the file is a stage-A shell with the PS2 table shape: the three PS2
 * textures transparent, the 14 PS2 sprite entries (texture, rectangle, mode word). */
int p4_golden_minimap_shell(uint8_t **out, size_t *out_size)
{
    static const struct { unsigned w, h, psm; } textures[3] = {{128, 128, 0x14}, {64, 64, 0x13}, {64, 64, 0x14}};
    static const struct { int tex; unsigned rect[4], mode; } sprites[14] = {
        {0, {1, 1, 89, 87}, 4}, {0, {1, 1, 89, 87}, 5}, {0, {1, 1, 89, 87}, 6}, {0, {1, 1, 89, 87}, 7}, {1, {1, 1, 31, 30}, 4}, {1, {44, 42, 63, 59}, 4},
        {1, {32, 1, 53, 22}, 4}, {1, {44, 23, 63, 41}, 4}, {1, {44, 23, 63, 41}, 4}, {1, {44, 23, 63, 41}, 4}, {1, {21, 47, 34, 59}, 4},
        {1, {1, 31, 20, 49}, 4}, {1, {21, 31, 38, 46}, 4}, {2, {1, 1, 41, 39}, 4}};
    size_t sprites_at = SPR_HEADER + 8u * 17, pos = (sprites_at + (size_t)SPRITE_BYTES * 14 + 15) / 16 * 16, at[3], tsize[3], total;
    if (!out || !out_size) return -1;
    for (unsigned i = 0; i < 3; ++i) {
        size_t pixels = (size_t)textures[i].w * textures[i].h;
        tsize[i] = TMX_HEADER + (textures[i].psm == 0x13 ? 0x400u + pixels : 0x40u + pixels / 2);
        at[i] = pos;
        pos = (pos + tsize[i] + 15) / 16 * 16;
    }
    total = pos;
    uint8_t *spr = calloc(1, total);
    if (!spr) return -1;
    memcpy(spr + 8, "SPR0", 4);
    wr32(spr, 1); wr32(spr + 0x0C, SPR_HEADER); wr32(spr + 0x10, (uint32_t)(total - 4));
    wr16(spr + 0x14, 3); wr16(spr + 0x16, 14); wr32(spr + 0x18, SPR_HEADER); wr32(spr + 0x1C, SPR_HEADER + 8 * 3);
    for (unsigned i = 0; i < 3; ++i) {
        uint8_t *t = spr + at[i];
        wr32(spr + SPR_HEADER + 8u * i + 4, (uint32_t)at[i]);
        wr16(t, 2); wr32(t + 4, (uint32_t)tsize[i]); memcpy(t + 8, "TMX0", 4);
        wr16(t + 0x10, 1); wr16(t + 0x12, textures[i].w); wr16(t + 0x14, textures[i].h); wr16(t + 0x16, textures[i].psm);
    }
    for (unsigned i = 0; i < 14; ++i) {
        size_t e = sprites_at + (size_t)SPRITE_BYTES * i;
        wr32(spr + SPR_HEADER + 8u * (3 + i) + 4, (uint32_t)e);
        wr32(spr + e + 0x14, (uint32_t)sprites[i].tex); wr32(spr + e + 0x18, sprites[i].mode);
        for (unsigned r = 0; r < 4; ++r) wr32(spr + e + 0x54 + 4u * r, sprites[i].rect[r]);
        memset(spr + e + 0x64, 0x80, 16);
    }
    *out = spr; *out_size = total;
    return 0;
}

/* ---- BGM: PCM -> PS2 CRI ADX (docs/golden_mode/golden-stage-a-deviations.md, "BGM") ------------------------------------------------------ */

/* Version 4 ADX with a loop block: the header layout the PS2 reader takes (src/cri/adx_hdr.c): +0 0x8000, +2 data offset - 4, +4 coding 3,
 * +5 frame bytes 18, +6 bits 4, +7 channels, +8 rate, +12 total samples, +16 cutoff, +18/+19 version 4 rev 0, +24..+31 the initial delays,
 * +32 loop block {u16 instruction samples, u16 loop count 1, u16 0, u16 type 1, u32 start sample, u32 start byte, u32 end sample, u32 end byte},
 * "(c)CRI" ends the header. */
enum { ADXE_HEAD = 0x40, ADXE_FRAME_SAMPLES = 32, ADXE_FRAME_BYTES = 18, ADXE_CUTOFF = 500 };
static void be16w(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 8); p[1] = (uint8_t)v; }
static void be32w(uint8_t *p, uint32_t v) { p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v; }
static int clip16(int v) { return v < -32768 ? -32768 : v > 32767 ? 32767 : v; }

/* The retail predictor coefficients (src/cri/cri_glue.c ADX_GetCoefficient, single precision, plain host cosf). */
static void adx_enc_coefficients(unsigned rate, int *c1, int *c2)
{
    float s2 = sqrtf(2.0f);
    float a = s2 - cosf(((float)ADXE_CUTOFF * 0x1.921fb4p+2f) / (float)rate);
    float k = s2 - 1.0f;
    float b = (a - sqrtf((a + k) * (a - k))) / k;
    *c1 = (int16_t)(int32_t)((b + b) * 4096.0f);
    *c2 = (int16_t)(int32_t)(-b * b * 4096.0f);
}

/* One frame (32 samples of one channel, `stride` ints apart): closed-loop quantisation against the decoder's own history (h[0] = last, h[1] = before). */
static void adx_enc_frame(const int16_t *x, unsigned stride, unsigned count, int c1, int c2, int *h, uint8_t *dst)
{
    int p1 = h[0], p2 = h[1], peak = 0, scale, nib[ADXE_FRAME_SAMPLES] = {0}, s1, s2;
    for (unsigned i = 0; i < ADXE_FRAME_SAMPLES; ++i) {                    /* open-loop estimate from the source samples */
        int v = i < count ? x[(size_t)i * stride] : 0;
        int r = v - ((c1 * p1 + c2 * p2) >> 12);
        if (r < 0) r = -r;
        if (r > peak) peak = r;
        p2 = p1; p1 = v;
    }
    scale = peak ? (peak + 6) / 7 : 0;
    for (int attempt = 0; attempt < 16; ++attempt) {
        int clipped = 0;
        s1 = h[0]; s2 = h[1];
        for (unsigned i = 0; i < ADXE_FRAME_SAMPLES; ++i) {
            int v = i < count ? x[(size_t)i * stride] : 0;
            int pred = (c1 * s1 + c2 * s2) >> 12, r = v - pred, q = 0;
            if (scale) {
                q = r >= 0 ? (r + scale / 2) / scale : -((-r + scale / 2) / scale);
                if (q > 7) { q = 7; clipped = clipped || r > 7 * scale + scale; }
                if (q < -8) { q = -8; clipped = clipped || -r > 8 * scale + scale; }
            }
            nib[i] = q;
            s2 = s1; s1 = clip16(q * scale + pred);
        }
        if (!clipped || scale >= 0x7FFF) break;
        scale += scale / 8 + 1;
        if (scale > 0x7FFF) scale = 0x7FFF;
    }
    be16w(dst, (uint32_t)scale);
    for (unsigned i = 0; i < ADXE_FRAME_SAMPLES; i += 2) dst[2 + i / 2] = (uint8_t)((nib[i] & 15) << 4 | (nib[i + 1] & 15));
    h[0] = s1; h[1] = s2;
}

struct P4GoldenAdxEnc {
    uint8_t *adx;
    size_t size;
    uint32_t frames, blocks, block, fill;                      /* declared frames, blocks, next block to write, frames waiting in `pending` */
    unsigned channels;
    int c1, c2, history[2][2];
    int16_t pending[ADXE_FRAME_SAMPLES * 2];
};

P4GoldenAdxEnc *p4_golden_adx_enc_begin(uint32_t frames, uint32_t rate, unsigned channels, int loop, uint32_t loop_start, uint32_t loop_end, char *reason, size_t capacity)
{
    if (!frames || rate < 8000 || rate > 96000 || channels < 1 || channels > 2) { refuse(reason, capacity, "PCM shape not supported (1..2 channels, 8..96 kHz, at least one frame)"); return NULL; }
    uint32_t blocks = (frames + ADXE_FRAME_SAMPLES - 1) / ADXE_FRAME_SAMPLES;
    size_t data = (size_t)blocks * ADXE_FRAME_BYTES * channels, total = ADXE_HEAD + data + 2048;
    uint32_t s = 0, e = 0;
    if (loop) {
        /* the loop points are frame aligned (the decoder restarts at a frame): start rounded down, end rounded up, both clamped to the stream */
        s = loop_start / ADXE_FRAME_SAMPLES * ADXE_FRAME_SAMPLES;
        e = (loop_end + ADXE_FRAME_SAMPLES - 1) / ADXE_FRAME_SAMPLES * ADXE_FRAME_SAMPLES;
        if (e > blocks * ADXE_FRAME_SAMPLES) e = blocks * ADXE_FRAME_SAMPLES;
        if (loop_end <= loop_start || s >= e) { refuse(reason, capacity, "loop points out of order"); return NULL; }
    }
    P4GoldenAdxEnc *enc = calloc(1, sizeof *enc);
    uint8_t *adx = total < (size_t)1 << 31 ? calloc(1, total) : NULL;
    if (!enc || !adx) { free(enc); free(adx); refuse(reason, capacity, "out of memory"); return NULL; }
    enc->adx = adx; enc->size = total; enc->frames = frames; enc->blocks = blocks; enc->channels = channels;
    adx_enc_coefficients(rate, &enc->c1, &enc->c2);
    be16w(adx, 0x8000); be16w(adx + 2, ADXE_HEAD - 4);
    adx[4] = 3; adx[5] = ADXE_FRAME_BYTES; adx[6] = 4; adx[7] = (uint8_t)channels;
    be32w(adx + 8, rate); be32w(adx + 12, frames); be16w(adx + 16, ADXE_CUTOFF);
    adx[18] = 4; adx[19] = 0;
    be16w(adx + 24, 0x16); be16w(adx + 26, 0x16); be16w(adx + 28, 0x16); be16w(adx + 30, 0x16);
    if (loop) {
        be16w(adx + 32, 0); be16w(adx + 34, 1); be16w(adx + 36, 0); be16w(adx + 38, 1);
        be32w(adx + 40, s); be32w(adx + 44, ADXE_HEAD + (s / ADXE_FRAME_SAMPLES) * ADXE_FRAME_BYTES * channels);
        be32w(adx + 48, e); be32w(adx + 52, ADXE_HEAD + (e / ADXE_FRAME_SAMPLES) * ADXE_FRAME_BYTES * channels);
    }
    memcpy(adx + ADXE_HEAD - 6, "(c)CRI", 6);
    return enc;
}

static const int16_t zero_pcm[ADXE_FRAME_SAMPLES * 2];
static void adx_enc_block(P4GoldenAdxEnc *e, const int16_t *pcm, uint32_t count)
{
    for (unsigned ch = 0; ch < e->channels; ++ch)
        adx_enc_frame(pcm + ch, e->channels, count, e->c1, e->c2, e->history[ch], e->adx + ADXE_HEAD + ((size_t)e->block * e->channels + ch) * ADXE_FRAME_BYTES);
    ++e->block;
}

int p4_golden_adx_enc_push(P4GoldenAdxEnc *e, const int16_t *pcm, uint32_t frames)
{
    if (!e || (!pcm && frames)) return -1;
    while (frames && e->block < e->blocks) {
        if (e->fill || frames < ADXE_FRAME_SAMPLES) {                      /* finish or start a partial block */
            uint32_t take = ADXE_FRAME_SAMPLES - e->fill < frames ? ADXE_FRAME_SAMPLES - e->fill : frames;
            memcpy(e->pending + (size_t)e->fill * e->channels, pcm, (size_t)take * e->channels * sizeof *pcm);
            e->fill += take; pcm += (size_t)take * e->channels; frames -= take;
            if (e->fill == ADXE_FRAME_SAMPLES) { adx_enc_block(e, e->pending, ADXE_FRAME_SAMPLES); e->fill = 0; }
        } else {
            adx_enc_block(e, pcm, ADXE_FRAME_SAMPLES);
            pcm += (size_t)ADXE_FRAME_SAMPLES * e->channels; frames -= ADXE_FRAME_SAMPLES;
        }
    }
    return 0;
}

/* Finishes the stream (a short input is padded with silence to the declared length) and hands the file over; the encoder is freed either way. */
int p4_golden_adx_enc_end(P4GoldenAdxEnc *e, uint8_t **out, size_t *out_size)
{
    if (!e) return -1;
    if (e->fill && e->block < e->blocks) { adx_enc_block(e, e->pending, e->fill); e->fill = 0; }
    while (e->block < e->blocks) adx_enc_block(e, zero_pcm, 0);
    uint8_t *end = e->adx + ADXE_HEAD + (size_t)e->blocks * ADXE_FRAME_BYTES * e->channels;
    end[0] = 0x80; end[1] = 0x01; end[2] = 0x00; end[3] = 0x0e;
    if (out) *out = e->adx; else free(e->adx);
    if (out_size) *out_size = e->size;
    free(e);
    return 0;
}
void p4_golden_adx_enc_abort(P4GoldenAdxEnc *e)
{
    if (!e) return;
    free(e->adx);
    free(e);
}

int p4_golden_pcm_to_adx(const int16_t *pcm, uint32_t frames, uint32_t rate, unsigned channels, int loop, uint32_t loop_start, uint32_t loop_end,
                         uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!out || !out_size || !pcm) return refuse(reason, capacity, "no input");
    P4GoldenAdxEnc *e = p4_golden_adx_enc_begin(frames, rate, channels, loop, loop_start, loop_end, reason, capacity);
    if (!e) return -1;
    if (p4_golden_adx_enc_push(e, pcm, frames)) { p4_golden_adx_enc_abort(e); return refuse(reason, capacity, "encoder push failed"); }
    return p4_golden_adx_enc_end(e, out, out_size);
}

/* ---- field route (docs/golden_mode/specs/re/field-env-cmr-p01-pm-golden-vs-ps2.md): fdNNN_MMM.arc -> FIELD/PACK/FNNN_MMM.P00, the empty scenery P01, PM1/PM2/PM3 ----------------- */

enum { ENV_PS2_SIZE = 1024, ENV_READ_END = 0x37C, ENV_FOG_AT = 0x294, ENV_FOG_END = 0x374, ENV_MAGIC = 0x23456789, ENV_PS2_VERSION = 0x10008,
       CMR_PS2_SIZE = 1024, CMR_READ_END = 0x250, CMR_MAGIC = 0x34567890 };

/* Golden ENV (version 0x10000..0x10014, at least 0x37C bytes) -> the 1,024-byte version 0x10008 file the PS2 loader consumes: Golden[0..0x293] + Golden[0x374..0x37B], rest zero.
 * The PS2 fog block 0x294..0x373 stays zero: no retail PS2 ENV carries fog the PS2 loader applies (GoldenBoot-12 fog audit), Golden zeroed it too. */
int p4_golden_env_to_ps2(const uint8_t *in, size_t size, uint8_t out[1024], char *reason, size_t capacity)
{
    if (!in || size < ENV_READ_END) return refuse(reason, capacity, "ENV shorter than 0x37C");
    uint32_t version = rd32(in + 4);
    if (rd32(in) != ENV_MAGIC || version < 0x10000 || version > 0x10014) return refuse(reason, capacity, "ENV magic or version not understood");
    memset(out, 0, ENV_PS2_SIZE);
    memcpy(out, in, ENV_FOG_AT);
    memcpy(out + ENV_FOG_END, in + ENV_FOG_END, ENV_READ_END - ENV_FOG_END);
    wr32(out + 4, ENV_PS2_VERSION);
    return 0;
}
/* Golden CMR (0x250 bytes or more, version 0x10000..0x10002) -> 1,024 bytes: bytes 0..0x24F, rest zero. */
int p4_golden_cmr_to_ps2(const uint8_t *in, size_t size, uint8_t out[1024], char *reason, size_t capacity)
{
    if (!in || size < CMR_READ_END) return refuse(reason, capacity, "CMR shorter than 0x250");
    uint32_t version = rd32(in + 4);
    if (rd32(in) != CMR_MAGIC || version < 0x10000 || version > 0x10002) return refuse(reason, capacity, "CMR magic or version not understood");
    memset(out, 0, CMR_PS2_SIZE);
    memcpy(out, in, CMR_READ_END);
    return 0;
}
/* The ENV member 'fMMM_SSS.ENV' of a pack: its state number SSS (the number after the underscore), -1 when the name is not that shape. */
static int env_member_state(const char *name, unsigned major)
{
    unsigned a = 0, b = 0;
    char tail[8] = {0};
    int n = 0;
    if (sscanf(name, "f%3u_%3u.%4s%n", &a, &b, tail, &n) < 3 || a != major || n != (int)strlen(name) || !ieq(tail, "ENV")) return -1;
    return (int)b;
}
static int env_pack_has(const Member *m, unsigned count, unsigned major, unsigned state)
{
    for (unsigned i = 0; i < count; ++i) if (env_member_state(m[i].name, major) == (int)state) return 1;
    return 0;
}
int p4_golden_field_pack_to_ps2(const uint8_t *pak2, size_t size, unsigned major, unsigned minor, uint8_t **out, size_t *out_size, unsigned *converted,
                                char *reason, size_t capacity)
{
    Member members[PAK_MAX];
    Piece pieces[2 * PAK_MAX];
    uint8_t *made[PAK_MAX] = {0};
    char alias_names[PAK_MAX][16];
    unsigned count = 0, kept = 0, made_count = 0, env_done = 0, aliases = 0;
    int result = -1;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (converted) *converted = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    if (parse_pak2(pak2, size, members, &count, reason, capacity)) return -1;
    for (unsigned i = 0; i < count; ++i) {
        size_t len = strlen(members[i].name);
        const uint8_t *bytes = members[i].bytes;
        size_t n = members[i].size;
        if (len > 4 && ieq(members[i].name + len - 4, ".ENV")) {
            uint8_t *conv = malloc(ENV_PS2_SIZE);
            if (!conv) { refuse(reason, capacity, "out of memory"); goto done; }
            if (p4_golden_env_to_ps2(bytes, n, conv, NULL, 0)) { free(conv); continue; }   /* an ENV that is not understood is left out: the PS2 loader then applies nothing */
            made[made_count++] = conv; bytes = conv; n = ENV_PS2_SIZE; ++env_done;
        } else if (len > 4 && ieq(members[i].name + len - 4, ".CMR")) {
            uint8_t *conv = malloc(CMR_PS2_SIZE);
            if (!conv) { refuse(reason, capacity, "out of memory"); goto done; }
            if (p4_golden_cmr_to_ps2(bytes, n, conv, NULL, 0)) { free(conv); continue; }
            made[made_count++] = conv; bytes = conv; n = CMR_PS2_SIZE;
        }
        pieces[kept++] = (Piece){members[i].name, bytes, n};
    }
    /* The PS2 resolver adds +900 to the base state for the weather conditions 1, 3 and 4 while flag 0x8A is set; Golden's own resolver (FUN_00659580) keeps the BASE state there
     * and ships no +900 member. So a PS2 request for state + 900 is answered by the member of the base state (field-env-cmr-p01-pm spec, section 7). */
    (void)minor;
    for (unsigned i = 0, base_count = kept; i < base_count && aliases < PAK_MAX; ++i) {
        int st = env_member_state(pieces[i].name, major);
        if (st < 0 || st >= 100 || env_pack_has(members, count, major, (unsigned)st + 900)) continue;
        snprintf(alias_names[aliases], sizeof alias_names[aliases], "f%03u_%03u.ENV", major, (unsigned)st + 900);
        pieces[kept++] = (Piece){alias_names[aliases++], pieces[i].bytes, pieces[i].size};
    }
    if (converted) *converted = env_done;
    result = write_archive(pieces, kept, out, out_size, reason, capacity);
done:
    for (unsigned i = 0; i < made_count; ++i) free(made[i]);
    return result;
}

/* FIELD/PACK/FNNN_MMM.P01: the scenery archive. Stand-in A (specification section P01): ONE member 'fNNN_MMM.rws' = a 12-byte empty RenderWare extension chunk
 * {3, 0, 0x1C020037}: a valid stream with no clump, so the PS2 loader takes its designed "resource without scene" state (flag 0x10000000). No geometry.
 * With a camera path (stand-in with spline) the stream also carries the field's camera spline as the PS2's chunk 0x0C (FldResource_ParseChunks case 12 -> the
 * resource's animation = FldRaySelectionResource.cameraPath, read by the path camera modes 3/4 of FldCameraAdvanceCurve): the chunk of a PS2 pack is
 * {0x0C, 0x28 + 12 n, 0x1C020037} + a 0x28-byte header (32 zero bytes, u32 n at +0x20, u32 kind at +0x24; kind 1 in every camera spline measured: f008_002) + n x 3 floats;
 * func_003bba90 / func_003bb210 / func_003bbbe0 (the guest loader) build and evaluate the curve. */
int p4_golden_p01_stand_in_camera(unsigned major, unsigned minor, const float (*points)[3], unsigned count, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    static const uint8_t ext[12] = {3, 0, 0, 0, 0, 0, 0, 0, 0x37, 0x00, 0x02, 0x1C};
    char name[32];
    uint8_t rws[12 + 0x28 + 12 * 32 + 12];
    size_t size = 0;
    if (count && (!points || count > 32)) return refuse(reason, capacity, "camera spline: more than 32 keys (the PS2 camera asserts at 0x20)");
    if (count) {
        wr32(rws, 0x0C); wr32(rws + 4, 0x28 + 12 * count); wr32(rws + 8, 0x1C020037);
        memset(rws + 12, 0, 0x28);
        wr32(rws + 12 + 0x20, count); wr32(rws + 12 + 0x24, 1);
        for (unsigned i = 0; i < count; ++i)
            for (unsigned k = 0; k < 3; ++k) { uint32_t bits; memcpy(&bits, &points[i][k], 4); wr32(rws + 12 + 0x28 + 12 * i + 4 * k, bits); }
        size = 12 + 0x28 + 12 * (size_t)count;
    }
    memcpy(rws + size, ext, sizeof ext); size += sizeof ext;
    snprintf(name, sizeof name, "f%03u_%03u.rws", major, minor);
    /* A dungeon floor asks the archive for one stream per part of its load list: band A (majors 40..49, F04n_000.P01) the parts of floor `major`, band B (60..69, F06n_00m.P01) the
     * special list of the floor `major - 20` (FldResource_QueueFieldResources; the P01 of F06n_00m is byte-identical to the floor's own). Every part number 1..14 gets the same empty
     * extension chunk, so a part resource is the designed "resource without scene" (the native part model is installed by the field hooks) instead of a member the loader cannot find. */
    if ((major >= 40 && major <= 49) || (major >= 60 && major <= 69)) {
        enum { PARTS = 14 };
        char part_names[PARTS + 1][32];
        Piece pieces[PARTS + 1];
        unsigned floor = major >= 60 ? major - 20 : major;
        for (unsigned part = 1; part <= PARTS; ++part) {
            snprintf(part_names[part - 1], sizeof part_names[0], "f%03u_%03u.rws", floor, part);
            pieces[part - 1] = (Piece){part_names[part - 1], rws, size};
        }
        if (major >= 60 || minor == 0 || minor > PARTS) {          /* the own member, unless it is one of the part names */
            pieces[PARTS] = (Piece){name, rws, size};
            return write_archive(pieces, PARTS + 1, out, out_size, reason, capacity);
        }
        return write_archive(pieces, PARTS, out, out_size, reason, capacity);
    }
    Piece piece = {name, rws, size};
    return write_archive(&piece, 1, out, out_size, reason, capacity);
}
int p4_golden_p01_stand_in(unsigned major, unsigned minor, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    return p4_golden_p01_stand_in_camera(major, minor, NULL, 0, out, out_size, reason, capacity);
}
/* Golden's camera path (field/pack/fNNN_MMM.arc::fNNN_MMM_spline.AMD: a bone `spline_point_NN_Bone` per key, the key = the bone's translation) -> the keys in PS2
 * space (x, -y, -z): measured identical to the 7 keys of the PS2 f008_002 pack (point 5 = the camera record's position of f008_002.CMR). */
typedef struct SplineScan { float (*points)[3]; unsigned max, count; uint32_t seen; int bad; } SplineScan;
/* GMO walk (docs/golden_mode/specs/re model formats; tests/golden_dungeon_floors.py _gmo_walk): entries {u16 type, u16 header, u32 size}: a command (type & 0x8000, header 0) is `size` bytes
 * with its operands from +8; a block has its children offset at +8, its data offset at +12 and its NUL-terminated name from +16 to +header. A bone (type 4) named spline_point_NN_Bone carries
 * the key as its 0x8048 command (three floats). */
static void spline_scan(const uint8_t *g, size_t size, size_t o, size_t end, SplineScan *scan, int depth)
{
    while (!scan->bad && o + 8 <= end && depth < 16) {
        unsigned type = rd16(g + o), head = rd16(g + o + 2);
        size_t entry = rd32(g + o + 4);
        if (head == 0 && (type & 0x8000)) { if (entry < 8) return; o += entry; continue; }
        if (entry < 16 || o + entry > end || head < 16 || head > entry) return;
        size_t children = rd32(g + o + 8);
        if (type == 4 && head >= 16 + 14 && !memcmp(g + o + 16, "spline_point_", 13)) {
            const uint8_t *name = g + o + 16;
            if (name[13] < '0' || name[13] > '9' || name[14] < '0' || name[14] > '9') { scan->bad = 1; return; }
            unsigned index = (unsigned)((name[13] - '0') * 10 + (name[14] - '0'));
            int found = 0;
            for (size_t c = o + children; c + 8 <= o + entry;) {
                unsigned ct = rd16(g + c), ch = rd16(g + c + 2);
                size_t cs = rd32(g + c + 4);
                if (cs < 8 || c + cs > o + entry) break;
                if (ch == 0 && ct == 0x8048 && cs >= 8 + 12) {
                    for (unsigned k = 0; k < 3; ++k) { uint32_t bits = rd32(g + c + 8 + 4 * k); float v; memcpy(&v, &bits, 4); if (!isfinite(v)) scan->bad = 1; scan->points[index < scan->max ? index : 0][k] = k ? -v : v; }
                    found = 1;
                }
                c += cs;
            }
            if (!found || index >= scan->max || index >= 32 || (scan->seen & (1u << index))) scan->bad = 1;
            else { scan->seen |= 1u << index; ++scan->count; }
        }
        if (children > 0 && children < entry) spline_scan(g, size, o + children, o + entry, scan, depth + 1);
        o += entry;
    }
}
int p4_golden_spline_from_amd(const uint8_t *amd, size_t size, float (*points)[3], unsigned max, unsigned *count, char *reason, size_t capacity)
{
    if (size < 8 || memcmp(amd, "CHNK", 4)) return refuse(reason, capacity, "camera spline: not an AMD");
    uint32_t members = rd32(amd + 4);
    size_t o = 8;
    for (uint32_t i = 0; i < members && o + 24 <= size; ++i) {
        size_t len = rd32(amd + o + 20);
        if (len > size - o - 24) break;
        if (!strncmp((const char *)amd + o, "MODEL_DATA", 16) && len >= 24 && !memcmp(amd + o + 24, "OMG.", 4)) {
            const uint8_t *g = amd + o + 24;
            size_t root = rd32(g + 20);
            SplineScan scan = {points, max > 32 ? 32 : max, 0, 0, 0};
            if (16 + root > len) return refuse(reason, capacity, "camera spline: the model data is cut short");
            spline_scan(g, len, 16, 16 + root, &scan, 0);
            if (scan.bad || !scan.count || scan.seen != (scan.count >= 32 ? 0xFFFFFFFFu : (1u << scan.count) - 1))
                return refuse(reason, capacity, "camera spline: the keys spline_point_00.. are missing, repeated, not finite or not contiguous");
            *count = scan.count;
            return 0;
        }
        o += 24 + len;
    }
    return refuse(reason, capacity, "camera spline: no model data");
}

/* PM1/PM2/PM3 (evtPolygonMovieBind 0x28FC40): the problems the PS2 reader would meet: magic, variant word, unknown record code, element size, bounds. 0 = safe as is. */
int p4_golden_pm_check(int kind, const uint8_t *d, size_t size, char *reason, size_t capacity)
{
    static const uint8_t codes1[] = {1, 2, 3, 6, 7, 8, 9, 10, 11, 12, 22, 23, 27}, codes2[] = {0, 1, 4, 5, 13, 14, 15, 16, 17, 18, 19, 20, 21, 24, 25, 26}, codes3[] = {4};
    static const struct { int kind; uint32_t code, size; } fixed[] = {{1, 1, 32}, {1, 3, 32}, {1, 7, 16}, {1, 2, 16}, {2, 0, 36}, {2, 4, 60}, {2, 13, 48}, {2, 21, 20}, {2, 26, 304}, {3, 4, 60}};
    static const uint32_t variant[4] = {0, 3, 12, 12};
    if (kind < 1 || kind > 3 || !d || size < 0x20) return refuse(reason, capacity, "PM file shorter than its 0x20-byte header");
    if (memcmp(d + 8, kind == 1 ? "PMD1" : kind == 2 ? "PMD2" : "PMD3", 4)) return refuse(reason, capacity, "PM magic is wrong");
    if (rd32(d + 0x14) != variant[kind]) return refuse(reason, capacity, "PM variant word is not the PS2 one");
    uint32_t n = rd32(d + 0x10);
    if (n > (size - 0x20) / 16) return refuse(reason, capacity, "PM record table runs past the file");
    for (uint32_t i = 0; i < n; ++i) {
        const uint8_t *r = d + 0x20 + 16u * i;
        uint32_t code = rd32(r), esize = rd32(r + 4), count = rd32(r + 8), off = rd32(r + 12);
        const uint8_t *list = kind == 1 ? codes1 : kind == 2 ? codes2 : codes3;
        size_t lists = kind == 1 ? sizeof codes1 : kind == 2 ? sizeof codes2 : sizeof codes3;
        int known = 0;
        for (size_t k = 0; k < lists; ++k) known |= list[k] == code;
        if (!known) return refuse(reason, capacity, "PM record code is outside the PS2 vocabulary (the binder would assert)");
        uint64_t end = (uint64_t)off + esize;
        for (size_t k = 0; k < sizeof fixed / sizeof fixed[0]; ++k)
            if (fixed[k].kind == kind && fixed[k].code == code) {
                if (esize != fixed[k].size) return refuse(reason, capacity, "PM record element size is not the PS2 one");
                end = (uint64_t)off + (uint64_t)esize * count;
            }
        if (end > size) return refuse(reason, capacity, "PM record block runs past the end of the file");
    }
    return 0;
}

/* ---- Environment (weather / time-of-day) state: Golden's resolver ---------------------------------------------------------------------
 * Port of golden_env_state of docs/golden_mode/specs/re/field-env-cmr-p01-pm-golden-vs-ps2.md section 7 (the 2020 i386 build's FUN_00659580 with its
 * pre-step FUN_00660670), replacing the PS2 FldEnvResolveState (0x154720) in Golden mode so that Golden's own ENV member names (+150/+250/+450/+650/+750,
 * +810) are requested and no +900 variant ever is. kind = field major id, state = base state, cond = weather condition 0..7, period = time slot 0..5,
 * winter = the date lies in January 1 .. February 29, flag_f12 = Golden's flag 0xF12 (bit 0x40000 of the dword at +0x1E0), band_state = the step record's
 * state when the current room is in a band (-1 = not in a band). */
static const struct { int8_t kind, state, to_kind, to_state; } env_winter[] = {
    {1, 2, 1, 1}, {6, 0x12, 6, 0xF}, {6, 0x13, 6, 0xE}, {6, 0x14, 6, 9}, {7, 4, 7, 1}, {8, 0xC, 8, 1}, {8, 0xD, 8, 2}, {8, 0xE, 8, 9},
    {9, 5, 9, 1}, {10, 5, 10, 1}, {10, 6, 10, 2}, {0xD, 9, 0xD, 8}, {0x11, 5, 0x11, 1}, {0x11, 6, 0x11, 3}
};
int32_t p4_golden_env_state(int32_t kind, int32_t state, int32_t cond, int32_t period, int flag_8a, int winter, int flag_f12, int32_t band_state)
{
    if (winter)
        for (size_t i = 0; i < sizeof env_winter / sizeof env_winter[0]; ++i)
            if (env_winter[i].kind == kind && env_winter[i].state == state) { kind = env_winter[i].to_kind; state = env_winter[i].to_state; break; }
    int32_t env = state;
    if (kind == 0x1C) return state == 2 ? (flag_f12 ? 3 : 2) : state;
    if (kind >= 0x14 && kind < 0x28) return state;
    if (band_state >= 0) return band_state;
    switch (kind) {
    case 4: case 14: case 15: case 16: case 18: case 100: return state;
    case 6: if (state <= 5) env = 1; break;
    case 8:
        if (state == 5) return period == 5 ? (winter ? 755 : 205) : (winter ? 655 : 5);
        if (state >= 3 && state <= 8) return state;
        if (state == 0xF) return 3;
        if (state == 0xB) return state;
        break;
    case 9: if (state != 1 && state != 4) return state; break;
    case 10: if (state == 4) env = 3; break;
    case 11: if (state == 2) return 2; break;
    case 12: if (state == 4 || state == 3) return state; break;
    case 13: if (state != 8) return state; break;
    case 17: if (state == 8 || state == 9) return state; break;
    default: break;
    }
    if (flag_8a) return (cond == 0 || cond == 2) ? env + 800 + (period == 5 ? 10 : 0) : env;
    switch (cond) {
    case 0: case 6: return env + (period == 4 ? 100 : period == 5 ? 200 : 0);
    case 1: case 4: return env + (period < 5 ? 600 : period == 5 ? 700 : 0);
    case 2: case 3: {
        int snow = cond == 2 ? winter : 1;
        return env + (snow ? (period < 5 ? 650 : period == 5 ? 750 : 0) : (period < 5 ? 400 : period == 5 ? 500 : 0));
    }
    case 5: return env + 450;
    case 7: return env + (period < 5 ? 150 : period == 5 ? 250 : 0);
    default: return env;
    }
}

/* ---- BATTLE/RESULT/SHUFFLE_W.BIN + SHUFFLE_S.BIN, BATTLE/RESULT/SF_TIME00.SPR, CARD/PSC_BASIC.BIN (Shuffle Time; docs/golden_mode/specs/re/shuffle-time-golden-vs-ps2.md) ----------------
 * Golden's battle/result/shuffle.arc (PAK v2) holds, member for member, what the PS2 shuffle archive carries (btlShuffleDrawLoadBlob reads it by POSITION): nine effects (SHU_01..09.EPL), three sprite packs (sf_time01..03.spr),
 * three message banks (btlShuffleMsg / Help / Help0) and the card table psc_basic.bin. Golden's sprite packs are re-authored UI at twice the resolution (118 sprites on three 1024-wide textures against the PS2's 66 on eight), so the PS2
 * sprite tables (texture sizes, rectangles, mode words: structure facts of the PS2 file shapes) are rebuilt with TRANSPARENT textures (stage-A deviation: the shuffle UI text/labels do not draw until the sprite mapping exists);
 * the effects the PS2 builder can build, the message banks and the card-table images of the PS2 shape are Golden's own. */
typedef struct ShufTex { uint16_t w, h; uint8_t psm; } ShufTex;
typedef struct ShufSprite { uint8_t tex, mode; uint16_t x0, y0, x1, y1; uint32_t extra[4]; } ShufSprite;
/* sf1: 8 textures, 66 sprites */
static const ShufTex sf1_tex[8] = {
    {32, 16, 0x14},
    {512, 256, 0x14},
    {128, 64, 0x14},
    {256, 128, 0x14},
    {64, 64, 0x13},
    {512, 128, 0x14},
    {64, 64, 0x13},
    {64, 64, 0x13},
};
static const ShufSprite sf1_spr[66] = {
    {0, 4, 0, 0, 0, 0, {0, 0, 0, 0}},
    {3, 4, 8, 31, 59, 50, {0, 0, 0, 0}},
    {3, 4, 79, 33, 119, 50, {0, 0, 0, 0}},
    {3, 4, 128, 31, 176, 51, {0, 0, 0, 0}},
    {3, 4, 2, 72, 105, 92, {0, 0, 0, 0}},
    {3, 4, 143, 52, 182, 72, {0, 0, 0, 0}},
    {3, 4, 210, 51, 231, 72, {0, 0, 0, 0}},
    {3, 4, 111, 51, 130, 70, {0, 0, 0, 0}},
    {1, 4, 1, 1, 141, 145, {0, 0, 0, 0}},
    {1, 4, 271, 1, 378, 106, {0, 0, 0, 0}},
    {1, 4, 158, 191, 239, 244, {0, 0, 0, 0}},
    {1, 4, 1, 146, 58, 226, {0, 0, 0, 0}},
    {1, 4, 379, 1, 424, 96, {0, 0, 0, 0}},
    {1, 4, 142, 122, 219, 190, {0, 0, 0, 0}},
    {1, 4, 142, 1, 270, 121, {0, 0, 0, 0}},
    {1, 4, 425, 63, 458, 126, {0, 0, 0, 0}},
    {1, 4, 59, 146, 129, 194, {0, 0, 0, 0}},
    {1, 4, 425, 1, 490, 62, {0, 0, 0, 0}},
    {1, 4, 240, 196, 430, 235, {0, 0, 0, 0}},
    {3, 4, 181, 32, 251, 51, {0, 0, 0, 0}},
    {3, 4, 188, 51, 209, 72, {0, 0, 0, 0}},
    {1, 4, 390, 97, 400, 130, {0, 0, 362, 0}},
    {1, 5, 390, 97, 400, 130, {0, 0, 0, 0}},
    {1, 4, 402, 97, 412, 130, {0, 0, 362, 0}},
    {1, 5, 402, 97, 412, 130, {0, 0, 0, 0}},
    {1, 4, 119, 245, 501, 253, {0, 335, 0, 0}},
    {1, 6, 119, 245, 501, 253, {0, 0, 0, 0}},
    {2, 4, 1, 0, 88, 64, {0, 0, 0, 0}},
    {3, 4, 1, 1, 181, 28, {0, 0, 0, 0}},
    {1, 4, 240, 176, 343, 195, {0, 0, 0, 0}},
    {0, 4, 0, 0, 0, 0, {0, 0, 0, 0}},
    {1, 4, 280, 107, 301, 126, {0, 0, 0, 0}},
    {1, 4, 302, 107, 323, 126, {0, 0, 0, 0}},
    {1, 4, 324, 107, 345, 126, {0, 0, 0, 0}},
    {1, 4, 346, 107, 367, 126, {0, 0, 0, 0}},
    {1, 4, 368, 107, 389, 126, {0, 0, 0, 0}},
    {1, 4, 280, 127, 301, 146, {0, 0, 0, 0}},
    {1, 4, 302, 127, 323, 146, {0, 0, 0, 0}},
    {1, 4, 324, 127, 345, 146, {0, 0, 0, 0}},
    {1, 4, 346, 127, 367, 146, {0, 0, 0, 0}},
    {1, 4, 368, 127, 389, 146, {0, 0, 0, 0}},
    {1, 4, 427, 145, 435, 153, {0, 0, 0, 0}},
    {1, 4, 281, 148, 300, 175, {0, 0, 0, 0}},
    {1, 4, 394, 152, 453, 168, {0, 0, 0, 0}},
    {1, 4, 240, 176, 376, 195, {0, 0, 0, 0}},
    {1, 4, 59, 195, 88, 221, {0, 0, 0, 0}},
    {1, 4, 89, 195, 118, 221, {0, 0, 0, 0}},
    {1, 4, 119, 195, 148, 221, {0, 0, 0, 0}},
    {1, 4, 220, 122, 249, 148, {0, 0, 0, 0}},
    {1, 4, 250, 122, 279, 148, {0, 0, 0, 0}},
    {1, 4, 250, 149, 279, 175, {0, 0, 0, 0}},
    {1, 4, 59, 222, 88, 248, {0, 0, 0, 0}},
    {1, 4, 89, 222, 118, 248, {0, 0, 0, 0}},
    {1, 4, 355, 148, 384, 174, {0, 0, 0, 0}},
    {1, 4, 220, 149, 249, 175, {0, 0, 0, 0}},
    {4, 4, 1, 1, 56, 56, {1, 0, 0, 0}},
    {5, 4, 1, 1, 263, 53, {0, 0, 0, 0}},
    {5, 4, 1, 54, 309, 108, {0, 0, 0, 0}},
    {5, 4, 264, 1, 484, 53, {0, 0, 0, 0}},
    {6, 4, 1, 1, 61, 61, {1, 0, 0, 0}},
    {7, 4, 1, 1, 61, 61, {1, 0, 0, 5505108}},
    {1, 4, 119, 245, 501, 253, {0, 167, 0, 0}},
    {1, 4, 119, 245, 501, 253, {0, 223, 0, 0}},
    {1, 4, 119, 245, 501, 253, {0, 279, 0, 0}},
    {3, 4, 89, 51, 110, 72, {0, 0, 0, 0}},
    {3, 4, 1, 50, 72, 69, {0, 0, 0, 0}},
};
/* sf2: 2 textures, 2 sprites */
static const ShufTex sf2_tex[2] = {
    {256, 256, 0x13},
    {256, 256, 0x13},
};
static const ShufSprite sf2_spr[2] = {
    {1, 4, 1, 1, 255, 255, {0, 0, 0, 0}},
    {0, 4, 1, 1, 255, 255, {1, 0, 0, 0}},
};
/* sf3: 1 textures, 1 sprites */
static const ShufTex sf3_tex[1] = {
    {256, 512, 0x14},
};
static const ShufSprite sf3_spr[1] = {
    {0, 4, 3, 2, 242, 450, {0, 0, 0, 0}},
};
/* sf0: 1 textures, 3 sprites */
static const ShufTex sf0_tex[1] = {
    {256, 256, 0x14},
};
static const ShufSprite sf0_spr[3] = {
    {0, 4, 1, 1, 253, 57, {0, 0, 0, 0}},
    {0, 4, 1, 58, 184, 111, {0, 0, 0, 0}},
    {0, 4, 1, 112, 158, 236, {0, 0, 0, 0}},
};

static size_t shuf_pal_bytes(uint8_t psm) { return psm == 0x13 ? 0x400 : psm == 0x14 ? 0x40 : 0; }
static size_t shuf_pix_bytes(const ShufTex *t) { return t->psm == 0x14 ? (size_t)t->w * t->h / 2 : t->psm == 1 ? (size_t)t->w * t->h * 3 : (size_t)t->w * t->h; }
static size_t shuf_tmx_size(const ShufTex *t) { return TMX_HEADER + shuf_pal_bytes(t->psm) + shuf_pix_bytes(t); }
/* A fully transparent TMX0 of the PS2 shape (palette alpha 0, pixels 0; the 24-bit kind has no alpha: black). */
static void shuf_tmx(uint8_t *p, const ShufTex *t)
{
    size_t total = shuf_tmx_size(t);
    memset(p, 0, total);
    wr16(p, 2); wr16(p + 2, 0); wr32(p + 4, (uint32_t)total);
    memcpy(p + 8, "TMX0", 4);
    wr16(p + 0x10, 1); wr16(p + 0x12, t->w); wr16(p + 0x14, t->h); wr16(p + 0x16, t->psm);
}
static uint8_t *shuf_spr(const ShufTex *tex, unsigned tc, const ShufSprite *sp, unsigned sc, size_t *size)
{
    size_t sprites_at = SPR_HEADER + 8u * (tc + sc), pos = (sprites_at + (size_t)SPRITE_BYTES * sc + 15) / 16 * 16, total = pos;
    for (unsigned i = 0; i < tc; ++i) total = (total + shuf_tmx_size(&tex[i]) + 15) / 16 * 16;
    uint8_t *spr = calloc(1, total);
    if (!spr) return NULL;
    memcpy(spr + 8, "SPR0", 4);
    wr32(spr, 1); wr32(spr + 4, 0);
    wr32(spr + 0x0C, SPR_HEADER);
    wr32(spr + 0x10, (uint32_t)(total - 4));
    wr16(spr + 0x14, tc); wr16(spr + 0x16, sc);
    wr32(spr + 0x18, SPR_HEADER); wr32(spr + 0x1C, SPR_HEADER + 8u * tc);
    for (unsigned i = 0; i < tc; ++i) {
        wr32(spr + SPR_HEADER + 8u * i, 0); wr32(spr + SPR_HEADER + 8u * i + 4, (uint32_t)pos);
        shuf_tmx(spr + pos, &tex[i]);
        pos = (pos + shuf_tmx_size(&tex[i]) + 15) / 16 * 16;
    }
    for (unsigned i = 0; i < sc; ++i) {
        size_t at = sprites_at + (size_t)SPRITE_BYTES * i;
        wr32(spr + SPR_HEADER + 8u * (tc + i), 0); wr32(spr + SPR_HEADER + 8u * (tc + i) + 4, (uint32_t)at);
        wr32(spr + at + 0x14, sp[i].tex); wr32(spr + at + 0x18, sp[i].mode);
        wr32(spr + at + 0x2C, sp[i].extra[0]); wr32(spr + at + 0x38, sp[i].extra[1]); wr32(spr + at + 0x40, sp[i].extra[2]); wr32(spr + at + 0x74, sp[i].extra[3]);
        wr32(spr + at + 0x54, sp[i].x0); wr32(spr + at + 0x58, sp[i].y0); wr32(spr + at + 0x5C, sp[i].x1); wr32(spr + at + 0x60, sp[i].y1);
        memset(spr + at + 0x64, 0x80, 16);
    }
    *size = total;
    return spr;
}
/* psc_basic.bin: u32 100, u16 member count, u16 0, then {u32 offset, u32 size} per member, then the TMX0 members back to back. The PS2 card builder (pscResBuildMiscCardW00) needs exactly ten. */
enum { PSC_PS2_MEMBERS = 10 };
static const ShufTex psc_ps2[PSC_PS2_MEMBERS] = {{256, 256, 0x13}, {256, 256, 0x13}, {64, 128, 0x13}, {64, 128, 0x13}, {64, 64, 0x13}, {64, 64, 1}, {64, 64, 0x13}, {128, 256, 0x13}, {128, 256, 0x14}, {128, 128, 0x13}};
/* the Golden member (index) of the same image shape that fills a PS2 slot, -1 = transparent */
static const int8_t psc_from[PSC_PS2_MEMBERS] = {0, 1, 3, 3, 4, -1, 4, -1, -1, 6};
int p4_golden_psc_basic_to_ps2(const uint8_t *in, size_t size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    Piece golden[16];
    unsigned gc = 0;
    if (out) *out = NULL;
    if (!in || size < 8 || !out || !out_size) return refuse(reason, capacity, "card table missing");
    gc = rd16(in + 4);
    if (rd32(in) != 100 || !gc || gc > 16 || size < 8u + 8u * gc) return refuse(reason, capacity, "card table: not a 100/<count> member table");
    for (unsigned i = 0; i < gc; ++i) {
        uint32_t off = rd32(in + 8 + 8 * i), len = rd32(in + 12 + 8 * i);
        if (off > size || len > size - off || len < TMX_HEADER || memcmp(in + off + 8, "TMX0", 4) || rd32(in + off + 4) != len) return refuse(reason, capacity, "card table: a member is not a TMX0 inside the file");
        golden[i] = (Piece){NULL, in + off, len};
    }
    size_t total = 8 + 8u * PSC_PS2_MEMBERS, at;
    for (unsigned i = 0; i < PSC_PS2_MEMBERS; ++i) total += shuf_tmx_size(&psc_ps2[i]);
    uint8_t *pack = calloc(1, total);
    if (!pack) return refuse(reason, capacity, "out of memory");
    wr32(pack, 100); wr16(pack + 4, PSC_PS2_MEMBERS);
    at = 8 + 8u * PSC_PS2_MEMBERS;
    for (unsigned i = 0; i < PSC_PS2_MEMBERS; ++i) {
        const ShufTex *t = &psc_ps2[i];
        size_t n = shuf_tmx_size(t);
        int g = psc_from[i];
        if (g >= 0 && (unsigned)g < gc && golden[g].size == n && rd16(golden[g].bytes + 0x12) == t->w && rd16(golden[g].bytes + 0x14) == t->h && rd16(golden[g].bytes + 0x16) == t->psm)
            memcpy(pack + at, golden[g].bytes, n);
        else
            shuf_tmx(pack + at, t);
        wr32(pack + 8 + 8 * i, (uint32_t)at); wr32(pack + 12 + 8 * i, (uint32_t)n);
        at += n;
    }
    *out = pack; *out_size = total;
    return 0;
}
/* BATTLE/RESULT/SF_TIME00.SPR (the "Shuffle Time" title: one 256x256 4-bit texture, three sprites). Golden draws no such title sprite: transparent. */
int p4_golden_sf_time00_to_ps2(uint8_t **out, size_t *out_size)
{
    *out = shuf_spr(sf0_tex, 1, sf0_spr, 3, out_size);
    return *out ? 0 : -1;
}
enum { SHUF_EPLS = 9, SHUF_ENTRIES = 16 };
static const char *const shuf_epl_ps2[SHUF_EPLS] = {"SHU_01.EPL", "SHU_02.EPL", "SHU_03.EPL", "SHU_04.EPL", "SHU_05.EPL", "SHU_06.EPL", "SHU_07.EPL", "SHU_08.EPL", "SHU_09.EPL"};
static const char *const shuf_epl_golden[SHUF_EPLS] = {"SHUFF_01.EPL", "SHUFF_02.EPL", "SHUFF_03.EPL", "SHUFF_04.EPL", "SHUFF_05.EPL", "SHUFF_06.EPL", NULL, NULL, "SHUFF_09.EPL"};
static const char *const shuf_bmd[3] = {"btlShuffleMsg.bmd", "btlShuffleHelp.bmd", "btlShuffleHelp0.bmd"};
static const Member *shuf_find(const Member *members, unsigned count, const char *name)
{
    for (unsigned k = 0; k < count; ++k) if (ieq(members[k].name, name)) return &members[k];
    return NULL;
}
int p4_golden_shuffle_to_ps2(const uint8_t *pak2, size_t size, uint8_t **out, size_t *out_size, unsigned *empty_effects, char *reason, size_t capacity)
{
    Member *members = calloc(PAK_MAX, sizeof *members);
    unsigned count = 0, empties = 0;
    uint8_t *made[SHUF_ENTRIES] = {0};
    Piece pieces[SHUF_ENTRIES];
    char names[SHUF_ENTRIES][64];
    int rc = -1;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (empty_effects) *empty_effects = 0;
    if (!members) return refuse(reason, capacity, "out of memory");
    if (!out || !out_size) { free(members); return refuse(reason, capacity, "no output"); }
    if (parse_pak2(pak2, size, members, &count, reason, capacity)) { free(members); return -1; }
    for (unsigned i = 0; i < SHUF_EPLS; ++i) {
        const Member *m = shuf_epl_golden[i] ? shuf_find(members, count, shuf_epl_golden[i]) : NULL;
        size_t n = 0;
        if (m && !epl_verdict(m->bytes, m->size)) pieces[i] = (Piece){NULL, m->bytes, m->size};
        else {
            made[i] = empty_epl(&n);
            if (!made[i]) { refuse(reason, capacity, "out of memory"); goto done; }
            pieces[i] = (Piece){NULL, made[i], n};
            ++empties;
        }
    }
    {   /* the three sprite packs, rebuilt with the PS2 tables */
        size_t n[3];
        made[9] = shuf_spr(sf1_tex, 8, sf1_spr, 66, &n[0]);
        made[10] = shuf_spr(sf2_tex, 2, sf2_spr, 2, &n[1]);
        made[11] = shuf_spr(sf3_tex, 1, sf3_spr, 1, &n[2]);
        for (unsigned i = 0; i < 3; ++i) {
            if (!made[9 + i]) { refuse(reason, capacity, "out of memory"); goto done; }
            pieces[9 + i] = (Piece){NULL, made[9 + i], n[i]};
        }
    }
    for (unsigned i = 0; i < 3; ++i) {
        const Member *m = shuf_find(members, count, shuf_bmd[i]);
        /* Golden pads a bank (to 32 bytes at least): the record size word (+4) may be up to 63 bytes short of the member */
        if (!m || m->size < 0x20 || memcmp(m->bytes + 8, "MSG1", 4) || rd32(m->bytes + 4) > m->size || m->size - rd32(m->bytes + 4) > 63) { refuse(reason, capacity, "shuffle pack: a message bank is missing or not a BMD"); goto done; }
        pieces[12 + i] = (Piece){NULL, m->bytes, rd32(m->bytes + 4)};
    }
    {
        const Member *m = shuf_find(members, count, "psc_basic.bin");
        size_t n = 0;
        if (!m) { refuse(reason, capacity, "shuffle pack: psc_basic.bin is missing"); goto done; }
        if (p4_golden_psc_basic_to_ps2(m->bytes, m->size, &made[15], &n, reason, capacity)) goto done;
        pieces[15] = (Piece){NULL, made[15], n};
    }
    for (unsigned i = 0; i < SHUF_ENTRIES; ++i) {
        const char *base = i < SHUF_EPLS ? shuf_epl_ps2[i] : i < 12 ? (i == 9 ? "sf_time01.spr" : i == 10 ? "sf_time02.spr" : "sf_time03.spr") : i < 15 ? shuf_bmd[i - 12] : "psc_basic.bin";
        const char *dir = i == 15 ? "../../../xrd630data/card/" : "../../../xrd630data/battle/result/";
        snprintf(names[i], sizeof names[i], "%s%s", dir, base);
        pieces[i].name = names[i];
    }
    rc = write_archive(pieces, SHUF_ENTRIES, out, out_size, reason, capacity);
    if (!rc && empty_effects) *empty_effects = empties;
done:
    for (unsigned i = 0; i < SHUF_ENTRIES; ++i) free(made[i]);
    free(members);
    return rc;
}

/* ---- Velvet Room banks (facility/cmbroot.arc) ----------------------------------------------------------------------------------------------
 * The PS2 combine code reads its message banks by RECORD INDEX (nmMesWindowShowSlotRecord(slot, index)); Golden keeps the same MSG1 records in banks of another
 * order and size (msg_combine.bmd 190 records, msg_combine_lvup.bmd 20) and with another speaker table. The PS2 bank is rebuilt from Golden's records in the PS2 order:
 * every PS2 record (identified by its label) is the Golden record of the same label (the duplicated labels by occurrence); the ten PS2 level-up lines that Golden moved to
 * msg_combine_lvup.bmd are taken from there under their Golden labels, and the three PS2 lines Golden has no counterpart for take the closest Golden line (a labelled
 * stage-A deviation). The record bytes are copied unchanged (pages, controls, labels); the page pointers are rebased, the relocation stream regenerated, and the speaker
 * field set to the PS2 table index of the PS2 record (0 = the PS2's blank narrator plate, 1 = Margaret, 2 = Igor, 0xFFFF = none, 0x8000|n = window slot n), which is a
 * structure fact of the PS2 bank, not content. */
typedef struct BankPick { const char *ps2; uint8_t source, occurrence; const char *golden; uint16_t speaker; uint8_t substitute; } BankPick;
static const BankPick combine_picks[155] = {
    {"combine_sel", 0, 0, "combine_sel", 0xFFFF, 0},
    {"combine_no_make", 0, 0, "combine_not_level", 0x0000, 2},
    {"comu_achieve_rank_A", 0, 0, "comu_achieve_rank_A", 0x0001, 0},
    {"comu_achieve_rank_B", 0, 0, "comu_achieve_rank_B", 0x0001, 0},
    {"comu_achieve_rank_C", 0, 0, "comu_achieve_rank_C", 0x0001, 0},
    {"comu_achieve_rank_D", 0, 0, "comu_achieve_rank_D", 0x0001, 0},
    {"comu_achieve_rank_E", 0, 0, "comu_achieve_rank_E", 0x0001, 0},
    {"cmb_comu_achieve", 0, 0, "cmb_comu_achieve", 0x0001, 0},
    {"cmb_comu_achieve_100", 0, 0, "cmb_comu_achieve_100", 0x0001, 0},
    {"cmb_comu_achieve_get_ite", 0, 0, "cmb_comu_achieve_get_ite", 0xFFFF, 0},
    {"zensyo_menu", 0, 0, "zensyo_menu", 0x0001, 0},
    {"zensyo_add_check", 0, 0, "zensyo_add_check", 0x0001, 0},
    {"zensyo_all_add_check", 0, 0, "zensyo_all_add_check", 0x0001, 0},
    {"zensyo_regist", 0, 0, "zensyo_regist", 0x0001, 0},
    {"zensyo_no_regist", 0, 0, "zensyo_no_regist", 0x0001, 0},
    {"zensyo_summons", 0, 0, "zensyo_summons", 0x0001, 0},
    {"zensyo_get_summons", 0, 0, "zensyo_get_summons", 0x0000, 0},
    {"zensyo_not_summons", 0, 0, "zensyo_not_summons", 0x0001, 0},
    {"zensyo_not2_summons", 0, 0, "zensyo_not2_summons", 0x0001, 0},
    {"zensyo_not3_summons", 0, 0, "zensyo_not3_summons", 0x0001, 0},
    {"zensyo_not4_summons", 0, 0, "zensyo_not4_summons", 0x0001, 0},
    {"zensyo_bonus", 0, 0, "book_bonus001", 0x0001, 2},
    {"zensyo_bonus_get", 0, 0, "cmb_comu_achieve_get_ite", 0x0000, 2},
    {"book_bonus001", 0, 0, "book_bonus001", 0x0001, 0},
    {"book_bonus002", 0, 0, "book_bonus002", 0x0001, 0},
    {"book_bonus003", 0, 0, "book_bonus003", 0x0001, 0},
    {"book_bonus004", 0, 0, "book_bonus004", 0x0001, 0},
    {"powerup_message", 0, 0, "powerup_message", 0x0001, 0},
    {"powerup_cancel", 0, 0, "powerup_cancel", 0x0001, 0},
    {"powerup_non", 0, 0, "powerup_non", 0x0001, 0},
    {"powerup_receive", 0, 0, "powerup_receive", 0x0001, 0},
    {"powerup_receive1", 0, 0, "powerup_receive1", 0x0001, 0},
    {"powerup_receive2", 0, 0, "powerup_receive2", 0x0001, 0},
    {"powerup_receive3", 0, 0, "powerup_receive3", 0x0001, 0},
    {"powerup_failed", 0, 0, "powerup_failed", 0x0001, 0},
    {"powerup_no_receive", 0, 0, "powerup_no_receive", 0x0001, 0},
    {"skill_powerup", 0, 0, "skill_powerup", 0x0001, 0},
    {"combine_check", 0, 0, "combine_check", 0x0002, 0},
    {"combine_not_level", 0, 0, "combine_not_level", 0x0002, 0},
    {"combine_possession", 0, 0, "combine_possession", 0x0002, 0},
    {"combine_accident", 0, 0, "combine_accident", 0x0002, 0},
    {"combine_fool_accident", 0, 0, "combine_fool_accident", 0x0002, 0},
    {"combine_burst", 0, 0, "combine_burst", 0x0002, 0},
    {"combine_before_comu_none", 0, 0, "combine_before_comu_none", 0x0002, 0},
    {"combine_before_comu_none", 0, 1, "combine_before_comu_none", 0x0002, 0},
    {"combine_before_comu_none", 0, 2, "combine_before_comu_none", 0x0002, 0},
    {"combine_comu_rank_00", 0, 0, "combine_comu_rank_00", 0x0002, 0},
    {"combine_comu_rank_01", 0, 0, "combine_comu_rank_01", 0x0002, 0},
    {"combine_comu_rank_02", 0, 0, "combine_comu_rank_02", 0x0002, 0},
    {"combine_comu_rank_03", 0, 0, "combine_comu_rank_03", 0x0002, 0},
    {"combine_comu_rank_04", 0, 0, "combine_comu_rank_04", 0x0002, 0},
    {"combine_comu_rank_05", 0, 0, "combine_comu_rank_05", 0x0002, 0},
    {"combine_comu_rank_06", 0, 0, "combine_comu_rank_06", 0x0002, 0},
    {"combine_comu_rank_07", 0, 0, "combine_comu_rank_07", 0x0002, 0},
    {"combine_comu_rank_08", 0, 0, "combine_comu_rank_08", 0x0002, 0},
    {"combine_comu_rank_09", 0, 0, "combine_comu_rank_09", 0x0002, 0},
    {"combine_comu_rank_10", 0, 0, "combine_comu_rank_10", 0x0002, 0},
    {"combine_comu_world", 0, 0, "combine_comu_world", 0x0002, 0},
    {"combine_comu_bonus", 0, 0, "combine_comu_bonus", 0x0000, 0},
    {"combine_get_comu_bonus", 0, 0, "combine_get_comu_bonus", 0x0000, 0},
    {"combine_no_comu_bonus", 0, 0, "combine_no_comu_bonus", 0x0000, 0},
    {"combine_level_up", 1, 0, "FCL_PERSONA_LVUP", 0x0000, 0},
    {"combine_statusup", 1, 0, "FCL_PERSONA_PARAMUP", 0x0000, 0},
    {"combine_levelup_getskill", 1, 0, "FCL_PERSONA_GETSKILL", 0x0000, 0},
    {"combine_remove_skill", 1, 0, "FCL_PERSONA_RMSKILL", 0x0000, 0},
    {"combine_skill_throw", 1, 0, "FCL_PERSONA_RMSKILL_Q", 0x0000, 0},
    {"combine_remove_skill1", 1, 0, "FCL_PERSONA_RMSKILL0", 0x0000, 0},
    {"combine_remove_skill2", 1, 0, "FCL_PERSONA_RMSKILL1", 0x0000, 0},
    {"combine_lvup_happen", 1, 0, "FCL_PERSONA_SKILLSHIFT", 0x0000, 1},
    {"combine_lvup_cry", 1, 0, "FCL_PERSONA_SKILLSHIFTCA", 0x0000, 0},
    {"combine_lvup_change", 1, 0, "FCL_PERSONA_LVUP", 0x0000, 1},
    {"weather_bonus_omen", 0, 0, "weather_bonus_omen", 0x0000, 0},
    {"weather_bonus_omen_add", 0, 0, "weather_bonus_omen_add", 0x0000, 0},
    {"combine_get_card", 0, 0, "combine_get_card", 0x0000, 0},
    {"weather_news_greeting", 0, 0, "weather_news_greeting", 0x0001, 0},
    {"weather_news_wait", 0, 0, "weather_news_wait", 0x0001, 0},
    {"combine_tutorial_mes_igo", 0, 0, "combine_tutorial_mes_igo", 0x0002, 0},
    {"combine_tutorial_mes_igo", 0, 1, "combine_tutorial_mes_igo", 0x0002, 0},
    {"combine_yohou_tutorial_m", 0, 0, "combine_yohou_tutorial_m", 0x0001, 0},
    {"book_tutorial_mes", 0, 0, "book_tutorial_mes", 0x0001, 0},
    {"combine_powerup_tutorial", 0, 0, "combine_powerup_tutorial", 0x0001, 0},
    {"weather_bonus_get_skill", 0, 0, "weather_bonus_get_skill", 0x0000, 0},
    {"weather_bonus_noget_skil", 0, 0, "weather_bonus_noget_skil", 0x0000, 0},
    {"weather_bonus_no_skill", 0, 0, "weather_bonus_no_skill", 0x0000, 0},
    {"weather_bonus_powerup", 0, 0, "weather_bonus_powerup", 0x0000, 0},
    {"weather_bonus_get_comubo", 0, 0, "weather_bonus_get_comubo", 0x0000, 0},
    {"weather_bonus_get_change", 0, 0, "weather_bonus_get_change", 0x0000, 0},
    {"weather_bonus_changeskil", 0, 0, "weather_bonus_changeskil", 0x0000, 0},
    {"msg_combine_HELP000", 0, 0, "msg_combine_HELP000", 0x0002, 0},
    {"msg_combine_HELP001", 0, 0, "msg_combine_HELP001", 0x0002, 0},
    {"msg_combine_HELP002", 0, 0, "msg_combine_HELP002", 0x0002, 0},
    {"msg_combine_HELP003", 0, 0, "msg_combine_HELP003", 0x0002, 0},
    {"msg_combine_HELP004", 0, 0, "msg_combine_HELP004", 0x0002, 0},
    {"msg_combine_HELP005", 0, 0, "msg_combine_HELP005", 0x0002, 0},
    {"msg_combine_HELP006", 0, 0, "msg_combine_HELP006", 0x0002, 0},
    {"msg_combine_HELP007", 0, 0, "msg_combine_HELP007", 0x0002, 0},
    {"msg_combine_HELP008", 0, 0, "msg_combine_HELP008", 0x0002, 0},
    {"msg_combine_MHELP001", 0, 0, "msg_combine_MHELP001", 0x0001, 0},
    {"msg_combine_MHELP002", 0, 0, "msg_combine_MHELP002", 0x0001, 0},
    {"msg_combine_MHELP003", 0, 0, "msg_combine_MHELP003", 0x0001, 0},
    {"cmm_please_000", 0, 0, "cmm_please_000", 0x0001, 0},
    {"cmm_please_001", 0, 0, "cmm_please_001", 0x0001, 0},
    {"cmm_please_002", 0, 0, "cmm_please_002", 0x0001, 0},
    {"cmm_please_003", 0, 0, "cmm_please_003", 0x0001, 0},
    {"cmm_please_004", 0, 0, "cmm_please_004", 0x0001, 0},
    {"cmm_please_005", 0, 0, "cmm_please_005", 0x0001, 0},
    {"cmm_please_006", 0, 0, "cmm_please_006", 0x0001, 0},
    {"cmm_please_007", 0, 0, "cmm_please_007", 0x0001, 0},
    {"cmm_please_008", 0, 0, "cmm_please_008", 0x0001, 0},
    {"cmm_please_009", 0, 0, "cmm_please_009", 0x0001, 0},
    {"cmm_please_010", 0, 0, "cmm_please_010", 0x0001, 0},
    {"cmm_please_0320", 0, 0, "cmm_please_0320", 0x0001, 0},
    {"cmm_please_flg_wait", 0, 0, "cmm_please_flg_wait", 0x0001, 0},
    {"msg_combine_MESSAGE000", 0, 0, "msg_combine_MESSAGE000", 0x8001, 0},
    {"msg_combine_MESSAGE001", 0, 0, "msg_combine_MESSAGE001", 0x8001, 0},
    {"msg_combine_MESSAGE002", 0, 0, "msg_combine_MESSAGE002", 0x8001, 0},
    {"msg_combine_MESSAGE003", 0, 0, "msg_combine_MESSAGE003", 0x8001, 0},
    {"msg_combine_MESSAGE004", 0, 0, "msg_combine_MESSAGE004", 0x8001, 0},
    {"msg_combine_MESSAGE005", 0, 0, "msg_combine_MESSAGE005", 0x8001, 0},
    {"msg_combine_MESSAGE006", 0, 0, "msg_combine_MESSAGE006", 0x8001, 0},
    {"msg_combine_MESSAGE007", 0, 0, "msg_combine_MESSAGE007", 0x8001, 0},
    {"msg_combine_MESSAGE008", 0, 0, "msg_combine_MESSAGE008", 0x8001, 0},
    {"msg_combine_MESSAGE009", 0, 0, "msg_combine_MESSAGE009", 0x8001, 0},
    {"msg_combine_MESSAGE010", 0, 0, "msg_combine_MESSAGE010", 0x8001, 0},
    {"msg_combine_MESSAGE011", 0, 0, "msg_combine_MESSAGE011", 0x8001, 0},
    {"msg_combine_MESSAGE012", 0, 0, "msg_combine_MESSAGE012", 0x8001, 0},
    {"msg_combine_MESSAGE013", 0, 0, "msg_combine_MESSAGE013", 0x8001, 0},
    {"msg_combine_MESSAGE014", 0, 0, "msg_combine_MESSAGE014", 0x8001, 0},
    {"msg_combine_MESSAGE015", 0, 0, "msg_combine_MESSAGE015", 0x8001, 0},
    {"msg_combine_MESSAGE016", 0, 0, "msg_combine_MESSAGE016", 0x8001, 0},
    {"msg_combine_MESSAGE017", 0, 0, "msg_combine_MESSAGE017", 0x8001, 0},
    {"msg_combine_MESSAGE018", 0, 0, "msg_combine_MESSAGE018", 0x8001, 0},
    {"msg_combine_MESSAGE019", 0, 0, "msg_combine_MESSAGE019", 0x8001, 0},
    {"msg_combine_MESSAGE020", 0, 0, "msg_combine_MESSAGE020", 0x8001, 0},
    {"msg_combine_MESSAGE021", 0, 0, "msg_combine_MESSAGE021", 0x8001, 0},
    {"msg_combine_MESSAGE022", 0, 0, "msg_combine_MESSAGE022", 0x8001, 0},
    {"msg_combine_MESSAGE023", 0, 0, "msg_combine_MESSAGE023", 0x8001, 0},
    {"msg_combine_MESSAGE024", 0, 0, "msg_combine_MESSAGE024", 0x8001, 0},
    {"msg_combine_MESSAGE025", 0, 0, "msg_combine_MESSAGE025", 0x8001, 0},
    {"msg_combine_MESSAGE026", 0, 0, "msg_combine_MESSAGE026", 0x8001, 0},
    {"msg_combine_MESSAGE027", 0, 0, "msg_combine_MESSAGE027", 0x8001, 0},
    {"msg_combine_MESSAGE028", 0, 0, "msg_combine_MESSAGE028", 0x8001, 0},
    {"msg_combine_MESSAGE029", 0, 0, "msg_combine_MESSAGE029", 0x8001, 0},
    {"msg_combine_MESSAGE030", 0, 0, "msg_combine_MESSAGE030", 0x8001, 0},
    {"msg_combine_MESSAGE031", 0, 0, "msg_combine_MESSAGE031", 0x8001, 0},
    {"msg_combine_MESSAGE032", 0, 0, "msg_combine_MESSAGE032", 0x8001, 0},
    {"msg_combine_MESSAGE033", 0, 0, "msg_combine_MESSAGE033", 0x8001, 0},
    {"msg_combine_MESSAGE034", 0, 0, "msg_combine_MESSAGE034", 0x8001, 0},
    {"msg_combine_MESSAGE035", 0, 0, "msg_combine_MESSAGE035", 0x8001, 0},
    {"msg_combine_MESSAGE036", 0, 0, "msg_combine_MESSAGE036", 0x8001, 0},
    {"msg_combine_MESSAGE037", 0, 0, "msg_combine_MESSAGE037", 0x8001, 0},
    {"msg_combine_MESSAGE038", 0, 0, "msg_combine_MESSAGE038", 0x8001, 0},
    {"msg_combine_MESSAGE039", 0, 0, "msg_combine_MESSAGE039", 0x8001, 0},
    {"msg_combine_MESSAGE040", 0, 0, "msg_combine_MESSAGE040", 0x8001, 0},
    {"msg_combine_MESSAGE041", 0, 0, "msg_combine_MESSAGE041", 0x8001, 0},};
static const BankPick cmm_picks[9] = {
    {"cmb_cmm_quest02", 0, 0, "cmb_cmm_quest02", 0, 0}, {"cmb_cmm_quest03", 0, 0, "cmb_cmm_quest03", 0, 0}, {"cmb_cmm_quest04", 0, 0, "cmb_cmm_quest04", 0, 0},
    {"cmb_cmm_quest05", 0, 0, "cmb_cmm_quest05", 0, 0}, {"cmb_cmm_quest06", 0, 0, "cmb_cmm_quest06", 0, 0}, {"cmb_cmm_quest07", 0, 0, "cmb_cmm_quest07", 0, 0},
    {"cmb_cmm_quest08", 0, 0, "cmb_cmm_quest08", 0, 0}, {"cmb_cmm_quest09", 0, 0, "cmb_cmm_quest09", 0, 0}, {"cmb_cmm_quest10", 0, 0, "cmb_cmm_quest10", 0, 0}};
typedef struct BankRec { size_t start, end, table; unsigned kind, pages; } BankRec;
/* The record of `label` (occurrence `occ`) in a Golden MSG1 bank (disc form, relocated byte 0); 0 = found, -1 = absent or malformed. */
static int bank_record(const uint8_t *b, size_t size, const char *label, unsigned occ, BankRec *rec)
{
    if (size < 32 + 16 || rd32(b) != 7 || memcmp(b + 8, "MSG1", 4) || b[28] || rd32(b + 4) > size) return -1;
    size = rd32(b + 4);
    uint32_t count = rd32(b + 24);
    if (size < 48 || count > (size - 48) / 8) return -1;
    for (uint32_t i = 0; i < count; ++i) {
        uint32_t kind = rd32(b + 32 + 8 * (size_t)i), ptr = rd32(b + 32 + 8 * (size_t)i + 4);
        size_t off = (size_t)32 + ptr;
        if (kind > 1 || ptr > size || size - off < 32) return -1;
        char lab[25];
        memcpy(lab, b + off, 24); lab[24] = 0;
        if (strcmp(lab, label)) continue;
        if (occ) { --occ; continue; }
        unsigned pages = kind ? rd16(b + off + 26) : rd16(b + off + 24);
        size_t table = off + (kind ? 32 : 28), end = table;
        if (pages) {
            if (size - table < 4 * (size_t)pages + 4) return -1;
            end = table + 4 * (size_t)pages + 4 + rd32(b + table + 4 * (size_t)pages);
            if (end > size) return -1;
            for (unsigned p = 0; p < pages; ++p) {
                size_t at = (size_t)32 + rd32(b + table + 4 * (size_t)p);
                if (at < table + 4 * (size_t)pages + 4 || at > end) return -1;
            }
        }
        rec->start = off; rec->end = end; rec->kind = kind; rec->pages = pages; rec->table = table;
        return 0;
    }
    return -1;
}
/* The PS2 bank of `count` picks from the Golden banks src[0] (msg_combine) and src[1] (msg_combine_lvup); `names` = the speaker table. */
static int build_ps2_bank(const BankPick *picks, unsigned count, const uint8_t *src[2], const size_t src_size[2], const char *const *names, unsigned name_count,
                          uint8_t **out, size_t *out_size, unsigned *substituted, char *reason, size_t capacity)
{
    BankRec rec[160];
    size_t total = 32 + 8 * (size_t)count + 16, pointers = 2 * (size_t)count + 1 + name_count;
    unsigned subs = 0;
    if (count > 160) return refuse(reason, capacity, "combine bank: too many records");
    for (unsigned i = 0; i < count; ++i) {
        const BankPick *p = picks + i;
        if (!src[p->source] || bank_record(src[p->source], src_size[p->source], p->golden, p->occurrence, rec + i)) {
            snprintf(reason, capacity, "combine bank: Golden record '%s' (for the PS2 '%s') is missing or malformed", p->golden, p->ps2);
            return -1;
        }
        total += (rec[i].end - rec[i].start + 3) / 4 * 4;
        pointers += rec[i].pages;
        subs += p->substitute != 0;
    }
    size_t names_at = total;
    total += 4 * (size_t)name_count;
    for (unsigned i = 0; i < name_count; ++i) total += strlen(names[i]) + 1;
    total = (total + 3) / 4 * 4;
    size_t reloc_at = total;
    uint8_t *bank = calloc(1, total + pointers * 3 + 8);
    uint32_t *words = malloc(pointers * sizeof *words);
    if (!bank || !words) { free(bank); free(words); return refuse(reason, capacity, "out of memory"); }
    size_t nwords = 0, at = 32 + 8 * (size_t)count + 16;
    wr32(bank, 7); memcpy(bank + 8, "MSG1", 4); wr32(bank + 24, count); wr16(bank + 30, 2);
    for (unsigned i = 0; i < count; ++i) words[nwords++] = 2 * i + 1;            /* word index counted from byte 32: the directory pointers ... */
    words[nwords++] = 2 * count;                                                   /* ... the speaker header's names pointer ... */
    for (unsigned i = 0; i < count; ++i) {                                         /* ... the page pointers of every record, in file order ... */
        const uint8_t *s = src[picks[i].source];
        size_t length = rec[i].end - rec[i].start;
        wr32(bank + 32 + 8 * (size_t)i, rec[i].kind);
        wr32(bank + 32 + 8 * (size_t)i + 4, (uint32_t)(at - 32));
        memcpy(bank + at, s + rec[i].start, length);
        if (!rec[i].kind) wr16(bank + at + 26, picks[i].speaker);
        for (unsigned p = 0; p < rec[i].pages; ++p) {
            size_t slot = rec[i].table - rec[i].start + 4 * (size_t)p;
            wr32(bank + at + slot, rd32(bank + at + slot) + (uint32_t)(at - rec[i].start));
            words[nwords++] = (uint32_t)((at + slot - 32) / 4);
        }
        at += (length + 3) / 4 * 4;
    }
    {
        size_t name_text = names_at + 4 * (size_t)name_count;
        wr32(bank + 32 + 8 * (size_t)count, (uint32_t)(names_at - 32));
        wr32(bank + 32 + 8 * (size_t)count + 4, name_count);
        for (unsigned i = 0; i < name_count; ++i) {                                /* ... and the speaker table entries */
            wr32(bank + names_at + 4 * (size_t)i, (uint32_t)(name_text - 32));
            words[nwords++] = (uint32_t)((names_at + 4 * (size_t)i - 32) / 4);
            memcpy(bank + name_text, names[i], strlen(names[i]) + 1);
            name_text += strlen(names[i]) + 1;
        }
    }
    {   /* the relocation stream: one single-word step per pointer (the PS2 decoder accepts every code form) */
        size_t r = reloc_at;
        uint32_t previous = 0;
        for (size_t k = 0; k < nwords; ++k) {
            uint32_t step = words[k] - previous;
            previous = words[k];
            if (step < 0x80u) bank[r++] = (uint8_t)(step << 1);
            else if (step < 0x4000u) { uint32_t code = (step << 2) | 1u; bank[r++] = (uint8_t)code; bank[r++] = (uint8_t)(code >> 8); }
            else { uint32_t code = (step << 3) | 3u; bank[r++] = (uint8_t)code; bank[r++] = (uint8_t)(code >> 8); bank[r++] = (uint8_t)(code >> 16); }
        }
        wr32(bank + 4, (uint32_t)r);
        wr32(bank + 16, (uint32_t)reloc_at); wr32(bank + 20, (uint32_t)(r - reloc_at));
        *out_size = r;
    }
    free(words);
    *out = bank;
    if (substituted) *substituted = subs;
    return 0;
}
int p4_golden_combine_msg_to_ps2(int community, const uint8_t *combine, size_t combine_size, const uint8_t *lvup, size_t lvup_size, uint8_t **out, size_t *out_size,
                                 unsigned *substituted, char *reason, size_t capacity)
{
    static const char *const combine_names[3] = {"\x80\x80", "Margaret", "Igor"};
    static const char *const cmm_names[1] = {"Margaret"};
    const uint8_t *src[2] = {combine, lvup};
    const size_t sizes[2] = {combine_size, lvup_size};
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (substituted) *substituted = 0;
    if (!out || !out_size || !combine) return refuse(reason, capacity, "no input");
    return community ? build_ps2_bank(cmm_picks, 9, src, sizes, cmm_names, 1, out, out_size, substituted, reason, capacity)
                     : build_ps2_bank(combine_picks, 155, src, sizes, combine_names, 3, out, out_size, substituted, reason, capacity);
}

/* ---- The shops' message banks (facility/item.arc msg_item.bmd, facility/weapon.arc msg_weapon.bmd) -----------------------------------------------------
 * The PS2 shop UI (Y_FclShopMainProc, one task for Shiroku's item shop and Daidara's weapon shop) loads FACILITY/MES/ISHOP_MESSAGE.BMD (Shiroku's greeting / buy lines, 5 records),
 * ISHOPTALKMSG.BMD (her 27 talks), WSHOPTALKMSG.BMD (Daidara's 32 lines: 27 talks, two community talks, three crafting lines) and FCL_DIALOG_MSG.BMD (the 14 generic shop lines and Daidara's
 * greetings); Golden keeps all of them in two banks under other names and in another order. Each PS2 bank is rebuilt in its own record order by label (the labels are the same strings
 * in both games; the PS2 ISHOP_BUY_MSG is Golden's ISHOP_BUY_MSG2), with the PS2 speaker table (one name; FCL_DIALOG_MSG has Daidara and a blank). The picks, the speakers and the order
 * are those of the owner's disc files, read by label. A bank the PS2 code loaded and Golden has no source for made the shop task retry the load every frame (the shop never opened). */
static const BankPick ishop_msg_picks[5] = {
    {"ISHOP_MSG_EITHER", 0, 0, "ISHOP_MSG_EITHER", 0x0000, 0},
    {"ISHOP_BUY_MSG", 0, 0, "ISHOP_BUY_MSG2", 0xffff, 0},
    {"ISHOP_ADDNEW", 0, 0, "ISHOP_ADDNEW", 0x0000, 0},
    {"SPECIAL_SELL", 0, 0, "SPECIAL_SELL", 0x0000, 0},
    {"ISHOP_HELLO", 0, 0, "ISHOP_HELLO", 0x0000, 0},
};
static const BankPick ishop_talk_picks[27] = {
    {"ISHOP_TALK001", 0, 0, "ISHOP_TALK001", 0x0000, 0},
    {"ISHOP_TALK002", 0, 0, "ISHOP_TALK002", 0x0000, 0},
    {"ISHOP_TALK003", 0, 0, "ISHOP_TALK003", 0x0000, 0},
    {"ISHOP_TALK004", 0, 0, "ISHOP_TALK004", 0x0000, 0},
    {"ISHOP_TALK005", 0, 0, "ISHOP_TALK005", 0x0000, 0},
    {"ISHOP_TALK006", 0, 0, "ISHOP_TALK006", 0x0000, 0},
    {"ISHOP_TALK007", 0, 0, "ISHOP_TALK007", 0x0000, 0},
    {"ISHOP_TALK008", 0, 0, "ISHOP_TALK008", 0x0000, 0},
    {"ISHOP_TALK009", 0, 0, "ISHOP_TALK009", 0x0000, 0},
    {"ISHOP_TALK010", 0, 0, "ISHOP_TALK010", 0x0000, 0},
    {"ISHOP_TALK011", 0, 0, "ISHOP_TALK011", 0x0000, 0},
    {"ISHOP_TALK012", 0, 0, "ISHOP_TALK012", 0x0000, 0},
    {"ISHOP_TALK013", 0, 0, "ISHOP_TALK013", 0x0000, 0},
    {"ISHOP_TALK014", 0, 0, "ISHOP_TALK014", 0x0000, 0},
    {"ISHOP_TALK015", 0, 0, "ISHOP_TALK015", 0x0000, 0},
    {"ISHOP_TALK016", 0, 0, "ISHOP_TALK016", 0x0000, 0},
    {"ISHOP_TALK017", 0, 0, "ISHOP_TALK017", 0x0000, 0},
    {"ISHOP_TALK018", 0, 0, "ISHOP_TALK018", 0x0000, 0},
    {"ISHOP_TALK019", 0, 0, "ISHOP_TALK019", 0x0000, 0},
    {"ISHOP_TALK020", 0, 0, "ISHOP_TALK020", 0x0000, 0},
    {"ISHOP_TALK021", 0, 0, "ISHOP_TALK021", 0x0000, 0},
    {"ISHOP_TALK022", 0, 0, "ISHOP_TALK022", 0x0000, 0},
    {"ISHOP_TALK023", 0, 0, "ISHOP_TALK023", 0x0000, 0},
    {"ISHOP_TALK024", 0, 0, "ISHOP_TALK024", 0x0000, 0},
    {"ISHOP_TALK025", 0, 0, "ISHOP_TALK025", 0x0000, 0},
    {"ISHOP_TALK026", 0, 0, "ISHOP_TALK026", 0x0000, 0},
    {"ISHOP_TALK027", 0, 0, "ISHOP_TALK027", 0x0000, 0},
};
static const BankPick wshop_talk_picks[32] = {
    {"WSHOP_TALK000", 0, 0, "WSHOP_TALK000", 0x0000, 0},
    {"WSHOP_TALK001", 0, 0, "WSHOP_TALK001", 0x0000, 0},
    {"WSHOP_TALK002", 0, 0, "WSHOP_TALK002", 0x0000, 0},
    {"WSHOP_TALK003", 0, 0, "WSHOP_TALK003", 0x0000, 0},
    {"WSHOP_TALK004", 0, 0, "WSHOP_TALK004", 0x0000, 0},
    {"WSHOP_TALK005", 0, 0, "WSHOP_TALK005", 0x0000, 0},
    {"WSHOP_TALK006", 0, 0, "WSHOP_TALK006", 0x0000, 0},
    {"WSHOP_TALK007", 0, 0, "WSHOP_TALK007", 0x0000, 0},
    {"WSHOP_TALK008", 0, 0, "WSHOP_TALK008", 0x0000, 0},
    {"WSHOP_TALK009", 0, 0, "WSHOP_TALK009", 0x0000, 0},
    {"WSHOP_TALK010", 0, 0, "WSHOP_TALK010", 0x0000, 0},
    {"WSHOP_TALK011", 0, 0, "WSHOP_TALK011", 0x0000, 0},
    {"WSHOP_TALK012", 0, 0, "WSHOP_TALK012", 0x0000, 0},
    {"WSHOP_TALK013", 0, 0, "WSHOP_TALK013", 0x0000, 0},
    {"WSHOP_TALK014", 0, 0, "WSHOP_TALK014", 0x0000, 0},
    {"WSHOP_TALK015", 0, 0, "WSHOP_TALK015", 0x0000, 0},
    {"WSHOP_TALK016", 0, 0, "WSHOP_TALK016", 0x0000, 0},
    {"WSHOP_TALK017", 0, 0, "WSHOP_TALK017", 0x0000, 0},
    {"WSHOP_TALK018", 0, 0, "WSHOP_TALK018", 0x0000, 0},
    {"WSHOP_TALK019", 0, 0, "WSHOP_TALK019", 0x0000, 0},
    {"WSHOP_TALK020", 0, 0, "WSHOP_TALK020", 0x0000, 0},
    {"WSHOP_TALK021", 0, 0, "WSHOP_TALK021", 0x0000, 0},
    {"WSHOP_TALK022", 0, 0, "WSHOP_TALK022", 0x0000, 0},
    {"WSHOP_TALK023", 0, 0, "WSHOP_TALK023", 0x0000, 0},
    {"WSHOP_TALK024", 0, 0, "WSHOP_TALK024", 0x0000, 0},
    {"WSHOP_TALK025", 0, 0, "WSHOP_TALK025", 0x0000, 0},
    {"WSHOP_TALK026", 0, 0, "WSHOP_TALK026", 0x0000, 0},
    {"WSHOP_TALKCMM001", 0, 0, "WSHOP_TALKCMM001", 0x0000, 0},
    {"WSHOP_TALKCMM002", 0, 0, "WSHOP_TALKCMM002", 0x0000, 0},
    {"WSHOP_NO_MAKE", 0, 0, "WSHOP_NO_MAKE", 0x0000, 0},
    {"WSHOP_NO_MATERIAL", 0, 0, "WSHOP_NO_MATERIAL", 0x0000, 0},
    {"WSHOP_KEEP_MATERIAL", 0, 0, "WSHOP_KEEP_MATERIAL", 0x0000, 0},
};
static const BankPick fcl_dialog_picks[14] = {
    {"Y_FCL_DIALOG_MSG_EITHER", 0, 0, "Y_FCL_DIALOG_MSG_EITHER", 0x0000, 0},
    {"Y_FCLSHOP_BUY_MSG", 0, 0, "Y_FCLSHOP_BUY_MSG", 0xffff, 0},
    {"Y_FCLSHOP_SELL_MSG", 0, 0, "Y_FCLSHOP_SELL_MSG", 0xffff, 0},
    {"Y_FCLSHOP_ADD_LIST", 0, 0, "Y_FCLSHOP_ADD_LIST", 0xffff, 0},
    {"Y_FCLSHOP_EQUIP", 0, 0, "Y_FCLSHOP_EQUIP", 0xffff, 0},
    {"Y_FCLSHOP_TRADE", 0, 0, "Y_FCLSHOP_TRADE", 0xffff, 0},
    {"Y_FCLSHOP_ALLSELL", 0, 0, "Y_FCLSHOP_ALLSELL", 0xffff, 0},
    {"Y_FCLSHOP_ADD_MES", 0, 0, "Y_FCLSHOP_ADD_MES", 0x0000, 0},
    {"Y_FCLSHOP_ADD_MES_RARE", 0, 0, "Y_FCLSHOP_ADD_MES_RARE", 0x0000, 0},
    {"Y_FCLSHOP_ADD_MES2", 0, 0, "Y_FCLSHOP_ADD_MES2", 0x0001, 0},
    {"Y_FCLSHOP_ADD_MES3", 0, 0, "Y_FCLSHOP_ADD_MES3", 0x0000, 0},
    {"Y_FCLSHOP_HELP", 0, 0, "Y_FCLSHOP_HELP", 0x0001, 0},
    {"WSHOP_HELLO", 0, 0, "WSHOP_HELLO", 0x0000, 0},
    {"WSHOP_HELLO_RAIN", 0, 0, "WSHOP_HELLO_RAIN", 0x0000, 0},
};
int p4_golden_shop_msg_to_ps2(int which, const uint8_t *golden, size_t golden_size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    static const char *const shiroku[1] = {"Old Lady Shiroku"};
    static const char *const daidara[1] = {"Old Man Daidara"};
    static const char *const dialog[2] = {"Old Man Daidara", "\x80\x80"};
    const uint8_t *src[2] = {golden, NULL};
    const size_t sizes[2] = {golden_size, 0};
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!out || !out_size || !golden) return refuse(reason, capacity, "no input");
    switch (which) {
    case P4_GOLDEN_SHOP_MSG: return build_ps2_bank(ishop_msg_picks, 5, src, sizes, shiroku, 1, out, out_size, NULL, reason, capacity);
    case P4_GOLDEN_SHOP_ITALK: return build_ps2_bank(ishop_talk_picks, 27, src, sizes, shiroku, 1, out, out_size, NULL, reason, capacity);
    case P4_GOLDEN_SHOP_WTALK: return build_ps2_bank(wshop_talk_picks, 32, src, sizes, daidara, 1, out, out_size, NULL, reason, capacity);
    case P4_GOLDEN_SHOP_DIALOG: return build_ps2_bank(fcl_dialog_picks, 14, src, sizes, dialog, 2, out, out_size, NULL, reason, capacity);
    default: return refuse(reason, capacity, "unknown shop bank");
    }
}

/* ---- Velvet Room stand-in textures ------------------------------------------------------------------------------------------------------
 * facility/dot.tmx, haihun_01.tmx, num01.tmx and effect/c_card_grow.tmx (the fusion card effect's soft dot, hyphen bar, digit sheet and card glow) and
 * effect/GL02..GL06.EPL (the card-grow flashes) have no Golden counterpart: Golden composes the card effect natively (combine.plg, cmbeff.tbl, card_l.tmx). The
 * textures are generated here from simple shapes (no PS2 bytes) in the TMX0 layout the PS2 reader takes (4-bit, 16 white entries with the PS2 alpha ramp 0..0x80),
 * the digit sheet is transparent, the EPLs are the empty effect (labelled stage-A deviation: the glow, the dot, the hyphen and the card digits are generic or absent). */
static uint8_t *tmx4_shape(unsigned w, unsigned h, int (*shape)(unsigned x, unsigned y, unsigned w, unsigned h), size_t *size)
{
    size_t total = TMX_HEADER + 0x40 + (size_t)w * h / 2;
    uint8_t *p = calloc(1, total);
    if (!p) return NULL;
    wr16(p, 2); wr16(p + 2, 0); wr32(p + 4, (uint32_t)total);
    memcpy(p + 8, "TMX0", 4);
    wr16(p + 0x10, 1); wr16(p + 0x12, w); wr16(p + 0x14, h); wr16(p + 0x16, 0x14); p[0x1B] = 0xFF;
    for (unsigned i = 0; i < 16; ++i) {
        uint8_t *e = p + TMX_HEADER + 4 * i;
        e[0] = e[1] = e[2] = 0xFF; e[3] = (uint8_t)((i * 128u + 7) / 15);
    }
    for (unsigned y = 0; y < h; ++y)
        for (unsigned x = 0; x < w; ++x) {
            int v = shape ? shape(x, y, w, h) : 0;
            uint8_t *b = p + TMX_HEADER + 0x40 + ((size_t)y * w + x) / 2;
            *b = (uint8_t)(((x & 1) ? (*b & 0x0F) | (v << 4) : (*b & 0xF0) | v));
        }
    *size = total;
    return p;
}
static int shape_dot(unsigned x, unsigned y, unsigned w, unsigned h)
{
    float dx = ((float)x + 0.5f) / (float)w * 2.0f - 1.0f, dy = ((float)y + 0.5f) / (float)h * 2.0f - 1.0f, r = sqrtf(dx * dx + dy * dy);
    if (r >= 1.0f) return 0;
    float a = 1.0f - r;
    return (int)(a * a * 15.0f + 0.5f);
}
static int shape_bar(unsigned x, unsigned y, unsigned w, unsigned h)
{
    (void)x; (void)w;
    return y >= h / 2 - 2 && y < h / 2 + 2 ? 15 : 0;
}
static int shape_glow(unsigned x, unsigned y, unsigned w, unsigned h)
{
    unsigned edge = x < w - 1 - x ? x : w - 1 - x, ey = y < h - 1 - y ? y : h - 1 - y;
    unsigned d = edge < ey ? edge : ey;
    return d >= 24 ? 15 : (int)(d * 15 / 24);
}
uint8_t *p4_golden_combine_standin_tmx(const char *key, size_t *size)
{
    if (ieq(key, "FACILITY/DOT.TMX")) return tmx4_shape(32, 32, shape_dot, size);
    if (ieq(key, "FACILITY/HAIHUN_01.TMX")) return tmx4_shape(16, 16, shape_bar, size);
    if (ieq(key, "FACILITY/NUM01.TMX")) return tmx4_shape(128, 64, NULL, size);
    if (ieq(key, "FACILITY/EFFECT/C_CARD_GROW.TMX")) return tmx4_shape(128, 128, shape_glow, size);
    return NULL;
}

/* ---- Golden sprite art -> PS2 SPR0 files (table-driven) --------------------------------------------------------------------------------------
 * Golden ships the PS2 UI art again at twice the resolution, composed in other sheets (`x2` SPR0 files: textures are 4-bit / 8-bit palettes or RGBA32, the sprite
 * rectangles of a texture with the doubled flag (+2) are in half-resolution units). The PS2 UI code keeps its own sprite tables (texture, mode word, rectangle) and draws
 * sprite N of its file: a PS2 file is therefore rebuilt with the PS2 table (structure facts of the file shapes: the texture sizes and the sprite rectangles) and every
 * mapped rectangle is filled by area-resampling the matching Golden sprite (same picture, found by measurement), into the PS2 rectangle. White-on-clear art becomes the
 * PS2 16-level alpha ramp (white entries, alpha 0..0x80, tinted by vertex colour at draw time); coloured art is quantised to the palette of the PS2 texture. */
typedef struct Rgba { uint8_t r, g, b, a; } Rgba;
typedef struct Img { unsigned w, h; Rgba *px; } Img;
typedef struct GoldSpr { const uint8_t *d; size_t n; unsigned textures, sprites; } GoldSpr;
static int gspr_open(const uint8_t *d, size_t n, GoldSpr *g)
{
    if (n < SPR_HEADER + 16 || memcmp(d + 8, "SPR0", 4)) return -1;
    g->d = d; g->n = n; g->textures = rd16(d + 0x14); g->sprites = rd16(d + 0x16);
    return SPR_HEADER + 8u * ((size_t)g->textures + g->sprites) > n ? -1 : 0;
}
/* The pixels of texture `t` as RGBA (alpha 0..0x80 doubled to 0..255), `unit` = 2 when the sprite rectangles of this texture are in half-resolution units. */
static int gspr_texture(const GoldSpr *g, unsigned t, Img *img, unsigned *unit)
{
    if (t >= g->textures) return -1;
    size_t at = rd32(g->d + SPR_HEADER + 8u * t + 4);
    if (at > g->n || g->n - at < TMX_HEADER || g->d[at] != 2 || memcmp(g->d + at + 8, "TMX0", 4)) return -1;
    unsigned w = rd16(g->d + at + 0x12), h = rd16(g->d + at + 0x14), kind = g->d[at + 0x16], pals = g->d[at + 0x10];
    if (!w || !h || w > 4096 || h > 4096) return -1;
    size_t entries = kind == 0x13 ? 256 : kind == 0x14 ? 16 : 0, pal_bytes = entries * 4 * (pals ? pals : 0);
    size_t pix = at + TMX_HEADER + pal_bytes, need = kind == 0x13 ? (size_t)w * h : kind == 0x14 ? (size_t)w * h / 2 : kind == 0 ? (size_t)w * h * 4 : 0;
    if (!need || (kind != 0 && !pals) || pix > g->n || g->n - pix < need) return -1;
    img->px = malloc((size_t)w * h * sizeof(Rgba));
    if (!img->px) return -1;
    img->w = w; img->h = h;
    *unit = rd16(g->d + at + 2) == 1 ? 2 : 1;
    const uint8_t *pal = g->d + at + TMX_HEADER, *p = g->d + pix;
    for (size_t i = 0; i < (size_t)w * h; ++i) {
        Rgba c;
        if (kind == 0) { c = (Rgba){p[4 * i], p[4 * i + 1], p[4 * i + 2], p[4 * i + 3]}; }
        else {
            unsigned idx = kind == 0x14 ? ((i & 1) ? p[i / 2] >> 4 : p[i / 2] & 15) : p[i];
            if (kind == 0x13) idx = (idx & 0x18) == 8 ? idx + 8 : (idx & 0x18) == 0x10 ? idx - 8 : idx;      /* CSM1: entries 8..15 and 16..23 of every 32 are swapped */
            c = (Rgba){pal[4 * idx], pal[4 * idx + 1], pal[4 * idx + 2], pal[4 * idx + 3]};
        }
        unsigned a = c.a * 2u;
        c.a = (uint8_t)(a > 255 ? 255 : a);
        img->px[i] = c;
    }
    return 0;
}
/* Doubling of texture `t` (the +2 halfword of its TMX0 header): 2 when the sprite rectangles are in half-resolution units. */
static unsigned gspr_unit(const GoldSpr *g, unsigned t)
{
    size_t at = rd32(g->d + SPR_HEADER + 8u * t + 4);
    return at < g->n && g->n - at >= 4 && rd16(g->d + at + 2) == 1 ? 2 : 1;
}
/* Rectangle (texture, left, top, right, bottom in texture pixels) of Golden sprite `i`. */
static int gspr_rect(const GoldSpr *g, unsigned i, unsigned *tex, int r[4])
{
    if (i >= g->sprites) return -1;
    size_t at = rd32(g->d + SPR_HEADER + 8u * ((size_t)g->textures + i) + 4);
    if (at > g->n || g->n - at < SPRITE_BYTES) return -1;
    int32_t t = (int32_t)rd32(g->d + at + 0x14);
    if (t < 0 || (unsigned)t >= g->textures) return -1;
    *tex = (unsigned)t;
    for (unsigned k = 0; k < 4; ++k) r[k] = (int)rd32(g->d + at + 0x54 + 4 * k) * (int)gspr_unit(g, (unsigned)t);
    return r[2] > r[0] && r[3] > r[1] ? 0 : -1;
}
/* Area resampling of the source rectangle into the destination rectangle (alpha-weighted colour). */
static void resample(const Img *src, const int s[4], Img *dst, const int d[4])
{
    int dw = d[2] - d[0], dh = d[3] - d[1], sw = s[2] - s[0], sh = s[3] - s[1];
    for (int y = 0; y < dh; ++y) {
        if (d[1] + y < 0 || (unsigned)(d[1] + y) >= dst->h) continue;
        float y0 = (float)s[1] + (float)y * (float)sh / (float)dh, y1 = (float)s[1] + (float)(y + 1) * (float)sh / (float)dh;
        for (int x = 0; x < dw; ++x) {
            if (d[0] + x < 0 || (unsigned)(d[0] + x) >= dst->w) continue;
            float x0 = (float)s[0] + (float)x * (float)sw / (float)dw, x1 = (float)s[0] + (float)(x + 1) * (float)sw / (float)dw;
            float sr = 0, sg = 0, sb = 0, sa = 0, wsum = 0;
            for (int sy = (int)y0; (float)sy < y1; ++sy) {
                if (sy < 0 || (unsigned)sy >= src->h) continue;
                float wy = (float)(sy + 1) < y1 ? (float)(sy + 1) : y1;
                wy -= (float)sy > y0 ? (float)sy : y0;
                for (int sx = (int)x0; (float)sx < x1; ++sx) {
                    if (sx < 0 || (unsigned)sx >= src->w) continue;
                    float wx = (float)(sx + 1) < x1 ? (float)(sx + 1) : x1;
                    wx -= (float)sx > x0 ? (float)sx : x0;
                    float wgt = wx * wy;
                    Rgba c = src->px[(size_t)sy * src->w + (size_t)sx];
                    sr += wgt * c.a * c.r; sg += wgt * c.a * c.g; sb += wgt * c.a * c.b; sa += wgt * c.a; wsum += wgt;
                }
            }
            Rgba out = {0, 0, 0, 0};
            if (wsum > 0 && sa > 0) out = (Rgba){(uint8_t)(sr / sa + 0.5f), (uint8_t)(sg / sa + 0.5f), (uint8_t)(sb / sa + 0.5f), (uint8_t)(sa / wsum + 0.5f)};
            dst->px[(size_t)(d[1] + y) * dst->w + (size_t)(d[0] + x)] = out;
        }
    }
}
/* A PS2 TMX0 (4-bit, 16 white entries with the PS2 alpha ramp 0..0x80) from the alpha of the canvas. */
static uint8_t *tmx4_alpha(const Img *c, size_t *size)
{
    size_t total = TMX_HEADER + 0x40 + (size_t)c->w * c->h / 2;
    uint8_t *p = calloc(1, total);
    if (!p) return NULL;
    wr16(p, 2); wr32(p + 4, (uint32_t)total); memcpy(p + 8, "TMX0", 4);
    wr16(p + 0x10, 1); wr16(p + 0x12, c->w); wr16(p + 0x14, c->h); wr16(p + 0x16, 0x14); p[0x1B] = 0xFF;
    for (unsigned i = 0; i < 16; ++i) { uint8_t *e = p + TMX_HEADER + 4 * i; e[0] = e[1] = e[2] = 0xFF; e[3] = (uint8_t)((i * 128u + 7) / 15); }
    for (size_t i = 0; i < (size_t)c->w * c->h; ++i) {
        unsigned v = (c->px[i].a * 15u + 127) / 255u;
        uint8_t *b = p + TMX_HEADER + 0x40 + i / 2;
        *b = (uint8_t)((i & 1) ? (*b & 0x0F) | (v << 4) : (*b & 0xF0) | v);
    }
    *size = total;
    return p;
}
/* Median-cut palette of at most n entries over the canvas (colour and alpha), n = 16 or 256. */
typedef struct Box { unsigned lo, hi; } Box;
static int cmp_axis;
static int cmp_rgba(const void *a, const void *b)
{
    const Rgba *x = a, *y = b;
    int u = cmp_axis == 0 ? x->r : cmp_axis == 1 ? x->g : cmp_axis == 2 ? x->b : x->a, v = cmp_axis == 0 ? y->r : cmp_axis == 1 ? y->g : cmp_axis == 2 ? y->b : y->a;
    return u - v;
}
static int quantize(const Img *c, unsigned n, Rgba *pal, uint8_t *index)
{
    size_t count = (size_t)c->w * c->h;
    Rgba *sorted = malloc(count * sizeof *sorted);
    Box boxes[256];
    unsigned nb = 1;
    if (!sorted) return -1;
    for (size_t i = 0; i < count; ++i) { sorted[i] = c->px[i]; if (!sorted[i].a) sorted[i] = (Rgba){0, 0, 0, 0}; }
    boxes[0] = (Box){0, (unsigned)count};
    while (nb < n) {
        unsigned best = nb, span_best = 0;
        int axis_best = 0;
        for (unsigned b = 0; b < nb; ++b) {
            if (boxes[b].hi - boxes[b].lo < 2) continue;
            unsigned lo[4] = {255, 255, 255, 255}, hi[4] = {0, 0, 0, 0};
            for (unsigned i = boxes[b].lo; i < boxes[b].hi; ++i) {
                unsigned v[4] = {sorted[i].r, sorted[i].g, sorted[i].b, sorted[i].a};
                for (int k = 0; k < 4; ++k) { if (v[k] < lo[k]) lo[k] = v[k]; if (v[k] > hi[k]) hi[k] = v[k]; }
            }
            for (int k = 0; k < 4; ++k)
                if (hi[k] - lo[k] > span_best) { span_best = hi[k] - lo[k]; best = b; axis_best = k; }
        }
        if (best == nb || !span_best) break;
        cmp_axis = axis_best;
        qsort(sorted + boxes[best].lo, boxes[best].hi - boxes[best].lo, sizeof *sorted, cmp_rgba);
        unsigned mid = boxes[best].lo + (boxes[best].hi - boxes[best].lo) / 2;
        boxes[nb] = (Box){mid, boxes[best].hi};
        boxes[best].hi = mid;
        ++nb;
    }
    memset(pal, 0, n * sizeof *pal);
    for (unsigned b = 0; b < nb; ++b) {
        unsigned long r = 0, g = 0, bl = 0, a = 0, w = 0;
        for (unsigned i = boxes[b].lo; i < boxes[b].hi; ++i) { r += sorted[i].r; g += sorted[i].g; bl += sorted[i].b; a += sorted[i].a; ++w; }
        if (w) pal[b] = (Rgba){(uint8_t)(r / w), (uint8_t)(g / w), (uint8_t)(bl / w), (uint8_t)(a / w)};
    }
    free(sorted);
    for (size_t i = 0; i < count; ++i) {
        unsigned best = 0;
        unsigned long best_d = (unsigned long)-1;
        for (unsigned b = 0; b < nb; ++b) {
            int dr = c->px[i].r - pal[b].r, dg = c->px[i].g - pal[b].g, db = c->px[i].b - pal[b].b, da = c->px[i].a - pal[b].a;
            if (!c->px[i].a) dr = dg = db = 0;
            unsigned long d = (unsigned long)(dr * dr + dg * dg + db * db + 2 * da * da);
            if (d < best_d) { best_d = d; best = b; }
        }
        index[i] = (uint8_t)best;
    }
    return 0;
}
/* A PS2 TMX0 of the canvas, 4-bit or 8-bit with its own palette (alpha 0..0x80; 8-bit palettes in CSM1 order). */
static uint8_t *tmx_quantized(const Img *c, unsigned bits, size_t *size)
{
    unsigned n = bits == 4 ? 16 : 256;
    size_t pixels = bits == 4 ? (size_t)c->w * c->h / 2 : (size_t)c->w * c->h, total = TMX_HEADER + 4 * (size_t)n + pixels;
    uint8_t *p = calloc(1, total), *index = malloc((size_t)c->w * c->h);
    Rgba pal[256];
    if (!p || !index || quantize(c, n, pal, index)) { free(p); free(index); return NULL; }
    wr16(p, 2); wr32(p + 4, (uint32_t)total); memcpy(p + 8, "TMX0", 4);
    wr16(p + 0x10, 1); wr16(p + 0x12, c->w); wr16(p + 0x14, c->h); wr16(p + 0x16, bits == 4 ? 0x14 : 0x13); p[0x1B] = 0xFF;
    for (unsigned i = 0; i < n; ++i) {
        unsigned slot = bits == 8 ? ((i & 0x18) == 8 ? i + 8 : (i & 0x18) == 0x10 ? i - 8 : i) : i;
        uint8_t *e = p + TMX_HEADER + 4 * (size_t)slot;
        e[0] = pal[i].r; e[1] = pal[i].g; e[2] = pal[i].b; e[3] = (uint8_t)((pal[i].a + 1) / 2);
    }
    for (size_t i = 0; i < (size_t)c->w * c->h; ++i) {
        uint8_t *b = p + TMX_HEADER + 4 * (size_t)n + (bits == 4 ? i / 2 : i);
        if (bits == 4) *b = (uint8_t)((i & 1) ? (*b & 0x0F) | (index[i] << 4) : (*b & 0xF0) | index[i]);
        else *b = index[i];
    }
    free(index);
    *size = total;
    return p;
}
typedef struct PsTex { uint16_t w, h; uint8_t bits, white; } PsTex;                      /* white: alpha-ramp art; otherwise quantised colour */
typedef struct PsSpr { int8_t tex; uint8_t mode; uint16_t x0, y0, x1, y1; } PsSpr;
typedef struct PsFill { uint16_t ps2; uint8_t file; uint16_t golden; int16_t src[4], dst[4]; uint16_t mode; uint8_t tint[3]; } PsFill;   /* PS2 sprite `ps2` <- sprite `golden` of the Golden sheet `file`; src / dst (when right > left) replace the Golden sprite's and the PS2 sprite's rectangles (texture pixels) ; mode = FILL_* flags, tint = the colour of FILL_TINT */
/* How a Golden sprite is placed into a PS2 rectangle: FILL_FIT = the ink (pixels with alpha above 24) of the Golden rectangle is scaled to fit the PS2 rectangle with its aspect kept and centred;
 * FILL_INK = the ink is stretched over the whole PS2 rectangle; FILL_FLIP = mirrored; FILL_TINT = the colour is replaced by `tint` (white art of Golden drawn in the colour the PS2 file's art has);
 * FILL_REL = `dst` is relative to the PS2 rectangle (several fills may share one PS2 sprite: icon and word). The result is composed over what the canvas holds. */
enum { FILL_FIT = 1, FILL_INK = 2, FILL_FLIP = 4, FILL_TINT = 8, FILL_REL = 16, FILL_BOARD = 32, FILL_DISC = 64, FILL_RECT = 128, FILL_RINGS = 256, FILL_CUT = 512, FILL_BOX = 1024, FILL_NATIVE = 2048 };
/* FILL_DISC / FILL_RECT / FILL_RINGS: no Golden art (the shop's plain discs, dark bars and rainbow quarter rings are drawn by its own geometry; measured on the PS2 file): an ellipse of colour `tint`
 * filling the PS2 rectangle, a rounded rectangle of colour `tint`, and the quarter rainbow of the item shop (centre at the rectangle's bottom right corner; the radial bands of the PS2 sprite: pale
 * yellow to 133, orange to 153, white to 165, lime to 169, pale yellow to 197, orange to 220, white to 227). Labelled deviation; every use is a row of the sprite tables below. */
static void draw_disc(Img *dst, const int d[4], const uint8_t c[3])
{
    float rx = (float)(d[2] - d[0]) / 2.0f, ry = (float)(d[3] - d[1]) / 2.0f, cx = (float)d[0] + rx, cy = (float)d[1] + ry;
    for (int y = d[1]; y < d[3]; ++y)
        for (int x = d[0]; x < d[2]; ++x) {
            if (x < 0 || y < 0 || (unsigned)x >= dst->w || (unsigned)y >= dst->h) continue;
            float dx = ((float)x + 0.5f - cx) / rx, dy = ((float)y + 0.5f - cy) / ry, r = sqrtf(dx * dx + dy * dy), cov = (1.0f - r) * (rx < ry ? rx : ry);
            if (cov <= 0.0f) continue;
            if (cov > 1.0f) cov = 1.0f;
            dst->px[(size_t)y * dst->w + (size_t)x] = (Rgba){c[0], c[1], c[2], (uint8_t)(cov * 255.0f + 0.5f)};
        }
}
/* FILL_BOX: a square-cornered solid rectangle (the frame bars of the item shop's description box). */
static void draw_box(Img *dst, const int d[4], const uint8_t c[3])
{
    for (int y = d[1]; y < d[3]; ++y)
        for (int x = d[0]; x < d[2]; ++x)
            if (x >= 0 && y >= 0 && (unsigned)x < dst->w && (unsigned)y < dst->h) dst->px[(size_t)y * dst->w + (size_t)x] = (Rgba){c[0], c[1], c[2], 255};
}
static void draw_rrect(Img *dst, const int d[4], const uint8_t c[3])
{
    int w = d[2] - d[0], h = d[3] - d[1];
    float rad = (float)(w < h ? w : h) / 3.0f;
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x) {
            float px = (float)x + 0.5f, py = (float)y + 0.5f, qx = px < rad ? rad - px : px > (float)w - rad ? px - ((float)w - rad) : 0.0f, qy = py < rad ? rad - py : py > (float)h - rad ? py - ((float)h - rad) : 0.0f;
            float cov = rad - sqrtf(qx * qx + qy * qy) + 0.5f;
            int X = d[0] + x, Y = d[1] + y;
            if (cov <= 0.0f || X < 0 || Y < 0 || (unsigned)X >= dst->w || (unsigned)Y >= dst->h) continue;
            if (cov > 1.0f) cov = 1.0f;
            dst->px[(size_t)Y * dst->w + (size_t)X] = (Rgba){c[0], c[1], c[2], (uint8_t)(cov * 255.0f + 0.5f)};
        }
}
/* FILL_CUT: the part of the PS2 rectangle outside a circle (src = centre x, centre y, radius, in pixels of the rectangle): the item shop's two large yellow arcs. */
static void draw_cut(Img *dst, const int d[4], const int16_t c[4], const uint8_t col[3])
{
    for (int y = d[1]; y < d[3]; ++y)
        for (int x = d[0]; x < d[2]; ++x) {
            if (x < 0 || y < 0 || (unsigned)x >= dst->w || (unsigned)y >= dst->h) continue;
            float dx = (float)(x - d[0]) + 0.5f - (float)c[0], dy = (float)(y - d[1]) + 0.5f - (float)c[1], cov = sqrtf(dx * dx + dy * dy) - (float)c[2] + 0.5f;
            if (cov <= 0.0f) continue;
            if (cov > 1.0f) cov = 1.0f;
            dst->px[(size_t)y * dst->w + (size_t)x] = (Rgba){col[0], col[1], col[2], (uint8_t)(cov * 255.0f + 0.5f)};
        }
}
static void draw_rings(Img *dst, const int d[4])
{
    static const struct { int upto; Rgba c; } band[] = {{133, {255, 254, 130, 255}}, {153, {255, 208, 39, 255}}, {165, {255, 255, 255, 255}}, {169, {156, 225, 11, 255}}, {197, {255, 254, 130, 255}},
                                                       {220, {255, 208, 39, 255}}, {227, {255, 255, 255, 255}}};
    float cx = (float)d[2], cy = (float)d[3];
    for (int y = d[1]; y < d[3]; ++y)
        for (int x = d[0]; x < d[2]; ++x) {
            if (x < 0 || y < 0 || (unsigned)x >= dst->w || (unsigned)y >= dst->h) continue;
            float dx = cx - ((float)x + 0.5f), dy = cy - ((float)y + 0.5f), r = sqrtf(dx * dx + dy * dy);
            for (unsigned b = 0; b < sizeof band / sizeof band[0]; ++b)
                if (r <= (float)band[b].upto + 0.5f) { dst->px[(size_t)y * dst->w + (size_t)x] = band[b].c; break; }
        }
}
/* FILL_BOARD: no Golden art (Golden's town map list has no slanted boards): the PS2 board shape is plain geometry, generated: a white parallelogram-like board whose left edge is vertical and whose right edge
 * runs linearly from the width src[0] / 10 pixels (first row, one pixel below the top of the PS2 rectangle) to src[1] / 10 (27th row), the edge pixel at fractional coverage. */
static void draw_board(Img *dst, const int d[4], int top10, int bottom10)
{
    for (int row = 1; row <= 27; ++row) {
        float w = ((float)top10 + (float)(bottom10 - top10) * (float)(row - 1) / 26.0f) / 10.0f;
        int y = d[1] + row;
        if (y < 0 || (unsigned)y >= dst->h) continue;
        for (int x = 0; (float)x < w + 0.999f; ++x) {
            float cov = w - (float)x;
            if (cov > 1.0f) cov = 1.0f;
            if (d[0] + x < 0 || (unsigned)(d[0] + x) >= dst->w || cov <= 0.0f) continue;
            dst->px[(size_t)y * dst->w + (size_t)(d[0] + x)] = (Rgba){255, 255, 255, (uint8_t)(cov * 255.0f + 0.5f)};
        }
    }
}
static int ink_box(const Img *src, const int s[4], int out[4])
{
    int x0 = s[2], y0 = s[3], x1 = s[0], y1 = s[1];
    for (int y = s[1]; y < s[3]; ++y) {
        if (y < 0 || (unsigned)y >= src->h) continue;
        for (int x = s[0]; x < s[2]; ++x) {
            if (x < 0 || (unsigned)x >= src->w) continue;
            if (src->px[(size_t)y * src->w + (size_t)x].a > 24) {
                if (x < x0) x0 = x;
                if (x + 1 > x1) x1 = x + 1;
                if (y < y0) y0 = y;
                if (y + 1 > y1) y1 = y + 1;
            }
        }
    }
    if (x1 <= x0 || y1 <= y0) return -1;
    out[0] = x0; out[1] = y0; out[2] = x1; out[3] = y1;
    return 0;
}
/* src over dst (straight alpha) for the pixels of `tmp` placed at (x0, y0) of `dst`. */
static void compose_over(const Img *tmp, Img *dst, int x0, int y0)
{
    for (unsigned y = 0; y < tmp->h; ++y) {
        if (y0 + (int)y < 0 || (unsigned)(y0 + (int)y) >= dst->h) continue;
        for (unsigned x = 0; x < tmp->w; ++x) {
            if (x0 + (int)x < 0 || (unsigned)(x0 + (int)x) >= dst->w) continue;
            Rgba s = tmp->px[(size_t)y * tmp->w + x], *d = &dst->px[(size_t)(y0 + (int)y) * dst->w + (size_t)(x0 + (int)x)];
            if (!s.a) continue;
            unsigned da = (unsigned)d->a * (255u - s.a) / 255u, oa = s.a + da;
            if (!oa) continue;
            d->r = (uint8_t)(((unsigned)s.r * s.a + (unsigned)d->r * da) / oa);
            d->g = (uint8_t)(((unsigned)s.g * s.a + (unsigned)d->g * da) / oa);
            d->b = (uint8_t)(((unsigned)s.b * s.a + (unsigned)d->b * da) / oa);
            d->a = (uint8_t)(oa > 255 ? 255 : oa);
        }
    }
}
static void place_sprite(const Img *src, const int s_in[4], Img *dst, const int d_in[4], unsigned mode, const uint8_t tint[3])
{
    int s[4] = {s_in[0], s_in[1], s_in[2], s_in[3]}, d[4] = {d_in[0], d_in[1], d_in[2], d_in[3]};
    if (mode & (FILL_FIT | FILL_INK)) {
        int box[4];
        if (ink_box(src, s, box)) return;
        memcpy(s, box, sizeof s);
    }
    if (mode & FILL_NATIVE) {
        /* FILL_NATIVE: the whole Golden rectangle (its own margins kept), at the scale of Golden's 960-wide screen space (the rectangle is in texels of its doubled texture: half a texel per unit) into the PS2 640-wide space (2/3, so a third of the texel size), centred in the PS2 rectangle: the
         * PS2 code draws a sprite at its rectangle's size, so art that fills the rectangle is the size the PS2 designed, art with Golden's margins is the size Golden designed. */
        int w = (s[2] - s[0] + 1) / 3, h = (s[3] - s[1] + 1) / 3, dw = d[2] - d[0], dh = d[3] - d[1];
        if (w < 1) w = 1;
        if (h < 1) h = 1;
        d[0] += (dw - w) / 2; d[1] += (dh - h) / 2; d[2] = d[0] + w; d[3] = d[1] + h;
    }
    if (mode & FILL_FIT) {
        int sw = s[2] - s[0], sh = s[3] - s[1], dw = d[2] - d[0], dh = d[3] - d[1];
        float k = (float)dw / (float)sw < (float)dh / (float)sh ? (float)dw / (float)sw : (float)dh / (float)sh;
        int w = (int)((float)sw * k + 0.5f), h = (int)((float)sh * k + 0.5f);
        if (w < 1) w = 1;
        if (h < 1) h = 1;
        d[0] += (dw - w) / 2; d[1] += (dh - h) / 2; d[2] = d[0] + w; d[3] = d[1] + h;
    }
    int dw = d[2] - d[0], dh = d[3] - d[1];
    if (dw < 1 || dh < 1) return;
    Img tmp = {(unsigned)dw, (unsigned)dh, calloc((size_t)dw * (size_t)dh, sizeof(Rgba))};
    if (!tmp.px) return;
    int full[4] = {0, 0, dw, dh};
    resample(src, s, &tmp, full);
    if (mode & FILL_FLIP)
        for (int y = 0; y < dh; ++y) for (int x = 0; x < dw / 2; ++x) { Rgba t = tmp.px[(size_t)y * dw + x]; tmp.px[(size_t)y * dw + x] = tmp.px[(size_t)y * dw + dw - 1 - x]; tmp.px[(size_t)y * dw + dw - 1 - x] = t; }
    if (mode & FILL_TINT)
        for (size_t i = 0; i < (size_t)dw * dh; ++i) { tmp.px[i].r = tint[0]; tmp.px[i].g = tint[1]; tmp.px[i].b = tint[2]; }
    compose_over(&tmp, dst, d[0], d[1]);
    free(tmp.px);
}
/* Captions Golden has no art for (the PS2 menu's own words): text drawn with Golden's own font (system/font/font0.fnt, 64 x 64 cells, ASCII at glyph = code - 0x20, advance = right - left + 1 from
 * its metrics), white on clear, scaled to the PS2 rectangle with its aspect kept; mode 1 = turned a quarter turn counter-clockwise, mode 2 clockwise (vertical captions). */
typedef struct PsText { uint16_t ps2; const char *text; uint8_t mode; int16_t rect[4]; uint8_t tint[3]; } PsText;   /* tint (when not all zero): the colour of the caption */   /* rect (when right > left) = the sub-rectangle of the PS2 sprite, relative to it */
static void render_caption(const Fnt *f, const char *text, Img *dst, const int d[4], unsigned mode, const uint8_t tint[3])
{
    unsigned total = 2;
    uint8_t packed[FNT_SRC_PACKED];
    for (const char *c = text; *c; ++c) {
        unsigned g = (unsigned char)*c - 0x20u;
        if (g >= FNT_GLYPHS) continue;
        int l = (int8_t)f->metrics[2 * g], r = (int8_t)f->metrics[2 * g + 1];
        total += *c == ' ' ? 18u : r ? (unsigned)(r - l + 1) : FNT_SRC_CELL;
    }
    Img line = {total, FNT_SRC_CELL, calloc((size_t)total * FNT_SRC_CELL, sizeof(Rgba))};
    if (!line.px) return;
    unsigned pen = 1;
    for (const char *c = text; *c; ++c) {
        unsigned g = (unsigned char)*c - 0x20u;
        if (g >= FNT_GLYPHS) continue;
        int l = (int8_t)f->metrics[2 * g], r = (int8_t)f->metrics[2 * g + 1];
        if (*c != ' ' && !decode_glyph(f, g, packed)) {
            for (int y = 0; y < FNT_SRC_CELL; ++y)
                for (int x = l; x < r && x < FNT_SRC_CELL; ++x) {
                    unsigned i = (unsigned)y * FNT_SRC_CELL + (unsigned)x, v = (i & 1) ? (unsigned)(packed[i / 2] >> 4) : (unsigned)(packed[i / 2] & 15);
                    unsigned a = v > 1 ? (v - 1) * 255u / 14u : 0;
                    if (pen + (unsigned)(x - l) < total) line.px[(size_t)y * total + pen + (unsigned)(x - l)] = (Rgba){255, 255, 255, (uint8_t)a};
                }
        }
        pen += *c == ' ' ? 18u : r ? (unsigned)(r - l + 1) : FNT_SRC_CELL;
    }
    Img src = line;
    if (mode & 3) {                                                  /* a quarter turn: counter-clockwise (mode 1: the text reads upwards) or clockwise (mode 2: it reads downwards) */
        src = (Img){FNT_SRC_CELL, total, calloc((size_t)total * FNT_SRC_CELL, sizeof(Rgba))};
        if (!src.px) { free(line.px); return; }
        for (unsigned y = 0; y < FNT_SRC_CELL; ++y) for (unsigned x = 0; x < total; ++x) {
            if (mode & 1) src.px[(size_t)(total - 1 - x) * FNT_SRC_CELL + y] = line.px[(size_t)y * total + x];
            else src.px[(size_t)x * FNT_SRC_CELL + (FNT_SRC_CELL - 1 - y)] = line.px[(size_t)y * total + x];
        }
    }
    int dw = d[2] - d[0], dh = d[3] - d[1];
    float kx = (float)dw / (float)src.w, ky = (float)dh / (float)src.h;
    /* the cell is about 1.35 times the height of the caption's letters */
    float k = (mode & 3) ? (kx * 1.3f < ky ? kx * 1.3f : ky) : (kx < ky * 1.3f ? kx : ky * 1.3f);
    int w = (int)((float)src.w * k + 0.5f), h = (int)((float)src.h * k + 0.5f);
    if (w >= 1 && h >= 1) {
        Img tmp = {(unsigned)w, (unsigned)h, calloc((size_t)w * (size_t)h, sizeof(Rgba))};
        if (tmp.px) {
            int full[4] = {0, 0, w, h}, box[4] = {0, 0, (int)src.w, (int)src.h};
            resample(&src, box, &tmp, full);
            if (tint[0] | tint[1] | tint[2]) for (size_t i = 0; i < (size_t)w * (size_t)h; ++i) { unsigned a2 = (unsigned)tmp.px[i].a * 3u / 2u; tmp.px[i].a = (uint8_t)(a2 > 255u ? 255u : a2); tmp.px[i].r = tint[0]; tmp.px[i].g = tint[1]; tmp.px[i].b = tint[2]; }
            compose_over(&tmp, dst, d[0] + (dw - w) / 2, d[1] + (dh - h) / 2);
            free(tmp.px);
        }
    }
    if (src.px != line.px) free(src.px);
    free(line.px);
}
typedef struct PsExtra { uint32_t color[4]; uint32_t word[6]; } PsExtra;                   /* the PS2 record's vertex colours (all zero = the default 0x80) and the table words at +0x2C, +0x38, +0x3C, +0x40, +0x44, +0x48 */
/* A PS2 sprite record with a border (+0x38 bottom, +0x3C left, +0x40 right) is drawn with that many pixels of the edge texel line of its rectangle smeared outward (sdkSpriteDraw): the plates, bars and
 * caps that stretch to a width or height. Golden's art is placed with a margin where the PS2 art is solid to the edge, so an edge line of the filled rectangle that is empty (while a border asks for it) is
 * replaced by the first inner line (within 12) that holds ink, the lines between included. */
static double line_cover(const Img *im, const int *r, unsigned side, int k)
{
    unsigned n = 0, total = 0;
    int a0 = side < 2 ? r[1] : r[0], a1 = side < 2 ? r[3] : r[2];
    for (int a = a0; a < a1; ++a, ++total) {
        int x = side == 0 ? r[0] + k : side == 1 ? r[2] - 1 - k : a, y = side == 2 ? r[1] + k : side == 3 ? r[3] - 1 - k : a;
        if (x >= 0 && y >= 0 && (unsigned)x < im->w && (unsigned)y < im->h && im->px[(size_t)y * im->w + x].a > 8) ++n;
    }
    return total ? (double)n / total : 0.0;
}
static void copy_line(Img *im, const int *r, unsigned side, int from, int to)
{
    int a0 = side < 2 ? r[1] : r[0], a1 = side < 2 ? r[3] : r[2];
    for (int a = a0; a < a1; ++a) {
        int fx = side == 0 ? r[0] + from : side == 1 ? r[2] - 1 - from : a, fy = side == 2 ? r[1] + from : side == 3 ? r[3] - 1 - from : a;
        int tx = side == 0 ? r[0] + to : side == 1 ? r[2] - 1 - to : a, ty = side == 2 ? r[1] + to : side == 3 ? r[3] - 1 - to : a;
        if (fx >= 0 && fy >= 0 && tx >= 0 && ty >= 0 && (unsigned)fx < im->w && (unsigned)tx < im->w && (unsigned)fy < im->h && (unsigned)ty < im->h)
            im->px[(size_t)ty * im->w + tx] = im->px[(size_t)fy * im->w + fx];
    }
}
static void extend_borders(Img *im, const PsSpr *sp, const PsExtra *ex)
{
    int r[4] = {sp->x0, sp->y0, sp->x1, sp->y1};
    /* side: 0 left (+0x3C = word 2), 1 right (+0x40 = word 3), 2 top (not in the tables), 3 bottom (+0x38 = word 1) */
    static const unsigned word_of_side[4] = {2, 3, 99, 1};
    for (unsigned side = 0; side < 4; ++side) {
        if (word_of_side[side] > 5 || !ex->word[word_of_side[side]]) continue;
        int span = side < 2 ? r[2] - r[0] : r[3] - r[1];
        if (span < 4) continue;
        if (line_cover(im, r, side, 0) >= 0.1) continue;
        int at = 0;
        for (int k = 1; k < 13 && k < span; ++k) if (line_cover(im, r, side, k) >= 0.5) { at = k; break; }
        for (int k = 0; k < at; ++k) copy_line(im, r, side, at, k);
    }
}
/* The PS2 SPR0 of the given texture/sprite tables with every PsFill resampled from the Golden sheets; `ok` (optional) = fills done. */
static int build_ps2_spr(const PsTex *tex, unsigned nt, const PsSpr *spr, const PsExtra *extra, unsigned ns, const PsFill *fill, unsigned nf, const GoldSpr *gold, unsigned ng,
                         const PsText *text, unsigned ntext, const Fnt *font, uint8_t **out, size_t *out_size, unsigned *done, char *reason, size_t capacity)
{
    Img canvas[32];
    Img src[8][32];
    unsigned unit[8][32], loaded[8][32] = {{0}};
    uint8_t *made[32] = {0};
    size_t sizes[32] = {0};
    int result = -1;
    unsigned filled = 0;
    memset(canvas, 0, sizeof canvas); memset(src, 0, sizeof src);
    if (nt > 32 || ng > 8) return refuse(reason, capacity, "sprite sheet: too many textures");
    for (unsigned t = 0; t < nt; ++t) {
        canvas[t].w = tex[t].w; canvas[t].h = tex[t].h;
        canvas[t].px = calloc((size_t)tex[t].w * tex[t].h, sizeof(Rgba));
        if (!canvas[t].px) { refuse(reason, capacity, "out of memory"); goto done; }
    }
    for (unsigned f = 0; f < nf; ++f) {
        const PsFill *fl = fill + f;
        unsigned gt = 0;
        int r[4];
        if (fl->ps2 >= ns || fl->file >= ng || spr[fl->ps2].tex < 0 || (unsigned)spr[fl->ps2].tex >= nt) { refuse(reason, capacity, "sprite sheet: fill outside the table"); goto done; }
        if (fl->mode & FILL_BOARD) {
            int bd[4] = {spr[fl->ps2].x0, spr[fl->ps2].y0, spr[fl->ps2].x1, spr[fl->ps2].y1};
            draw_board(&canvas[spr[fl->ps2].tex], bd, fl->src[0], fl->src[1]);
            ++filled;
            continue;
        }
        if (fl->mode & (FILL_DISC | FILL_RECT | FILL_RINGS | FILL_CUT | FILL_BOX)) {
            int gd[4] = {spr[fl->ps2].x0, spr[fl->ps2].y0, spr[fl->ps2].x1, spr[fl->ps2].y1};
            if (fl->dst[2] > fl->dst[0] && fl->dst[3] > fl->dst[1]) {
                int ox = (fl->mode & FILL_REL) ? spr[fl->ps2].x0 : 0, oy = (fl->mode & FILL_REL) ? spr[fl->ps2].y0 : 0;
                gd[0] = ox + fl->dst[0]; gd[1] = oy + fl->dst[1]; gd[2] = ox + fl->dst[2]; gd[3] = oy + fl->dst[3];
            }
            if (fl->mode & FILL_DISC) draw_disc(&canvas[spr[fl->ps2].tex], gd, fl->tint);
            else if (fl->mode & FILL_BOX) draw_box(&canvas[spr[fl->ps2].tex], gd, fl->tint);
            else if (fl->mode & FILL_RECT) draw_rrect(&canvas[spr[fl->ps2].tex], gd, fl->tint);
            else if (fl->mode & FILL_CUT) draw_cut(&canvas[spr[fl->ps2].tex], gd, fl->src, fl->tint);
            else draw_rings(&canvas[spr[fl->ps2].tex], gd);
            ++filled;
            continue;
        }
        const GoldSpr *g = gold + fl->file;
        if (fl->golden >= g->sprites) { refuse(reason, capacity, "sprite sheet: Golden sprite outside the sheet"); goto done; }
        if (gspr_rect(g, fl->golden, &gt, r) || gt >= 32) { refuse(reason, capacity, "sprite sheet: Golden sprite has no texture or rectangle"); goto done; }
        if (!loaded[fl->file][gt]) {
            if (gspr_texture(g, gt, &src[fl->file][gt], &unit[fl->file][gt])) { refuse(reason, capacity, "sprite sheet: a Golden texture is not decodable"); goto done; }
            loaded[fl->file][gt] = 1;
        }
        int d[4] = {spr[fl->ps2].x0, spr[fl->ps2].y0, spr[fl->ps2].x1, spr[fl->ps2].y1};
        if (fl->src[2] > fl->src[0] && fl->src[3] > fl->src[1]) for (unsigned k = 0; k < 4; ++k) r[k] = fl->src[k];
        if (fl->dst[2] > fl->dst[0] && fl->dst[3] > fl->dst[1]) for (unsigned k = 0; k < 4; ++k) d[k] = fl->dst[k];
        if (fl->mode & FILL_REL) { d[0] = spr[fl->ps2].x0 + fl->dst[0]; d[1] = spr[fl->ps2].y0 + fl->dst[1]; d[2] = spr[fl->ps2].x0 + fl->dst[2]; d[3] = spr[fl->ps2].y0 + fl->dst[3]; }
        place_sprite(&src[fl->file][gt], r, &canvas[spr[fl->ps2].tex], d, fl->mode, fl->tint);
        ++filled;
    }
    for (unsigned t_i = 0; t_i < ntext; ++t_i) {
        const PsText *tx = text + t_i;
        if (!font || tx->ps2 >= ns || spr[tx->ps2].tex < 0 || (unsigned)spr[tx->ps2].tex >= nt) { refuse(reason, capacity, "sprite sheet: caption outside the table or no font"); goto done; }
        int d[4] = {spr[tx->ps2].x0, spr[tx->ps2].y0, spr[tx->ps2].x1, spr[tx->ps2].y1};
        if (tx->rect[2] > tx->rect[0] && tx->rect[3] > tx->rect[1]) { d[2] = d[0] + tx->rect[2]; d[3] = d[1] + tx->rect[3]; d[0] += tx->rect[0]; d[1] += tx->rect[1]; }
        render_caption(font, tx->text, &canvas[spr[tx->ps2].tex], d, tx->mode, tx->tint);
        ++filled;
    }
    if (extra) for (unsigned i = 0; i < ns; ++i) if (spr[i].tex >= 0 && (unsigned)spr[i].tex < nt) extend_borders(&canvas[spr[i].tex], spr + i, extra + i);
    for (unsigned t = 0; t < nt; ++t) {
        if (tex[t].white || tex[t].bits == 4) made[t] = tex[t].white ? tmx4_alpha(canvas + t, sizes + t) : tmx_quantized(canvas + t, 4, sizes + t);
        else made[t] = tmx_quantized(canvas + t, 8, sizes + t);
        if (!made[t]) { refuse(reason, capacity, "out of memory"); goto done; }
    }
    {
        size_t sprites_at = SPR_HEADER + 8u * ((size_t)nt + ns), pos = (sprites_at + (size_t)SPRITE_BYTES * ns + 15) / 16 * 16, total = pos;
        for (unsigned t = 0; t < nt; ++t) total = (total + sizes[t] + 15) / 16 * 16;
        uint8_t *o = calloc(1, total);
        if (!o) { refuse(reason, capacity, "out of memory"); goto done; }
        memcpy(o + 8, "SPR0", 4);
        wr32(o, 1); wr32(o + 0x0C, SPR_HEADER); wr32(o + 0x10, (uint32_t)(total - 4));
        wr16(o + 0x14, nt); wr16(o + 0x16, ns);
        wr32(o + 0x18, SPR_HEADER); wr32(o + 0x1C, SPR_HEADER + 8u * nt);
        for (unsigned t = 0; t < nt; ++t) {
            wr32(o + SPR_HEADER + 8u * t + 4, (uint32_t)pos);
            memcpy(o + pos, made[t], sizes[t]);
            pos = (pos + sizes[t] + 15) / 16 * 16;
        }
        for (unsigned i = 0; i < ns; ++i) {
            size_t at = sprites_at + (size_t)SPRITE_BYTES * i;
            wr32(o + SPR_HEADER + 8u * ((size_t)nt + i) + 4, (uint32_t)at);
            wr32(o + at + 0x14, (uint32_t)(int32_t)spr[i].tex); wr32(o + at + 0x18, spr[i].mode);
            wr32(o + at + 0x54, spr[i].x0); wr32(o + at + 0x58, spr[i].y0); wr32(o + at + 0x5C, spr[i].x1); wr32(o + at + 0x60, spr[i].y1);
            if (extra && (extra[i].color[0] | extra[i].color[1] | extra[i].color[2] | extra[i].color[3])) for (unsigned k = 0; k < 4; ++k) wr32(o + at + 0x64 + 4 * k, extra[i].color[k]);
            else memset(o + at + 0x64, 0x80, 16);
            if (extra) {
                static const uint8_t words_at[6] = {0x2C, 0x38, 0x3C, 0x40, 0x44, 0x48};
                for (unsigned k = 0; k < 6; ++k) wr32(o + at + words_at[k], extra[i].word[k]);
            }
        }
        *out = o; *out_size = total;
        if (done) *done = filled;
        result = 0;
    }
done:
    for (unsigned t = 0; t < nt; ++t) { free(canvas[t].px); free(made[t]); }
    for (unsigned f = 0; f < 8; ++f) for (unsigned t = 0; t < 32; ++t) free(src[f][t].px);
    return result;
}

/* FIELD/FLD_LMAP.BIN (the town map screen's common art: l_map_color, l_map_font, l_map_itamask, l_map_mask, l_map_telop): Golden merged this art into the l_mapx2.spr of each area archive
 * (field/lmap_spr/l_map_NN.arc): the quarter-disc frame colour (sprites 0, 1) and mask (3, 4), the houndstooth (6), two bars (8, 9) and the ten place-name images (11..20, RGBA at twice the
 * size: Yasogami High School, Central Shopping District, Junes Department Store, Samegawa Flood Plain, Dojima Residence, School Road, Okina City, Mt. Yasogami, Mountain Cabin, Shichiri Beach).
 * The PS2 sprite tables (texture sizes, rectangles, mode words) are kept; the five PS2 areas' names fill l_map_font (the list) and l_map_telop (the big title), the disc art and bars their
 * PS2 rectangles. The five slanted board shapes of l_map_itamask (sprites 0..4) have no Golden sprite (Golden's list has another design, searched: no sheet of field/lmap_spr, init or camp has them): they are plain
 * geometry (a vertical left edge, a linear right edge), measured on the PS2 file's shapes and generated (FILL_BOARD; labelled deviation). */
static const PsTex lmap_color_tex[1] = {{256, 256, 4, 0}};
static const PsSpr lmap_color_spr[3] = {{0, 4, 1, 1, 231, 232}, {0, 6, 1, 1, 231, 232}, {0, 4, 0, 0, 0, 0}};
static const PsFill lmap_color_fill[2] = {{0, 0, 0, {0}, {0}}, {1, 0, 1, {0}, {0}}};
static const PsTex lmap_font_tex[1] = {{256, 128, 4, 1}};
static const PsSpr lmap_font_spr[13] = {{0, 4, 0, 0, 197, 23}, {0, 4, 0, 0, 254, 23}, {0, 4, 0, 0, 197, 23}, {0, 4, 0, 0, 197, 23}, {0, 4, 0, 0, 197, 23}, {0, 4, 0, 0, 0, 0},
                                        {0, 4, 0, 0, 0, 0}, {0, 4, 1, 1, 207, 24}, {0, 4, 1, 25, 230, 48}, {0, 4, 1, 49, 225, 72}, {0, 4, 1, 74, 212, 97}, {0, 4, 1, 97, 174, 120}, {0, 4, 0, 0, 0, 0}};
static const PsFill lmap_font_fill[5] = {{7, 0, 11, {0}, {0}}, {8, 0, 12, {0}, {0}}, {9, 0, 13, {0}, {0}}, {10, 0, 14, {0}, {0}}, {11, 0, 15, {0}, {0}}};
static const PsTex lmap_itamask_tex[1] = {{128, 128, 4, 1}};
static const PsSpr lmap_itamask_spr[9] = {{0, 4, 2, 1, 39, 31}, {0, 4, 2, 31, 39, 61}, {0, 4, 58, 91, 111, 120}, {0, 4, 2, 61, 49, 90}, {0, 4, 2, 91, 55, 120}, {0, 4, 0, 0, 0, 0},
                                          {0, 4, 42, 1, 53, 38}, {0, 4, 55, 1, 65, 26}, {0, 4, 0, 0, 0, 0}};
static const PsFill lmap_itamask_fill[7] = {{6, 0, 8, {0}, {0}, 0, {0}}, {7, 0, 9, {0}, {0}, 0, {0}},
                                             {0, 0, 0, {288, 216, 0, 0}, {0}, FILL_BOARD, {0}}, {1, 0, 0, {346, 240, 0, 0}, {0}, FILL_BOARD, {0}}, {2, 0, 0, {437, 292, 0, 0}, {0}, FILL_BOARD, {0}},
                                             {3, 0, 0, {403, 212, 0, 0}, {0}, FILL_BOARD, {0}}, {4, 0, 0, {377, 122, 0, 0}, {0}, FILL_BOARD, {0}}};
static const PsTex lmap_mask_tex[2] = {{128, 128, 4, 1}, {256, 256, 4, 1}};
static const PsSpr lmap_mask_spr[5] = {{1, 4, 1, 1, 231, 232}, {1, 6, 1, 1, 231, 232}, {0, 4, 0, 0, 0, 0}, {0, 4, 1, 1, 100, 109}, {0, 4, 0, 0, 0, 0}};
static const PsFill lmap_mask_fill[3] = {{0, 0, 3, {0}, {0}}, {1, 0, 4, {0}, {0}}, {3, 0, 6, {0}, {0}}};
static const PsTex lmap_telop_tex[1] = {{512, 256, 4, 1}};
static const PsSpr lmap_telop_spr[9] = {{0, 4, 1, 1, 363, 39}, {0, 4, 1, 40, 406, 78}, {0, 4, 1, 79, 395, 117}, {0, 4, 1, 118, 296, 156}, {0, 4, 1, 157, 368, 195}, {0, 4, 0, 0, 0, 0},
                                        {0, 12, 0, 0, 0, 0}, {0, 12, 0, 0, 177, 448}, {0, 4, 0, 0, 0, 0}};
static const PsFill lmap_telop_fill[5] = {{0, 0, 11, {0}, {0}}, {1, 0, 12, {0}, {0}}, {2, 0, 13, {0}, {0}}, {3, 0, 15, {0}, {0}}, {4, 0, 14, {0}, {0}}};
int p4_golden_lmap_common_to_ps2(const uint8_t *lmap_spr, size_t size, uint8_t **out, size_t *out_size, unsigned *filled, char *reason, size_t capacity)
{
    static const struct { const char *name; const PsTex *tex; unsigned nt; const PsSpr *spr; unsigned ns; const PsFill *fill; unsigned nf; } files[5] = {
        {"l_map_color.spr", lmap_color_tex, 1, lmap_color_spr, 3, lmap_color_fill, 2}, {"l_map_font.spr", lmap_font_tex, 1, lmap_font_spr, 13, lmap_font_fill, 5},
        {"l_map_itamask.spr", lmap_itamask_tex, 1, lmap_itamask_spr, 9, lmap_itamask_fill, 7}, {"l_map_mask.spr", lmap_mask_tex, 2, lmap_mask_spr, 5, lmap_mask_fill, 3},
        {"l_map_telop.spr", lmap_telop_tex, 1, lmap_telop_spr, 9, lmap_telop_fill, 5}};
    GoldSpr gold;
    Piece pieces[5];
    uint8_t *made[5] = {0};
    size_t sizes[5] = {0};
    unsigned total = 0;
    int result = -1;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (filled) *filled = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    if (gspr_open(lmap_spr, size, &gold) || gold.textures != 3 || gold.sprites != 21) return refuse(reason, capacity, "area map sheet: not the 3-texture / 21-sprite l_mapx2.spr");
    for (unsigned i = 0; i < 5; ++i) {
        unsigned done = 0;
        if (build_ps2_spr(files[i].tex, files[i].nt, files[i].spr, NULL, files[i].ns, files[i].fill, files[i].nf, &gold, 1, NULL, 0, NULL, &made[i], &sizes[i], &done, reason, capacity)) goto cleanup;
        total += done;
        pieces[i] = (Piece){files[i].name, made[i], sizes[i]};
    }
    result = write_archive(pieces, 5, out, out_size, reason, capacity);
    if (!result && filled) *filled = total;
cleanup:
    for (unsigned i = 0; i < 5; ++i) free(made[i]);
    return result;
}

/* ---- Velvet Room sprite files ------------------------------------------------------------------------------------------------------------------
 * FACILITY/GATTAI_BU01.SPR is Margaret's portrait (one 256 x 512 8-bit texture, 2 sprites): Golden's chara_magax2.spr holds the same picture (1024 x 1024 RGBA); the portrait's bounding box
 * (216,32)-(876,1022) of Golden's sheet fills the PS2 portrait's bounding box (5,4)-(255,434), which is how the PS2 picture frames her.
 * FACILITY/VELVET01.SPR (26 textures, 489 sprites): the PS2 tables (texture sizes, rectangles, mode words, vertex colours and table words, structure facts of the file) with every rectangle that holds art
 * on the PS2 (379) filled but five ornaments: from the Golden sprite of the same words or shape (velvet_01x2, velvet_arrowx2 and the camp sheet c_main01x2), composed prompts, or text of Golden's font
 * (docs/golden_mode/specs/re/velvet-room-golden-vs-ps2.md section 3; the five absent ornaments are a labelled stage-A deviation). */
static const PsTex velvet_tex[26] = {
    {128, 64, 4, 1}, {64, 64, 4, 1}, {64, 64, 4, 1}, {64, 64, 4, 1}, {64, 64, 4, 1}, {256, 512, 4, 1}, {256, 256, 4, 1}, {256, 256, 8, 0}, {512, 256, 4, 1}, {32, 64, 8, 0}, {64, 64, 8, 0}, {256, 256, 4, 1}, {256, 256, 4, 1},
    {128, 128, 8, 0}, {256, 256, 8, 0}, {128, 128, 4, 0}, {128, 64, 4, 0}, {128, 64, 4, 0}, {64, 64, 4, 0}, {32, 32, 4, 0}, {256, 128, 4, 0}, {256, 128, 4, 1}, {256, 128, 4, 1}, {256, 512, 4, 1}, {256, 256, 4, 1}, {128, 128, 8, 0}
};
/* tex, mode, left, top, right, bottom of the 489 sprites of the PS2 file; velvet_extra: vertex colours and the six table words at +0x2C, +0x38, +0x3C, +0x40, +0x44, +0x48 */
static const PsSpr velvet_spr[489] = {
    {0, 4, 46, 31, 91, 46}, {0, 4, 1, 1, 46, 16}, {0, 4, 1, 16, 46, 31}, {0, 4, 1, 31, 46, 46}, {0, 4, 1, 46, 46, 61}, {0, 4, 46, 1, 91, 16},
    {0, 4, 46, 16, 91, 31}, {0, 4, 91, 1, 104, 15}, {0, 5, 91, 1, 104, 15}, {0, 4, 110, 1, 125, 16}, {0, 4, 91, 16, 106, 31}, {0, 4, 110, 16, 125, 31},
    {0, 4, 91, 31, 106, 46}, {0, 4, 110, 31, 125, 46}, {0, 4, 46, 46, 61, 61}, {0, 4, 61, 46, 76, 61}, {0, 4, 76, 46, 91, 61}, {0, 4, 91, 46, 106, 61},
    {0, 4, 110, 46, 125, 61}, {1, 4, 1, 1, 42, 43}, {2, 4, 1, 1, 42, 43}, {3, 4, 1, 1, 42, 43}, {4, 4, 1, 1, 42, 43}, {24, 4, 206, 13, 254, 59},
    {24, 4, 211, 61, 249, 96}, {1, 4, 43, 1, 53, 15}, {0, 4, 0, 0, 0, 0}, {6, 4, 0, 0, 0, 0}, {6, 4, 2, 4, 40, 26}, {6, 4, 4, 27, 68, 49},
    {6, 4, 3, 51, 66, 73}, {6, 4, 5, 76, 67, 98}, {6, 4, 3, 100, 64, 122}, {6, 4, 1, 124, 51, 146}, {6, 4, 3, 148, 55, 170}, {6, 4, 2, 172, 61, 194},
    {6, 4, 3, 195, 58, 217}, {6, 4, 5, 220, 59, 242}, {6, 4, 48, 4, 103, 26}, {6, 4, 83, 27, 142, 49}, {6, 4, 92, 52, 153, 74}, {6, 4, 88, 76, 138, 98},
    {6, 4, 172, 53, 234, 75}, {6, 4, 63, 124, 109, 146}, {6, 4, 69, 147, 120, 169}, {6, 4, 72, 172, 115, 194}, {6, 4, 71, 196, 121, 218}, {6, 4, 70, 219, 112, 241},
    {6, 4, 130, 4, 182, 26}, {6, 4, 85, 100, 129, 122}, {6, 4, 154, 27, 216, 49}, {6, 4, 153, 75, 204, 97}, {6, 4, 0, 0, 0, 0}, {6, 4, 0, 0, 0, 0},
    {0, 4, 0, 0, 0, 0}, {6, 4, 249, 219, 255, 233}, {0, 4, 0, 0, 0, 0}, {6, 4, 134, 101, 155, 120}, {6, 4, 155, 101, 176, 120}, {6, 4, 176, 101, 197, 120},
    {6, 4, 197, 101, 218, 120}, {6, 4, 134, 120, 155, 139}, {6, 4, 155, 120, 176, 139}, {6, 4, 176, 120, 197, 139}, {6, 4, 197, 120, 218, 139}, {6, 4, 134, 140, 155, 159},
    {6, 4, 155, 140, 176, 159}, {6, 4, 176, 140, 197, 159}, {6, 4, 197, 140, 218, 159}, {0, 4, 0, 0, 0, 0}, {6, 4, 134, 216, 156, 233}, {6, 4, 157, 216, 179, 233},
    {6, 4, 180, 216, 202, 233}, {6, 4, 203, 216, 225, 233}, {6, 4, 226, 216, 248, 233}, {6, 4, 134, 234, 156, 251}, {6, 4, 157, 234, 179, 251}, {6, 4, 180, 234, 202, 251},
    {6, 4, 203, 234, 225, 251}, {6, 4, 226, 234, 248, 251}, {0, 4, 0, 0, 0, 0}, {6, 4, 134, 160, 205, 178}, {6, 4, 134, 179, 202, 196}, {6, 4, 134, 197, 159, 214},
    {6, 4, 160, 197, 185, 214}, {0, 4, 0, 0, 0, 0}, {8, 4, 1, 1, 37, 57}, {8, 4, 1, 1, 37, 57}, {8, 4, 1, 1, 37, 57}, {8, 4, 1, 1, 37, 57},
    {8, 4, 1, 1, 37, 57}, {8, 4, 1, 1, 37, 57}, {8, 4, 1, 1, 37, 57}, {8, 5, 1, 1, 37, 57}, {8, 5, 1, 1, 37, 57}, {8, 5, 1, 1, 37, 57},
    {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {8, 4, 40, 1, 91, 47}, {8, 4, 40, 1, 91, 47}, {8, 4, 40, 1, 91, 47}, {8, 4, 40, 1, 91, 47},
    {8, 4, 40, 1, 91, 47}, {8, 4, 40, 1, 91, 47}, {8, 4, 40, 1, 91, 47}, {8, 5, 40, 1, 91, 47}, {8, 5, 40, 1, 91, 47}, {8, 5, 40, 1, 91, 47},
    {8, 5, 40, 1, 91, 47}, {8, 5, 40, 1, 91, 47}, {8, 5, 40, 1, 91, 47}, {0, 4, 0, 0, 0, 0}, {8, 4, 104, 1, 230, 19}, {8, 4, 104, 20, 211, 38},
    {8, 4, 104, 39, 202, 57}, {8, 4, 232, 60, 273, 70}, {8, 4, 287, 31, 306, 57}, {8, 4, 1, 58, 19, 67}, {0, 4, 0, 0, 0, 0}, {8, 4, 254, 31, 283, 58},
    {8, 4, 254, 31, 283, 58}, {8, 4, 254, 31, 283, 58}, {8, 4, 254, 31, 283, 58}, {0, 4, 0, 0, 0, 0}, {18, 4, 1, 1, 40, 28}, {18, 4, 1, 29, 41, 57},
    {14, 4, 44, 19, 216, 237}, {0, 4, 0, 0, 0, 0}, {8, 4, 329, 1, 511, 182}, {8, 4, 3, 192, 440, 252}, {8, 4, 3, 192, 440, 252}, {0, 4, 0, 0, 0, 0},
    {14, 12, 1, 1, 641, 103}, {14, 12, 1, 1, 641, 103}, {14, 12, 1, 1, 46, 118}, {14, 12, 1, 1, 46, 105}, {14, 12, 1, 1, 46, 118}, {14, 12, 1, 1, 46, 105},
    {16, 4, 1, 0, 89, 24}, {16, 4, 1, 40, 55, 64}, {16, 4, 54, 23, 127, 47}, {17, 4, 1, 1, 106, 29}, {17, 4, 1, 30, 116, 58}, {0, 4, 0, 0, 0, 0},
    {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {23, 4, 70, 77, 228, 101}, {22, 4, 2, 1, 196, 25}, {22, 4, 2, 25, 196, 49}, {22, 4, 2, 50, 196, 74},
    {22, 4, 7, 75, 161, 99}, {22, 4, 2, 100, 170, 124}, {8, 4, 71, 58, 212, 81}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0},
    {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {8, 4, 3, 166, 307, 189}, {8, 4, 3, 166, 307, 189}, {8, 6, 3, 166, 307, 189}, {8, 6, 3, 166, 307, 189},
    {8, 6, 3, 166, 307, 189}, {0, 4, 0, 0, 0, 0}, {8, 4, 20, 58, 40, 72}, {8, 5, 20, 58, 40, 72}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0},
    {0, 4, 0, 0, 0, 0}, {8, 4, 92, 1, 103, 10}, {8, 4, 92, 1, 103, 10}, {8, 4, 92, 1, 103, 10}, {8, 4, 92, 1, 103, 10}, {8, 6, 92, 1, 103, 10},
    {8, 6, 92, 1, 103, 10}, {8, 6, 92, 1, 103, 10}, {8, 6, 92, 1, 103, 10}, {8, 4, 92, 1, 103, 10}, {8, 4, 92, 1, 103, 10}, {8, 4, 92, 1, 103, 10},
    {8, 4, 92, 1, 103, 10}, {8, 6, 92, 1, 103, 10}, {8, 6, 92, 1, 103, 10}, {8, 6, 92, 1, 103, 10}, {8, 6, 92, 1, 103, 10}, {0, 4, 0, 0, 0, 0},
    {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {8, 4, 1, 68, 19, 94}, {8, 5, 1, 68, 19, 94}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0},
    {0, 4, 0, 0, 0, 0}, {15, 4, 2, 1, 121, 42}, {15, 4, 2, 43, 112, 84}, {12, 4, 184, 75, 230, 93}, {12, 4, 184, 97, 240, 115}, {0, 4, 0, 0, 0, 0},
    {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {7, 4, 1, 4, 255, 242}, {7, 5, 1, 4, 255, 242}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0},
    {0, 4, 0, 0, 0, 0}, {5, 4, 1, 1, 160, 310}, {0, 4, 0, 0, 0, 0}, {9, 4, 1, 5, 29, 55}, {9, 4, 1, 5, 29, 55}, {9, 4, 1, 5, 29, 55},
    {9, 5, 1, 5, 29, 55}, {9, 5, 1, 5, 29, 55}, {9, 5, 1, 5, 29, 55}, {9, 5, 1, 5, 29, 55}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0},
    {0, 4, 0, 0, 0, 0}, {11, 4, 3, 3, 176, 93}, {11, 4, 4, 3, 98, 121}, {0, 4, 0, 0, 0, 0}, {13, 4, 1, 1, 83, 106}, {12, 4, 109, 135, 187, 237},
    {0, 4, 0, 0, 0, 0}, {11, 4, 8, 5, 80, 82}, {11, 4, 8, 5, 80, 82}, {11, 4, 8, 83, 80, 160}, {11, 4, 8, 83, 80, 160}, {11, 4, 8, 161, 80, 238},
    {11, 4, 8, 161, 80, 238}, {11, 4, 81, 5, 153, 82}, {11, 4, 81, 5, 153, 82}, {11, 4, 81, 83, 153, 160}, {11, 4, 81, 83, 153, 160}, {11, 4, 81, 161, 153, 238},
    {11, 4, 81, 161, 153, 238}, {11, 4, 154, 5, 226, 82}, {11, 4, 154, 5, 226, 82}, {11, 4, 154, 83, 226, 160}, {11, 4, 154, 83, 226, 160}, {11, 4, 154, 161, 226, 238},
    {11, 4, 154, 161, 226, 238}, {0, 4, 0, 0, 0, 0}, {12, 4, 110, 1, 177, 19}, {12, 4, 103, 20, 174, 38}, {12, 4, 112, 38, 166, 56}, {12, 4, 104, 58, 176, 76},
    {12, 4, 106, 77, 176, 95}, {12, 4, 105, 97, 177, 115}, {12, 4, 109, 116, 179, 134}, {12, 4, 191, 1, 229, 19}, {12, 4, 190, 19, 238, 37}, {0, 4, 0, 0, 0, 0},
    {12, 4, 3, 1, 99, 23}, {12, 4, 3, 25, 100, 48}, {12, 4, 3, 50, 97, 74}, {12, 4, 3, 76, 91, 99}, {12, 4, 3, 101, 92, 125}, {12, 4, 4, 127, 94, 151},
    {5, 4, 1, 392, 111, 416}, {12, 4, 3, 171, 102, 202}, {12, 4, 3, 202, 75, 226}, {12, 4, 3, 227, 83, 251}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0},
    {0, 4, 0, 0, 0, 0}, {19, 4, 2, 2, 31, 30}, {23, 4, 91, 51, 186, 75}, {0, 4, 0, 0, 0, 0}, {20, 4, 1, 1, 38, 42}, {20, 4, 39, 1, 76, 42},
    {20, 4, 77, 1, 114, 42}, {20, 4, 115, 1, 152, 42}, {20, 4, 153, 1, 190, 42}, {20, 4, 1, 43, 38, 84}, {20, 4, 39, 43, 76, 84}, {20, 4, 77, 43, 114, 84},
    {20, 4, 115, 43, 152, 84}, {20, 4, 153, 43, 190, 84}, {0, 4, 0, 0, 0, 0}, {23, 4, 1, 328, 191, 351}, {23, 4, 67, 376, 236, 399}, {23, 4, 1, 351, 166, 374},
    {23, 4, 167, 350, 191, 373}, {23, 4, 4, 374, 68, 397}, {23, 4, 155, 416, 179, 445}, {23, 4, 180, 426, 199, 445}, {23, 4, 1, 398, 109, 421}, {23, 4, 1, 422, 143, 445},
    {23, 4, 200, 423, 216, 445}, {23, 5, 200, 423, 216, 445}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {8, 4, 21, 83, 206, 106},
    {8, 4, 1, 130, 163, 155}, {8, 4, 5, 107, 98, 130}, {8, 4, 281, 118, 329, 143}, {0, 4, 0, 0, 0, 0}, {21, 4, 201, 34, 249, 110}, {21, 4, 201, 34, 249, 110},
    {21, 5, 201, 34, 249, 110}, {21, 5, 201, 34, 249, 110}, {21, 4, 151, 67, 170, 115}, {21, 5, 151, 67, 170, 115}, {0, 4, 0, 0, 0, 0}, {21, 4, 93, 67, 150, 124},
    {21, 4, 93, 67, 150, 124}, {21, 4, 93, 67, 150, 124}, {21, 4, 93, 67, 150, 124}, {21, 4, 93, 67, 150, 124}, {21, 4, 93, 67, 150, 124}, {21, 4, 93, 67, 150, 124},
    {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {21, 4, 18, 67, 52, 90}, {21, 4, 53, 67, 92, 90}, {21, 4, 1, 67, 17, 90}, {21, 5, 1, 67, 17, 90},
    {0, 4, 0, 0, 0, 0}, {21, 4, 1, 1, 39, 33}, {21, 4, 40, 1, 83, 33}, {21, 4, 84, 1, 127, 33}, {21, 4, 128, 1, 155, 33}, {21, 4, 156, 1, 183, 33},
    {21, 4, 184, 1, 209, 33}, {21, 4, 1, 34, 27, 66}, {21, 4, 28, 34, 55, 66}, {21, 4, 56, 34, 82, 66}, {21, 4, 83, 34, 123, 66}, {21, 4, 124, 34, 158, 66},
    {21, 4, 159, 34, 198, 66}, {21, 4, 210, 1, 230, 18}, {21, 4, 12, 92, 74, 118}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {0, 12, 0, 0, 2, 45},
    {0, 12, 0, 0, 212, 42}, {0, 12, 0, 0, 142, 42}, {0, 12, 0, 0, 108, 42}, {0, 12, 0, 0, 86, 42}, {0, 12, 0, 0, 72, 42}, {0, 12, 0, 0, 61, 42},
    {0, 12, 0, 0, 61, 42}, {0, 4, 0, 0, 0, 0}, {12, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0},
    {0, 4, 0, 0, 0, 0}, {23, 4, 29, 101, 154, 125}, {23, 4, 21, 126, 196, 150}, {23, 4, 89, 151, 144, 175}, {23, 4, 115, 138, 217, 162}, {8, 4, 0, 0, 0, 0},
    {8, 4, 251, 71, 328, 98}, {8, 4, 279, 99, 328, 117}, {12, 4, 179, 40, 214, 76}, {12, 4, 215, 40, 242, 68}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0},
    {5, 4, 18, 311, 190, 335}, {23, 4, 33, 446, 195, 470}, {23, 4, 44, 471, 188, 495}, {23, 4, 3, 1, 193, 25}, {23, 4, 18, 26, 161, 50}, {23, 4, 27, 52, 69, 76},
    {23, 4, 14, 76, 65, 100}, {5, 4, 57, 364, 234, 388}, {5, 4, 3, 465, 195, 489}, {23, 4, 14, 202, 191, 226}, {23, 4, 1, 226, 151, 250}, {23, 4, 3, 251, 179, 275},
    {23, 4, 5, 280, 103, 302}, {23, 4, 6, 302, 120, 326}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {23, 4, 0, 0, 0, 0}, {24, 4, 5, 2, 132, 24},
    {24, 4, 4, 28, 199, 50}, {24, 4, 1, 53, 135, 78}, {24, 4, 6, 78, 153, 101}, {24, 4, 5, 104, 153, 126}, {24, 4, 5, 130, 160, 152}, {24, 4, 7, 156, 163, 178},
    {24, 4, 3, 183, 145, 205}, {24, 4, 4, 208, 119, 233}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0},
    {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {8, 4, 232, 2, 262, 29}, {8, 4, 232, 2, 262, 29}, {8, 4, 232, 2, 262, 29}, {8, 4, 232, 2, 262, 29},
    {8, 4, 267, 2, 306, 29}, {8, 4, 267, 2, 306, 29}, {8, 4, 267, 2, 306, 29}, {8, 4, 267, 2, 306, 29}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0},
    {0, 4, 0, 0, 0, 0}, {8, 4, 232, 31, 249, 58}, {8, 4, 232, 31, 249, 58}, {8, 4, 232, 31, 249, 58}, {8, 4, 232, 31, 249, 58}, {0, 4, 0, 0, 0, 0},
    {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {8, 5, 232, 31, 249, 58}, {8, 5, 232, 31, 249, 58}, {8, 5, 232, 31, 249, 58}, {8, 5, 232, 31, 249, 58},
    {8, 5, 232, 31, 249, 58}, {8, 5, 232, 31, 249, 58}, {8, 5, 232, 31, 249, 58}, {8, 5, 232, 31, 249, 58}, {8, 5, 232, 31, 249, 58}, {8, 5, 232, 31, 249, 58},
    {8, 5, 232, 31, 249, 58}, {8, 5, 232, 31, 249, 58}, {8, 5, 232, 31, 249, 58}, {8, 5, 232, 31, 249, 58}, {8, 5, 232, 31, 249, 58}, {0, 4, 0, 0, 0, 0},
    {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {8, 4, 41, 48, 59, 82}, {8, 4, 41, 48, 59, 82}, {8, 5, 41, 48, 59, 82}, {8, 5, 41, 48, 59, 82},
    {8, 5, 41, 48, 59, 82}, {8, 5, 41, 48, 59, 82}, {8, 5, 41, 48, 59, 82}, {8, 5, 41, 48, 59, 82}, {8, 5, 41, 48, 59, 82}, {8, 5, 41, 48, 59, 82},
    {0, 4, 0, 0, 0, 0}, {8, 5, 41, 48, 59, 82}, {0, 4, 0, 0, 0, 0}, {8, 4, 41, 48, 59, 82}, {8, 4, 41, 48, 59, 82}, {8, 5, 41, 48, 59, 82},
    {8, 5, 41, 48, 59, 82}, {8, 5, 41, 48, 59, 82}, {8, 5, 41, 48, 59, 82}, {8, 5, 41, 48, 59, 82}, {8, 5, 41, 48, 59, 82}, {8, 5, 41, 48, 59, 82},
    {8, 5, 41, 48, 59, 82}, {0, 4, 0, 0, 0, 0}, {8, 4, 307, 2, 326, 29}, {0, 4, 0, 0, 0, 0}, {0, 12, 0, 0, 640, 448}, {10, 4, 1, 1, 63, 24},
    {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {23, 4, 223, 270, 235, 373}, {23, 5, 223, 270, 235, 373}, {23, 4, 238, 280, 250, 373}, {23, 5, 238, 280, 250, 373},
    {23, 4, 193, 245, 205, 373}, {23, 5, 193, 245, 205, 373}, {23, 4, 208, 255, 220, 373}, {23, 5, 208, 255, 220, 373}, {23, 4, 238, 264, 252, 278}, {0, 4, 0, 0, 0, 0},
    {24, 4, 138, 0, 201, 24}, {24, 4, 153, 104, 250, 129}, {24, 4, 175, 161, 198, 252}, {24, 4, 214, 175, 237, 237}, {0, 4, 0, 0, 0, 0}, {5, 4, 1, 336, 150, 363},
    {5, 4, 1, 364, 54, 391}, {0, 4, 0, 0, 0, 0}, {25, 4, 1, 1, 83, 106}, {0, 4, 0, 0, 0, 0}, {0, 4, 0, 0, 0, 0}, {23, 4, 223, 270, 235, 373},
    {23, 5, 223, 270, 235, 373}, {23, 4, 193, 245, 205, 373}, {23, 5, 193, 245, 205, 373}, {0, 4, 0, 0, 0, 0}, {25, 4, 90, 1, 118, 124}, {0, 4, 0, 0, 0, 0},
    {5, 4, 1, 417, 225, 463}, {5, 4, 112, 392, 244, 415}, {0, 12, 640, 448, 1280, 896},
};
static const PsExtra velvet_extra[489] = {
    {{0,0,0,0},{0,0,0,0,3,0}}, {{0,0,0,0},{0,0,0,0,3,0}}, {{0,0,0,0},{0,0,0,0,3,0}}, {{0,0,0,0},{0,0,0,0,3,0}},
    {{0,0,0,0},{0,0,0,0,3,0}}, {{0,0,0,0},{0,0,0,0,3,0}}, {{0,0,0,0},{0,0,0,0,3,0}}, {{0,0,0,0},{0,0,0,131,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,7,0}}, {{0,0,0,0},{0,0,0,0,4294967293,0}}, {{0,0,0,0},{0,0,0,0,4294967294,0}}, {{0,0,0,0},{0,0,0,0,4294967295,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,3,0}}, {{0,0,0,0},{0,0,0,0,3,0}}, {{0,0,0,0},{0,0,0,0,1,0}},
    {{0,0,0,0},{0,0,0,0,3,0}}, {{0,0,0,0},{0,0,0,0,4,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,4294967295,0}}, {{0,0,0,0},{0,0,0,0,3,0}}, {{0,0,0,0},{0,0,0,0,4294967294,0}}, {{0,0,0,0},{0,0,0,0,2,0}},
    {{0,0,0,0},{0,0,0,0,3,0}}, {{0,0,0,0},{0,0,0,0,3,0}}, {{0,0,0,0},{0,0,0,0,2,0}}, {{0,0,0,0},{0,0,0,0,3,0}},
    {{0,0,0,0},{0,0,0,0,2,1}}, {{0,0,0,0},{0,0,0,0,3,0}}, {{0,0,0,0},{0,0,0,0,4294967288,0}}, {{0,0,0,0},{0,0,0,0,2,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,175,0,0,0}}, {{0,0,0,0},{0,0,228,0,0,0}},
    {{0,0,0,0},{0,0,172,0,0,0}}, {{0,0,0,0},{0,0,224,0,0,0}}, {{0,0,0,0},{0,0,141,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,250,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}},
    {{0,0,0,0},{0,0,600,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0xFFU,0xFFU,0x0U,0x0U},{0,0,0,0,0,0}}, {{0x0U,0x0U,0xFFU,0xFFU},{0,0,0,0,0,0}}, {{0xCCFF33FFU,0xCCFF33FFU,0xCCFF3300U,0xCCFF3300U},{0,0,0,0,0,0}}, {{0xCCFF33FFU,0xCCFF33FFU,0xCCFF3300U,0xCCFF3300U},{0,0,0,0,0,0}},
    {{0xCCFF3300U,0xCCFF3300U,0xCCFF33FFU,0xCCFF33FFU},{0,0,0,0,0,0}}, {{0xCCFF3300U,0xCCFF3300U,0xCCFF33FFU,0xCCFF33FFU},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,3}}, {{0,0,0,0},{0,0,0,0,0,3}},
    {{0,0,0,0},{0,0,0,0,0,3}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,12,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,270,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,186,0,0,0,0}}, {{0,0,0,0},{0,167,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,44,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,94,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,264,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,2,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,8,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,17,0}}, {{0,0,0,0},{0,0,0,0,15,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,5,0}}, {{0,0,0,0},{0,0,0,0,5,0}}, {{0,0,0,0},{0,0,0,0,5,0}}, {{0,0,0,0},{0,0,0,0,4,0}},
    {{0,0,0,0},{0,0,0,0,5,0}}, {{0,0,0,0},{0,0,0,0,5,0}}, {{0,0,0,0},{0,0,0,0,4294967294,0}}, {{0,0,0,0},{0,0,0,0,2,0}},
    {{0,0,0,0},{0,0,0,0,3,0}}, {{0,0,0,0},{0,0,0,0,2,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}},
    {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}},
    {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,4294967284,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,516,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,541,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,4294967282,4294967291}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,4294967290,2}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0x4972FFFFU,0x4972FFFFU,0x4972FFFFU,0x4972FFFFU},{0,0,0,0,0,0}},
    {{0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU},{0,0,0,0,0,0}}, {{0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU},{0,0,0,0,0,0}}, {{0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU},{0,0,0,0,0,0}}, {{0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU},{0,0,0,0,0,0}},
    {{0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU},{0,0,0,0,0,0}}, {{0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU},{0,0,0,0,0,0}}, {{0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,8,0}}, {{0,0,0,0},{0,0,0,0,8,0}}, {{0,0,0,0},{0,0,0,0,8,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,8,1}}, {{0,0,0,0},{0,0,0,0,8,0}}, {{0,0,0,0},{0,0,0,0,8,0}}, {{0,0,0,0},{0,0,0,0,8,0}},
    {{0,0,0,0},{0,0,0,0,8,0}}, {{0,0,0,0},{0,0,0,0,8,0}}, {{0,0,0,0},{0,0,0,0,8,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,8,1}}, {{0,0,0,0},{0,0,0,0,8,1}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,8,1}}, {{0,0,0,0},{0,0,0,0,2,1}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,8,2}}, {{0,0,0,0},{0,0,0,0,8,2}}, {{0,0,0,0},{0,0,0,0,8,2}},
    {{0,0,0,0},{0,0,0,0,8,2}}, {{0,0,0,0},{0,0,0,0,8,2}}, {{0,0,0,0},{0,0,0,0,8,2}}, {{0,0,0,0},{0,0,0,0,8,2}},
    {{0,0,0,0},{0,0,0,0,8,2}}, {{0,0,0,0},{0,0,0,0,8,2}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,25,0,0,0}}, {{0,0,0,0},{0,0,7,0,0,0}}, {{0,0,0,0},{0,0,27,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,284,0,0,0}}, {{0,0,0,0},{0,0,268,0,0,0}},
    {{0,0,0,0},{0,0,203,0,0,0}}, {{0,0,0,0},{0,0,134,0,0,0}}, {{0,0,0,0},{0,0,115,0,0,0}}, {{0,0,0,0},{0,0,173,0,0,0}},
    {{0,0,0,0},{0,0,308,0,0,0}}, {{0,0,0,0},{0,0,253,0,0,0}}, {{0,0,0,0},{0,0,41,0,0,0}}, {{0,0,0,0},{0,0,465,0,0,0}},
    {{0,0,0,0},{0,0,271,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,260,0,0}}, {{0,0,0,0},{0,0,203,0,0,0}}, {{0,0,0,0},{0,0,240,0,0,0}},
    {{0,0,0,0},{0,0,258,0,0,0}}, {{0,0,0,0},{0,0,202,0,0,0}}, {{0,0,0,0},{0,0,256,0,0,0}}, {{0,0,0,0},{0,0,199,0,0,0}},
    {{0,0,0,0},{0,0,241,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,700,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0xFFU,0xFFU,0xFFU,0xFFU},{0,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,375,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,300,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,375,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,300,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,21,2}}, {{0,0,0,0},{0,0,0,0,4,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,52}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,375,0,0}},
    {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{1,0,0,375,0,0}}, {{0,0,0,0},{1,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}},
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,4294967276,0}},
    {{0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU,0xFFFFFFFFU},{0,0,0,0,0,0}},
};

/* PS2 sprite <- sheet (0 velvet_01x2, 1 velvet_arrowx2, 5 c_main01x2) sprite, or a caption drawn with Golden's font: every sprite the Velvet Room draws in Golden mode, in the order the PS2 file has them.
 * Where Golden has the same words or the same shape (menu captions, digits, the spread diagrams, card backs, ornaments, caps, bars, arcana names of the camp sheet, weekdays and weather) the Golden
 * sprite is placed in the PS2 rectangle (fit = the ink keeps its aspect); the xbox button glyphs of c_main01x2 stand for the PS2 button icons; words Golden has no art for are text of the font. */
static const PsFill velvet_fill[336] = {
    {23, 0, 144, {0}, {0}, 0, {0, 0, 0}},
    {24, 0, 144, {0}, {0}, 0, {0, 0, 0}},
    {57, 0, 64, {0}, {0}, 0, {0, 0, 0}},
    {58, 0, 65, {0}, {0}, 0, {0, 0, 0}},
    {59, 0, 66, {0}, {0}, 0, {0, 0, 0}},
    {60, 0, 67, {0}, {0}, 0, {0, 0, 0}},
    {61, 0, 68, {0}, {0}, 0, {0, 0, 0}},
    {62, 0, 69, {0}, {0}, 0, {0, 0, 0}},
    {63, 0, 70, {0}, {0}, 0, {0, 0, 0}},
    {64, 0, 71, {0}, {0}, 0, {0, 0, 0}},
    {65, 0, 72, {0}, {0}, 0, {0, 0, 0}},
    {66, 0, 73, {0}, {0}, 0, {0, 0, 0}},
    {67, 0, 74, {0}, {0}, 0, {0, 0, 0}},
    {68, 0, 75, {0}, {0}, 0, {0, 0, 0}},
    {82, 0, 80, {0}, {0}, 0, {0, 0, 0}},
    {83, 0, 81, {0}, {0}, 0, {0, 0, 0}},
    {84, 0, 81, {0}, {0}, 0, {0, 0, 0}},
    {112, 0, 85, {0}, {0}, 0, {0, 0, 0}},
    {113, 0, 84, {0}, {0}, 0, {0, 0, 0}},
    {114, 0, 83, {0}, {0}, 0, {0, 0, 0}},
    {119, 0, 89, {0}, {0}, 0, {0, 0, 0}},
    {120, 0, 89, {0}, {0}, 0, {0, 0, 0}},
    {121, 0, 89, {0}, {0}, 0, {0, 0, 0}},
    {122, 0, 89, {0}, {0}, 0, {0, 0, 0}},
    {128, 0, 38, {0}, {0}, 0, {0, 0, 0}},
    {169, 0, 49, {0}, {0}, 0, {0, 0, 0}},
    {170, 0, 49, {0}, {0}, 0, {0, 0, 0}},
    {171, 0, 49, {0}, {0}, 0, {0, 0, 0}},
    {172, 0, 49, {0}, {0}, 0, {0, 0, 0}},
    {173, 0, 49, {0}, {0}, 0, {0, 0, 0}},
    {174, 0, 49, {0}, {0}, 0, {0, 0, 0}},
    {175, 0, 49, {0}, {0}, 0, {0, 0, 0}},
    {176, 0, 49, {0}, {0}, 0, {0, 0, 0}},
    {177, 0, 49, {0}, {0}, 0, {0, 0, 0}},
    {178, 0, 49, {0}, {0}, 0, {0, 0, 0}},
    {179, 0, 49, {0}, {0}, 0, {0, 0, 0}},
    {180, 0, 49, {0}, {0}, 0, {0, 0, 0}},
    {181, 0, 49, {0}, {0}, 0, {0, 0, 0}},
    {182, 0, 49, {0}, {0}, 0, {0, 0, 0}},
    {183, 0, 49, {0}, {0}, 0, {0, 0, 0}},
    {184, 0, 49, {0}, {0}, 0, {0, 0, 0}},
    {188, 0, 99, {0}, {0}, 0, {0, 0, 0}},
    {189, 0, 99, {0}, {0}, 0, {0, 0, 0}},
    {195, 0, 87, {0}, {0}, 0, {0, 0, 0}},
    {196, 0, 88, {0}, {0}, 0, {0, 0, 0}},
    {281, 0, 95, {0}, {0}, 0, {0, 0, 0}},
    {283, 0, 96, {0}, {0}, 0, {0, 0, 0}},
    {288, 0, 99, {0}, {0}, 0, {0, 0, 0}},
    {289, 0, 99, {0}, {0}, 0, {0, 0, 0}},
    {403, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {404, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {405, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {406, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {410, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {486, 0, 39, {0}, {0}, 0, {0, 0, 0}},
    {252, 1, 67, {0}, {0}, 0, {0, 0, 0}},
    {253, 1, 55, {0}, {0}, 0, {0, 0, 0}},
    {254, 1, 56, {0}, {0}, 0, {0, 0, 0}},
    {255, 1, 57, {0}, {0}, 0, {0, 0, 0}},
    {256, 1, 58, {0}, {0}, 0, {0, 0, 0}},
    {257, 1, 59, {0}, {0}, 0, {0, 0, 0}},
    {258, 1, 60, {0}, {0}, 0, {0, 0, 0}},
    {260, 1, 66, {0}, {0}, 0, {0, 0, 0}},
    {261, 1, 65, {0}, {0}, 0, {0, 0, 0}},
    {468, 1, 93, {0}, {0}, 0, {0, 0, 0}},
    {469, 1, 94, {0}, {0}, 0, {0, 0, 0}},
    {487, 1, 64, {0}, {0}, 0, {0, 0, 0}},
    {0, 5, 170, {0}, {14, 0, 45, 15}, 17, {0, 0, 0}},
    {1, 5, 171, {0}, {14, 0, 45, 15}, 17, {0, 0, 0}},
    {2, 5, 172, {0}, {14, 0, 45, 15}, 17, {0, 0, 0}},
    {3, 5, 173, {0}, {14, 0, 45, 15}, 17, {0, 0, 0}},
    {4, 5, 174, {0}, {14, 0, 45, 15}, 17, {0, 0, 0}},
    {5, 5, 175, {0}, {14, 0, 45, 15}, 17, {0, 0, 0}},
    {6, 5, 176, {0}, {14, 0, 45, 15}, 17, {0, 0, 0}},
    {7, 0, 34, {0}, {0}, 0, {0, 0, 0}},
    {8, 0, 35, {0}, {0}, 0, {0, 0, 0}},
    {9, 5, 227, {0}, {0}, 0, {0, 0, 0}},
    {10, 5, 228, {0}, {0}, 0, {0, 0, 0}},
    {11, 5, 229, {0}, {0}, 0, {0, 0, 0}},
    {12, 5, 230, {0}, {0}, 0, {0, 0, 0}},
    {13, 5, 231, {0}, {0}, 0, {0, 0, 0}},
    {14, 5, 232, {0}, {0}, 0, {0, 0, 0}},
    {15, 5, 233, {0}, {0}, 0, {0, 0, 0}},
    {16, 5, 234, {0}, {0}, 0, {0, 0, 0}},
    {17, 5, 235, {0}, {0}, 0, {0, 0, 0}},
    {18, 5, 236, {0}, {0}, 0, {0, 0, 0}},
    {19, 5, 183, {0}, {0}, 1, {0, 0, 0}},
    {20, 5, 262, {0}, {0}, 1, {0, 0, 0}},
    {21, 5, 261, {0}, {0}, 1, {0, 0, 0}},
    {22, 5, 264, {0}, {0}, 1, {0, 0, 0}},
    {25, 5, 237, {0}, {0}, 0, {0, 0, 0}},
    {28, 5, 85, {0}, {0}, 1, {0, 0, 0}},
    {29, 5, 86, {0}, {0}, 1, {0, 0, 0}},
    {30, 5, 87, {0}, {0}, 1, {0, 0, 0}},
    {31, 5, 88, {0}, {0}, 1, {0, 0, 0}},
    {32, 5, 89, {0}, {0}, 1, {0, 0, 0}},
    {33, 5, 90, {0}, {0}, 1, {0, 0, 0}},
    {34, 5, 91, {0}, {0}, 1, {0, 0, 0}},
    {35, 5, 92, {0}, {0}, 1, {0, 0, 0}},
    {36, 5, 93, {0}, {0}, 1, {0, 0, 0}},
    {37, 5, 94, {0}, {0}, 1, {0, 0, 0}},
    {38, 5, 95, {0}, {0}, 1, {0, 0, 0}},
    {39, 5, 96, {0}, {0}, 1, {0, 0, 0}},
    {40, 5, 97, {0}, {0}, 1, {0, 0, 0}},
    {41, 5, 98, {0}, {0}, 1, {0, 0, 0}},
    {42, 5, 99, {0}, {0}, 1, {0, 0, 0}},
    {43, 5, 100, {0}, {0}, 1, {0, 0, 0}},
    {44, 5, 101, {0}, {0}, 1, {0, 0, 0}},
    {45, 5, 102, {0}, {0}, 1, {0, 0, 0}},
    {46, 5, 103, {0}, {0}, 1, {0, 0, 0}},
    {47, 5, 104, {0}, {0}, 1, {0, 0, 0}},
    {48, 5, 105, {0}, {0}, 1, {0, 0, 0}},
    {49, 5, 106, {0}, {0}, 1, {0, 0, 0}},
    {50, 5, 107, {0}, {0}, 1, {0, 0, 0}},
    {51, 5, 108, {0}, {0}, 1, {0, 0, 0}},
    {70, 5, 2, {0}, {0}, 0, {0, 0, 0}},
    {71, 5, 3, {0}, {0}, 0, {0, 0, 0}},
    {72, 5, 4, {0}, {0}, 0, {0, 0, 0}},
    {73, 5, 5, {0}, {0}, 0, {0, 0, 0}},
    {74, 5, 6, {0}, {0}, 0, {0, 0, 0}},
    {75, 5, 7, {0}, {0}, 0, {0, 0, 0}},
    {76, 5, 8, {0}, {0}, 0, {0, 0, 0}},
    {77, 5, 9, {0}, {0}, 0, {0, 0, 0}},
    {78, 5, 10, {0}, {0}, 0, {0, 0, 0}},
    {79, 5, 11, {0}, {0}, 0, {0, 0, 0}},
    {81, 0, 89, {0}, {2, 6, 8, 12}, 17, {0, 0, 0}},
    {81, 0, 89, {0}, {12, 6, 18, 12}, 17, {0, 0, 0}},
    {81, 0, 89, {0}, {22, 6, 28, 12}, 17, {0, 0, 0}},
    {81, 0, 89, {0}, {32, 6, 38, 12}, 17, {0, 0, 0}},
    {81, 0, 89, {0}, {42, 6, 48, 12}, 17, {0, 0, 0}},
    {81, 0, 89, {0}, {52, 6, 58, 12}, 17, {0, 0, 0}},
    {81, 0, 89, {0}, {62, 6, 68, 12}, 17, {0, 0, 0}},
    {115, 0, 89, {0}, {2, 2, 8, 8}, 17, {0, 0, 0}},
    {115, 0, 89, {0}, {12, 2, 18, 8}, 17, {0, 0, 0}},
    {115, 0, 89, {0}, {22, 2, 28, 8}, 17, {0, 0, 0}},
    {115, 0, 89, {0}, {32, 2, 38, 8}, 17, {0, 0, 0}},
    {117, 5, 158, {0}, {0}, 1, {0, 0, 0}},
    {86, 0, 42, {0}, {0}, 5, {0, 0, 0}},
    {87, 0, 42, {0}, {0}, 5, {0, 0, 0}},
    {88, 0, 42, {0}, {0}, 5, {0, 0, 0}},
    {89, 0, 42, {0}, {0}, 5, {0, 0, 0}},
    {90, 0, 42, {0}, {0}, 5, {0, 0, 0}},
    {91, 0, 42, {0}, {0}, 5, {0, 0, 0}},
    {92, 0, 42, {0}, {0}, 5, {0, 0, 0}},
    {93, 0, 42, {0}, {0}, 5, {0, 0, 0}},
    {94, 0, 42, {0}, {0}, 5, {0, 0, 0}},
    {95, 0, 42, {0}, {0}, 5, {0, 0, 0}},
    {205, 0, 37, {0}, {0}, 1, {0, 0, 0}},
    {129, 0, 160, {0}, {0}, 2, {0, 0, 0}},
    {130, 0, 161, {0}, {0}, 2, {0, 0, 0}},
    {98, 0, 42, {0}, {0}, 0, {0, 0, 0}},
    {99, 0, 42, {0}, {0}, 0, {0, 0, 0}},
    {100, 0, 42, {0}, {0}, 0, {0, 0, 0}},
    {101, 0, 42, {0}, {0}, 0, {0, 0, 0}},
    {102, 0, 42, {0}, {0}, 0, {0, 0, 0}},
    {103, 0, 42, {0}, {0}, 0, {0, 0, 0}},
    {104, 0, 42, {0}, {0}, 0, {0, 0, 0}},
    {105, 0, 42, {0}, {0}, 0, {0, 0, 0}},
    {106, 0, 42, {0}, {0}, 0, {0, 0, 0}},
    {107, 0, 42, {0}, {0}, 0, {0, 0, 0}},
    {108, 0, 42, {0}, {0}, 0, {0, 0, 0}},
    {109, 0, 42, {0}, {0}, 0, {0, 0, 0}},
    {110, 0, 42, {0}, {0}, 0, {0, 0, 0}},
    {124, 0, 2, {0}, {0}, 8, {200, 240, 32}},
    {125, 0, 3, {0}, {0}, 8, {200, 240, 32}},
    {126, 1, 6, {0}, {0}, 0, {0, 0, 0}},
    {200, 1, 1, {0}, {0}, 0, {0, 0, 0}},
    {201, 1, 2, {0}, {0}, 0, {0, 0, 0}},
    {220, 1, 73, {0}, {0}, 0, {0, 0, 0}},
    {221, 1, 71, {0}, {0}, 0, {0, 0, 0}},
    {476, 1, 74, {0}, {0}, 0, {0, 0, 0}},
    {223, 1, 22, {0}, {0}, 0, {0, 0, 0}},
    {224, 1, 22, {0}, {0}, 0, {0, 0, 0}},
    {225, 1, 23, {0}, {0}, 1, {0, 0, 0}},
    {226, 1, 23, {0}, {0}, 1, {0, 0, 0}},
    {227, 1, 24, {0}, {0}, 0, {0, 0, 0}},
    {228, 1, 24, {0}, {0}, 0, {0, 0, 0}},
    {229, 1, 25, {0}, {0}, 0, {0, 0, 0}},
    {230, 1, 25, {0}, {0}, 0, {0, 0, 0}},
    {231, 1, 26, {0}, {0}, 0, {0, 0, 0}},
    {232, 1, 26, {0}, {0}, 0, {0, 0, 0}},
    {233, 1, 27, {0}, {0}, 0, {0, 0, 0}},
    {234, 1, 27, {0}, {0}, 0, {0, 0, 0}},
    {235, 1, 33, {0}, {0}, 0, {0, 0, 0}},
    {236, 1, 33, {0}, {0}, 0, {0, 0, 0}},
    {237, 1, 32, {0}, {0}, 0, {0, 0, 0}},
    {238, 1, 32, {0}, {0}, 0, {0, 0, 0}},
    {239, 1, 31, {0}, {0}, 0, {0, 0, 0}},
    {240, 1, 31, {0}, {0}, 0, {0, 0, 0}},
    {242, 1, 55, {0}, {0}, 1, {0, 0, 0}},
    {243, 1, 56, {0}, {0}, 1, {0, 0, 0}},
    {244, 1, 57, {0}, {0}, 1, {0, 0, 0}},
    {245, 1, 58, {0}, {0}, 1, {0, 0, 0}},
    {246, 1, 59, {0}, {0}, 1, {0, 0, 0}},
    {247, 1, 60, {0}, {0}, 1, {0, 0, 0}},
    {248, 1, 64, {0}, {0}, 1, {0, 0, 0}},
    {249, 1, 66, {0}, {0}, 1, {0, 0, 0}},
    {250, 1, 65, {0}, {0}, 1, {0, 0, 0}},
    {266, 1, 124, {0}, {0}, 0, {0, 0, 0}},
    {268, 5, 14, {0}, {0}, 8, {112, 232, 248}},
    {269, 5, 15, {0}, {0}, 8, {112, 232, 248}},
    {270, 5, 16, {0}, {0}, 8, {112, 232, 248}},
    {271, 5, 17, {0}, {0}, 8, {112, 232, 248}},
    {272, 5, 18, {0}, {0}, 8, {112, 232, 248}},
    {273, 5, 19, {0}, {0}, 8, {112, 232, 248}},
    {274, 5, 20, {0}, {0}, 8, {112, 232, 248}},
    {275, 5, 21, {0}, {0}, 8, {112, 232, 248}},
    {276, 5, 22, {0}, {0}, 8, {112, 232, 248}},
    {277, 5, 23, {0}, {0}, 8, {112, 232, 248}},
    {282, 0, 97, {0}, {0}, 0, {0, 0, 0}},
    {284, 0, 98, {0}, {0}, 0, {0, 0, 0}},
    {285, 0, 98, {0}, {0}, 0, {0, 0, 0}},
    {293, 0, 24, {0}, {0}, 0, {0, 0, 0}},
    {294, 0, 23, {0}, {0}, 0, {0, 0, 0}},
    {295, 0, 22, {0}, {0}, 0, {0, 0, 0}},
    {296, 0, 21, {0}, {0}, 0, {0, 0, 0}},
    {298, 0, 42, {0}, {0}, 0, {0, 0, 0}},
    {299, 0, 42, {0}, {0}, 0, {0, 0, 0}},
    {300, 0, 42, {0}, {0}, 0, {0, 0, 0}},
    {301, 0, 42, {0}, {0}, 0, {0, 0, 0}},
    {302, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {303, 0, 27, {0}, {0}, 0, {0, 0, 0}},
    {305, 0, 40, {0}, {0}, 0, {0, 0, 0}},
    {306, 0, 40, {0}, {0}, 0, {0, 0, 0}},
    {307, 0, 40, {0}, {0}, 0, {0, 0, 0}},
    {308, 0, 40, {0}, {0}, 0, {0, 0, 0}},
    {309, 0, 40, {0}, {0}, 0, {0, 0, 0}},
    {310, 0, 40, {0}, {0}, 0, {0, 0, 0}},
    {311, 0, 40, {0}, {0}, 0, {0, 0, 0}},
    {316, 0, 17, {0}, {0}, 0, {0, 0, 0}},
    {317, 0, 17, {0}, {0}, 0, {0, 0, 0}},
    {319, 0, 2, {0}, {0}, 0, {0, 0, 0}},
    {320, 0, 3, {0}, {0}, 0, {0, 0, 0}},
    {321, 0, 4, {0}, {0}, 0, {0, 0, 0}},
    {322, 0, 5, {0}, {0}, 0, {0, 0, 0}},
    {323, 0, 6, {0}, {0}, 0, {0, 0, 0}},
    {324, 0, 7, {0}, {0}, 0, {0, 0, 0}},
    {325, 0, 8, {0}, {0}, 0, {0, 0, 0}},
    {326, 0, 9, {0}, {0}, 0, {0, 0, 0}},
    {327, 0, 10, {0}, {0}, 0, {0, 0, 0}},
    {328, 0, 11, {0}, {0}, 0, {0, 0, 0}},
    {329, 0, 12, {0}, {0}, 0, {0, 0, 0}},
    {330, 0, 13, {0}, {0}, 0, {0, 0, 0}},
    {331, 0, 14, {0}, {0}, 0, {0, 0, 0}},
    {332, 0, 15, {0}, {0}, 0, {0, 0, 0}},
    {356, 5, 465, {0}, {0}, 0, {0, 0, 0}},
    {357, 5, 465, {0}, {0}, 0, {0, 0, 0}},
    {392, 0, 34, {0}, {0}, 0, {0, 0, 0}},
    {393, 0, 34, {0}, {0}, 0, {0, 0, 0}},
    {394, 0, 34, {0}, {0}, 0, {0, 0, 0}},
    {395, 0, 34, {0}, {0}, 0, {0, 0, 0}},
    {396, 0, 61, {0}, {0}, 2, {0, 0, 0}},
    {397, 0, 61, {0}, {0}, 2, {0, 0, 0}},
    {398, 0, 61, {0}, {0}, 2, {0, 0, 0}},
    {399, 0, 61, {0}, {0}, 2, {0, 0, 0}},
    {411, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {412, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {413, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {414, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {415, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {416, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {417, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {418, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {419, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {420, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {421, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {422, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {423, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {424, 0, 115, {0}, {0}, 0, {0, 0, 0}},
    {428, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {429, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {430, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {431, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {432, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {433, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {434, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {435, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {436, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {437, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {439, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {441, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {442, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {443, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {444, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {445, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {446, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {447, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {448, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {449, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {450, 0, 26, {0}, {0}, 0, {0, 0, 0}},
    {354, 5, 420, {0}, {0}, 2, {0, 0, 0}},
    {158, 0, 61, {0}, {0}, 2, {0, 0, 0}},
    {159, 0, 61, {0}, {0}, 2, {0, 0, 0}},
    {160, 0, 61, {0}, {0}, 2, {0, 0, 0}},
    {161, 0, 61, {0}, {0}, 2, {0, 0, 0}},
    {162, 0, 61, {0}, {0}, 2, {0, 0, 0}},
    {458, 1, 131, {0}, {0}, 0, {0, 0, 0}},
    {459, 1, 131, {0}, {0}, 0, {0, 0, 0}},
    {462, 1, 131, {0}, {0}, 0, {0, 0, 0}},
    {463, 1, 131, {0}, {0}, 0, {0, 0, 0}},
    {479, 1, 131, {0}, {0}, 0, {0, 0, 0}},
    {480, 1, 131, {0}, {0}, 0, {0, 0, 0}},
    {481, 1, 131, {0}, {0}, 0, {0, 0, 0}},
    {482, 1, 131, {0}, {0}, 0, {0, 0, 0}},
    {460, 1, 139, {0}, {0}, 0, {0, 0, 0}},
    {461, 1, 139, {0}, {0}, 0, {0, 0, 0}},
    {464, 1, 139, {0}, {0}, 0, {0, 0, 0}},
    {465, 1, 139, {0}, {0}, 0, {0, 0, 0}},
    {466, 5, 308, {0}, {0}, 0, {0, 0, 0}},
    {473, 0, 149, {0}, {0}, 0, {0, 0, 0}},
    {474, 0, 145, {0}, {0}, 0, {0, 0, 0}},
    {455, 1, 4, {0}, {0}, 0, {0, 0, 0}},
    {207, 1, 77, {0}, {0}, 8, {144, 88, 224}},
    {208, 1, 77, {0}, {0}, 8, {144, 88, 224}},
    {209, 1, 77, {0}, {0}, 8, {144, 88, 224}},
    {210, 1, 77, {0}, {0}, 8, {144, 88, 224}},
    {211, 1, 77, {0}, {0}, 8, {144, 88, 224}},
    {212, 1, 77, {0}, {0}, 8, {144, 88, 224}},
    {213, 1, 77, {0}, {0}, 8, {144, 88, 224}},
    {193, 5, 420, {0}, {0, 0, 119, 41}, 26, {36, 52, 168}},
    {193, 0, 89, {0}, {6, 14, 26, 34}, 25, {0, 8, 80}},
    {194, 5, 420, {0}, {0, 0, 110, 41}, 26, {36, 52, 168}},
    {194, 0, 89, {0}, {24, 14, 44, 34}, 25, {88, 120, 255}},
    {138, 5, 114, {0}, {0, 0, 26, 24}, 17, {0, 0, 0}},
    {138, 0, 22, {0}, {28, 0, 88, 24}, 17, {0, 0, 0}},
    {139, 5, 111, {0}, {0, 0, 26, 24}, 17, {0, 0, 0}},
    {139, 5, 127, {0}, {28, 0, 54, 24}, 17, {0, 0, 0}},
    {140, 5, 112, {0}, {0, 0, 26, 24}, 17, {0, 0, 0}},
    {140, 5, 128, {0}, {28, 0, 73, 24}, 17, {0, 0, 0}},
    {141, 5, 111, {0}, {0, 0, 26, 24}, 17, {0, 0, 0}},
    {141, 5, 145, {0}, {28, 0, 105, 24}, 17, {0, 0, 0}},
    {142, 5, 111, {0}, {0, 0, 26, 24}, 17, {0, 0, 0}},
    {142, 5, 146, {0}, {28, 0, 115, 24}, 17, {0, 0, 0}},
    {265, 5, 114, {0}, {0}, 1, {0, 0, 0}},
    {286, 0, 92, {0}, {0, 0, 70, 23}, 17, {0, 0, 0}},
    {287, 0, 91, {0}, {44, 0, 142, 23}, 17, {0, 0, 0}},
};
static const PsText velvet_text[44] = {
    {146, "Main Menu", 0, {0}},
    {147, "Select the 1st card", 0, {0}},
    {148, "Select the 2nd card", 0, {0}},
    {149, "Select the 3rd card", 0, {0}},
    {150, "What will you do?", 0, {0}},
    {151, "Conversation topic", 0, {0}},
    {152, "Which Persona?", 0, {0}},
    {279, "Persona Compendium", 0, {0}},
    {280, "Persona Registration", 0, {0}},
    {349, "Fuse Personas", 0, {0}},
    {350, "Check Compendium", 0, {0}},
    {351, "Leave", 0, {0}},
    {360, "Margaret's Request", 0, {0}},
    {361, "View Compendium", 0, {0}},
    {362, "Register Persona", 0, {0}},
    {363, "Request Augmentative", 0, {0}},
    {364, "Retrieve Persona", 0, {0}},
    {366, "Done", 0, {0}},
    {367, "Augmentative Fusion", 0, {0}},
    {368, "Persona Compendium", 0, {0}},
    {369, "Persona Registration", 0, {0}},
    {371, "Augmentative Fusion", 0, {0}},
    {373, "Link progress", 0, {0}},
    {377, "Fusion basics", 0, {0}},
    {378, "Fusion & Social Links", 0, {0}},
    {379, "Types of fusion", 0, {0}},
    {380, "Special Fusions", 0, {0}},
    {381, "Skill inheritance", 0, {0}},
    {382, "Inheritance rules", 0, {0}},
    {383, "Fusion accidents", 0, {0}},
    {384, "Fusion forecast", 0, {0}},
    {385, "Heightening", 0, {0}},
    {365, "Talk", 0, {0}},
    {470, "Conditions", 1, {0}},
    {471, "Effects", 1, {0}},
    {484, "Skill info", 1, {0}},
    {259, "Fusion", 0, {0, 0, 99, 15}},
    {259, "Forecast", 0, {0, 15, 99, 31}},
    {372, "Total Social", 0, {0, 0, 92, 24}},
    {286, "R1", 0, {76, 0, 108, 23}},
    {287, "L1", 0, {0, 0, 38, 23}},
    {314, "L1", 0, {0}},
    {315, "R1", 0, {0}},
    {355, "NEW", 0, {0}},
};
static const unsigned velvet_fill_count = sizeof velvet_fill / sizeof velvet_fill[0], velvet_text_count = sizeof velvet_text / sizeof velvet_text[0];
int p4_golden_velvet_spr_to_ps2(const uint8_t *const sheets[6], const size_t sizes[6], const uint8_t *font, size_t font_size, uint8_t **out, size_t *out_size, unsigned *filled, char *reason, size_t capacity)
{
    GoldSpr gold[6];
    Fnt fnt;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (filled) *filled = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    for (unsigned i = 0; i < 6; ++i) if (!sheets[i] || gspr_open(sheets[i], sizes[i], gold + i)) return refuse(reason, capacity, "Velvet sprites: a Golden sheet is not an SPR0");
    if (!font || parse_fnt(font, font_size, &fnt, reason, capacity)) return refuse(reason, capacity, "Velvet sprites: Golden's font is not usable");
    return build_ps2_spr(velvet_tex, 26, velvet_spr, velvet_extra, 489, velvet_fill, velvet_fill_count, gold, 6, velvet_text, velvet_text_count, &fnt, out, out_size, filled, reason, capacity);
}
/* ---- The Shiroku Store's sprites ------------------------------------------------------------------------------------------------------------------
 * FACILITY/46SHOP_SPR01.SPR (20 textures, 90 sprites; the item shop's logo, sign, captions, button prompts, digits, ornaments, weather and sale marks): the PS2 tables (structure facts of the owner's
 * disc file) with each rectangle that holds art filled from Golden's own shop sheet (facility/item.arc::46shopx2.spr: the frog logo, the four sign characters, `Shiroku Store`, `Own:`, `New items!`,
 * `Help`, the umbrella, the sun, `Sale!!`, the green frog, the thin bars and half discs, the triangles), the camp sheet (the italic digits, the A / B / X button glyphs) and text of Golden's font
 * (the captions Golden's sheet does not have: `Buy which item?`, `Shop Menu`, `Buy item`, `Talk`, `Leave` and the prompts' words); the plain discs, the two dark bars and the quarter rainbows are
 * drawn geometry measured on the PS2 file (FILL_DISC / FILL_RECT / FILL_RINGS / FILL_CUT: the plain discs, the dark bars, the green plate behind `New items!`, the quarter rainbows and the two large
 * yellow arcs). Without a Golden counterpart and left clear: the bottle icon (36), the three wide cloud banks (42, 44, 45) and the dots (35, 63). Golden's art differs from the PS2's in design for the
 * logo caption, the sign (no cream outline) and the clouds (one spiral cloud, orange outlined); the placement keeps the PS2 rectangles.
 */
static const PsTex shop46_tex[20] = {
    {256, 256, 4, 0}, {256, 256, 4, 0}, {256, 128, 4, 0}, {128, 128, 8, 0}, {256, 256, 4, 0}, {256, 512, 4, 0}, {256, 128, 4, 0}, {256, 256, 4, 0}, {128, 128, 4, 0}, {256, 256, 4, 0}, {128, 128, 4, 0}, {128, 128, 4, 0}, {256, 128, 4, 0}, {256, 256, 4, 0}, {256, 256, 4, 0}, {128, 128, 4, 1}, {256, 256, 4, 1}, {256, 64, 4, 0}, {256, 256, 4, 1}, {64, 64, 8, 0}
};
static const PsSpr shop46_spr[90] = {
    {0, 4, 1, 1, 179, 178}, {0, 4, 1, 179, 161, 203}, {0, 4, 1, 205, 191, 232}, {1, 4, 1, 1, 91, 71}, {1, 4, 92, 1, 182, 71}, {1, 4, 1, 72, 92, 152}, {1, 4, 92, 72, 182, 152}, {8, 4, 1, 1, 59, 47}, {8, 4, 60, 1, 118, 47}, {8, 4, 1, 48, 60, 99}, {8, 4, 60, 48, 118, 99}, {1, 4, 1, 153, 168, 183}, {1, 4, 2, 186, 112, 210}, {1, 4, 1, 215, 64, 237}, {1, 4, 96, 212, 175, 234}, {2, 4, 1, 4, 110, 28}, {2, 4, 1, 29, 61, 51}, {2, 4, 2, 55, 79, 77}, {2, 4, 217, 1, 235, 95}, {2, 4, 237, 1, 255, 95}, {2, 4, 96, 26, 204, 65}, {3, 4, 1, 2, 55, 24}, {3, 4, 1, 102, 70, 124}, {3, 4, 1, 25, 110, 47}, {3, 4, 1, 48, 99, 70}, {15, 4, 1, 1, 19, 16}, {15, 4, 20, 1, 38, 16}, {15, 4, 39, 1, 57, 16}, {15, 4, 58, 1, 76, 16}, {15, 4, 77, 1, 95, 16}, {15, 4, 96, 1, 114, 16}, {15, 4, 1, 17, 19, 32}, {15, 4, 20, 17, 38, 32}, {15, 4, 39, 17, 57, 32}, {15, 4, 58, 17, 76, 32}, {15, 4, 77, 17, 84, 32}, {3, 4, 95, 87, 126, 115}, {4, 4, 1, 1, 230, 230}, {4, 5, 1, 1, 230, 230}, {4, 6, 1, 1, 230, 230}, {4, 7, 1, 1, 230, 230}, {5, 4, 2, 2, 162, 450}, {6, 4, 1, 1, 196, 90}, {7, 4, 84, 203, 133, 252}, {9, 4, 1, 1, 224, 104}, {9, 4, 1, 110, 233, 189}, {10, 4, 1, 1, 126, 117}, {5, 4, 183, 2, 201, 173}, {5, 4, 164, 2, 178, 152}, {5, 4, 164, 154, 176, 191}, {5, 4, 164, 193, 247, 216}, {5, 4, 208, 2, 228, 143}, {5, 4, 231, 2, 251, 143}, {15, 4, 1, 33, 23, 57}, {15, 4, 24, 33, 46, 57}, {15, 4, 47, 33, 69, 57}, {15, 4, 70, 33, 92, 57}, {15, 4, 93, 33, 115, 57}, {15, 4, 1, 58, 23, 82}, {15, 4, 24, 58, 46, 82}, {15, 4, 47, 58, 69, 82}, {15, 4, 70, 58, 92, 82}, {15, 4, 93, 58, 115, 82}, {15, 4, 116, 58, 127, 82}, {7, 4, 1, 2, 169, 199}, {7, 4, 173, 3, 228, 255}, {7, 4, 1, 200, 27, 226}, {7, 4, 29, 200, 55, 226}, {7, 4, 57, 200, 67, 230}, {7, 4, 71, 200, 81, 230}, {11, 4, 1, 1, 29, 29}, {11, 4, 29, 1, 56, 29}, {11, 4, 57, 1, 85, 29}, {11, 4, 85, 1, 114, 29}, {11, 4, 1, 30, 29, 58}, {11, 4, 29, 30, 57, 58}, {11, 4, 57, 30, 85, 58}, {11, 4, 85, 30, 114, 58}, {11, 4, 1, 59, 29, 87}, {11, 4, 29, 59, 58, 87}, {11, 4, 1, 88, 115, 118}, {12, 4, 1, 1, 191, 80}, {13, 4, 1, 1, 192, 193}, {11, 4, 59, 60, 93, 86}, {11, 6, 59, 60, 93, 86}, {14, 4, 1, 1, 227, 227}, {16, 4, 2, 2, 241, 208}, {18, 4, 2, 2, 200, 205}, {17, 4, 15, 0, 200, 64}, {19, 4, 2, 2, 47, 54}
};
static const PsExtra shop46_extra[90] = {
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,20,0}}, {{0,0,0,0},{0,0,0,0,16,0}}, {{0,0,0,0},{0,0,0,0,6,0}}, {{0,0,0,0},{0,0,0,0,20,0}}, {{0,0,0,0},{0,0,0,0,16,0}}, {{0,0,0,0},{0,0,0,0,6,0}}, {{0,0,0,0},{0,0,0,195,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,8,0}}, {{0,0,0,0},{0,0,0,0,8,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,650,0,0}}, {{0,0,0,0},{0,0,0,650,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,348,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,900,0,0}}, {{0,0,0,0},{0,0,0,900,0,0}}, {{0,0,0,0},{0,0,0,169,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,368,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{525041792,525041792,525041792,525041792},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}
};
static const PsFill shop46_fill[88] = {
    {0, 0, 1, {0}, {0}, 0, {0, 0, 0}},
    {1, 0, 46, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {3, 0, 42, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {4, 0, 43, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {5, 0, 44, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {6, 0, 45, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {7, 0, 42, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {8, 0, 43, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {9, 0, 44, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {10, 0, 45, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {41, 0, 3, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {46, 0, 3, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {47, 0, 6, {0}, {0}, FILL_TINT, {126, 0, 8}},
    {48, 0, 6, {0}, {0}, FILL_TINT, {126, 0, 8}},
    {49, 0, 6, {0}, {0}, FILL_TINT, {126, 0, 8}},
    {50, 0, 30, {0}, {0}, FILL_TINT|FILL_FIT, {112, 0, 0}},
    {51, 0, 0, {0}, {1, 1, 20, 31}, FILL_BOX|FILL_REL, {255, 254, 130}},
    {51, 0, 0, {0}, {1, 1, 7, 139}, FILL_BOX|FILL_REL, {255, 254, 130}},
    {51, 0, 0, {0}, {2, 137, 20, 141}, FILL_BOX|FILL_REL, {255, 254, 130}},
    {51, 0, 0, {0}, {7, 31, 13, 137}, FILL_BOX|FILL_REL, {78, 0, 0}},
    {51, 0, 0, {0}, {7, 31, 20, 41}, FILL_BOX|FILL_REL, {78, 0, 0}},
    {51, 0, 0, {0}, {7, 134, 20, 137}, FILL_BOX|FILL_REL, {78, 0, 0}},
    {52, 0, 0, {0}, {0, 1, 19, 31}, FILL_BOX|FILL_REL, {255, 254, 130}},
    {52, 0, 0, {0}, {13, 1, 19, 139}, FILL_BOX|FILL_REL, {255, 254, 130}},
    {52, 0, 0, {0}, {0, 137, 18, 141}, FILL_BOX|FILL_REL, {255, 254, 130}},
    {52, 0, 0, {0}, {7, 31, 13, 137}, FILL_BOX|FILL_REL, {78, 0, 0}},
    {52, 0, 0, {0}, {0, 31, 13, 41}, FILL_BOX|FILL_REL, {78, 0, 0}},
    {52, 0, 0, {0}, {0, 134, 13, 137}, FILL_BOX|FILL_REL, {78, 0, 0}},
    {25, 1, 2, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {26, 1, 3, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {27, 1, 4, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {28, 1, 5, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {29, 1, 6, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {30, 1, 7, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {31, 1, 8, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {32, 1, 9, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {33, 1, 10, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {34, 1, 11, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {53, 1, 2, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {54, 1, 3, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {55, 1, 4, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {56, 1, 5, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {57, 1, 6, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {58, 1, 7, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {59, 1, 8, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {60, 1, 9, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {61, 1, 10, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {62, 1, 11, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {70, 1, 2, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {71, 1, 3, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {72, 1, 4, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {73, 1, 5, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {74, 1, 6, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {75, 1, 7, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {76, 1, 8, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {77, 1, 9, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {78, 1, 10, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {79, 1, 11, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {66, 0, 16, {0}, {0}, FILL_TINT, {255, 255, 128}},
    {67, 0, 17, {0}, {0}, FILL_TINT|FILL_FLIP, {255, 255, 128}},
    {68, 0, 19, {0}, {0}, FILL_TINT|FILL_FLIP, {255, 255, 128}},
    {69, 0, 20, {0}, {0}, FILL_TINT, {255, 255, 128}},
    {80, 0, 9, {0}, {0}, FILL_TINT|FILL_FIT, {112, 0, 0}},
    {81, 0, 0, {0}, {0}, FILL_RECT, {160, 240, 48}},
    {81, 0, 21, {0}, {14, 16, 176, 62}, FILL_TINT|FILL_FIT|FILL_REL, {16, 48, 0}},
    {64, 0, 0, {-301, 313, 436, 0}, {0}, FILL_CUT, {255, 254, 130}},
    {65, 0, 0, {-417, 119, 439, 0}, {0}, FILL_CUT, {255, 254, 130}},
    {83, 0, 39, {0}, {0}, FILL_TINT|FILL_FIT, {120, 0, 0}},
    {84, 0, 40, {0}, {0}, FILL_TINT|FILL_FIT, {120, 0, 0}},
    {86, 0, 34, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {87, 0, 34, {638, 4, 966, 316}, {0}, FILL_FIT, {0, 0, 0}},
    {88, 0, 38, {0}, {0}, FILL_TINT|FILL_FIT, {32, 120, 216}},
    {89, 0, 32, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {43, 0, 0, {0}, {0}, FILL_DISC, {255, 208, 48}},
    {82, 0, 0, {0}, {0}, FILL_DISC, {255, 255, 128}},
    {85, 0, 0, {0}, {0}, FILL_DISC, {128, 0, 8}},
    {18, 0, 0, {0}, {0}, FILL_RECT, {24, 24, 40}},
    {19, 0, 0, {0}, {0}, FILL_RECT, {24, 24, 40}},
    {37, 0, 0, {0}, {0}, FILL_RINGS, {0, 0, 0}},
    {38, 0, 0, {0}, {0}, FILL_RINGS, {0, 0, 0}},
    {39, 0, 0, {0}, {0}, FILL_RINGS, {0, 0, 0}},
    {40, 0, 0, {0}, {0}, FILL_RINGS, {0, 0, 0}},
    {21, 1, 111, {0}, {0, 0, 22, 22}, FILL_FIT|FILL_REL, {0, 0, 0}},
    {22, 1, 112, {0}, {0, 0, 22, 22}, FILL_FIT|FILL_REL, {0, 0, 0}},
    {23, 1, 114, {0}, {0, 0, 22, 22}, FILL_FIT|FILL_REL, {0, 0, 0}},
    {24, 1, 114, {0}, {0, 0, 22, 22}, FILL_FIT|FILL_REL, {0, 0, 0}},
    {20, 1, 112, {0}, {0, 14, 18, 32}, FILL_FIT|FILL_REL, {0, 0, 0}},
    {20, 1, 111, {0}, {52, 20, 70, 38}, FILL_FIT|FILL_REL, {0, 0, 0}},
};
static const PsText shop46_text[14] = {
    {2, "Buy which item?", 0, {0}, {72, 16, 0}},
    {11, "Shop Menu", 0, {0}, {255, 232, 96}},
    {12, "Buy item", 0, {0}, {240, 232, 176}},
    {13, "Talk", 0, {0}, {240, 232, 176}},
    {14, "Leave", 0, {0}, {240, 232, 176}},
    {15, "Buy item", 0, {0}, {32, 32, 40}},
    {16, "Talk", 0, {0}, {32, 32, 40}},
    {17, "Leave", 0, {0}, {32, 32, 40}},
    {21, "OK", 0, {24, 0, 54, 22}, {255, 232, 64}},
    {22, "Back", 0, {24, 0, 69, 22}, {255, 232, 64}},
    {23, "Show info", 0, {24, 0, 109, 22}, {255, 232, 64}},
    {24, "Hide info", 0, {24, 0, 98, 22}, {255, 232, 64}},
    {20, "Back", 0, {20, 8, 50, 28}, {255, 255, 255}},
    {20, "OK", 0, {72, 14, 100, 34}, {255, 255, 255}},
};
int p4_golden_shop46_spr_to_ps2(const uint8_t *const sheets[2], const size_t sizes[2], const uint8_t *font, size_t font_size, uint8_t **out, size_t *out_size, unsigned *filled, char *reason, size_t capacity)
{
    GoldSpr gold[2];
    Fnt fnt;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (filled) *filled = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    for (unsigned i = 0; i < 2; ++i) if (!sheets[i] || gspr_open(sheets[i], sizes[i], gold + i)) return refuse(reason, capacity, "shop sprites: a Golden sheet is not an SPR0");
    if (!font || parse_fnt(font, font_size, &fnt, reason, capacity)) return refuse(reason, capacity, "shop sprites: Golden's font is not usable");
    return build_ps2_spr(shop46_tex, 20, shop46_spr, shop46_extra, 90, shop46_fill, sizeof shop46_fill / sizeof shop46_fill[0], gold, 2, shop46_text, sizeof shop46_text / sizeof shop46_text[0], &fnt, out, out_size, filled, reason, capacity);
}
/* ---- INIT/CAMP.BIN's c_top_01.spr: the money readout ----------------------------------------------------------------------------------------------
 * The item shop (and the camp menu) draw the player's money with shdDrawNumberText (0x3645C0 family): the yen sign is sprite 25 of init/c_top_01.spr and the digits are sprites 14..23 (ch - 0x22), the '.'
 * separator 24 (Golden's comma: the only grouping mark of its camp sheet), advancing 19 px per digit. Golden's camp sheet has the same pieces (c_main01x2: yen sign 1, digits 2..11, the separator 12), so those 12 PS2 rectangles of the 76-sprite / 4-texture PS2 table are
 * filled from it; the rest of the member stays the blank stage-A shell (the camp's other labels need the SPR family; docs/golden_mode/specs/re/camp-bins-golden-vs-ps2.md section 2). */
static const PsTex ctop_tex[4] = {
    {512, 256, 4, 0}, {128, 128, 4, 0}, {256, 128, 4, 1}, {32, 32, 4, 1}
};
static const PsSpr ctop_spr[76] = {
    {1, 4, 1, 0, 62, 21}, {1, 4, 63, 0, 127, 21}, {1, 4, 1, 21, 85, 43}, {1, 4, 1, 43, 117, 64}, {1, 4, 1, 64, 93, 85}, {1, 4, 1, 85, 92, 106}, {1, 4, 1, 106, 106, 128}, {0, 4, 1, 96, 114, 142}, {0, 4, 340, 1, 463, 47}, {0, 4, 1, 1, 161, 48}, {0, 4, 115, 96, 344, 142}, {0, 4, 162, 1, 339, 47}, {0, 4, 2, 49, 177, 95}, {0, 4, 218, 49, 422, 96}, {0, 4, 395, 97, 419, 121}, {0, 4, 419, 97, 443, 121}, {0, 4, 443, 97, 467, 121}, {0, 4, 467, 97, 491, 121}, {0, 4, 395, 121, 419, 145}, {0, 4, 419, 121, 443, 145}, {0, 4, 443, 121, 467, 145}, {0, 4, 467, 121, 491, 145}, {0, 4, 425, 49, 449, 73}, {0, 4, 423, 73, 447, 97}, {0, 4, 447, 73, 459, 97}, {0, 4, 345, 96, 385, 146}, {0, 4, 296, 195, 455, 218}, {0, 4, 1, 147, 165, 170}, {0, 4, 1, 170, 258, 193}, {0, 4, 2, 218, 243, 241}, {0, 4, 165, 146, 431, 168}, {0, 4, 2, 196, 242, 217}, {0, 4, 259, 170, 444, 194}, {2, 4, 62, 59, 105, 77}, {2, 4, 145, 0, 238, 20}, {2, 4, 90, 94, 179, 111}, {2, 4, 79, 39, 165, 59}, {2, 4, 3, 94, 88, 114}, {2, 4, 62, 77, 120, 94}, {2, 4, 105, 59, 168, 77}, {2, 4, 121, 77, 194, 95}, {2, 4, 168, 40, 237, 58}, {2, 4, 169, 59, 238, 77}, {0, 4, 434, 149, 510, 167}, {0, 4, 244, 220, 329, 241}, {2, 4, 0, 0, 77, 20}, {0, 4, 447, 173, 508, 191}, {2, 4, 1, 39, 79, 59}, {2, 4, 62, 21, 110, 39}, {2, 4, 1, 77, 61, 95}, {2, 4, 110, 21, 155, 39}, {2, 4, 151, 111, 209, 128}, {2, 4, 195, 77, 236, 94}, {2, 4, 80, 0, 144, 20}, {2, 4, 90, 111, 143, 128}, {2, 4, 154, 21, 239, 39}, {2, 4, 2, 59, 61, 76}, {0, 4, 333, 218, 438, 239}, {2, 5, 250, 55, 255, 106}, {2, 4, 250, 55, 255, 106}, {0, 4, 333, 218, 403, 238}, {0, 4, 473, 194, 483, 209}, {0, 5, 473, 194, 483, 209}, {0, 4, 485, 194, 495, 209}, {0, 5, 485, 194, 495, 209}, {2, 4, 241, 1, 247, 58}, {2, 4, 249, 1, 256, 55}, {0, 4, 465, 1, 501, 28}, {2, 4, 3, 118, 68, 126}, {2, 4, 209, 93, 241, 119}, {0, 4, 438, 217, 460, 237}, {2, 5, 241, 1, 247, 58}, {2, 4, 243, 58, 248, 128}, {2, 5, 243, 58, 248, 128}, {0, 4, 1, 244, 352, 251}, {3, 4, 0, 0, 32, 32}
};
static const PsExtra ctop_extra[76] = {
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,2}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,187,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,204,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,204,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,121,0,0,0}}, {{0,0,0,0},{0,0,360,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,103,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}
};
static const PsFill ctop_fill[12] = {
    {14, 0, 2, {0}, {2, 1, 22, 23}, FILL_INK|FILL_REL, {0, 0, 0}},
    {15, 0, 3, {0}, {2, 1, 22, 23}, FILL_INK|FILL_REL, {0, 0, 0}},
    {16, 0, 4, {0}, {2, 1, 22, 23}, FILL_INK|FILL_REL, {0, 0, 0}},
    {17, 0, 5, {0}, {2, 1, 22, 23}, FILL_INK|FILL_REL, {0, 0, 0}},
    {18, 0, 6, {0}, {2, 1, 22, 23}, FILL_INK|FILL_REL, {0, 0, 0}},
    {19, 0, 7, {0}, {2, 1, 22, 23}, FILL_INK|FILL_REL, {0, 0, 0}},
    {20, 0, 8, {0}, {2, 1, 22, 23}, FILL_INK|FILL_REL, {0, 0, 0}},
    {21, 0, 9, {0}, {2, 1, 22, 23}, FILL_INK|FILL_REL, {0, 0, 0}},
    {22, 0, 10, {0}, {2, 1, 22, 23}, FILL_INK|FILL_REL, {0, 0, 0}},
    {23, 0, 11, {0}, {2, 1, 22, 23}, FILL_INK|FILL_REL, {0, 0, 0}},
    {24, 0, 12, {0}, {0, 14, 12, 24}, FILL_FIT|FILL_REL, {0, 0, 0}},
    {25, 0, 1, {0}, {0}, FILL_FIT, {0, 0, 0}},
};
static int build_ctop(const uint8_t *camp_sheet, size_t camp_size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    GoldSpr gold;
    if (!camp_sheet || gspr_open(camp_sheet, camp_size, &gold)) return refuse(reason, capacity, "camp money glyphs: Golden's c_main01x2.spr is not an SPR0");
    return build_ps2_spr(ctop_tex, 4, ctop_spr, ctop_extra, 76, ctop_fill, sizeof ctop_fill / sizeof ctop_fill[0], &gold, 1, NULL, 0, NULL, out, out_size, NULL, reason, capacity);
}
/* ---- INIT/CAMP.BIN's fld_01.spr: the field HUD (date, weekday, time of day, weather) ---------------------------------------------------------------
 * The PS2 field draws its date/time HUD from init/fld_01.spr (11 textures, 38 sprites). Golden's camp sheet (c_main01x2.spr) carries the same pieces under the same developer names (sprite names are in the
 * SPR0 records: the weekday words `◆SUN◆`.., the digits `●0●`.. and `●/●`, the time-of-day words `時間帯◆朝`.., the weather icons `fld_sunny`/`fld_cloudy`/`fld_rainy`/`fld_snow`, the icon base `fld_base`, the
 * rainbow `fld_Stripe`), so each PS2 slot is filled from the Golden sprite of the same role (table shapes: the owner's disc); the icons are drawn in the PS2 icon yellow (Golden's white silhouettes are tinted by vertex colour). The date plate's end cap (7) is a plain
 * rounded cap (Golden's 下地fld bars are another shape). Left clear: the gradient plate (37); fog (36) has no Golden icon, the cloudy one stands in. Labelled deviation: the PS2 layout draws the pieces. */
static const PsTex fld_tex[11] = {
    {128, 64, 4, 1}, {64, 64, 4, 0}, {128, 256, 4, 0}, {128, 128, 4, 0}, {128, 128, 4, 0}, {128, 64, 4, 0}, {64, 64, 4, 0}, {64, 64, 4, 0}, {64, 64, 4, 0}, {64, 64, 4, 0}, {64, 64, 4, 0}
};
static const PsSpr fld_spr[38] = {
    {0, 4, 46, 31, 90, 45}, {0, 4, 1, 1, 45, 15}, {0, 4, 1, 16, 45, 30}, {0, 4, 1, 31, 45, 45}, {0, 4, 1, 46, 45, 60}, {0, 4, 46, 2, 90, 16}, {0, 4, 46, 16, 90, 30}, {0, 4, 91, 1, 104, 15}, {0, 5, 91, 1, 104, 15}, {0, 4, 110, 1, 124, 15}, {0, 4, 91, 16, 105, 30}, {0, 4, 110, 16, 124, 30}, {0, 4, 91, 31, 105, 45}, {0, 4, 110, 31, 124, 45}, {0, 4, 46, 46, 60, 60}, {0, 4, 61, 46, 75, 60}, {0, 4, 76, 46, 90, 60}, {0, 4, 91, 46, 105, 60}, {0, 4, 110, 46, 124, 60}, {5, 4, 93, 1, 103, 15}, {2, 4, 1, 4, 128, 32}, {2, 4, 2, 40, 88, 68}, {2, 4, 1, 79, 108, 103}, {2, 4, 2, 143, 104, 167}, {2, 4, 2, 206, 125, 230}, {2, 4, 1, 111, 82, 139}, {2, 4, 3, 172, 86, 200}, {5, 4, 1, 31, 124, 57}, {5, 4, 1, 2, 86, 30}, {3, 4, 1, 1, 127, 127}, {4, 4, 1, 1, 127, 127}, {1, 4, 1, 1, 42, 43}, {6, 4, 1, 1, 42, 43}, {7, 4, 1, 1, 42, 43}, {8, 4, 1, 1, 42, 43}, {9, 4, 1, 1, 42, 43}, {10, 4, 1, 1, 42, 43}, {0, 12, 0, 0, 66, 66}
};
static const PsExtra fld_extra[38] = {
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,119,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,4294967211u,0}}, {{0,0,0,0},{0,0,0,0,4294967253u,0}}, {{0,0,0,0},{0,0,0,0,4294967233u,0}}, {{0,0,0,0},{0,0,0,0,4294967240u,0}}, {{0,0,0,0},{0,0,0,0,4294967217u,0}}, {{0,0,0,0},{0,0,0,0,4294967259u,0}}, {{0,0,0,0},{0,0,0,0,4294967256u,0}}, {{0,0,0,0},{0,0,0,0,4294967217u,0}}, {{0,0,0,0},{0,0,0,0,4294967256u,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{1786314496u,1786314496u,1786314624u,1786314624u},{1,0,0,0,0,0}}
};
/* Golden sprite indices of c_main01x2.spr (names in the SPR0 records): weekdays 170..176 (SUN..SAT), digits 227..236 and the slash 237, time words 208 Morning, 209 Early Morning, 210 Afternoon, 211 Lunchtime,
 * 212 Evening, 213 After School, 214 Daytime, icon base 259, sunny 260, cloudy 261, rainy 262, snow 264, rainbow 255 / 256. */
static const PsFill fld_fill[] = {
    {0, 0, 170, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {1, 0, 171, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {2, 0, 172, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {3, 0, 173, {0}, {0}, FILL_NATIVE, {0, 0, 0}},
    {4, 0, 174, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {5, 0, 175, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {6, 0, 176, {0}, {0}, FILL_NATIVE, {0, 0, 0}},
    {9, 0, 227, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {10, 0, 228, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {11, 0, 229, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {12, 0, 230, {0}, {0}, FILL_NATIVE, {0, 0, 0}},
    {13, 0, 231, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {14, 0, 232, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {15, 0, 233, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {16, 0, 234, {0}, {0}, FILL_NATIVE, {0, 0, 0}},
    {17, 0, 235, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {18, 0, 236, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {19, 0, 237, {0}, {0}, FILL_NATIVE, {0, 0, 0}},
    {20, 0, 209, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {21, 0, 208, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {22, 0, 211, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {23, 0, 210, {0}, {0}, FILL_NATIVE, {0, 0, 0}},
    {24, 0, 213, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {25, 0, 212, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {26, 0, 214, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {27, 0, 213, {0}, {0}, FILL_NATIVE, {0, 0, 0}},
    {28, 0, 214, {0}, {0}, FILL_NATIVE, {0, 0, 0}},
    {29, 0, 255, {0}, {0}, FILL_FIT, {0, 0, 0}}, {30, 0, 256, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {7, 0, 0, {0}, {0}, FILL_RECT, {255, 255, 255}},
    {31, 0, 259, {0}, {0}, FILL_NATIVE, {0, 0, 0}}, {32, 0, 260, {0}, {0}, FILL_TINT|FILL_NATIVE, {244, 254, 58}}, {33, 0, 262, {0}, {0}, FILL_TINT|FILL_NATIVE, {244, 254, 58}},
    {34, 0, 261, {0}, {0}, FILL_TINT|FILL_NATIVE, {244, 254, 58}}, {35, 0, 264, {0}, {0}, FILL_TINT|FILL_NATIVE, {244, 254, 58}}, {36, 0, 261, {0}, {0}, FILL_TINT|FILL_NATIVE, {244, 254, 58}},
};
static int build_fld(const uint8_t *camp_sheet, size_t camp_size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    GoldSpr gold;
    if (!camp_sheet || gspr_open(camp_sheet, camp_size, &gold)) return refuse(reason, capacity, "field HUD: Golden's c_main01x2.spr is not an SPR0");
    return build_ps2_spr(fld_tex, 11, fld_spr, fld_extra, 38, fld_fill, sizeof fld_fill / sizeof fld_fill[0], &gold, 1, NULL, 0, NULL, out, out_size, NULL, reason, capacity);
}
int p4_golden_init_camp_to_ps2(const uint8_t *camp_sheet, size_t camp_size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    static const char *const names[6] = {"c_equip_01.spr", "c_equip_help_02.spr", "c_tittle_01.spr", "c_top_01.spr", "fld_01.spr", "noiz.spr"};
    static const unsigned shapes[6][2] = {{6, 98}, {21, 208}, {3, 33}, {4, 76}, {11, 38}, {1, 4}};
    Piece pieces[6];
    uint8_t *made[6] = {0};
    int result = -1;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    for (unsigned i = 0; i < 6; ++i) {
        size_t n = 0;
        if (i == 3) { if (build_ctop(camp_sheet, camp_size, made + i, &n, reason, capacity)) goto done; }
        else if (i == 4) { if (build_fld(camp_sheet, camp_size, made + i, &n, reason, capacity)) goto done; }
        else made[i] = blank_spr(shapes[i][0], shapes[i][1], &n);
        if (!made[i]) { refuse(reason, capacity, "out of memory"); goto done; }
        pieces[i] = (Piece){names[i], made[i], n};
    }
    result = write_archive(pieces, 6, out, out_size, reason, capacity);
done:
    for (unsigned i = 0; i < 6; ++i) free(made[i]);
    return result;
}
/* ---- Daidara's sprites ----------------------------------------------------------------------------------------------------------------------------
 * FACILITY/METAL_001.SPR (14 textures, 144 sprites; the equipment shop's logo, plates, bars, stat labels, gems, kanji, captions, prompts and digits): the PS2 tables with each rectangle that holds art filled from
 * Golden's own Daidara sheet (facility/weapon.arc::shop_daidarax2.spr: the brush logo, the rivet bars and stubs, At / Hit / Df / Ev, the octagon, Before / After, the gems, the New Item stamp, the two kanji,
 * the panel), the camp sheet (italic digits, the LB / RB / A / B / X button glyphs), the Shiroku sheet (`Own:`, the triangles) and text of Golden's font (the captions of the PS2 menu: Shop Menu, Buy weapon, Buy armor,
 * Buy accessory, Sell item, Talk, Leave, the three questions, the prompts' words, Metal works). The plates, thin lines, rivets and the Equipped plaque are drawn geometry. Without a Golden counterpart and
 * left clear: the brush stroke (1), the partial logo strips (14..16, 136, 137), the chain circle and arcs (85..87, 91, 92, 67..72), the hammer (77), the pin blocks (74, 75), the dots (122, 123). */
static const PsTex metal_tex[14] = {
    {1024, 1024, 4, 1}, {256, 512, 4, 1}, {256, 128, 4, 0}, {512, 256, 4, 0}, {256, 256, 4, 1}, {512, 256, 4, 1}, {512, 512, 4, 1}, {512, 256, 4, 0}, {512, 128, 4, 1}, {256, 128, 4, 0}, {64, 64, 4, 0}, {64, 64, 4, 0}, {128, 64, 4, 0}, {32, 32, 4, 0}
};
static const PsSpr metal_spr[144] = {
    {3, 4, 2, 13, 316, 204}, {8, 4, 1, 1, 313, 110}, {5, 4, 434, 1, 490, 199}, {3, 4, 2, 205, 133, 251}, {3, 4, 137, 205, 268, 251}, {6, 4, 2, 175, 509, 470}, {6, 4, 2, 2, 509, 173}, {0, 4, 0, 0, 0, 0}, {6, 4, 2, 472, 307, 494}, {6, 6, 2, 472, 307, 494}, {3, 4, 2, 1, 510, 9}, {3, 4, 2, 1, 510, 9}, {3, 12, 0, 0, 300, 219}, {3, 12, 0, 0, 300, 219}, {3, 12, 0, 0, 163, 160}, {3, 12, 0, 0, 100, 160}, {3, 12, 0, 0, 140, 160}, {3, 6, 2, 1, 510, 9}, {3, 6, 2, 1, 510, 9}, {3, 6, 2, 1, 510, 9}, {3, 6, 0, 1, 0, 1}, {6, 4, 308, 472, 320, 480}, {6, 6, 308, 472, 320, 480}, {6, 4, 308, 472, 320, 480}, {6, 6, 308, 472, 320, 480}, {3, 4, 321, 17, 371, 60}, {3, 4, 373, 17, 423, 60}, {3, 4, 319, 64, 368, 107}, {3, 4, 373, 64, 424, 107}, {8, 4, 314, 59, 374, 119}, {8, 4, 375, 59, 510, 78}, {8, 4, 375, 79, 510, 98}, {10, 4, 1, 1, 63, 62}, {11, 4, 1, 1, 63, 62}, {3, 4, 318, 109, 454, 136}, {3, 4, 346, 139, 429, 164}, {3, 4, 317, 168, 405, 204}, {3, 4, 427, 13, 452, 36}, {3, 6, 427, 13, 452, 36}, {3, 4, 469, 13, 486, 172}, {3, 4, 469, 13, 486, 172}, {3, 5, 469, 13, 486, 172}, {3, 4, 492, 25, 508, 118}, {3, 4, 492, 25, 508, 118}, {3, 5, 492, 25, 508, 118}, {3, 4, 492, 25, 508, 118}, {3, 5, 492, 25, 508, 118}, {8, 4, 316, 1, 344, 30}, {8, 4, 344, 1, 372, 30}, {8, 4, 372, 1, 400, 30}, {8, 4, 400, 1, 428, 30}, {8, 4, 428, 1, 456, 30}, {8, 4, 456, 1, 484, 30}, {8, 4, 316, 30, 344, 59}, {8, 4, 344, 30, 372, 59}, {8, 4, 372, 30, 400, 59}, {8, 4, 400, 30, 428, 59}, {4, 4, 0, 0, 0, 0}, {4, 4, 11, 3, 152, 29}, {4, 4, 8, 31, 138, 57}, {4, 4, 18, 59, 128, 86}, {4, 4, 35, 88, 186, 115}, {4, 4, 9, 116, 104, 144}, {4, 4, 33, 145, 86, 171}, {4, 4, 27, 172, 97, 198}, {4, 4, 9, 200, 249, 226}, {0, 4, 0, 0, 0, 0}, {5, 4, 150, 1, 232, 115}, {5, 4, 150, 116, 260, 223}, {5, 4, 233, 1, 317, 45}, {5, 4, 233, 46, 314, 110}, {5, 4, 319, 1, 413, 126}, {5, 4, 261, 127, 379, 213}, {5, 4, 380, 127, 432, 179}, {5, 4, 1, 1, 146, 222}, {5, 12, 0, 0, 349, 100}, {0, 4, 0, 0, 0, 0}, {7, 4, 1, 1, 253, 244}, {7, 4, 254, 1, 459, 105}, {7, 4, 254, 106, 433, 237}, {0, 4, 0, 0, 0, 0}, {9, 4, 10, 5, 183, 40}, {9, 4, 10, 41, 183, 76}, {9, 4, 42, 77, 172, 112}, {0, 4, 0, 0, 0, 0}, {0, 4, 1, 1, 1011, 1014}, {1, 4, 1, 1, 255, 510}, {1, 5, 1, 1, 255, 510}, {0, 4, 0, 0, 0, 0}, {13, 4, 2, 2, 255, 275}, {13, 4, 2, 276, 365, 511}, {13, 4, 255, 1, 485, 111}, {13, 4, 255, 1, 485, 111}, {13, 4, 255, 113, 345, 238}, {13, 4, 347, 113, 421, 243}, {13, 4, 370, 429, 444, 494}, {0, 4, 0, 0, 0, 0}, {4, 4, 207, 2, 218, 42}, {4, 4, 224, 2, 237, 116}, {4, 4, 243, 2, 254, 116}, {4, 4, 189, 2, 204, 47}, {4, 4, 189, 2, 204, 47}, {4, 5, 189, 2, 204, 47}, {0, 4, 0, 0, 0, 0}, {2, 4, 1, 24, 155, 54}, {2, 4, 1, 1, 186, 24}, {2, 4, 1, 83, 103, 109}, {2, 4, 90, 54, 201, 80}, {2, 4, 187, 3, 249, 29}, {2, 4, 1, 54, 89, 80}, {2, 4, 183, 29, 255, 55}, {0, 4, 0, 0, 0, 0}, {2, 4, 105, 81, 131, 103}, {2, 4, 132, 81, 158, 103}, {2, 4, 159, 81, 185, 103}, {2, 4, 186, 81, 212, 103}, {2, 4, 213, 81, 239, 103}, {2, 4, 105, 104, 131, 126}, {2, 4, 132, 104, 158, 126}, {2, 4, 159, 104, 185, 126}, {2, 4, 186, 104, 212, 126}, {2, 4, 213, 104, 239, 126}, {2, 4, 240, 104, 254, 126}, {4, 4, 233, 140, 239, 154}, {0, 4, 0, 0, 0, 0}, {3, 4, 272, 207, 380, 253}, {3, 5, 272, 207, 380, 253}, {0, 4, 0, 0, 0, 0}, {3, 4, 383, 208, 492, 235}, {3, 4, 0, 0, 0, 0}, {4, 4, 6, 226, 174, 251}, {6, 4, 415, 472, 427, 505}, {6, 5, 415, 472, 427, 505}, {0, 4, 0, 0, 0, 0}, {3, 4, 2, 1, 510, 9}, {3, 6, 2, 1, 510, 9}, {3, 12, 0, 0, 100, 162}, {3, 12, 0, 0, 140, 162}, {12, 4, 1, 1, 127, 41}, {0, 4, 0, 0, 0, 0}, {5, 4, 1, 227, 234, 254}, {5, 4, 380, 180, 396, 214}, {5, 5, 380, 180, 396, 214}, {0, 4, 0, 0, 0, 0}
};
static const PsExtra metal_extra[144] = {
    {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,1000,1000,0,0}}, {{0,0,0,0},{0,0,1000,1000,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,368,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,150,0,0,0,0}}, {{0,0,0,0},{0,211,0,0,0,0}}, {{255,255,255,255},{0,0,0,0,0,0}}, {{255,255,255,255},{0,0,0,0,0,0}}, {{255,255,255,255},{0,0,0,0,0,0}}, {{4274467327,4274467327,4274467327,4274467327},{0,0,0,0,0,0}}, {{4274467327,4274467327,4274467327,4274467327},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,300,300,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,141,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,129,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,32,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,499,0,0}}, {{0,0,0,0},{0,0,0,522,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,467,0,0}}, {{0,0,0,0},{0,0,0,478,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,477,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,225,0,0}}, {{4288020735,4288020735,4288020735,4288020735},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,5,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,365,0,0}}, {{0,0,0,0},{0,0,0,81,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,374,0,0}}, {{0,0,0,0},{0,0,0,439,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,4294967294}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,167,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,154,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{4274467327,4274467327,4274467327,4274467327},{0,0,0,0,0,0}}, {{4274467327,4274467327,4274467327,4274467327},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,434,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}, {{0,0,0,0},{0,0,0,0,0,0}}
};
static const PsFill metal_fill[103] = {
    {0, 0, 1, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {12, 0, 1, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {13, 0, 1, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {3, 0, 0, {0}, {0}, FILL_RECT, {255, 255, 255}},
    {3, 0, 0, {0}, {6, 6, 12, 12}, FILL_DISC|FILL_REL, {80, 80, 96}},
    {3, 0, 0, {0}, {119, 6, 125, 12}, FILL_DISC|FILL_REL, {80, 80, 96}},
    {3, 0, 0, {0}, {6, 34, 12, 40}, FILL_DISC|FILL_REL, {80, 80, 96}},
    {3, 0, 0, {0}, {119, 34, 125, 40}, FILL_DISC|FILL_REL, {80, 80, 96}},
    {4, 0, 0, {0}, {0}, FILL_RECT, {255, 255, 255}},
    {4, 0, 0, {0}, {6, 6, 12, 12}, FILL_DISC|FILL_REL, {80, 80, 96}},
    {4, 0, 0, {0}, {119, 6, 125, 12}, FILL_DISC|FILL_REL, {80, 80, 96}},
    {4, 0, 0, {0}, {6, 34, 12, 40}, FILL_DISC|FILL_REL, {80, 80, 96}},
    {4, 0, 0, {0}, {119, 34, 125, 40}, FILL_DISC|FILL_REL, {80, 80, 96}},
    {125, 0, 0, {0}, {0}, FILL_RECT, {255, 255, 255}},
    {125, 0, 0, {0}, {6, 6, 12, 12}, FILL_DISC|FILL_REL, {80, 80, 96}},
    {125, 0, 0, {0}, {96, 6, 102, 12}, FILL_DISC|FILL_REL, {80, 80, 96}},
    {125, 0, 0, {0}, {6, 34, 12, 40}, FILL_DISC|FILL_REL, {80, 80, 96}},
    {125, 0, 0, {0}, {96, 34, 102, 40}, FILL_DISC|FILL_REL, {80, 80, 96}},
    {126, 0, 0, {0}, {0}, FILL_RECT, {255, 255, 255}},
    {126, 0, 0, {0}, {6, 6, 12, 12}, FILL_DISC|FILL_REL, {80, 80, 96}},
    {126, 0, 0, {0}, {96, 6, 102, 12}, FILL_DISC|FILL_REL, {80, 80, 96}},
    {126, 0, 0, {0}, {6, 34, 12, 40}, FILL_DISC|FILL_REL, {80, 80, 96}},
    {126, 0, 0, {0}, {96, 34, 102, 40}, FILL_DISC|FILL_REL, {80, 80, 96}},
    {5, 0, 103, {0}, {0}, 0, {0, 0, 0}},
    {6, 0, 103, {0}, {0}, 0, {0, 0, 0}},
    {8, 0, 69, {0}, {0}, 0, {0, 0, 0}},
    {9, 0, 70, {0}, {0}, 0, {0, 0, 0}},
    {10, 0, 0, {0}, {0}, FILL_RECT, {255, 255, 255}},
    {11, 0, 0, {0}, {0}, FILL_RECT, {255, 255, 255}},
    {17, 0, 0, {0}, {0}, FILL_RECT, {255, 255, 255}},
    {18, 0, 0, {0}, {0}, FILL_RECT, {255, 255, 255}},
    {19, 0, 0, {0}, {0}, FILL_RECT, {255, 255, 255}},
    {134, 0, 0, {0}, {0}, FILL_RECT, {255, 255, 255}},
    {135, 0, 0, {0}, {0}, FILL_RECT, {255, 255, 255}},
    {21, 0, 18, {0}, {0}, 0, {0, 0, 0}},
    {22, 0, 19, {0}, {0}, 0, {0, 0, 0}},
    {23, 0, 20, {0}, {0}, 0, {0, 0, 0}},
    {24, 0, 21, {0}, {0}, 0, {0, 0, 0}},
    {25, 0, 48, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {26, 0, 46, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {27, 0, 49, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {28, 0, 47, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {29, 0, 51, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {30, 0, 32, {0}, {0}, 0, {0, 0, 0}},
    {31, 0, 31, {0}, {0}, 0, {0, 0, 0}},
    {32, 0, 93, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {33, 0, 94, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {36, 2, 9, {0}, {0}, FILL_TINT|FILL_FIT, {255, 255, 255}},
    {37, 2, 39, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {38, 2, 40, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {39, 0, 60, {0}, {0}, 0, {0, 0, 0}},
    {40, 0, 60, {0}, {0}, 0, {0, 0, 0}},
    {41, 0, 60, {0}, {0}, 0, {0, 0, 0}},
    {42, 0, 63, {0}, {0}, 0, {0, 0, 0}},
    {43, 0, 63, {0}, {0}, 0, {0, 0, 0}},
    {44, 0, 63, {0}, {0}, 0, {0, 0, 0}},
    {45, 0, 63, {0}, {0}, 0, {0, 0, 0}},
    {46, 0, 63, {0}, {0}, 0, {0, 0, 0}},
    {47, 1, 2, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {48, 1, 3, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {49, 1, 4, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {50, 1, 5, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {51, 1, 6, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {52, 1, 7, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {53, 1, 8, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {54, 1, 9, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {55, 1, 10, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {56, 1, 11, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {112, 1, 2, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {113, 1, 3, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {114, 1, 4, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {115, 1, 5, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {116, 1, 6, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {117, 1, 7, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {118, 1, 8, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {119, 1, 9, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {120, 1, 10, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {121, 1, 11, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {73, 0, 52, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {78, 0, 89, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {79, 0, 91, {0}, {0}, FILL_FIT, {0, 0, 0}},
    {97, 0, 39, {0}, {0}, 0, {0, 0, 0}},
    {98, 0, 60, {0}, {0}, 0, {0, 0, 0}},
    {99, 0, 60, {0}, {0}, 0, {0, 0, 0}},
    {100, 0, 5, {0}, {0}, 0, {0, 0, 0}},
    {101, 0, 5, {0}, {0}, 0, {0, 0, 0}},
    {102, 0, 5, {0}, {0}, 0, {0, 0, 0}},
    {131, 0, 57, {0}, {0}, 0, {0, 0, 0}},
    {132, 0, 58, {0}, {0}, 0, {0, 0, 0}},
    {141, 0, 54, {0}, {0}, 0, {0, 0, 0}},
    {142, 0, 55, {0}, {0}, 0, {0, 0, 0}},
    {138, 0, 0, {0}, {0}, FILL_RECT, {120, 120, 120}},
    {34, 1, 116, {0}, {112, 2, 136, 26}, FILL_FIT|FILL_REL, {0, 0, 0}},
    {104, 1, 115, {0}, {0, 2, 34, 28}, FILL_FIT|FILL_REL, {0, 0, 0}},
    {104, 1, 116, {0}, {38, 2, 72, 28}, FILL_FIT|FILL_REL, {0, 0, 0}},
    {105, 1, 115, {0}, {0, 0, 34, 23}, FILL_FIT|FILL_REL, {0, 0, 0}},
    {105, 1, 116, {0}, {38, 0, 72, 23}, FILL_FIT|FILL_REL, {0, 0, 0}},
    {106, 1, 114, {0}, {0, 0, 26, 26}, FILL_FIT|FILL_REL, {0, 0, 0}},
    {107, 1, 114, {0}, {0, 0, 26, 26}, FILL_FIT|FILL_REL, {0, 0, 0}},
    {108, 1, 111, {0}, {0, 0, 26, 26}, FILL_FIT|FILL_REL, {0, 0, 0}},
    {109, 1, 112, {0}, {0, 0, 26, 26}, FILL_FIT|FILL_REL, {0, 0, 0}},
    {110, 1, 112, {0}, {0, 0, 26, 26}, FILL_FIT|FILL_REL, {0, 0, 0}},
    {128, 1, 115, {0}, {0, 2, 34, 25}, FILL_FIT|FILL_REL, {0, 0, 0}},
};
static const PsText metal_text[25] = {
    {2, "Metal works", 2, {0}, {255, 255, 255}},
    {58, "Shop Menu", 0, {0}, {255, 255, 255}},
    {59, "Buy weapon", 0, {0}, {255, 255, 255}},
    {60, "Buy armor", 0, {0}, {255, 255, 255}},
    {61, "Buy accessory", 0, {0}, {255, 255, 255}},
    {62, "Sell item", 0, {0}, {255, 255, 255}},
    {63, "Talk", 0, {0}, {255, 255, 255}},
    {64, "Leave", 0, {0}, {255, 255, 255}},
    {65, "Buy whose equipment?", 0, {0}, {255, 255, 255}},
    {81, "Buy which item?", 0, {0}, {240, 255, 32}},
    {82, "Sell which item?", 0, {0}, {240, 255, 32}},
    {83, "How many?", 0, {0}, {240, 255, 32}},
    {34, "Expendables", 0, {0, 0, 108, 27}, {255, 255, 255}},
    {35, "Equipment", 0, {0}, {255, 255, 255}},
    {104, "Switch char", 0, {76, 0, 154, 30}, {255, 255, 255}},
    {105, "Switch list", 0, {76, 0, 185, 23}, {255, 255, 255}},
    {106, "Hide info", 0, {28, 0, 102, 26}, {255, 255, 255}},
    {107, "Show info", 0, {28, 0, 111, 26}, {255, 255, 255}},
    {108, "OK", 0, {28, 0, 62, 26}, {255, 255, 255}},
    {109, "Leave", 0, {28, 0, 88, 26}, {255, 255, 255}},
    {110, "Back", 0, {28, 0, 72, 26}, {255, 255, 255}},
    {128, "Materials", 0, {40, 0, 109, 27}, {255, 255, 255}},
    {130, "Sell all materials", 0, {0}, {255, 255, 255}},
    {140, "There is nothing to sell.", 0, {0}, {255, 255, 255}},
    {138, "Equipped", 0, {10, 4, 116, 36}, {24, 24, 24}},
};
int p4_golden_metal_spr_to_ps2(const uint8_t *const sheets[3], const size_t sizes[3], const uint8_t *font, size_t font_size, uint8_t **out, size_t *out_size, unsigned *filled, char *reason, size_t capacity)
{
    GoldSpr gold[3];
    Fnt fnt;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (filled) *filled = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    for (unsigned i = 0; i < 3; ++i) if (!sheets[i] || gspr_open(sheets[i], sizes[i], gold + i)) return refuse(reason, capacity, "shop sprites: a Golden sheet is not an SPR0");
    if (!font || parse_fnt(font, font_size, &fnt, reason, capacity)) return refuse(reason, capacity, "shop sprites: Golden's font is not usable");
    return build_ps2_spr(metal_tex, 14, metal_spr, metal_extra, 144, metal_fill, sizeof metal_fill / sizeof metal_fill[0], gold, 3, metal_text, sizeof metal_text / sizeof metal_text[0], &fnt, out, out_size, filled, reason, capacity);
}
static const PsTex gattai_tex[1] = {{256, 512, 8, 0}};
static const PsSpr gattai_spr[2] = {{0, 4, 0, 0, 0, 0}, {0, 4, 1, 1, 255, 511}};
static const PsFill gattai_fill[1] = {{1, 0, 1, {216, 32, 876, 1022}, {5, 4, 255, 434}}};
int p4_golden_gattai_to_ps2(const uint8_t *chara_maga, size_t size, uint8_t **out, size_t *out_size, char *reason, size_t capacity)
{
    GoldSpr gold;
    if (out) *out = NULL;
    if (out_size) *out_size = 0;
    if (!out || !out_size) return refuse(reason, capacity, "no output");
    if (gspr_open(chara_maga, size, &gold) || gold.textures != 1 || gold.sprites != 2) return refuse(reason, capacity, "portrait sheet: not the 1-texture / 2-sprite chara_magax2.spr");
    return build_ps2_spr(gattai_tex, 1, gattai_spr, NULL, 2, gattai_fill, 1, &gold, 1, NULL, 0, NULL, out, out_size, NULL, reason, capacity);
}
