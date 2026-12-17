/* Golden's camp screens, native drawing (include/p4pc/golden_camp_ui.h). Original code: the draw-queue plumbing follows golden_difficulty_screen.c. */
#include "p4pc/golden_camp_ui.h"
#include "p4pc/golden_atlas.h"
#include "p4pc/golden_camp_layout.h"
#include "p4pc/golden_font.h"
#include "p4pc/golden_message_native.h"
#include "p4pc/golden_names_native.h"
#include "p4pc/golden_texture.h"
#include "p4pc/game_items_native.h"
#include "p4pc/game_mode.h"
#include "p4pc/gmem.h"
#include "p4pc/guest.h"
#include "p4pc/mod_resources.h"
#include "p4pc/pad_prompt.h"
#include "../pad/pad_sdl.h"
#include "golden_cpk_vfs.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern uint8_t *PrimAllocQueueNode(void);
extern void PrimAppendNode(uint8_t *queue, uint8_t *node);
extern int32_t datGetMoney(void);
extern void sdkSndStartStream(int32_t, int32_t, int32_t, int32_t);
extern int32_t titleSelectSlot(uint8_t *menu, int32_t selection);
extern int frFontExDrawTextDeferredWithCharWidth(float x, float y, float depth, int color, signed char mode, int font, const char *text, int flags,
    int unused, void *queue, int spacing);
extern uint32_t datGetItemNameId(int16_t item);
extern void fclMesWindowDrawItemCategory(float depth, int16_t item, int32_t x, int32_t y, int32_t color, int32_t font, int32_t mode);
extern uint32_t datEntryGetFlags(int16_t item);
extern uint32_t datPersonaNamePart1(int16_t unit);   /* the given name (the retail plate shows "Yu", not the full name) */
extern uint32_t datPersonaNamePart0(int16_t unit);   /* the family name: the status page shows "Yosuke Hanamura" (Part1 + Part0) */
extern uint16_t datGetPersonaIdByUnit(int16_t unit);
extern uint8_t datPersonaGetArcana(uint16_t persona);
extern const uint8_t *datPersonaGetRecord(uint16_t unit);   /* DatPersonaRecord *: id +2, level +4 */
extern const uint8_t *datPersonaGetRow(uint16_t persona);   /* the persona's static table row: its name from byte 0 */
extern int32_t datGetExperienceToNextLevel(int16_t unit);
extern void shdPersonaFillStatusBlock(const uint8_t *record, uint8_t *status, int32_t stat_mode);   /* PersonaRenderRecord (decomp/src/shdPersona.c): id +2, level +4, stats +7, affinities +20 (7 words), next exp +56 */
extern uint32_t datCalcGetHpById(int16_t), datCalcGetSpById(int16_t), datCalcMaxHpById(int16_t), datCalcMaxSpById(int16_t);
extern int32_t datCalcGetLevelById(int16_t);
extern uint8_t *func_00243840(int32_t);        /* a skill's name (overrides/00243840.c datCalcGetIdRecord: the host pointer of its string) */
extern int32_t cmpSkillElementLabelId(uint16_t);
extern int16_t datGetEquippedItemByUnit(int16_t unit, int16_t slot);
extern int32_t datIdBand(int16_t item);
extern uint16_t datEntryGetPrimaryValue(int16_t item), datEntryGetSecondaryValue(int16_t item), datEntryGetMiddleBandValue(int16_t item), datEntryGetLastBandValue(int16_t item);
extern uint16_t datItemValue(int16_t item);
extern int32_t fclMesWindowDrawTableItem(int32_t item, float x, float y, float depth, int32_t color, int32_t font, int32_t mode, int32_t table);

#define QUEUE(index) (0x00793e80u + (index) * 0x30u)
enum { COMMANDS = 768, SHEET_SPRITES = 1200, FONT_SPR0 = 1010, FONT_GLYPHS = 95, FONT = 1, TEXT_SLOTS = 64, TEXT_BYTES = 48 };
#define FONT_SCALE 0x007645a0u
/* The sprites the camp screens draw (indices of c_main01x2.spr); loaded once, the first time a camp screen opens. */
static const uint16_t wanted[] = {
    1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 111, 112, 113, 114, 115, 116, 127, 128, 162, 301, 302, 303, 304, 305, 306, 307, 136, 141, 142, 552, 553, 533, 547, 548, 549, 557, 558, 559, 561, 562, 564, 565, 567, 554, 555, 308, 330, 331, 377, 378, 379, 380, 381, 328, 433, 434, 435, 436, 458, 459,
    267, 268, 269, 270, 271, 272, 273, 274, 275, 278, 279, 280, 281, 282, 283, 284, 285, 287, 288, 289, 290, 291, 292, 293, 294,
};
/* keyboard.spr sprites the footer can use: arrows, Tab, Shift, Enter, Backspace, Space, the blank plate, Caps, the Ctrl keys */
static const uint8_t key_wanted[] = {1, 2, 3, 4, 7, 8, 9, 10, 13, 16, 28, 29, 33, 34};
typedef struct Sprite { uint32_t token; uint16_t w, h; } Sprite;
typedef struct DrawCommand { uint32_t token; float x, y, depth, sx, sy; uint32_t rgba; } DrawCommand;
static struct {
    int state;                        /* 0 not tried, 1 ready, -1 failed */
    P4Resources *resources;
    uint32_t white;
    Sprite sprite[SHEET_SPRITES];
    DrawCommand commands[COMMANDS];
    unsigned next;
    unsigned text_next;               /* the next slot of the text arena's ring */
    uint8_t glyph_left[FONT_GLYPHS], glyph_right[FONT_GLYPHS];   /* the ink span of ASCII glyph g (code - 0x20) in its 64 x 64 cell; sprite FONT_SPR0 + g is that span at half size */
    int font_ready;                   /* Golden's own font (font0.fnt) is loaded: names are drawn with it */
    int quest;                        /* Golden's Quest row is focused (the PS2 selection stays on the row above) */
    int last_row, tween_frame, tween_dir;   /* the displayed selection, and the three-frame drop-in of a newly selected row */
} ui;
static uint32_t text_arena;           /* guest ring of TEXT_SLOTS strings the deferred font draws read (port-owned: never freed) */
static const P4CampQuad *help_quad;     /* the help quad being drawn while help_queued */
static int help_order;
static int help_queued;               /* set while the Show Info card's help text is being queued (p4_golden_camp_help_queue) */
static int (*quest_handler)(void);
uint8_t *p4_golden_camp_help_queue(void) { return help_queued ? P4_G2H(QUEUE(0xd7)) : NULL; }

static void draw_command(uint8_t *payload, int32_t index)
{
    const DrawCommand c = ui.commands[(unsigned)index % COMMANDS];
    (void)payload;
    if (p4_resources_pin(c.token)) return;
    p4_resources_draw(c.token, c.x, c.y, c.depth, c.rgba, c.sx, c.sy);
    p4_resources_release(c.token);
}
static void queue_image(uint32_t token, float x, float y, float depth, uint32_t rgba, float sx, float sy)
{
    uint8_t *node = PrimAllocQueueNode();
    unsigned index;
    uint32_t address;
    if (!node || !token) return;
    index = ui.next++ % COMMANDS;
    ui.commands[index] = (DrawCommand){token, x, y, depth, sx, sy, rgba};
    address = P4_H2G(node);
    P4_G32(address + 8u) = p4_fn_h2g_sig(draw_command, "vpi");
    P4_G32(address + 12u) = 0;
    P4_G32(address + 16u) = index;
    P4_G32(address + 20u) = 0;
    P4_G32(address + 24u) = 0;
    PrimAppendNode(P4_G2H(QUEUE(0xd7)), node);
}
static int add_image(const char *name, const uint8_t *rgba, uint32_t width, uint32_t height, uint32_t *token)
{
    P4ContentSource source;
    char key[96];
    memset(&source, 0, sizeof source);
    source.origin = P4_TEXTURE_OVERRIDE;
    source.rank = P4_CONTENT_RANK_GOLDEN_CACHE;
    snprintf(source.provider, sizeof source.provider, "golden.camp");
    snprintf(source.key, sizeof source.key, "golden-camp::%s", name);
    snprintf(key, sizeof key, "golden.camp:%s", name);
    return p4_resources_image(ui.resources, "golden.camp", key, &source, rgba, (size_t)width * height * 4u, width, height, 1, token);
}
static void release_assets(void)
{
    if (ui.resources) p4_resources_retire(ui.resources);
    memset(&ui, 0, sizeof ui);
    ui.state = -1;
}
/* One sprite of a sheet, cropped to physical texels, as a resource image under `id` (index into ui.sprite). */
static int add_sprite(const P4GoldenAtlas *atlas, unsigned index, unsigned id, uint8_t **crop)
{
    P4GoldenSprite sprite;
    char name[16];
    uint32_t w, h;
    if (id >= SHEET_SPRITES || p4_golden_atlas_sprite(atlas, (int)index, &sprite) || sprite.x1 <= sprite.x0 || sprite.y1 <= sprite.y0) return -1;
    w = (uint32_t)(sprite.x1 - sprite.x0); h = (uint32_t)(sprite.y1 - sprite.y0);   /* physical texels: twice the reference size */
    free(*crop);
    *crop = malloc((size_t)w * h * 4u);
    if (!*crop || p4_golden_atlas_crop(atlas, (int)index, *crop, (size_t)w * h * 4u)) return -1;
    snprintf(name, sizeof name, "s%u", id);
    if (add_image(name, *crop, w, h, &ui.sprite[id].token)) return -1;
    ui.sprite[id].w = (uint16_t)w; ui.sprite[id].h = (uint16_t)h;
    return 0;
}
/* The footer captions are turned 30 degrees counter-clockwise (Golden draws them rotated; the resource draw has no rotation, so the turned image is built once). */
static int add_turned(const P4GoldenAtlas *atlas, unsigned index, unsigned id, float degrees, uint8_t **crop)
{
    P4GoldenSprite sprite;
    uint8_t *turned;
    char name[16];
    int w, h, ow, oh, rc;
    if (p4_golden_atlas_sprite(atlas, (int)index, &sprite) || sprite.x1 <= sprite.x0 || sprite.y1 <= sprite.y0) return -1;
    w = sprite.x1 - sprite.x0; h = sprite.y1 - sprite.y0;
    free(*crop);
    *crop = malloc((size_t)w * (size_t)h * 4u);
    if (!*crop || p4_golden_atlas_crop(atlas, (int)index, *crop, (size_t)w * (size_t)h * 4u)) return -1;
    p4_golden_camp_rotated_size(w, h, degrees, &ow, &oh);
    turned = malloc((size_t)ow * (size_t)oh * 4u);
    if (!turned) return -1;
    p4_golden_camp_rotate_rgba(*crop, w, h, degrees, turned, ow, oh);
    snprintf(name, sizeof name, "t%u", id);
    rc = add_image(name, turned, (uint32_t)ow, (uint32_t)oh, &ui.sprite[id].token);
    free(turned);
    if (rc) return -1;
    ui.sprite[id].w = (uint16_t)ow; ui.sprite[id].h = (uint16_t)oh;
    return 0;
}
static int load_assets(void)
{
    static const uint8_t white[4] = {255, 255, 255, 255};
    uint8_t *bytes = NULL, *keys = NULL, *crop = NULL;
    size_t size = 0, key_size = 0;
    P4GoldenAtlas atlas, key_atlas;
    memset(&atlas, 0, sizeof atlas);
    memset(&key_atlas, 0, sizeof key_atlas);
    ui.state = -1;
    if (p4_golden_vfs_read_member("init_free.bin/init/camp.arc/c_main01x2.spr", &bytes, &size) || p4_golden_atlas_open(bytes, size, &atlas)) { fprintf(stderr, "Golden camp: the sheet failed at line %d%c", __LINE__, 10); goto fail; }
    ui.resources = p4_resources_create(64u << 20);
    if (!ui.resources || add_image("white", white, 1, 1, &ui.white)) { fprintf(stderr, "Golden camp: the sheet failed at line %d%c", __LINE__, 10); goto fail; }
    for (unsigned i = 0; i < sizeof wanted / sizeof wanted[0]; ++i)
        if (add_sprite(&atlas, wanted[i], wanted[i], &crop)) { fprintf(stderr, "Golden camp: sprite %u of the camp sheet did not load%c", (unsigned)wanted[i], 10); { fprintf(stderr, "Golden camp: the sheet failed at line %d%c", __LINE__, 10); goto fail; } }
    if (add_turned(&atlas, 127, P4_CAMP_SPR_OK, 30.0f, &crop) || add_turned(&atlas, 128, P4_CAMP_SPR_BACK, 30.0f, &crop)) { fprintf(stderr, "Golden camp: the sheet failed at line %d%c", __LINE__, 10); goto fail; }
    if (add_turned(&atlas, 143, P4_CAMP_SPR_SWITCH, 30.0f, &crop) || add_turned(&atlas, 132, P4_CAMP_SPR_SHOW, 30.0f, &crop) || add_turned(&atlas, 144, P4_CAMP_SPR_USE, 30.0f, &crop) ||
        add_turned(&atlas, 131, P4_CAMP_SPR_HIDE, 30.0f, &crop) ||
        add_turned(&atlas, 136, P4_CAMP_SPR_SWITCHCHAR, 30.0f, &crop) || add_turned(&atlas, 137, P4_CAMP_SPR_EQUIP, 30.0f, &crop)) { fprintf(stderr, "Golden camp: the sheet failed at line %d%c", __LINE__, 10); goto fail; }
    if (add_turned(&atlas, 130, P4_CAMP_SPR_DISMISS, 30.0f, &crop) || add_turned(&atlas, 141, P4_CAMP_SPR_PSTATUS, 30.0f, &crop) || add_turned(&atlas, 140, P4_CAMP_SPR_ASSIGN, 30.0f, &crop)) { fprintf(stderr, "Golden camp: the sheet failed at line %d%c", __LINE__, 10); goto fail; }
    if (add_turned(&atlas, 148, P4_CAMP_SPR_DETAILS, 30.0f, &crop)) { fprintf(stderr, "Golden camp: the sheet failed at line %d%c", __LINE__, 10); goto fail; }
    if (add_turned(&atlas, 304, P4_CAMP_SPR_PLV, 14.5f, &crop)) { fprintf(stderr, "Golden camp: the sheet failed at line %d%c", __LINE__, 10); goto fail; }
    /* the item kind icons (the sprites p4_golden_item_sprite answers with) */
    for (unsigned i = 0x33; i <= 0x6c; ++i) add_sprite(&atlas, i, i, &crop);       /* a gap of the sheet (an empty sprite) stays unloaded: nothing is drawn for it */
    for (unsigned i = 0x251; i <= 0x253; ++i) add_sprite(&atlas, i, i, &crop);
    /* the keyboard key plates (keyboard.spr): the Space plate with its label, and a blank plate for any other key */
    if (p4_golden_vfs_read_member("init_free.bin/init/camp.arc/keyboard.spr", &keys, &key_size) || p4_golden_atlas_open(keys, key_size, &key_atlas)) { fprintf(stderr, "Golden camp: the sheet failed at line %d%c", __LINE__, 10); goto fail; }
    for (unsigned i = 0; i < sizeof key_wanted / sizeof key_wanted[0]; ++i)
        if (add_sprite(&key_atlas, key_wanted[i], P4_CAMP_SPR_KB0 + key_wanted[i], &crop)) { fprintf(stderr, "Golden camp: the sheet failed at line %d%c", __LINE__, 10); goto fail; }
    /* the key-name glyphs (built in: the game font cannot draw a letter small enough for a key plate) */
    for (int g = 0; g < P4_CAMP_GLYPHS; ++g) {
        static uint8_t glyph[P4_CAMP_GLYPH_W * P4_CAMP_GLYPH_H * 4];
        char name[16];
        p4_golden_camp_glyph_rgba(g, glyph);
        snprintf(name, sizeof name, "g%d", g);
        if (add_image(name, glyph, P4_CAMP_GLYPH_W, P4_CAMP_GLYPH_H, &ui.sprite[P4_CAMP_SPR_GLYPH0 + g].token)) { fprintf(stderr, "Golden camp: the sheet failed at line %d%c", __LINE__, 10); goto fail; }
        ui.sprite[P4_CAMP_SPR_GLYPH0 + g].w = P4_CAMP_GLYPH_W; ui.sprite[P4_CAMP_SPR_GLYPH0 + g].h = P4_CAMP_GLYPH_H;
    }
    /* Golden's own font (system/font/font0.fnt, 64 x 64 cells): every ASCII glyph as a white image whose alpha is the glyph's 4-bit coverage, halved by a box filter */
    {
        uint8_t *fnt = NULL;
        size_t fnt_size = 0;
        P4GoldenFont font;
        if (!p4_golden_vfs_read_member("init.bin/system/font/font0.fnt", &fnt, &fnt_size) && !p4_golden_font_open(fnt, fnt_size, &font) && font.width == 64 && font.height == 64) {
            int ok = 1;
            for (int g = 0; g < FONT_GLYPHS && ok; ++g) {
                uint8_t packed[P4_GOLDEN_FONT_BITMAP_MAX];
                int l, r;
                if (p4_golden_font_metrics(&font, (uint16_t)g, &l, &r) || p4_golden_font_glyph(&font, (uint16_t)g, packed, sizeof packed)) { ok = 0; break; }
                ui.glyph_left[g] = (uint8_t)l; ui.glyph_right[g] = (uint8_t)r;
                if (g > 0 && r > l) {
                    const int gw = r - l, tw = (gw + 1) / 2, th = 32;
                    uint8_t *px = calloc((size_t)tw * th * 4u, 1);
                    char name[16];
                    if (!px) { ok = 0; break; }
                    for (int y = 0; y < th; ++y) for (int x = 0; x < tw; ++x) {
                        unsigned sum = 0, n = 0;
                        for (int j = 0; j < 2; ++j) for (int i = 0; i < 2; ++i) {
                            const int sx = l + 2 * x + i, sy = 2 * y + j;
                            unsigned idx, v;
                            if (sx >= r) continue;
                            idx = (unsigned)sy * 64u + (unsigned)sx;
                            v = (idx & 1) ? (unsigned)(packed[idx / 2] >> 4) : (unsigned)(packed[idx / 2] & 15);
                            sum += v > 1 ? (v - 1) * 255u / 14u : 0u; ++n;
                        }
                        { uint8_t *o = px + ((size_t)y * tw + x) * 4u; o[0] = o[1] = o[2] = 255; o[3] = (uint8_t)(n ? sum / n : 0); }
                    }
                    snprintf(name, sizeof name, "f%d", g);
                    if (add_image(name, px, (uint32_t)tw, (uint32_t)th, &ui.sprite[FONT_SPR0 + g].token)) ok = 0;
                    ui.sprite[FONT_SPR0 + g].w = (uint16_t)tw; ui.sprite[FONT_SPR0 + g].h = th;
                    free(px);
                }
            }
            ui.font_ready = ok;
            if (!ok) fprintf(stderr, "Golden camp: font0.fnt did not convert, the PS2 font draws the names%c", 10);
        }
        free(fnt);
    }
    if (p4_resources_freeze(ui.resources, 1)) { fprintf(stderr, "Golden camp: the sheet failed at line %d%c", __LINE__, 10); goto fail; }
    ui.last_row = -1; ui.tween_frame = 3;
    free(crop); p4_golden_atlas_free(&atlas); p4_golden_atlas_free(&key_atlas); free(bytes); free(keys);
    ui.state = 1;
    return 0;
fail:
    fprintf(stderr, "Golden camp: the camp sheet could not be loaded, the PS2 camp draw runs%c", 10);
    free(crop); p4_golden_atlas_free(&atlas); p4_golden_atlas_free(&key_atlas); free(bytes); free(keys);
    release_assets();
    return -1;
}
/* Golden's reference space is 960 x 540; the port's canvas is 640 x 448 (scaled 2/3, centred vertically: the difficulty screen's convention). */
static float cx(float x) { return x * (640.0f / 960.0f); }
static float cy(float y) { return 44.0f + y * (640.0f / 960.0f); }
static float name_tune[3] = {0.83f, -15.0f, -10.0f};   /* the game font's scale and offset (reference pixels) for the item names; P4PC_GOLDEN_NAME_TUNE="scale,dx,dy" while calibrating */
/* Golden's text in its own font: the 64 x 64 cell is drawn at FONT_K (0.417) reference pixels per texel (measured on retail: "Soul Drop" is 136 pixels wide at x 450), the cell's top edge at y, glyph
 * g advancing by (right - left + 1) cells, a space by its metrics (the same rule as the PS2 font conversion). Returns 0 for a string with a character outside ASCII (the PS2 font draws it). */
static int golden_text(const P4CampQuad *q, int order)
{
    const float k = 0.417f * (q->w > 0 ? q->w : 1.0f), track = q->h > 0 ? q->h : 1.0f;   /* h = the advance multiplier (1 unless a screen sets it) */
    float pen = q->x;                  /* a glyph's cropped bitmap is drawn AT the pen, which advances by p4_golden_camp_glyph_advance */
    const uint32_t rgba = (uint32_t)q->r | (uint32_t)q->g << 8 | (uint32_t)q->b << 16 | (uint32_t)q->a << 24;
    for (const char *c = q->text; *c; ++c) if ((unsigned char)*c < 0x20 || (unsigned char)*c > 0x7e) return 0;
    if (q->centred) {                  /* x is the centre of the string's advance box */
        float width = 0.0f;
        for (const char *c = q->text; *c; ++c) {
            const int g = *c - 0x20, l = ui.glyph_left[g], r = ui.glyph_right[g];
            width += p4_golden_camp_glyph_advance(*c, l, r, k, track);
        }
        pen -= width * 0.5f;
    }
    for (const char *c = q->text; *c; ++c) {
        const int g = *c - 0x20, l = ui.glyph_left[g], r = ui.glyph_right[g];
        if (*c != ' ' && r > l && ui.sprite[FONT_SPR0 + g].token) {
            const Sprite *s = &ui.sprite[FONT_SPR0 + g];
            queue_image(s->token, cx(pen), cy(q->y), 58600.0f - (float)order, rgba, (float)(r - l) * k * (640.0f / 960.0f) / (float)s->w, 32.0f * 2.0f * k * (640.0f / 960.0f) / (float)s->h);
        }
        pen += p4_golden_camp_glyph_advance(*c, l, r, k, track);
    }
    return 1;
}
/* A token stream (a Golden help text) in Golden's own font at (x, y) reference pixels: lines break at a newline token or at the first space past `wrap` pixels, controls are skipped. */
static void golden_stream(P4GoldenText text, float x, float y, float wrap, uint32_t rgba, int order)
{
    const float k = 0.417f, pitch = 35.0f;
    float pen = x, line = y;
    P4GoldenToken t;
    for (int guard = 0; guard < 600 && !p4_golden_text_next(&text, &t) && t.kind != P4_GOLDEN_END; ++guard) {
        int g, l, r;
        if (t.kind == P4_GOLDEN_NEWLINE) { pen = x; line += pitch; continue; }
        if (t.kind != P4_GOLDEN_GLYPH || t.scalar < 0x20 || t.scalar > 0x7e) continue;
        g = (int)t.scalar - 0x20; l = ui.glyph_left[g]; r = ui.glyph_right[g];
        if (t.scalar == 0x20 && pen - x > wrap) { pen = x; line += pitch; continue; }
        if (t.scalar != 0x20 && r > l && ui.sprite[FONT_SPR0 + g].token) {
            const Sprite *s = &ui.sprite[FONT_SPR0 + g];
            queue_image(s->token, cx(pen), cy(line), 58600.0f - (float)order, rgba, (float)(r - l) * k * (640.0f / 960.0f) / (float)s->w, 32.0f * 2.0f * k * (640.0f / 960.0f) / (float)s->h);
        }
        pen += p4_golden_camp_glyph_advance((int)t.scalar, l, r, k, 0.96f);      /* the help text is set 4% tighter than the names (retail: "Restores 100HP to an" is 298 pixels) */
    }
}
/* itfMesWindowQueueEntry's hook (config/mirror_fixes.txt): while the camp card queues an item's help, draw it natively; 0 = the PS2 window draws it. */
int p4_golden_camp_help_capture(const uint8_t *record, int32_t index)
{
    P4GoldenText text;
    if (!help_queued || !help_quad || !ui.font_ready || p4_golden_message_native_peek(record, index, &text)) return 0;
    golden_stream(text, help_quad->x, help_quad->y, 380.0f, (uint32_t)help_quad->r | (uint32_t)help_quad->g << 8 | (uint32_t)help_quad->b << 16 | (uint32_t)help_quad->a << 24, help_order);
    return 1;
}
/* The camp busts (data.cpk camp/bustup/c_cha0Na.tmx, 1024 x 1024 RGBA: the player's own Golden files, read when a screen first shows the character): box-filtered to 512 x 512 and published as a resource of their own. */
static struct { P4Resources *res; uint32_t token; int state; } busts[P4_CAMP_STATUS_MEMBERS];
static uint32_t bust_token(int index)
{
    char key[64];
    unsigned char *bytes = NULL;
    size_t size = 0;
    P4GoldenTexture tex;
    uint8_t *half = NULL;
    P4ContentSource source;
    if (index < 0 || index >= P4_CAMP_STATUS_MEMBERS) return 0;
    if (busts[index].state) return busts[index].state > 0 ? busts[index].token : 0;
    busts[index].state = -1;
    memset(&tex, 0, sizeof tex);
    snprintf(key, sizeof key, "camp/bustup/c_cha%02da.tmx", index + 1);
    if (p4_golden_vfs_read_member(key, &bytes, &size)) { fprintf(stderr, "Golden camp: %s did not load (no portrait)%c", key, 10); return 0; }
    if (p4_golden_texture_decode(bytes, size, &tex) || tex.level_count < 1 || tex.levels[0].width != 1024 || tex.levels[0].height != 1024) { free(bytes); fprintf(stderr, "Golden camp: %s is not a 1024 x 1024 texture%c", key, 10); p4_golden_texture_free(&tex); return 0; }
    free(bytes);
    half = malloc(512u * 512u * 4u);
    if (half) {
        const uint8_t *src = tex.levels[0].rgba;
        for (unsigned y = 0; y < 512; ++y) for (unsigned x = 0; x < 512; ++x) {
            unsigned a = 0, c[3] = {0, 0, 0};
            for (unsigned j = 0; j < 2; ++j) for (unsigned i = 0; i < 2; ++i) {
                const uint8_t *p = src + ((size_t)(2 * y + j) * 1024u + 2 * x + i) * 4u;
                a += p[3]; c[0] += (unsigned)p[0] * p[3]; c[1] += (unsigned)p[1] * p[3]; c[2] += (unsigned)p[2] * p[3];
            }
            {
                uint8_t *o = half + ((size_t)y * 512u + x) * 4u;
                o[0] = (uint8_t)(a ? c[0] / a : 0); o[1] = (uint8_t)(a ? c[1] / a : 0); o[2] = (uint8_t)(a ? c[2] / a : 0); o[3] = (uint8_t)(a / 4u);
            }
        }
    }
    p4_golden_texture_free(&tex);
    if (!half) return 0;
    busts[index].res = p4_resources_create(2u << 20);
    memset(&source, 0, sizeof source);
    source.origin = P4_TEXTURE_OVERRIDE; source.rank = P4_CONTENT_RANK_GOLDEN_CACHE;
    snprintf(source.provider, sizeof source.provider, "golden.camp"); snprintf(source.key, sizeof source.key, "golden-camp::bust%d", index);
    snprintf(key, sizeof key, "golden.camp:bust%d", index);
    if (!busts[index].res || p4_resources_image(busts[index].res, "golden.camp", key, &source, half, 512u * 512u * 4u, 512, 512, 1, &busts[index].token) || p4_resources_freeze(busts[index].res, 1)) {
        free(half); fprintf(stderr, "Golden camp: the portrait of %s could not be published%c", key, 10);
        return 0;
    }
    free(half);
    busts[index].state = 1;
    return busts[index].token;
}
/* The Persona art of the Status screen's third page (the player's camp/persona/pst_NNN.tmx, NNN = the persona id in three hex digits): halved when it is 1024 texels wide, published as a resource of its own. */
static struct { P4Resources *res; uint32_t token; int state; uint16_t w, h; } persona_art[256];
static uint32_t persona_art_token(int id, int *w, int *h)
{
    char key[64];
    unsigned char *bytes = NULL;
    size_t size = 0;
    P4GoldenTexture tex;
    uint8_t *img = NULL;
    uint32_t width, height;
    P4ContentSource source;
    if (id < 1 || id > 255) return 0;
    if (persona_art[id].state) { if (persona_art[id].state < 0) return 0; *w = persona_art[id].w; *h = persona_art[id].h; return persona_art[id].token; }
    persona_art[id].state = -1;
    memset(&tex, 0, sizeof tex);
    snprintf(key, sizeof key, "camp/persona/pst_%03x.tmx", id);
    if (p4_golden_vfs_read_member(key, &bytes, &size)) { fprintf(stderr, "Golden camp: %s did not load (no Persona art)%c", key, 10); return 0; }
    if (p4_golden_texture_decode(bytes, size, &tex) || tex.level_count < 1) { free(bytes); fprintf(stderr, "Golden camp: %s did not decode%c", key, 10); p4_golden_texture_free(&tex); return 0; }
    free(bytes);
    width = tex.levels[0].width; height = tex.levels[0].height;
    if (getenv("P4PC_GOLDEN_CAMP_ART_LOG")) fprintf(stderr, "Golden camp: %s is %u x %u%c", key, width, height, 10);
    if (width >= 1024 && height >= 1024 && !(width & 1) && !(height & 1)) {
        img = malloc((size_t)(width / 2) * (height / 2) * 4u);
        if (img) {
            for (unsigned y = 0; y < height / 2; ++y) for (unsigned x = 0; x < width / 2; ++x) {
                unsigned a = 0, c[3] = {0, 0, 0};
                for (unsigned j = 0; j < 2; ++j) for (unsigned i = 0; i < 2; ++i) {
                    const uint8_t *p = tex.levels[0].rgba + ((size_t)(2 * y + j) * width + 2 * x + i) * 4u;
                    a += p[3]; c[0] += (unsigned)p[0] * p[3]; c[1] += (unsigned)p[1] * p[3]; c[2] += (unsigned)p[2] * p[3];
                }
                {
                    uint8_t *o = img + ((size_t)y * (width / 2) + x) * 4u;
                    o[0] = (uint8_t)(a ? c[0] / a : 0); o[1] = (uint8_t)(a ? c[1] / a : 0); o[2] = (uint8_t)(a ? c[2] / a : 0); o[3] = (uint8_t)(a / 4u);
                }
            }
            width /= 2; height /= 2;
        }
    } else {
        img = malloc((size_t)width * height * 4u);
        if (img) { memcpy(img, tex.levels[0].rgba, (size_t)width * height * 4u); for (size_t i = 3; i < (size_t)width * height * 4u; i += 4) img[i] = (uint8_t)(img[i] / 2u); }
    }
    p4_golden_texture_free(&tex);
    if (!img) return 0;
    persona_art[id].res = p4_resources_create(width * height * 4u + (1u << 20));
    memset(&source, 0, sizeof source);
    source.origin = P4_TEXTURE_OVERRIDE; source.rank = P4_CONTENT_RANK_GOLDEN_CACHE;
    snprintf(source.provider, sizeof source.provider, "golden.camp"); snprintf(source.key, sizeof source.key, "golden-camp::persona%d", id);
    snprintf(key, sizeof key, "golden.camp:persona%d", id);
    if (!persona_art[id].res || p4_resources_image(persona_art[id].res, "golden.camp", key, &source, img, (size_t)width * height * 4u, (int)width, (int)height, 1, &persona_art[id].token) || p4_resources_freeze(persona_art[id].res, 1)) {
        free(img); fprintf(stderr, "Golden camp: the art of persona %d could not be published%c", id, 10);
        return 0;
    }
    free(img);
    persona_art[id].state = 1; persona_art[id].w = (uint16_t)width; persona_art[id].h = (uint16_t)height;
    *w = (int)width; *h = (int)height;
    return persona_art[id].token;
}
static void draw_quads(const P4CampQuad *q, int n)
{
    for (int i = 0; i < n; ++i) {
        const uint32_t rgba = (uint32_t)q[i].r | (uint32_t)q[i].g << 8 | (uint32_t)q[i].b << 16 | (uint32_t)q[i].a << 24;
        if (q[i].sprite == P4_CAMP_RECT) {
            queue_image(ui.white, cx(q[i].x), cy(q[i].y), (q[i].front ? 58500.0f : 58800.0f) - (float)i, rgba, cx(q[i].w), cx(q[i].h));
        } else if (q[i].sprite == P4_CAMP_HELP) {
            /* the PS2 message window draws the item's help (the same call the PS2 card makes) at the card's text position */
            help_queued = 1; help_quad = &q[i]; help_order = i;
            fclMesWindowDrawItemCategory(0.0f, (int16_t)atoi(q[i].text), (int32_t)lroundf(cx(q[i].x)), (int32_t)lroundf(cy(q[i].y)), (int32_t)((unsigned)q[i].r << 24 | (unsigned)q[i].g << 16 | (unsigned)q[i].b << 8 | q[i].a), 1, 8);
            help_queued = 0;
        } else if (q[i].sprite == P4_CAMP_EFFECT) {
            /* the PS2 card's effect line (fclMesWindowDrawTableItem, table 3): the same window call, its record drawn natively by the help capture */
            const int16_t item = (int16_t)atoi(q[i].text);
            help_queued = 1; help_quad = &q[i]; help_order = i;
            fclMesWindowDrawTableItem((datEntryGetFlags(item) & 0x8000u) ? 0 : (int32_t)(datItemValue(item) & 0xFFFFu), (float)lroundf(cx(q[i].x)), (float)lroundf(cy(q[i].y)), 0.0f,
                (int32_t)((unsigned)q[i].r << 24 | (unsigned)q[i].g << 16 | (unsigned)q[i].b << 8 | q[i].a), 1, 6, 3);
            help_queued = 0;
        } else if (q[i].sprite == P4_CAMP_NAME && ui.font_ready && golden_text(&q[i], i)) {
            /* drawn with Golden's own font */
        } else if (q[i].sprite == P4_CAMP_NAME) {
            /* a name in the game font: the string goes to a guest ring (the deferred draw reads it later), the font scale is scaled around the base for this one call */
            const int32_t base = (int32_t)P4_G32(FONT_SCALE);
            char *slot;
            if (!text_arena) text_arena = p4_gport_alloc(TEXT_SLOTS * TEXT_BYTES, 16);
            if (!text_arena || !q[i].text[0]) continue;
            slot = P4_GPTR(char, text_arena + (ui.text_next++ % TEXT_SLOTS) * TEXT_BYTES);
            snprintf(slot, TEXT_BYTES, "%s", q[i].text);
            P4_G32(FONT_SCALE) = (uint32_t)lroundf((float)(base > 0 ? base : 128) * q[i].w * name_tune[0]);
            frFontExDrawTextDeferredWithCharWidth(cx(q[i].x + name_tune[1] - (q[i].centred ? (float)strlen(q[i].text) * 9.0f : 0.0f)), cy(q[i].y + name_tune[2]), 58600.0f - (float)i, (int)((unsigned)q[i].r << 24 | (unsigned)q[i].g << 16 | (unsigned)q[i].b << 8 | q[i].a), 8, FONT, slot, 0, 0,
                P4_G2H(QUEUE(0xd7)), -1);
            P4_G32(FONT_SCALE) = (uint32_t)base;
        } else if (q[i].sprite == P4_CAMP_TEXT) {
            /* a key name: its glyphs side by side (each P4_CAMP_GLYPH_W / 2 reference pixels wide at scale 1), centred on (x, y) */
            const size_t n = strlen(q[i].text);
            const float gw = (float)P4_CAMP_GLYPH_W * 0.5f * q[i].w, gh = (float)P4_CAMP_GLYPH_H * 0.5f * q[i].w;
            float x = q[i].x - (float)n * gw * 0.5f;
            for (size_t k = 0; k < n; ++k, x += gw) {
                const int g = p4_golden_camp_glyph_id(q[i].text[k]);
                if (g >= 0) queue_image(ui.sprite[P4_CAMP_SPR_GLYPH0 + g].token, cx(x), cy(q[i].y - gh * 0.5f), 58650.0f - (float)i, rgba, (640.0f / 960.0f) * 0.5f * q[i].w, (640.0f / 960.0f) * 0.5f * q[i].w);
            }
        } else if (q[i].sprite == P4_CAMP_PERSONA_ART) {
            int aw = 0, ah = 0;
            const uint32_t token = persona_art_token(atoi(q[i].text), &aw, &ah);
            if (token && aw > 0 && ah > 0) queue_image(token, cx(q[i].x), cy(q[i].y), 58800.0f - (float)i, rgba, q[i].w * (640.0f / 960.0f) / (float)aw, q[i].h * (640.0f / 960.0f) / (float)ah);
        } else if (q[i].sprite >= P4_CAMP_BUST0 && q[i].sprite < P4_CAMP_BUST0 + P4_CAMP_STATUS_MEMBERS) {
            const uint32_t token = bust_token(q[i].sprite - P4_CAMP_BUST0);
            if (token) queue_image(token, cx(q[i].x), cy(q[i].y), 58800.0f - (float)i, rgba, q[i].w * (640.0f / 960.0f) / 512.0f, q[i].h * (640.0f / 960.0f) / 512.0f);
        } else if ((unsigned)q[i].sprite < SHEET_SPRITES && ui.sprite[q[i].sprite].token) {
            const Sprite *s = &ui.sprite[q[i].sprite];
            const float sx = q[i].w > 0 ? q[i].w * (640.0f / 960.0f) / (float)s->w : (640.0f / 960.0f) * 0.5f;
            const float sy = q[i].h > 0 ? q[i].h * (640.0f / 960.0f) / (float)s->h : (640.0f / 960.0f) * 0.5f;
            float x = q[i].x, y = q[i].y;
            if (q[i].centred) { x -= (float)s->w * 0.25f; y -= (float)s->h * 0.25f; }
            queue_image(s->token, cx(x), cy(y), 58700.0f - (float)i, rgba, sx, sy);
        }
    }
}
/* ---- the main menu ------------------------------------------------------------------------------------------------------------------------------------------ */
/* The PS2 title selector's work block (decomp CampMenuWork / CampMenuTween): +0x10 selection, +0x1C visibleOptions[7], +0x38 optionCount, +0x94 eleven tweens of 0x30 bytes
 * (+0x10 float position x, +0x1A opacity): row r uses tween r; the description tween is the one after the last row, the money plate's tween 8, the footer's 9. */
static int32_t rd32(const uint8_t *p) { int32_t v; memcpy(&v, p, 4); return v; }
static float rdf(const uint8_t *p) { float v; memcpy(&v, p, 4); return v; }
/* The footer prompt of a PS2 button: the keyboard key plate, or the gamepad face-button glyph (c_main01x2 111 A, 112 B, 113 Y, 114 X). */
static P4CampPrompt prompt_of(uint16_t bit)
{
    P4CampPrompt out;
    P4PadPrompt p;
    memset(&out, 0, sizeof out);
    if (p4pc_pad_prompt(bit, &p)) return out;
    if (p.gamepad) {
        static const int16_t glyph[4] = {111, 112, 114, 113};   /* SDL south / east / west / north */
        out.kind = P4_CAMP_PROMPT_PAD;
        out.sprite = p.button >= 0 && p.button < 4 ? glyph[p.button] : (bit == P4PC_PAD_CROSS ? 111 : 112);
        if (bit == P4PC_PAD_L1) out.sprite = 115;       /* the shoulder buttons: c_main01x2 115 L, 116 R */
        else if (bit == P4PC_PAD_R1) out.sprite = 116;
    } else if (p.space || p4_golden_camp_key_plate(p.key)) {
        out.kind = P4_CAMP_PROMPT_PLATE;
        out.sprite = (int16_t)(p.space ? 16 : p4_golden_camp_key_plate(p.key));
    } else if (p.key[0]) {
        /* a key without a labelled plate: its name on the blank plate (the first three characters of a long name: ESC, DEL, ...) */
        out.kind = P4_CAMP_PROMPT_KEY;
        snprintf(out.text, sizeof out.text, "%.3s", p.key);
    }
    return out;
}
int p4_golden_camp_title_draw(const uint8_t *menu)
{
    P4CampMenu m;
    P4CampQuad quads[64];
    int count, quest_row, selected_row;
    if (p4_game_mode() != P4_GAME_MODE_GOLDEN || !menu) return 0;
    if (ui.state == 0) load_assets();
    if (ui.state < 0) return 0;
    memset(&m, 0, sizeof m);
    count = rd32(menu + 0x38);
    if (count < 1 || count > 7) return 0;
    quest_row = p4_golden_camp_quest_row(count);
    selected_row = p4_golden_camp_display_row(rd32(menu + 0x10), ui.quest, count);
    m.count = count + (quest_row >= 0);
    m.selection = selected_row;
    for (int row = 0; row < m.count; ++row) {
        /* the PS2 rows keep their tweens; Quest borrows the row above's */
        const int ps2 = quest_row >= 0 && row >= quest_row ? row - 1 : row;
        const uint8_t *tween = menu + 0x94 + ps2 * 0x30;
        const int option = row == quest_row ? 7 : rd32(menu + 0x1C + 4 * ps2);
        m.option[row] = (uint8_t)(option & 7);
        m.slide[row] = rdf(tween + 0x10);
        m.alpha[row] = tween[0x1A];
    }
    /* the newly selected row drops in over three frames (PS2 titleLayoutSlots: Golden's own tween is not known, this is the PS2 one) */
    if (ui.last_row >= 0 && ui.last_row != selected_row) { ui.tween_frame = 0; ui.tween_dir = selected_row > ui.last_row ? 1 : -1; }
    else if (ui.tween_frame < 3) ++ui.tween_frame;
    ui.last_row = selected_row;
    if (ui.tween_frame < 3) {
        uint8_t a;
        m.rise[selected_row] = p4_golden_camp_select_tween(ui.tween_frame, ui.tween_dir, &a);
        if (m.alpha[selected_row] > a) m.alpha[selected_row] = a;
    }
    m.help_alpha = menu[0x94 + count * 0x30 + 0x1A];
    m.money_alpha = menu[0x94 + 8 * 0x30 + 0x1A];
    m.footer_alpha = menu[0x94 + 9 * 0x30 + 0x1A];
    m.footer_slide = rdf(menu + 0x94 + 9 * 0x30 + 0x10) * 1.5f;
    m.money = datGetMoney();
    m.prompt[0] = prompt_of(P4PC_PAD_CROSS);
    m.prompt[1] = prompt_of(P4PC_PAD_CIRCLE);
    draw_quads(quads, p4_golden_camp_menu_layout(&m, quads, 64));
    return 1;
}

/* ---- the Quest row (cmpMain state 2) ---------------------------------------------------------------------------------------------------------------------------- */
int p4_golden_camp_quest_rows(void)
{
    if (p4_game_mode() != P4_GAME_MODE_GOLDEN) return 0;
    if (ui.state == 0) load_assets();
    return ui.state > 0;
}
int p4_golden_camp_quest_cursor(int selection, int count)
{
    return p4_golden_camp_quest_rows() ? p4_golden_camp_display_row(selection, ui.quest, count) : selection;
}
void p4_golden_camp_quest_select(uint8_t *menu, int cursor)
{
    int selection = cursor, quest = 0;
    const int count = rd32(menu + 0x38);
    if (p4_golden_camp_quest_rows()) p4_golden_camp_resolve_row(cursor, count, &selection, &quest);
    if (quest != ui.quest) {
        /* Quest gained or lost the focus without the PS2 selection changing (S.Link <-> Quest): the PS2 selector would stay silent, so play its move sound here */
        ui.quest = quest;
        if (selection == rd32(menu + 0x10)) sdkSndStartStream(0, 1, 0, 0);
    }
    titleSelectSlot(menu, selection);
}
int p4_golden_camp_quest_confirm(void)
{
    if (!ui.quest || ui.state <= 0) return 0;
    if (quest_handler && quest_handler()) return 1;
    sdkSndStartStream(0, 2, 0, 4);   /* no Quest screen yet: the refusal sound */
    return 1;
}
void p4_golden_camp_quest_reset(void) { ui.quest = 0; ui.last_row = -1; ui.tween_frame = 3; }
void p4_golden_camp_set_quest_handler(int (*open)(void)) { quest_handler = open; }

/* ---- the Item screen (cmpMain states 3..6, radarDrawPanel) -------------------------------------------------------------------------------------------------------- */
/* The PS2 RadarMenu work block (decomp/include/radar_menu_internal.h): +0 opacity, +4/+8 origin, +0x14 flags (1 label, 2 list, 4 party rows, 8 heading, 0x40/0x80 prompts, 0x100 card,
 * 0x400 scroll bar), +0x22 selection[3] (cursor row, first row shown), +0x34 party ids, +0x3C party count, +0x3E inventory {s16 id, s16 count} (read through p4_game_tables_items_native_inventory_rows: a mod catalog expands it), +0xC3E inventory count, +0x12D8 thirty tweens
 * of 0x30 bytes (+0x10 x, +0x1A opacity). Row r of the list uses tween 2 + r (text) and 9 + r (icon); the highlight bar tween 1; the label 0; the scroll bar 15; the footer 28. */
static int16_t rd16(const uint8_t *p) { int16_t v; memcpy(&v, p, 2); return v; }
static float tween_x(const uint8_t *s, int i) { return rdf(s + 0x12D8 + i * 0x30 + 0x10) * 1.5f; }
static uint8_t tween_a(const uint8_t *s, int i, float op) { return (uint8_t)(s[0x12D8 + i * 0x30 + 0x1A] * op + 0.5f); }
static float tween_motion_x(const uint8_t *s, int i) { return rdf(s + 0xC80 + i * 0x30 + 0x10) * 1.5f; }
static uint8_t tween_motion_a(const uint8_t *s, int i, float op) { return (uint8_t)(s[0xC80 + i * 0x30 + 0x1A] * op + 0.5f); }
static void copy_name(char *dst, size_t size, uint32_t guest)
{
    dst[0] = 0;
    if (guest) p4_golden_camp_name_ascii(dst, size, P4_GPTR(const char, guest));   /* a name typed on the PS2 name entry is pairs 0x80 xx: Golden's font draws its letters */
}
/* Witness aid (not Golden behaviour): P4PC_GOLDEN_CAMP_FAKE_PARTY=1 shows four plates (the leader repeated) so the plate geometry of a party of four can be seen on a one-member save. */
static int fake_party(int count)
{
    static int fake = -1;
    if (fake < 0) fake = getenv("P4PC_GOLDEN_CAMP_FAKE_PARTY") != NULL;
    return fake && count > 0 ? P4_CAMP_MEMBERS : count;
}
int p4_golden_camp_item_rows(void)
{
    if (p4_game_mode() != P4_GAME_MODE_GOLDEN) return 6;
    if (ui.state == 0) load_assets();
    return ui.state > 0 ? P4_CAMP_ITEM_ROWS : 6;
}
int p4_golden_camp_item_draw(const uint8_t *s)
{
    P4CampItem m;
    P4CampQuad quads[400];
    int32_t flags;
    int total, first, cursor;
    const P4GameItemInventoryRow *inventory;
    float op;
    if (p4_game_mode() != P4_GAME_MODE_GOLDEN || !s) return 0;
    if (ui.state == 0) {
        const char *tune = getenv("P4PC_GOLDEN_NAME_TUNE");
        if (tune) sscanf(tune, "%f,%f,%f", &name_tune[0], &name_tune[1], &name_tune[2]);
        load_assets();
    }
    if (ui.state < 0) return 0;
    flags = rd32(s + 0x14);
    if (!(flags & 2) && !(flags & 8)) return 0;     /* the list (or the target phase's card) is the screen: without it (entering, leaving) the PS2 draw runs */
    memset(&m, 0, sizeof m);
    inventory = p4_game_tables_items_native_inventory_rows((void *)s);
    if (!inventory) return 0;
    op = (float)s[0] / 255.0f;
    total = rd16(s + 0xC3E);
    cursor = rd16(s + 0x22);
    first = rd16(s + 0x24);
    if (total <= 0) return 0;                                  /* an empty category: the PS2 "no items" line draws */

    m.total = total; m.first = first; m.selected = cursor;
    {   /* every party member's plate (partyIds at +0x34, the count at +0x3C, tween entry 17 + i); the cursor member (flag 0x10, selection[2]) or all of them (0x20) are highlighted in the target phase */
        const int real = rd16(s + 0x3C) < P4_CAMP_MEMBERS ? rd16(s + 0x3C) : P4_CAMP_MEMBERS;
        const int count = fake_party(real);
        m.members = count < 0 ? 0 : count;
        for (int i = 0; i < m.members; ++i) {
            const int16_t id = rd16(s + 0x34 + 2 * (i < real ? i : 0));
            P4CampMember *p = &m.member[i];
            copy_name(p->name, sizeof p->name, datPersonaNamePart1(id));
            p->level = datCalcGetLevelById(id);
            p->hp = (int)(datCalcGetHpById(id) & 0xFFFF); p->hp_max = (int)(datCalcMaxHpById(id) & 0xFFFF);
            p->sp = (int)(datCalcGetSpById(id) & 0xFFFF); p->sp_max = (int)(datCalcMaxSpById(id) & 0xFFFF);
            p->highlight = (flags & 8) && (((flags & 0x10) && rd16(s + 0x26) == i) || (flags & 0x20)) ? 1 : 0;
            p->dx = 0.0f;                    /* the PS2 slide (about 37 reference pixels at rest) has no Golden counterpart: the plates stand flush left */
            p->alpha = tween_a(s, 17 + i, op);
        }
    }
    if (flags & 8) {                                           /* the target phase (Use it on whom?): the item's card, the party plates */
        const int index = first + cursor;
        const int16_t item = index >= 0 && index < total ? inventory[index].id : 0;
        m.target = 1;
        copy_name(m.card_name, sizeof m.card_name, datGetItemNameId(item));
        m.card_icon = (int16_t)p4_golden_item_sprite(datEntryGetFlags(item));
        m.card_count = index >= 0 && index < total ? inventory[index].quantity : 0;
        m.info_item = item;
        m.card_alpha = tween_a(s, 8, op);
        m.label_alpha = (flags & 1) ? tween_a(s, 0, op) : 0;
        m.caption = 547; m.caption_alpha = m.label_alpha;
        m.footer_alpha = tween_a(s, 28, op);
        m.footer_slide = tween_x(s, 28);
        m.prompt[3] = prompt_of(P4PC_PAD_CROSS);
        m.prompt[4] = prompt_of(P4PC_PAD_CIRCLE);
        draw_quads(quads, p4_golden_camp_item_layout(&m, quads, 400));
        return 1;
    }
    m.rows = total - first < P4_CAMP_ITEM_ROWS ? total - first : P4_CAMP_ITEM_ROWS;
    if (m.rows < 0) m.rows = 0;
    for (int r = 0; r < m.rows; ++r) {
        const int index = first + r, t = r > 5 ? 5 : r;
        const int16_t id = inventory[index].id;
        P4CampItemRow *row = &m.row[r];
        copy_name(row->name, sizeof row->name, datGetItemNameId(id));
        row->icon = (int16_t)p4_golden_item_sprite(datEntryGetFlags(id));
        row->count = inventory[index].quantity;
        row->dx = tween_x(s, 2 + t);
        row->text_alpha = tween_a(s, 2 + t, op);
        row->icon_alpha = tween_a(s, 9 + t, op);
        if (r == cursor) row->icon_alpha = row->text_alpha;
    }
    m.bar_dx = tween_x(s, 1);
    m.bar_alpha = tween_a(s, 1, op);
    m.scroll_alpha = (flags & 0x400) ? tween_a(s, 15, op) : 0;
    m.label_alpha = (flags & 1) ? tween_a(s, 0, op) : 0;
    m.caption = (flags & 8) ? 547 : 548; m.caption_alpha = m.label_alpha;      /* the heading with the item's name (flag 8) is the target phase */
    m.info = (flags & 0x100) != 0;
    m.card_alpha = tween_a(s, 16, op);
    if (cursor >= 0 && first + cursor < total) m.info_item = inventory[first + cursor].id;
    m.footer_alpha = tween_a(s, 28, op);
    m.footer_slide = tween_x(s, 28);
    m.prompt[0] = prompt_of(P4PC_PAD_L1);
    m.prompt[1] = prompt_of(P4PC_PAD_R1);
    m.prompt[2] = prompt_of(P4PC_PAD_SQUARE);
    m.prompt[3] = prompt_of(P4PC_PAD_CROSS);
    m.prompt[4] = prompt_of(P4PC_PAD_CIRCLE);
    draw_quads(quads, p4_golden_camp_item_layout(&m, quads, 400));
    return 1;
}

/* ---- the Skill screen (cmpMain state 5, cmpSkillMenuDraw) ---------------------------------------------------------------------------------------------------- */
/* The PS2 skill work block (CmpSkillWork, decomp/src/Camp/cmpSkill.c): +0x1C visible flags (2 party plates, 8 the list, 0x10 the cursor in it, 0x20 the chosen skill's header, 0x40 the recipient plates, 0x80 the
 * info card), +0x5C selected member, +0x5E cursor row, +0x60 first row shown, +0xF4 party ids, +0xFC party count, +0x100 the skills (12 bytes: s16 member slot, u16 skill id, u32 HP cost, u32 SP cost), +0x580 their
 * count, +0x584 the tweens (0x30 each; row text 10 + r, icons 18 + r, the bar 9, the scroll bar 16, the heading 0, the footer 36). The native draw covers choosing the member and choosing the skill; the header, the
 * recipient phase and the info card stay PS2 draws. Element tile of a skill: label 0x2B..0x32 = Golden's tiles 67..74 (physical, fire, ice, electric, wind, light, dark, almighty), 0x33 the plus tile (75), 0x35 the passive tile (78). */
int p4_golden_camp_skill_draw(const uint8_t *s)
{
    static const int16_t tile[8] = {67, 68, 69, 70, 71, 73, 74, 72};
    P4CampSkill m;
    P4CampQuad quads[300];
    uint32_t visible;
    float op;
    int total, first, cursor;
    if (p4_game_mode() != P4_GAME_MODE_GOLDEN || !s) return 0;
    if (ui.state == 0) load_assets();
    if (ui.state < 0) return 0;
    visible = (uint32_t)rd32(s + 0x1C);
    if (!(visible & 8) || (visible & (0x20u | 0x40u | 0x80u))) return 0;     /* the list must be up; the header, recipient and card phases are PS2 draws */
    memset(&m, 0, sizeof m);
    op = (float)s[0] / 255.0f;
    total = rd16(s + 0x580);
    first = rd16(s + 0x60);
    cursor = rd16(s + 0x5E);
    m.total = total; m.first = first;
    m.list_phase = (visible & 0x10) != 0;
    m.selected = m.list_phase ? cursor : -1;
    m.rows = total - first < P4_CAMP_SKILL_ROWS ? total - first : P4_CAMP_SKILL_ROWS;
    if (m.rows < 0) m.rows = 0;
    for (int r = 0; r < m.rows; ++r) {
        const uint8_t *rec = s + 0x100 + 12 * (first + r);
        const int16_t id = (int16_t)(uint16_t)rd16(rec + 2);
        const int label = cmpSkillElementLabelId((uint16_t)id);
        const int t = r > 5 ? 5 : r;
        P4CampSkillRow *row = &m.row[r];
        { const uint8_t *skill_name = func_00243840(id); snprintf(row->name, sizeof row->name, "%s", skill_name ? (const char *)skill_name : ""); }
        row->icon = label >= 0x2B && label <= 0x32 ? tile[label - 0x2B] : label == 0x33 ? 75 : label == 0x35 ? 78 : -1;
        row->hp = rd32(rec + 4); row->sp = rd32(rec + 8);
        row->text_alpha = (uint8_t)(s[0x584 + 0x30 * (10 + t) + 0x1A] * op + 0.5f);
        row->icon_alpha = (uint8_t)(s[0x584 + 0x30 * (18 + t) + 0x1A] * op + 0.5f);
        if (r == cursor && m.list_phase) row->icon_alpha = row->text_alpha;
    }
    m.bar_alpha = (uint8_t)(s[0x584 + 0x30 * 9 + 0x1A] * op + 0.5f);
    m.scroll_alpha = (visible & 0x2000) ? (uint8_t)(s[0x584 + 0x30 * 16 + 0x1A] * op + 0.5f) : 0;
    m.label_alpha = (visible & 1) ? (uint8_t)(s[0x584 + 0x1A] * op + 0.5f) : 0;
    m.footer_alpha = (uint8_t)(s[0x584 + 0x30 * 36 + 0x1A] * op + 0.5f);
    m.footer_slide = rdf(s + 0x584 + 0x30 * 36 + 0x10) * 1.5f;
    {   /* the plates: the cursor member is the dark one while a member is chosen, the orange one while his list is open */
        const int real = rd16(s + 0xFC) < P4_CAMP_MEMBERS ? rd16(s + 0xFC) : P4_CAMP_MEMBERS;
        const int count = fake_party(real);
        m.members = count < 0 ? 0 : count;
        for (int i = 0; i < m.members; ++i) {
            const int16_t id = rd16(s + 0xF4 + 2 * (i < real ? i : 0));
            P4CampMember *p = &m.member[i];
            copy_name(p->name, sizeof p->name, datPersonaNamePart1(id));
            p->level = datCalcGetLevelById(id);
            p->hp = (int)(datCalcGetHpById(id) & 0xFFFF); p->hp_max = (int)(datCalcMaxHpById(id) & 0xFFFF);
            p->sp = (int)(datCalcGetSpById(id) & 0xFFFF); p->sp_max = (int)(datCalcMaxSpById(id) & 0xFFFF);
            p->highlight = rd16(s + 0x5C) == i ? (m.list_phase ? 2 : 1) : 0;
            p->alpha = (uint8_t)(op * 255.0f + 0.5f);
        }
    }
    m.prompt[0] = prompt_of(P4PC_PAD_SQUARE);
    m.prompt[1] = prompt_of(P4PC_PAD_CROSS);
    m.prompt[2] = prompt_of(P4PC_PAD_CIRCLE);
    draw_quads(quads, p4_golden_camp_skill_layout(&m, quads, 300));
    return 1;
}

/* ---- the Equip screen (cmpEquipMenuDraw) ------------------------------------------------------------------------------------------------------------------- */
/* The PS2 CmpEquipWork (decomp/src/Camp/cmpEquip.c): +0 opacity, +0x1C visible flags (1 item list, 2 compare header, 4 party names, 8 the member's tab, 0x10 the equipment cards, 0x20 the card highlight, 0x40 item card,
 * 0x2000 scroll bar), +0x28 selection[4] (member, slot, list page, list row), +0x38 party ids, +0x48 party count, +0xC48 equipped[8][3], +0xC80 forty-one motions of 0x30 bytes (+0x10 x, +0x1A opacity): the names use
 * motion 21 + i, the cards' labels 10 + r, their icon tiles 13 + r, their bars 16 + r, the tab 29 / 30, the heading 0, the footer 36. The native draw covers choosing the member and choosing the slot (no list, header or
 * item card); a fourth card, Golden's Clothes, has no state in the PS2 equipment logic and is not shown. */
int p4_golden_camp_equip_rows(void)
{
    if (p4_game_mode() != P4_GAME_MODE_GOLDEN) return 5;
    if (ui.state == 0) load_assets();
    return ui.state > 0 ? P4_CAMP_EQUIP_ROWS : 5;
}
static void equip_stats(int16_t item, int band, int stat[2])
{
    if (band == 0) { stat[0] = datEntryGetPrimaryValue(item); stat[1] = datEntryGetSecondaryValue(item); }
    else if (band == 1) { stat[0] = datEntryGetMiddleBandValue(item); stat[1] = datEntryGetLastBandValue(item); }
    else stat[0] = stat[1] = 0;
}
int p4_golden_camp_equip_draw(const uint8_t *s)
{
    static const char *const label[3] = {"Weapons", "Armor", "Accessories"};
    P4CampEquip m;
    P4CampQuad quads[300];
    uint32_t visible;
    float op;
    int member, count;
    if (p4_game_mode() != P4_GAME_MODE_GOLDEN || !s) return 0;
    if (ui.state == 0) load_assets();
    if (ui.state < 0) return 0;
    visible = (uint32_t)rd32(s + 0x1C);
    memset(&m, 0, sizeof m);
    op = (float)s[0] / 255.0f;
    count = rd16(s + 0x48);
    member = rd16(s + 0x28);
    if (count < 1 || count > P4_CAMP_EQUIP_MEMBERS || member < 0 || member >= count) return 0;
    if (visible & (1u | 0x40u)) {                                               /* the item list (1) or its Show Info card (0x40) */
        const int16_t unit = rd16(s + 0x38 + 2 * member);
        const P4GameItemEquipmentRow *gear = p4_game_tables_items_native_equipment_rows((void *)s);   /* the list is kept outside the fixed work block (cmpEquipBuildItemList's override): a mod catalog expands it */
        const int kind = rd16(s + 0x2A), total = rd16(s + 0xC46), first = rd16(s + 0x2C), cursor = rd16(s + 0x2E);
        int16_t equipped;
        if (!gear || kind < 0 || kind > 2 || total <= 0) return 0;
        equipped = datGetEquippedItemByUnit(unit, (int16_t)kind);
        m.phase = 2; m.members = count; m.selected_member = member; m.kind = kind;
        for (int i = 0; i < count; ++i) copy_name(m.member[i], sizeof m.member[i], datPersonaNamePart1(rd16(s + 0x38 + 2 * i)));
        m.nstat = datIdBand(equipped) == 2 ? 0 : 2;
        m.total = total; m.first = first; m.selected = cursor; m.info = (visible & 0x40) != 0;
        m.rows = total - first < P4_CAMP_EQUIP_ROWS ? total - first : P4_CAMP_EQUIP_ROWS;
        if (m.rows < 0) m.rows = 0;
        {
            const int band = datIdBand(equipped);
            int base[2];
            equip_stats(equipped, band, base);
            copy_name(m.band.name, sizeof m.band.name, datGetItemNameId(equipped));
            m.band.icon = (int16_t)p4_golden_item_sprite(datEntryGetFlags(equipped));
            m.band.stat[0] = base[0]; m.band.stat[1] = base[1]; m.band.count = -1; m.band.alpha = m.band.icon_alpha = tween_motion_a(s, 20, op);
            for (int r = 0; r < m.rows; ++r) {
                const P4GameItemEquipmentRow *rec = &gear[first + r];
                const int16_t id = rec->id;
                int st[2];
                P4CampEquipRow *row = &m.row[r];
                equip_stats(id, band, st);
                copy_name(row->name, sizeof row->name, datGetItemNameId(id));
                row->icon = (int16_t)p4_golden_item_sprite(datEntryGetFlags(id));
                row->stat[0] = st[0]; row->stat[1] = st[1];
                row->arrow[0] = (int8_t)(st[0] < base[0] ? -1 : st[0] > base[0] ? 1 : 0);
                row->arrow[1] = (int8_t)(st[1] < base[1] ? -1 : st[1] > base[1] ? 1 : 0);
                row->count = rec->quantity;
                row->alpha = row->icon_alpha = tween_motion_a(s, 3 + (r > 4 ? 4 : r), op);
                row->dx = tween_motion_x(s, 3 + (r > 4 ? 4 : r));
            }
            if (m.selected >= 0 && m.selected < m.rows) m.info_item = gear[first + m.selected].id;
        }
        m.tab_alpha = (visible & 8) ? tween_motion_a(s, 30, op) : 0;
        m.band_alpha = (visible & 2) ? tween_motion_a(s, 20, op) : 0;
        m.bar_alpha = m.row[0].alpha;
        m.scroll_alpha = (visible & 0x2000) ? tween_motion_a(s, 8, op) : 0;
        m.card_alpha = tween_motion_a(s, 9, op);
        m.label_alpha = tween_motion_a(s, 1, op);
        m.caption_alpha = m.label_alpha;
        m.footer_alpha = tween_motion_a(s, 36, op);
        m.footer_slide = tween_motion_x(s, 36);
        m.list_prompt[0] = prompt_of(P4PC_PAD_L1); m.list_prompt[1] = prompt_of(P4PC_PAD_R1); m.list_prompt[2] = prompt_of(P4PC_PAD_SQUARE);
        m.list_prompt[3] = prompt_of(P4PC_PAD_CROSS); m.list_prompt[4] = prompt_of(P4PC_PAD_CIRCLE);
        draw_quads(quads, p4_golden_camp_equip_layout(&m, quads, 300));
        return 1;
    }
    if ((visible & 2u) || !(visible & 0x14u)) return 0;
    m.members = count; m.selected_member = member; m.phase = (visible & 0x20) ? 1 : 0;
    for (int i = 0; i < count; ++i) {
        copy_name(m.member[i], sizeof m.member[i], datPersonaNamePart1(rd16(s + 0x38 + 2 * i)));
        m.member_alpha[i] = (visible & 4) ? tween_motion_a(s, 21 + i, op) : 0;
        m.member_dx[i] = tween_motion_x(s, 21 + i);
    }
    m.tab_alpha = (visible & 8) ? tween_motion_a(s, 30, op) : 0;
    m.slots = 4;                                   /* Golden's fourth card, Clothes: the PS2 equipment logic has no costume state, the card is drawn empty and cannot be chosen */
    for (int r = 0; r < 3; ++r) {
        const int16_t item = datGetEquippedItemByUnit(rd16(s + 0x38 + 2 * member), (int16_t)r);
        P4CampEquipSlot *p = &m.slot[r];
        snprintf(p->label, sizeof p->label, "%s", label[r]);
        copy_name(p->name, sizeof p->name, datGetItemNameId(item));
        p->icon = (int16_t)p4_golden_item_sprite(datEntryGetFlags(item));
        p->alpha = (visible & 0x10) ? tween_motion_a(s, 10 + r, op) : 0;
        p->bar_alpha = (visible & 0x20) ? tween_motion_a(s, 16 + r, op) : 0;
    }
    {
        P4CampEquipSlot *p = &m.slot[3];
        snprintf(p->label, sizeof p->label, "Clothes");
        p->icon = 81;
        p->alpha = m.slot[2].alpha; p->bar_alpha = m.slot[2].bar_alpha;
    }
    m.selected_slot = rd16(s + 0x2A);
    m.footer_alpha = tween_motion_a(s, 36, op);
    m.label_alpha = tween_motion_a(s, 0, op);       /* the heading's own tween; it stays at zero in Golden mode (witness EQ1), so the footer's stands in */
    if (!m.label_alpha) m.label_alpha = m.footer_alpha;
    m.footer_slide = tween_motion_x(s, 36);
    m.prompt[0] = prompt_of(P4PC_PAD_CROSS);
    m.prompt[1] = prompt_of(P4PC_PAD_CIRCLE);
    draw_quads(quads, p4_golden_camp_equip_layout(&m, quads, 300));
    return 1;
}


/* ---- the Persona list (cmpPersonaMenuDraw) --------------------------------------------------------------------------------------------------------------------- */
/* The PS2 CmpPersonaWork (decomp/src/Camp/cmpPersona.c): +0 opacity, +0x18 mode, +0x1C visible flags (1 heading, 2 party rows, 4 the roster rows, 0x20 the active marker, 0x100 the Persona display, 0x200 / 0x400 the captions), +0x36 rosterSlots[12],
 * +0x4E personaCount, +0x50 selected[4] (party member, roster row), +0x1054 twenty-eight motions of 0x30 bytes (+0x10 x, +0x14 y, +0x1A opacity): roster row i uses motion 2 + i, the footer 24, the captions 25 / 26, the heading 27. */
extern const uint8_t *datPersonaRosterSlot(int16_t slot);
extern int32_t datGetActiveRosterIndex(int32_t character);
extern int32_t datPersonaRosterCapacity(void);
static int persona_entered, persona_art_native;
unsigned p4_golden_camp_persona_pad(unsigned pad)
{
    if (p4_game_mode() != P4_GAME_MODE_GOLDEN || ui.state <= 0) return pad;
    return persona_entered ? 0x20u : 0x40u;      /* the member phase: in -> OK on the hero, out -> Back */
}
void p4_golden_camp_persona_entered(int entered) { persona_entered = entered; }
int p4_golden_camp_persona_art_native(void) { return persona_art_native; }
void p4_golden_camp_persona_released(void) { persona_art_native = 0; persona_entered = 0; }
int p4_golden_camp_persona_draw(const uint8_t *s)
{
    P4CampPersonaList m;
    P4CampQuad quads[200];
    int32_t visible, mode;
    int count, capacity;
    float op;
    persona_art_native = 0;
    if (p4_game_mode() != P4_GAME_MODE_GOLDEN || !s) return 0;
    if (ui.state == 0) load_assets();
    if (ui.state < 0) return 0;
    visible = rd32(s + 0x1C); mode = rd32(s + 0x18);
    if (mode >= 0 && mode <= 2) return 2;       /* opening, closing and the member phase (Golden never shows it): the PS2 party rows, heading, captions and footer stay hidden */
    if (!(visible & 4) || !(mode == 3 || mode == 4 || mode == 5 || mode == 11 || mode == 12)) return 0;
    count = rd16(s + 0x4E);
    capacity = datPersonaRosterCapacity() & 0xFFFF;
    if (capacity > P4_CAMP_PERSONA_ROWS) capacity = P4_CAMP_PERSONA_ROWS;
    if (count < 1 || capacity < 1) return 0;
    op = (float)s[0] / 255.0f;
    memset(&m, 0, sizeof m);
    m.rows = capacity; m.selected = rd16(s + 0x52);
    for (int i = 0; i < capacity; ++i) {
        const uint8_t *tween = s + 0x1054 + 0x30 * (2 + i);
        P4CampPersonaRow *row = &m.row[i];
        row->dx = rdf(tween + 0x10) * 1.5f; row->dy = rdf(tween + 0x14) * 1.2f;   /* the PS2 canvas is 640 x 448: x scales by 1.5, y by 1.2 */
        row->alpha = (uint8_t)(tween[0x1A] * op + 0.5f);
        row->present = i < count;
        if (!row->present) continue;
        {
            const uint8_t *record = datPersonaRosterSlot(rd16(s + 0x36 + 2 * i));
            if (record) {
                const uint16_t id = (uint16_t)rd16(record + 2);
                const uint32_t golden_name = p4_golden_persona_name(id);
                const uint8_t *table = datPersonaGetRow(id);
                row->level = record[4];
                if (golden_name) copy_name(row->name, sizeof row->name, golden_name);
                else if (table) snprintf(row->name, sizeof row->name, "%.16s", (const char *)table);
                if (i == m.selected) m.art = id;
            }
        }
        row->active = (visible & 0x20) && i == datGetActiveRosterIndex(1);
    }
    if (m.selected < 0 || m.selected >= capacity) m.selected = -1;
    m.label_alpha = (visible & 1) ? (uint8_t)(s[0x1054 + 0x30 * 27 + 0x1A] * op + 0.5f) : 0;
    m.caption_alpha = (visible & 0x400) ? (uint8_t)(s[0x1054 + 0x30 * 26 + 0x1A] * op + 0.5f) : (visible & 0x200) ? (uint8_t)(s[0x1054 + 0x30 * 25 + 0x1A] * op + 0.5f) : 0;
    m.art_alpha = m.selected >= 0 ? m.row[m.selected].alpha : 0;
    m.footer_alpha = (uint8_t)(s[0x1054 + 0x30 * 24 + 0x1A] * op + 0.5f);
    m.footer_slide = rdf(s + 0x1054 + 0x30 * 24 + 0x10) * 1.5f;
    m.prompt[0] = prompt_of(P4PC_PAD_TRIANGLE); m.prompt[1] = prompt_of(P4PC_PAD_SQUARE); m.prompt[2] = prompt_of(P4PC_PAD_CROSS); m.prompt[3] = prompt_of(P4PC_PAD_CIRCLE);
    draw_quads(quads, p4_golden_camp_persona_list_layout(&m, quads, 200));
    persona_art_native = 1;
    return 1;
}


/* ---- the S.Link list (datCommunityListDraw) --------------------------------------------------------------------------------------------------------------------- */
/* The PS2 CommunityMenu (decomp/src/nmCmdList_inferred_00353b50.c; cmpMain work + 0x4774): +0 opacity, +0x1C flags (1 the list, 2 the detail page, 4 the emblems, 0x10 the heading marker, 0x20 / 0x40 the hints), +0x24 selection[3]
 * (cursor row, first row, detail row), +0x38 twenty-one rows of 12 bytes (+0 arcana, +2 community id, +4 rank, +8 mode: 0 normal, 1 Max, 2 reversed, 3 broken), +0x134 row count, and the tween slots of 0x30 bytes from +0x150 (+0x10 x, +0x14 y, +0x1A
 * opacity): slot 0 the heading marker, 1..5 the rows' main group, 23..27 their bands; the left hint's alpha +0x7CA, the footer's x +0x430 and alpha +0x43A, the scroll bar's alpha +0x82A. The detail page (flag 2) stays a PS2 draw. */
extern uint8_t *cmmNameRecord(uint32_t);
int p4_golden_camp_slink_draw(const uint8_t *s)
{
    P4CampSlinkList m;
    P4CampQuad quads[200];
    int32_t flags;
    int total, first, cursor;
    float op;
    if (p4_game_mode() != P4_GAME_MODE_GOLDEN || !s) return 0;
    if (ui.state == 0) load_assets();
    if (ui.state < 0) return 0;
    flags = rd32(s + 0x1C);
    if (!(flags & 1) || (flags & 2)) return 0;                       /* the list, not the detail page */
    total = rd16(s + 0x134); first = rd16(s + 0x26); cursor = rd16(s + 0x24);
    if (total < 1 || first < 0 || first >= total) return 0;
    op = (float)s[0] / 255.0f;
    memset(&m, 0, sizeof m);
    m.total = total; m.first = first; m.selected = cursor;
    m.rows = total - first < P4_CAMP_SLINK_ROWS ? total - first : P4_CAMP_SLINK_ROWS;
    for (int r = 0; r < m.rows; ++r) {
        const uint8_t *rec = s + 0x38 + 12 * (first + r), *tween = s + 0x150 + 0x30 * (1 + r);
        const uint8_t *name = cmmNameRecord((uint32_t)(uint16_t)rd16(rec + 2));
        P4CampSlinkRow *row = &m.row[r];
        if (name) p4_golden_camp_name_ascii(row->name, sizeof row->name, (const char *)name);
        snprintf(row->arcana, sizeof row->arcana, "%s", p4_golden_camp_arcana_name(rec[0]));
        row->rank = (uint16_t)rd16(rec + 4); row->mode = rd32(rec + 8);
        row->dx = rdf(tween + 0x10) * 1.5f; row->dy = rdf(tween + 0x14) * 1.2f;
        row->alpha = (uint8_t)(tween[0x1A] * op + 0.5f);
    }
    m.bust = P4_CAMP_BUST0;                                           /* the protagonist (unit 1), winter uniform */
    m.label_alpha = (flags & 0x10) ? (uint8_t)(s[0x150 + 0x1A] * op + 0.5f) : 0;
    m.bust_alpha = m.label_alpha;
    m.caption_alpha = (flags & 0x20) ? (uint8_t)(s[0x7CA] * op + 0.5f) : 0;
    m.scroll_alpha = (uint8_t)(s[0x82A] * op + 0.5f);
    m.footer_alpha = (uint8_t)(s[0x43A] * op + 0.5f);
    m.footer_slide = rdf(s + 0x430) * 1.5f;
    m.prompt[0] = prompt_of(P4PC_PAD_CROSS); m.prompt[1] = prompt_of(P4PC_PAD_CIRCLE);
    draw_quads(quads, p4_golden_camp_slink_list_layout(&m, quads, 200));
    return 1;
}

/* ---- the Status screen (radarDrawFrame) --------------------------------------------------------------------------------------------------------------------- */
/* The PS2 CampMenu (decomp/include/camp_menu_internal.h): +0 opacity, +0x1C flags (8 the party list, 0x10 / 0x80 / 0x400 persona and character labels, 0x20 the radar chart, 1 / 2 / 4 / 0x100 / 0x200 corner decorations), +0x22 party ids,
 * +0x32 party count, +0x34 selection[2], +0x40 forty-one tweens of 0x30 bytes (the list rows use 1 + i, the footer 16). The native draw covers page 1 (choosing whose status to view: the list alone); the pages of one member
 * return 0 and stay PS2 draws until measured. The portrait is the character's winter-uniform bust (character = unit id - 1: Yu, Yosuke, Chie, Yukiko, Rise, Kanji, Naoto, Teddie). */
/* Status page 2 (PS2 CampMenu mode 4, the member's overview): the plate, the name, HP / SP, the next experience, the Persona, Attack and Defense. The primary label state (CampMenu +0x1878)
 * holds the member's unit id at +4; its tweens are entries 9 (name, HP, SP), 10 (next exp), 11..14 (plate pieces), 19 (heading, caption), 16 (footer). */
static int status_page_draw(const uint8_t *s, int32_t flags, float op)
{
    P4CampStatusPage m;
    P4CampQuad quads[200];
    const int16_t unit = rd16(s + 0x187C);
    const uint8_t *record;
    uint16_t persona;
    const uint8_t *row;
    char part0[24];
    if (unit < 1 || unit > P4_CAMP_STATUS_MEMBERS) return 0;
    memset(&m, 0, sizeof m);
    copy_name(m.name, sizeof m.name, datPersonaNamePart1(unit));
    copy_name(part0, sizeof part0, datPersonaNamePart0(unit));
    if (part0[0] && strlen(m.name) + strlen(part0) + 2 < sizeof m.name) { strcat(m.name, " "); strcat(m.name, part0); }
    m.level = datCalcGetLevelById(unit) & 0xFF;
    m.hp = (int)datCalcGetHpById(unit); m.max_hp = (int)datCalcMaxHpById(unit);
    m.sp = (int)datCalcGetSpById(unit); m.max_sp = (int)datCalcMaxSpById(unit);
    m.next_exp = datGetExperienceToNextLevel(unit);
    record = datPersonaGetRecord((uint16_t)unit);
    persona = datGetPersonaIdByUnit(unit);
    if (record) m.persona_level = record[4];
    {
        const uint32_t golden_name = p4_golden_persona_name(persona);
        row = datPersonaGetRow(persona);
        if (golden_name) copy_name(m.persona, sizeof m.persona, golden_name);
        else if (row) snprintf(m.persona, sizeof m.persona, "%.16s", (const char *)row);
    }
    snprintf(m.arcana, sizeof m.arcana, "%s", p4_golden_camp_arcana_name(datPersonaGetArcana(persona)));
    m.attack = datEntryGetPrimaryValue(datGetEquippedItemByUnit(unit, 0));
    m.defense = datEntryGetPrimaryValue(datGetEquippedItemByUnit(unit, 1));
    m.bust = P4_CAMP_BUST0 + unit - 1;
    m.alpha = (uint8_t)(s[0x40 + 0x30 * 9 + 0x1A] * op + 0.5f);
    m.bust_alpha = m.alpha;
    m.label_alpha = (flags & 2) ? (uint8_t)(s[0x40 + 0x30 * 19 + 0x1A] * op + 0.5f) : 0;
    m.footer_alpha = (uint8_t)(s[0x40 + 0x30 * 16 + 0x1A] * op + 0.5f);
    m.footer_slide = rdf(s + 0x40 + 0x30 * 16 + 0x10) * 1.5f;
    m.prompt[0] = prompt_of(P4PC_PAD_SQUARE); m.prompt[1] = prompt_of(P4PC_PAD_L1); m.prompt[2] = prompt_of(P4PC_PAD_R1); m.prompt[3] = prompt_of(P4PC_PAD_CIRCLE);
    draw_quads(quads, p4_golden_camp_status_page_layout(&m, quads, 200));
    return 1;
}
/* Status page 3 (PS2 CampMenu modes 5 and 6, the member's Persona): the primary label state (CampMenu +0x1878, unit at +4) names the member; the Persona record gives the skills (+0xC) and
 * shdPersonaFillStatusBlock the stats, the resistances and the experience still needed. The tweens of these modes are not the status page's: the screen fades in with the menu's opacity and `frame`. */
static int status_persona_draw(const uint8_t *s, float op)
{
    static uint8_t block[64] __attribute__((aligned(8)));
    P4CampStatusPersona m;
    P4CampQuad quads[300];
    const int16_t unit = rd16(s + 0x187C);
    const uint8_t *record;
    uint16_t persona;
    int frame;
    if (unit < 1 || unit > P4_CAMP_STATUS_MEMBERS) return 0;
    record = datPersonaGetRecord((uint16_t)unit);
    if (!record) return 0;
    memset(&m, 0, sizeof m);
    copy_name(m.member, sizeof m.member, datPersonaNamePart1(unit));
    persona = datGetPersonaIdByUnit(unit);
    {
        const uint32_t golden_name = p4_golden_persona_name(persona);
        const uint8_t *row = datPersonaGetRow(persona);
        if (golden_name) copy_name(m.persona, sizeof m.persona, golden_name);
        else if (row) snprintf(m.persona, sizeof m.persona, "%.16s", (const char *)row);
    }
    snprintf(m.arcana, sizeof m.arcana, "%s", p4_golden_camp_arcana_name(datPersonaGetArcana(persona)));
    memset(block, 0, sizeof block);
    shdPersonaFillStatusBlock(record, block, 2);
    m.level = record[4];
    m.next_exp = (int)rd32(block + 56);
    for (int i = 0; i < 5; ++i) m.stat[i] = block[7 + i];
    for (int i = 0; i < 7; ++i) snprintf(m.resist[i], sizeof m.resist[i], "%s", p4_golden_camp_affinity_text((uint32_t)rd32(block + 20 + 4 * i)));
    for (int i = 0; i < 8; ++i) {
        const uint16_t id = (uint16_t)rd16(record + 0xC + 2 * i);
        const uint8_t *name = id ? func_00243840(id) : NULL;
        if (name) p4_golden_camp_name_ascii(m.skill[i], sizeof m.skill[i], (const char *)name);
    }
    m.art = persona;
    frame = rd16(s + 0x20);
    {   /* witness aid: P4PC_GOLDEN_CAMP_ART_FORCE=c0,c1,... cycles the art through these persona ids (hex) every 90 frames */
        static int force[16], forced = -1, forced_count;
        if (forced < 0) {
            const char *env = getenv("P4PC_GOLDEN_CAMP_ART_FORCE");
            forced = 0;
            while (env && *env && forced_count < 16) { force[forced_count++] = (int)strtol(env, (char **)&env, 16); if (*env == ',') ++env; }
            forced = 1;
        }
        if (forced_count) { static unsigned tick; m.art = force[(tick++ / 90u) % (unsigned)forced_count]; }
    }
    m.alpha = (uint8_t)(255.0f * op * (frame >= 6 ? 1.0f : (float)(frame < 0 ? 0 : frame) / 6.0f) + 0.5f);
    m.art_alpha = m.alpha; m.label_alpha = m.alpha; m.footer_alpha = m.alpha;
    m.prompt[0] = prompt_of(P4PC_PAD_SQUARE); m.prompt[1] = prompt_of(P4PC_PAD_CIRCLE);
    draw_quads(quads, p4_golden_camp_status_persona_layout(&m, quads, 300));
    return 1;
}
/* The camp's input hook (config/mirror_fixes.txt): in Golden mode every member's Persona page opens (the PS2 camp opens it for the hero only). */
int p4_golden_camp_status_persona_page(void) { return p4_game_mode() == P4_GAME_MODE_GOLDEN && ui.state > 0; }
int p4_golden_camp_status_draw(const uint8_t *s)
{
    P4CampStatusList m;
    P4CampQuad quads[200];
    int32_t flags;
    int count, cursor;
    float op;
    if (p4_game_mode() != P4_GAME_MODE_GOLDEN || !s) return 0;
    if (ui.state == 0) load_assets();
    if (ui.state < 0) return 0;
    flags = rd32(s + 0x1C);
    if (rd32(s + 0x18) == 4 && (flags & 0x10)) return status_page_draw(s, flags, (float)s[0] / 255.0f);
    if ((rd32(s + 0x18) == 5 || rd32(s + 0x18) == 6) && (flags & 0x10)) return status_persona_draw(s, (float)s[0] / 255.0f);
    if (!(flags & 8) || (flags & (0x10 | 0x20 | 0x80 | 0x400))) return 0;
    count = rd16(s + 0x32); cursor = rd16(s + 0x34);
    if (count < 1 || count > P4_CAMP_STATUS_MEMBERS || cursor < 0 || cursor >= count) return 0;
    op = (float)s[0] / 255.0f;
    memset(&m, 0, sizeof m);
    m.members = count; m.selected = cursor;
    for (int i = 0; i < count; ++i) {
        const int16_t id = rd16(s + 0x22 + 2 * i);
        copy_name(m.name[i], sizeof m.name[i], datPersonaNamePart1(id));
        m.level[i] = datCalcGetLevelById(id) & 0xFF;
        m.alpha[i] = (uint8_t)(s[0x40 + 0x30 * (1 + i) + 0x1A] * op + 0.5f);
        m.dx[i] = rdf(s + 0x40 + 0x30 * (1 + i) + 0x10) * 1.5f;
    }
    {
        const int id = rd16(s + 0x22 + 2 * cursor);
        m.bust = id >= 1 && id <= P4_CAMP_STATUS_MEMBERS ? P4_CAMP_BUST0 + id - 1 : 0;
    }
    m.label_alpha = (flags & 1) ? (uint8_t)(s[0x40 + 0x30 * 18 + 0x1A] * op + 0.5f) : 0;
    m.caption_alpha = (flags & 2) ? (uint8_t)(s[0x40 + 0x30 * 19 + 0x1A] * op + 0.5f) : 0;
    if (!m.caption_alpha) m.caption_alpha = m.label_alpha;
    m.bust_alpha = m.alpha[cursor];
    m.footer_alpha = (uint8_t)(s[0x40 + 0x30 * 16 + 0x1A] * op + 0.5f);
    m.footer_slide = rdf(s + 0x40 + 0x30 * 16 + 0x10) * 1.5f;
    m.prompt[0] = prompt_of(P4PC_PAD_CROSS);
    m.prompt[1] = prompt_of(P4PC_PAD_CIRCLE);
    draw_quads(quads, p4_golden_camp_status_list_layout(&m, quads, 200));
    return 1;
}
