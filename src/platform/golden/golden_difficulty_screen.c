/* Golden's new-game difficulty screen (include/p4pc/golden_difficulty_screen.h). */
#include "p4pc/golden_difficulty_screen.h"
#include "p4pc/golden_atlas.h"
#include "p4pc/golden_difficulty_flow.h"
#include "p4pc/golden_difficulty_native.h"
#include "p4pc/golden_difficulty_text.h"
#include "p4pc/golden_message.h"
#include "p4pc/golden_texture.h"
#include "p4pc/game_mode.h"
#include "p4pc/gmem.h"
#include "p4pc/guest.h"
#include "p4pc/mod_resources.h"
#include "p4pc/ui_overlay.h"
#include "golden_cpk_vfs.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

extern uint8_t *PrimAllocQueueNode(void);
extern void PrimAppendNode(uint8_t *queue, uint8_t *node);
extern int frFontExDrawTextDeferredWithCharWidth(float x, float y, float depth, int color, signed char mode, int font, const char *text, int flags,
    int unused, void *queue, int spacing);
extern void sdkListStateConfigure(uint8_t *state, int32_t rows, int32_t count, int32_t cursor, int32_t scroll);
extern void sdkListStateSetSecondaryMasks(uint8_t *state, uint16_t a, uint16_t b, uint16_t c, uint16_t d);
extern int32_t sdkListStateHandleInput(uint8_t *state);
extern void sdkSndStartStream(int32_t, int32_t, int32_t, int32_t);
extern void p4gl_context_capture_next(const char *path);   /* render/p4gl_context.c: write the next presented frame to a PNG */

#define QUEUE(index) (0x00793e80u + (index) * 0x30u)
#define FONT_SCALE 0x007645a0u
#define PAD_EDGE 0x008C024Eu       /* the pad edge word the game polls: 0x40 Cross, 0x20 Circle */
enum { FONT = 1, TEXT_SLOTS = 48, TEXT_BYTES = 96, COMMANDS = 1024, FADE_TICKS = 15, BIKE_FRAMES = 8 };

/* The reference space of Golden's screens is 960x540 (the exe's draw code: half-size quads of 1920x1080); the port's canvas is 640x448: scaled by 2/3 and centred vertically. */
static float cx(float x) { return x * (640.0f / 960.0f); }
static float cy(float y) { return 44.0f + y * (640.0f / 960.0f); }

typedef struct Assets {
    int state;                    /* 0 not tried, 1 ready, -1 failed */
    uint8_t *message_bytes, *help_bytes, *table_bytes;
    P4GoldenMessage message, help;
    P4GoldenModeTable table;
    P4Resources *resources;
    uint32_t white, arrow, picture, bike[BIKE_FRAMES];
    unsigned bike_count;
    float picture_x, picture_y, picture_w, picture_h;      /* reference units */
    float bike_w, bike_h;
    char name[P4_MODE_ROWS][P4_MODE_TEXT_LINE];
} Assets;
typedef struct DrawCommand { uint32_t token; float x, y, depth, sx, sy; uint32_t rgba; } DrawCommand;

static Assets assets;
static struct {
    int active, done;
    P4GoldenModeFlow flow;
    unsigned tick, fade_out;
    uint32_t text_arena;
    unsigned text_next;
    DrawCommand commands[COMMANDS];
    unsigned command_next;
} screen;

static void free_assets(void)
{
    if (assets.resources) p4_resources_retire(assets.resources);
    free(assets.message_bytes); free(assets.help_bytes); free(assets.table_bytes);
    memset(&assets, 0, sizeof assets);
    assets.state = -1;
}
static int read_member(const char *name, uint8_t **bytes, size_t *size)
{
    char key[160];
    snprintf(key, sizeof key, "title/mode_init.arc/%s", name);   /* a CPK file of its own (data_e.cpk), a PAK inside */
    return p4_golden_vfs_read_member(key, bytes, size);
}
static int add_image(const char *name, const uint8_t *rgba, uint32_t width, uint32_t height, uint32_t *token)
{
    P4ContentSource source;
    char key[96];
    memset(&source, 0, sizeof source);
    source.origin = P4_TEXTURE_OVERRIDE;
    source.rank = P4_CONTENT_RANK_GOLDEN_CACHE;
    snprintf(source.provider, sizeof source.provider, "golden.difficulty");
    snprintf(source.key, sizeof source.key, "golden-difficulty::%s", name);
    snprintf(key, sizeof key, "golden.difficulty:%s", name);
    return p4_resources_image(assets.resources, "golden.difficulty", key, &source, rgba, (size_t)width * height * 4u, width, height, 1, token);
}
/* Averages 2x2 blocks (the picture is 1920x1080, the reference space half of it). */
static uint8_t *halve(const uint8_t *rgba, uint32_t width, uint32_t height, uint32_t x0, uint32_t y0, uint32_t w, uint32_t h)
{
    const uint32_t ow = (w + 1) / 2, oh = (h + 1) / 2;
    uint8_t *out = malloc((size_t)ow * oh * 4u);
    if (!out) return NULL;
    for (uint32_t y = 0; y < oh; ++y)
        for (uint32_t x = 0; x < ow; ++x) {
            unsigned sum[4] = {0, 0, 0, 0}, n = 0;
            for (uint32_t dy = 0; dy < 2; ++dy)
                for (uint32_t dx = 0; dx < 2; ++dx) {
                    const uint32_t sx = x0 + 2 * x + dx, sy = y0 + 2 * y + dy;
                    if (sx >= x0 + w || sy >= y0 + h || sx >= width || sy >= height) continue;
                    const uint8_t *p = rgba + ((size_t)sy * width + sx) * 4u;
                    for (int c = 0; c < 4; ++c) sum[c] += p[c];
                    ++n;
                }
            for (int c = 0; c < 4; ++c) out[((size_t)y * ow + x) * 4u + c] = (uint8_t)(n ? sum[c] / n : 0);
        }
    return out;
}
static int load_picture(void)
{
    uint8_t *bytes = NULL, *small = NULL;
    size_t size = 0;
    P4GoldenTexture texture;
    uint32_t minx = UINT32_MAX, miny = UINT32_MAX, maxx = 0, maxy = 0;
    int result = -1;
    memset(&texture, 0, sizeof texture);
    if (read_member("f48_01a01.tmx", &bytes, &size) || p4_golden_texture_decode(bytes, size, &texture) || !texture.level_count) goto done;
    {
        const P4GoldenTextureLevel *level = &texture.levels[0];
        for (uint32_t y = 0; y < level->height; ++y)
            for (uint32_t x = 0; x < level->width; ++x) {
                const uint8_t *p = level->rgba + ((size_t)y * level->width + x) * 4u;
                if (p[3] > 8 && (p[0] > 8 || p[1] > 8 || p[2] > 8)) {
                    if (x < minx) minx = x;
                    if (y < miny) miny = y;
                    if (x > maxx) maxx = x;
                    if (y > maxy) maxy = y;
                }
            }
        if (minx == UINT32_MAX) goto done;                    /* a black picture: nothing to draw */
        minx &= ~1u; miny &= ~1u;
        {
            const uint32_t w = maxx - minx + 1, h = maxy - miny + 1;
            small = halve(level->rgba, level->width, level->height, minx, miny, w, h);
            if (!small) goto done;
            assets.picture_x = (float)(minx / 2); assets.picture_y = (float)(miny / 2);
            assets.picture_w = (float)((w + 1) / 2); assets.picture_h = (float)((h + 1) / 2);
            if (add_image("picture", small, (w + 1) / 2, (h + 1) / 2, &assets.picture)) goto done;
        }
    }
    result = 0;
done:
    free(small);
    p4_golden_texture_free(&texture);
    free(bytes);
    return result;
}
static int load_bike(void)
{
    uint8_t *bytes = NULL, *crop = NULL;
    size_t size = 0;
    P4GoldenAtlas atlas;
    int result = -1;
    memset(&atlas, 0, sizeof atlas);
    if (read_member("bike.spr", &bytes, &size) || p4_golden_atlas_open(bytes, size, &atlas) || atlas.sprite_count < BIKE_FRAMES) goto done;
    for (unsigned i = 0; i < BIKE_FRAMES; ++i) {
        P4GoldenSprite sprite;
        char name[16];
        uint32_t w, h;
        if (p4_golden_atlas_sprite(&atlas, (int)i, &sprite) || sprite.x1 <= sprite.x0 || sprite.y1 <= sprite.y0) goto done;
        w = (uint32_t)(sprite.x1 - sprite.x0); h = (uint32_t)(sprite.y1 - sprite.y0);   /* the physical corners: twice the logical size */
        free(crop);
        crop = malloc((size_t)w * h * 4u);
        if (!crop || p4_golden_atlas_crop(&atlas, (int)i, crop, (size_t)w * h * 4u)) goto done;
        snprintf(name, sizeof name, "bike%u", i);
        if (add_image(name, crop, w, h, &assets.bike[i])) goto done;
        assets.bike_w = (float)sprite.width; assets.bike_h = (float)sprite.height;
        ++assets.bike_count;
    }
    result = 0;
done:
    free(crop);
    p4_golden_atlas_free(&atlas);
    free(bytes);
    return result;
}
/* The cursor arrow of the list (P4G.exe 0x7180B0: a small right-pointing wedge in the row's colour); drawn as a 38 x 22 white wedge, tinted at draw time. */
static int load_arrow(void)
{
    uint8_t wedge[38 * 22 * 4];
    memset(wedge, 255, sizeof wedge);
    for (int y = 0; y < 22; ++y)
        for (int x = 0; x < 38; ++x) {
            const float half = 11.0f * (1.0f - (float)x / 38.0f);
            const float d = fabsf((float)y + 0.5f - 11.0f);
            wedge[((size_t)y * 38 + (size_t)x) * 4 + 3] = d <= half ? 255 : 0;
        }
    return add_image("arrow", wedge, 38, 22, &assets.arrow);
}
static int load_assets(void)
{
    size_t size;
    static const uint8_t white[4] = {255, 255, 255, 255};
    const char *step = "mode_init.bmd";
    char reason[160] = "";
    assets.state = -1;
    if (read_member("mode_init.bmd", &assets.message_bytes, &size) || p4_golden_message_open(assets.message_bytes, size, &assets.message)) goto fail;
    step = "mode_init_help.bmd";
    if (read_member("mode_init_help.bmd", &assets.help_bytes, &size) || p4_golden_message_open(assets.help_bytes, size, &assets.help)) goto fail;
    step = "modeTable.bin";
    if (read_member("modeTable.bin", &assets.table_bytes, &size) || p4_golden_mode_table_parse(assets.table_bytes, size, &assets.table, reason, sizeof reason)) goto fail;
    step = "the difficulty names";
    for (unsigned i = 0; i < P4_MODE_ROWS; ++i) {
        P4GoldenModePage page;
        if (p4_golden_mode_page_text(&assets.message, 2, (uint16_t)i, NULL, &page) || page.count != 1) goto fail;
        snprintf(assets.name[i], sizeof assets.name[i], "%s", page.line[0]);
    }
    step = "the image resources";
    assets.resources = p4_resources_create(48u << 20);
    if (!assets.resources || add_image("white", white, 1, 1, &assets.white) || load_arrow()) goto fail;
    step = "the disclaimer picture / bike frames";
    if (load_picture() || load_bike()) goto fail;
    if (p4_resources_freeze(assets.resources, 1)) goto fail;
    assets.state = 1;
    return 0;
fail:
    fprintf(stderr, "Golden difficulty screen: %s could not be loaded%s%s, Normal is chosen%c", step, reason[0] ? ": " : "", reason, 10);
    free_assets();
    return -1;
}

/* ---- drawing ------------------------------------------------------------------------------------------------------------------------------------------------------------- */
static void draw_command(uint8_t *payload, int32_t index)
{
    DrawCommand c;
    (void)payload;
    c = screen.commands[(unsigned)index % COMMANDS];
    if (p4_resources_pin(c.token)) return;
    p4_resources_draw(c.token, c.x, c.y, c.depth, c.rgba, c.sx, c.sy);
    p4_resources_release(c.token);
}
static void queue_image(uint32_t token, float x, float y, float depth, uint32_t rgba, float sx, float sy)
{
    uint8_t *node = PrimAllocQueueNode();
    uint32_t address;
    unsigned index;
    if (!node || !token) return;
    index = screen.command_next++ % COMMANDS;
    screen.commands[index] = (DrawCommand){token, x, y, depth, sx, sy, rgba};
    address = P4_H2G(node);
    P4_G32(address + 8u) = p4_fn_h2g_sig(draw_command, "vpi");
    P4_G32(address + 12u) = 0;
    P4_G32(address + 16u) = index;
    P4_G32(address + 20u) = 0;
    P4_G32(address + 24u) = 0;
    PrimAppendNode(P4_G2H(QUEUE(0xd7)), node);
}
static uint32_t rgba(unsigned r, unsigned g, unsigned b, unsigned a) { return r | g << 8 | b << 16 | a << 24; }
static void rect(float x0, float y0, float x1, float y1, float depth, uint32_t colour)
{
    queue_image(assets.white, cx(x0), cy(y0), depth, colour, cx(x1) - cx(x0), cy(y1) - cy(y0));
}
static void text(float x, float y, float scale, unsigned rgb, unsigned alpha, const char *string)
{
    char *slot;
    int32_t base = (int32_t)P4_G32(FONT_SCALE);
    if (!screen.text_arena || screen.text_next >= TEXT_SLOTS || !string[0]) return;
    slot = P4_GPTR(char, screen.text_arena + screen.text_next++ * TEXT_BYTES);
    snprintf(slot, TEXT_BYTES, "%s", string);
    P4_G32(FONT_SCALE) = (uint32_t)lroundf((float)(base > 0 ? base : 128) * scale);
    frFontExDrawTextDeferredWithCharWidth(cx(x), cy(y), 58990.0f, (int)(rgb << 8 | (alpha & 255u)), 8, FONT, slot, 0, 0, P4_G2H(QUEUE(0xd7)), -1);
    P4_G32(FONT_SCALE) = (uint32_t)base;
}
static void lines(const P4GoldenModePage *page, float x, float y, float step, float scale, unsigned alpha)
{
    for (unsigned i = 0; i < page->count; ++i) text(x, y + step * (float)i, scale, 0xFFFFFF, alpha, page->line[i]);
}
static void panel(float x0, float y0, float x1, float y1, unsigned alpha)
{
    rect(x0 - 3, y0 - 3, x1 + 3, y1 + 3, 59300.0f, rgba(235, 235, 235, alpha * 90 / 255));
    rect(x0, y0, x1, y1, 59200.0f, rgba(16, 16, 24, alpha * 215 / 255));
}
/* The colours of the retail screens (measured on a Steam frame of the list; the exe's own theme struct holds the same family: row colours Q+0x18.. are the arrows' colours). */
#define COLOR_YELLOW 254, 245, 30
#define COLOR_DARK 37, 37, 37
#define COLOR_BAND 69, 69, 69
#define COLOR_PILL 251, 181, 29
static const unsigned row_color[5][3] = {{0, 168, 255}, {255, 138, 0}, {76, 201, 0}, {197, 96, 249}, {255, 0, 0}};
static float plate_bottom;      /* the yellow plate's lower edge, in reference units: it settles on the selected row (P4G.exe 0x95F9A4: 125 + 50 * row) */
static void draw_screen(unsigned fade)
{
    const P4GoldenModeFlow *flow = &screen.flow;
    P4GoldenModePage page;
    const char *name = assets.name[flow->cursor];
    const unsigned alpha = fade > 255 ? 255 : fade;
    screen.text_next = 0;
    p4_ui_overlay_layer_begin();
    rect(0, -100, 960, 640, 59900.0f, flow->phase == P4_MODE_PHASE_LIST ? rgba(COLOR_DARK, 255) : rgba(0, 0, 0, 255));
    if (assets.picture && flow->phase != P4_MODE_PHASE_LIST) queue_image(assets.picture, cx(assets.picture_x), cy(assets.picture_y), 59800.0f, rgba(255, 255, 255, alpha),
        640.0f / 960.0f, 640.0f / 960.0f);
    if (flow->phase == P4_MODE_PHASE_LIST) {
        /* Golden's list (P4G.exe 0x7180B0 and a retail frame): a yellow plate from the top down to the selected row, the rows above it and the selected one in dark type, the
         * rows below in yellow on the dark ground, the title in an orange pill, the cursor arrow in the row's colour, the bike dark on the plate's edge, the help text in a
         * full-width grey band (0x719130: 960 x 122 at y 384). Rows are 50 units apart from the centre y 104.5; the selected row sits 31 units to the left. */
        const float target = 125.0f + 50.0f * (float)flow->cursor;
        const float row_x = 125.0f, row_center = 104.5f, step = 50.0f, cell_half = 21.0f;
        plate_bottom += (target - plate_bottom) * 0.35f;
        if (fabsf(target - plate_bottom) < 0.3f) plate_bottom = target;
        rect(0, -100, 960, plate_bottom, 59850.0f, rgba(COLOR_YELLOW, alpha));
        rect(0, 19.0f, 374.0f, 58.5f, 59700.0f, rgba(COLOR_PILL, alpha));
        text(50.0f, 39.0f - 22.0f, 1.0f, 0x252525, alpha, assets.table.init_title);
        for (int i = 0; i < P4_MODE_ROWS; ++i) {
            const int selected = i == flow->cursor;
            const unsigned rgb = row_center + step * (float)i <= plate_bottom ? 0x252525u : 0xFEF51Eu;   /* dark while the plate covers the row (it settles after a move) */
            text(row_x + (selected ? -31.0f : 0.0f), row_center + step * (float)i - cell_half, 1.35f, rgb, alpha, assets.name[i]);
        }
        if (assets.arrow) {
            const float y = row_center + step * (float)flow->cursor;
            queue_image(assets.arrow, cx(65.0f), cy(y - 5.5f), 59100.0f, rgba(row_color[flow->cursor][0], row_color[flow->cursor][1], row_color[flow->cursor][2], alpha),
                (19.0f / 38.0f) * (640.0f / 960.0f), (11.0f / 22.0f) * (640.0f / 960.0f));
        }
        if (assets.bike_count) {
            const unsigned frame = (screen.tick / 2u) % assets.bike_count;
            const float s = 0.7f + (plate_bottom - 125.0f) / 500.0f;   /* 0x717F50: 0.7 + (y - 125) * 0.1 / 50 of the logical size; the image holds twice that */
            const float draw = s * 0.5f * (640.0f / 960.0f);
            queue_image(assets.bike[frame], cx(746.0f - 0.5f * assets.bike_w * s), cy(plate_bottom - assets.bike_h * s), 59100.0f, rgba(COLOR_DARK, alpha), draw, draw);
        }
        rect(0, 384.0f, 960, 506.0f, 59600.0f, rgba(COLOR_BAND, alpha));
        if (!p4_golden_mode_page_text(&assets.help, (uint32_t)flow->cursor, 0, NULL, &page)) lines(&page, 82.0f, 390.0f, 34.0f, 1.1f, alpha);
    } else if (flow->phase == P4_MODE_PHASE_INTRO) {
        panel(60.0f, 384.0f, 900.0f, 506.0f, alpha);
        if (!p4_golden_mode_page_text(&assets.message, 1, (uint16_t)flow->page, NULL, &page)) lines(&page, 92.0f, 402.0f, 30.0f, 0.95f, alpha);
    } else if (flow->phase == P4_MODE_PHASE_CONFIRM) {
        panel(60.0f, 384.0f, 900.0f, 506.0f, alpha);
        if (!p4_golden_mode_page_text(&assets.message, flow->round ? 7 : 3, (uint16_t)flow->page, name, &page)) lines(&page, 92.0f, 402.0f, 30.0f, 0.95f, alpha);
        if (flow->page == 1) {
            panel(770.0f, 292.0f, 910.0f, 372.0f, alpha);
            for (unsigned i = 0; i < 2; ++i) {
                char label[P4_MODE_TEXT_LINE + 4];
                const int selected = flow->yes == (i == 0);
                if (p4_golden_mode_page_text(&assets.message, 0, (uint16_t)i, NULL, &page)) continue;
                snprintf(label, sizeof label, "%s%s", selected ? "> " : "  ", page.line[0]);
                text(790.0f, 300.0f + 36.0f * (float)i, 1.1f, selected ? 0xFFFFFF : 0x9A9AA8, alpha, label);
            }
        }
    }
    if (screen.fade_out) {
        const unsigned shade = screen.fade_out * 255u / FADE_TICKS;
        rect(0, -100, 960, 640, 59000.0f, rgba(0, 0, 0, shade > 255 ? 255 : shade));
    }
}

/* ---- the command -------------------------------------------------------------------------------------------------------------------------------------------------------------- */
/* Witness diagnostics (hidden runs): P4PC_GOLDEN_DIFFICULTY_SCRIPT="w60,cross,w20,down,cross" replaces the pad with scripted presses (wN waits N updates; cross, circle, up, down),
 * P4PC_GOLDEN_DIFFICULTY_CAPTURE=<path prefix> writes a PNG of the frame after every phase change (<prefix>_<n>.png). Both are read once; neither exists without the variable. */
static unsigned scripted_input(int *scripted)
{
    static const char *script;
    static int read, wait;
    *scripted = 0;
    if (!read) { script = getenv("P4PC_GOLDEN_DIFFICULTY_SCRIPT"); read = 1; }
    if (!script || !*script) return 0;
    *scripted = 1;
    if (wait > 0) { --wait; return 0; }
    while (*script == ',' || *script == ' ') ++script;
    if (!*script) return 0;
    if (*script == 'w') { wait = atoi(script + 1); while (*script && *script != ',') ++script; return 0; }
    {
        unsigned bit = 0;
        if (!strncmp(script, "cross", 5)) bit = P4_MODE_PRESS_CONFIRM;
        else if (!strncmp(script, "circle", 6)) bit = P4_MODE_PRESS_CANCEL;
        else if (!strncmp(script, "up", 2)) bit = P4_MODE_PRESS_UP;
        else if (!strncmp(script, "down", 4)) bit = P4_MODE_PRESS_DOWN;
        while (*script && *script != ',') ++script;
        return bit;
    }
}
static void capture_state(const char *what)
{
    static const char *prefix;
    static int read;
    static unsigned n;
    char path[512];
    if (!read) { prefix = getenv("P4PC_GOLDEN_DIFFICULTY_CAPTURE"); read = 1; }
    if (!prefix || !*prefix) return;
    snprintf(path, sizeof path, "%s_%02u_%s.png", prefix, n++, what);
    p4gl_context_capture_next(path);
}
static unsigned read_input(void)
{
    int scripted;
    unsigned pressed = scripted_input(&scripted);
    if (scripted) return pressed;
    const uint16_t edge = P4_G16(PAD_EDGE);
    if (edge & 0x40u) pressed |= P4_MODE_PRESS_CONFIRM;
    if (edge & 0x20u) pressed |= P4_MODE_PRESS_CANCEL;
    {
        uint8_t query[0x30];
        const int32_t rows = screen.flow.phase == P4_MODE_PHASE_LIST ? P4_MODE_ROWS : 2;
        const int32_t cursor = screen.flow.phase == P4_MODE_PHASE_LIST ? screen.flow.cursor : screen.flow.yes ? 0 : 1;
        memset(query, 0, sizeof query);
        sdkListStateConfigure(query, rows, rows, cursor, 0);
        sdkListStateSetSecondaryMasks(query, 0x4000, 0x1000, 0, 0);
        if (sdkListStateHandleInput(query)) {
            int32_t moved;
            memcpy(&moved, query + 0x24, sizeof moved);
            if (moved > cursor) pressed |= P4_MODE_PRESS_DOWN;
            else if (moved < cursor) pressed |= P4_MODE_PRESS_UP;
        }
    }
    return pressed;
}
static void apply(int row)
{
    int word = -1;
    if (assets.state > 0) word = p4_golden_difficulty_apply_preset(&assets.table, (unsigned)row);
    else p4_golden_difficulty_choose_normal();
    fprintf(stderr, "Golden difficulty: %s chosen (row %d), the preset's flags are set, the word is %d%c", assets.state > 0 ? assets.name[row] : "NORMAL", row, word, 10);
}
int p4_golden_difficulty_screen_active(void) { return screen.active && !screen.done; }
int p4_golden_difficulty_screen_run(void)
{
    if (p4_game_mode() != P4_GAME_MODE_GOLDEN) return 1;
    if (!screen.active) {
        memset(&screen.flow, 0, sizeof screen.flow);
        screen.tick = screen.fade_out = screen.text_next = screen.command_next = 0;
        screen.done = 0;
        if (assets.state == 0) load_assets();
        if (assets.state < 0) { p4_golden_difficulty_choose_normal(); screen.done = 1; return 1; }
        if (!screen.text_arena) screen.text_arena = p4_gport_alloc(TEXT_SLOTS * TEXT_BYTES, 16);
        if (!screen.text_arena) { p4_golden_difficulty_choose_normal(); screen.done = 1; return 1; }
        p4_golden_mode_flow_init(&screen.flow, 0);
        plate_bottom = 125.0f + 50.0f * (float)screen.flow.cursor;
        screen.active = 1;
    }
    if (screen.done) return 1;
    ++screen.tick;
    if (screen.flow.phase != P4_MODE_PHASE_DONE) {
        const int event = p4_golden_mode_flow_step(&screen.flow, screen.tick > FADE_TICKS ? read_input() : 0);
        if (screen.tick == FADE_TICKS + 2) capture_state("intro0");
        if (event) {
            static const char *const phases[] = {"intro", "list", "confirm", "done"};
            char what[32];
            snprintf(what, sizeof what, "%s%d_c%d", phases[screen.flow.phase], screen.flow.page, screen.flow.cursor);
            capture_state(what);
        }
        if (event == P4_MODE_EVENT_MOVED) sdkSndStartStream(0, 1, 0, 0);
        else if (event == P4_MODE_EVENT_PAGE || event == P4_MODE_EVENT_OPEN_CONFIRM || event == P4_MODE_EVENT_APPLY) sdkSndStartStream(0, 0, 0, 1);
        else if (event == P4_MODE_EVENT_DECLINE) sdkSndStartStream(0, 2, 0, 4);
        if (event == P4_MODE_EVENT_APPLY) apply(screen.flow.chosen);
    } else if (++screen.fade_out > FADE_TICKS) {
        screen.done = 1; screen.active = 0;
        return 1;
    }
    draw_screen(screen.tick >= FADE_TICKS ? 255u : screen.tick * 255u / FADE_TICKS);
    return 0;
}
