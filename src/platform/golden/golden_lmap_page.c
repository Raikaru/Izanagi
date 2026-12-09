/* The second page of Golden's town map list (include/p4pc/golden_lmap_page.h). */
#include "p4pc/golden_lmap_page.h"
#include "p4pc/gmem.h"
#include "p4pc/guest.h"
#include "p4pc/mod_resources.h"
#include "p4pc/ui_overlay.h"
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

extern uint8_t *PrimAllocQueueNode(void);
extern void PrimAppendNode(uint8_t *queue, uint8_t *node);
extern int frFontExDrawTextDeferredWithCharWidth(float x, float y, float depth, int color, signed char mode, int font, const char *text, int flags,
    int unused, void *queue, int spacing);

#define QUEUE(index) (0x00793e80u + (index) * 0x30u)
#define FONT_SCALE 0x007645a0u
enum { FONT = 1, TEXT_SLOTS = 8, TEXT_BYTES = 64, COMMANDS = 16 };
typedef struct DrawCommand { uint32_t token; float x, y, depth, sx, sy; uint32_t rgba; } DrawCommand;
static struct { int state; P4Resources *resources; uint32_t white, text_arena; DrawCommand commands[COMMANDS]; unsigned command_next, text_next; } page;

static void draw_command(uint8_t *payload, int32_t index)
{
    DrawCommand c = page.commands[(unsigned)index % COMMANDS];
    (void)payload;
    if (p4_resources_pin(c.token)) return;
    p4_resources_draw(c.token, c.x, c.y, c.depth, c.rgba, c.sx, c.sy);
    p4_resources_release(c.token);
}
static void queue_rect(float x0, float y0, float x1, float y1, float depth, uint32_t rgba)
{
    uint8_t *node = PrimAllocQueueNode();
    uint32_t address;
    unsigned index;
    if (!node) return;
    index = page.command_next++ % COMMANDS;
    page.commands[index] = (DrawCommand){page.white, x0, y0, depth, x1 - x0, y1 - y0, rgba};
    address = P4_H2G(node);
    P4_G32(address + 8u) = p4_fn_h2g_sig(draw_command, "vpi");
    P4_G32(address + 12u) = 0;
    P4_G32(address + 16u) = index;
    P4_G32(address + 20u) = 0;
    P4_G32(address + 24u) = 0;
    PrimAppendNode(P4_G2H(QUEUE(0xd7)), node);
}
static void queue_text(float x, float y, float scale, unsigned rgb, const char *string)
{
    int32_t base = (int32_t)P4_G32(FONT_SCALE);
    char *slot;
    if (!page.text_arena || page.text_next >= TEXT_SLOTS || !string[0]) return;
    slot = P4_GPTR(char, page.text_arena + page.text_next++ * TEXT_BYTES);
    snprintf(slot, TEXT_BYTES, "%s", string);
    P4_G32(FONT_SCALE) = (uint32_t)lroundf((float)(base > 0 ? base : 128) * scale);
    frFontExDrawTextDeferredWithCharWidth(x, y, 58990.0f, (int)(rgb << 8 | 255u), 8, FONT, slot, 0, 0, P4_G2H(QUEUE(0xd7)), -1);
    P4_G32(FONT_SCALE) = (uint32_t)base;
}
static int prepare(void)
{
    static const uint8_t white[4] = {255, 255, 255, 255};
    P4ContentSource source;
    if (page.state) return page.state > 0 ? 0 : -1;
    page.state = -1;
    memset(&source, 0, sizeof source);
    source.origin = P4_TEXTURE_OVERRIDE;
    source.rank = P4_CONTENT_RANK_GOLDEN_CACHE;
    snprintf(source.provider, sizeof source.provider, "golden.lmap");
    snprintf(source.key, sizeof source.key, "golden-lmap::white");
    page.resources = p4_resources_create(1u << 20);
    if (!page.resources || p4_resources_image(page.resources, "golden.lmap", "golden.lmap:white", &source, white, sizeof white, 1, 1, 1, &page.white) ||
        p4_resources_freeze(page.resources, 1) || !(page.text_arena = p4_gport_alloc(TEXT_SLOTS * TEXT_BYTES, 16))) {
        fprintf(stderr, "Golden town map: the second page's drawing resources could not be made, the page is not drawn%c", 10);
        return -1;
    }
    page.state = 1;
    return 0;
}
void p4_golden_lmap_page_draw(const char *const *rows, int count, int selected, const char *footer)
{
    if (prepare()) return;
    page.text_next = 0;
    p4_ui_overlay_layer_begin();
    /* the PS2 list's rows sit at x 125..405, y 300..440 of the 640 x 448 canvas (the Golden map frame, witnessed at 2x) */
    queue_rect(109.0f, 283.0f, 423.0f, 445.0f, 59350.0f, 0x90EBEBEBu);   /* the border first, the plate over it (queue order) */
    queue_rect(112.0f, 286.0f, 420.0f, 442.0f, 59300.0f, 0xF0101018u);
    for (int i = 0; i < count && i < 5; ++i)
        queue_text(130.0f, 294.0f + 28.0f * (float)i, 1.0f, i == selected ? 0xFFFFFFu : 0xE08020u, rows[i]);
    if (footer) queue_text(130.0f, 294.0f + 28.0f * 3.0f + 8.0f, 0.8f, 0xFFE060u, footer);
}
