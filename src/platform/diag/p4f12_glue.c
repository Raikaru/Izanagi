/* See p4f12_glue.h. */
#include "p4f12_glue.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <SDL3/SDL.h>

#include "../../render/p4gl.h"
#include "../config/support_page.h"
#include "../pad/pad_sdl.h"
#include "p4diag.h"
#include "p4pc/hostpath.h"
#include "p4pc/os.h"
#include "p4pc/mod_services.h"
#include "p4pc/ui_overlay.h"

extern void (*p4dt_update_hook)(void); /* src/platform/dt.c */

#define F12_UI_OWNER 0x46310001u /* owner id of the overlay items (a mod's is a small index; this one is never a mod) */
#define NOTICE_MAX 4
#define NOTICE_MS 5000
#define LINE_GLYPHS 40 /* of the overlay's 47: room for the plate's margin */

typedef struct Notice {
    char head[P4_UI_OVERLAY_TEXT_MAX];
    char body[P4_UI_OVERLAY_TEXT_MAX];
    uint32_t rgb;
} Notice;

static Notice queue[NOTICE_MAX];
static unsigned queue_count;
static int head_item = -1, body_item = -1;
static uint64_t shown_until_ms;

size_t p4f12_fold(char *out, size_t capacity, const char *source, size_t max_glyphs)
{
    size_t n = 0, limit = max_glyphs < capacity - 1 ? max_glyphs : capacity - 1;
    int cut = 0;

    if (capacity == 0) {
        return 0;
    }
    for (size_t i = 0; source[i] != '\0'; i++) {
        const unsigned char c = (unsigned char)source[i];

        if (c >= 0x80 && (c & 0xC0) == 0x80) {
            continue; /* a UTF-8 continuation byte folds into its lead byte's '?' */
        }
        if (n >= limit) {
            cut = 1;
            break;
        }
        out[n++] = (c >= 0x20 && c < 0x7F) ? (char)c : '?';
    }
    if (cut && limit >= 3) {
        out[limit - 3] = out[limit - 2] = out[limit - 1] = '.';
        n = limit;
    }
    out[n] = '\0';
    return n;
}

static uint64_t now_ms(void)
{
    return p4_os_now_ns() / 1000000u;
}

static void notice(const char *head, const char *body, int is_error)
{
    Notice *n;

    if (queue_count >= NOTICE_MAX) {
        return;
    }
    n = &queue[queue_count++];
    memset(n, 0, sizeof *n);
    n->rgb = is_error ? 0xFF8080 : 0xFFD84C;
    p4f12_fold(n->head, sizeof n->head, head, LINE_GLYPHS);
    p4f12_fold(n->body, sizeof n->body, body, LINE_GLYPHS);
    if (n->body[0] == '\0') {
        memcpy(n->body, "-", 2);
    }
}

static int add_text(float y, uint32_t rgb, const char *text)
{
    P4UiOverlayItem item;

    memset(&item, 0, sizeof item);
    item.kind = P4_UI_ITEM_TEXT;
    item.context = P4_UI_CONTEXT_SCREEN;
    item.x = 320.0f;
    item.y = y;
    item.align = P4_UI_ALIGN_CENTER;
    item.rgb = rgb;
    item.alpha = 255;
    item.scale = 1.0f;
    item.plate = 1;
    item.fade = 1;
    item.width = 620;
    item.text = text;
    return p4_ui_overlay_add(F12_UI_OWNER, &item);
}

/* The overlay's SCREEN layer is drawn by the game-services draw seam, which is only switched on when something tells it a row or item exists (a Lua mod's
 * overlay does through lua_overlay.c). With no mod running the seam's hooks are not even made yet: make them, and say the items changed. */
static void overlay_changed(void)
{
    p4_mod_services_prepare();
    p4_mod_hud_status_changed();
}

static void clear_shown(void)
{
    if (head_item >= 0) {
        p4_ui_overlay_remove(F12_UI_OWNER, head_item);
    }
    if (body_item >= 0) {
        p4_ui_overlay_remove(F12_UI_OWNER, body_item);
    }
    head_item = body_item = -1;
    overlay_changed();
}

static void drop_first(void)
{
    if (queue_count > 0) {
        queue_count--;
        memmove(&queue[0], &queue[1], queue_count * sizeof queue[0]);
    }
}

/* One notice at a time, five seconds each, under the top of the screen (RetroAchievements' toasts are above). */
static void pump_notice(void)
{
    const uint64_t t = now_ms();

    if (head_item >= 0) {
        if (t < shown_until_ms) {
            return;
        }
        clear_shown();
        drop_first();
    }
    if (queue_count > 0) {
        head_item = add_text(64.0f, queue[0].rgb, queue[0].head);
        body_item = add_text(88.0f, 0xFFFFFF, queue[0].body);
        if (head_item < 0 || body_item < 0) {
            clear_shown(); /* the overlay is full (a mod's text runs): tried again at the next update, the notice waits */
            return;
        }
        shown_until_ms = t + NOTICE_MS;
        overlay_changed();
    }
}

static void after_update(void)
{
    p4support_update();
    pump_notice();
}

static void context(char *out, size_t capacity)
{
    P4DiagArea area;
    char text[96];
    char red[160];

    p4diag_area_read(&area);
    p4diag_area_format(&area, text, sizeof text);
    p4diag_redact(text, red, sizeof red);
    snprintf(out, capacity, "area: %s", red);
}

static void bundled_mods(char *out, size_t capacity)
{
    const char *env = p4_host_getenv("P4PC_BUNDLED_MOD_DIR");
    const char *base;

    out[0] = '\0';
    if (env != NULL) {
        snprintf(out, capacity, "%s", env); /* set and empty: none */
        return;
    }
    base = SDL_GetBasePath();
    if (base != NULL) {
        snprintf(out, capacity, "%smods", base);
    }
}

static void key(void)
{
    p4support_f12();
}

void p4f12_install(void)
{
    P4SupportF12 f12;

    memset(&f12, 0, sizeof f12);
    f12.snapshot_request = p4gl_context_snapshot_request;
    f12.snapshot_state = p4gl_context_snapshot_state;
    f12.context = context;
    f12.notice = notice;
    f12.bundled_mods = bundled_mods;
    if (p4support_set_f12(&f12) != 0) {
        return;
    }
    p4pc_pad_set_diag_key_hook(key);
    p4dt_update_hook = after_update;
}
