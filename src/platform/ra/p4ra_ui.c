/* RetroAchievements toasts: see p4ra_ui.h. */
#include "p4ra_ui.h"

#include <stdio.h>
#include <string.h>

#include "p4pc/ui_overlay.h"

#define TOAST_TICKS 150 /* 5 s at the PS2's 30 ticks a second */
#define QUEUE_MAX 8
#define LINE_GLYPHS 40 /* of the overlay's 47: room for the plate's margin */

typedef struct Toast {
    char head[P4_UI_OVERLAY_TEXT_MAX];
    char body[P4_UI_OVERLAY_TEXT_MAX];
    uint32_t rgb;
} Toast;

static Toast queue[QUEUE_MAX];
static unsigned queue_count;
static int shown = -1, head_item = -1, body_item = -1;
static int ticks_left;

size_t p4ra_ui_fold(char *out, size_t capacity, const char *source, size_t max_glyphs)
{
    size_t n = 0, i, limit = max_glyphs < capacity - 1 ? max_glyphs : capacity - 1;
    int cut = 0;

    if (capacity == 0) {
        return 0;
    }
    for (i = 0; source[i] != '\0'; i++) {
        unsigned char c = (unsigned char)source[i];

        if (c >= 0x80 && (c & 0xC0) == 0x80) {
            continue; /* a UTF-8 continuation byte folds into the lead byte's '?' */
        }
        if (n >= limit) {
            cut = 1;
            break;
        }
        out[n++] = (c >= 0x20 && c < 0x7F) ? (char)c : '?';
    }
    if (cut && limit >= 3) {
        out[limit - 3] = '.';
        out[limit - 2] = '.';
        out[limit - 1] = '.';
        n = limit;
    }
    out[n] = '\0';
    return n;
}

void p4ra_ui_push(P4RaNoticeKind kind, const char *title, const char *text, unsigned points)
{
    Toast *t;
    char buffer[96];

    if (queue_count >= QUEUE_MAX) {
        return; /* a burst of notices: the newest are dropped, the log has them */
    }
    t = &queue[queue_count++];
    memset(t, 0, sizeof *t);
    switch (kind) {
    case P4RA_NOTICE_UNLOCK:
        snprintf(buffer, sizeof buffer, "ACHIEVEMENT UNLOCKED (%u)", points);
        t->rgb = 0xFFD84C;
        break;
    case P4RA_NOTICE_MASTERY:
        snprintf(buffer, sizeof buffer, "MASTERED");
        t->rgb = 0xFFD84C;
        break;
    case P4RA_NOTICE_LOGIN:
        snprintf(buffer, sizeof buffer, "RETROACHIEVEMENTS");
        t->rgb = 0xA8E8FF;
        break;
    case P4RA_NOTICE_GAME:
        snprintf(buffer, sizeof buffer, "RETROACHIEVEMENTS");
        t->rgb = 0xA8E8FF;
        break;
    case P4RA_NOTICE_PROGRESS:
        snprintf(buffer, sizeof buffer, "PROGRESS");
        t->rgb = 0xFFFFFF;
        break;
    case P4RA_NOTICE_ERROR:
        snprintf(buffer, sizeof buffer, "RETROACHIEVEMENTS");
        t->rgb = 0xFF8080;
        break;
    default:
        snprintf(buffer, sizeof buffer, "RETROACHIEVEMENTS");
        t->rgb = 0xFFFFFF;
        break;
    }
    p4ra_ui_fold(t->head, sizeof t->head, buffer, LINE_GLYPHS);
    /* the body is the title for an unlock, the text for the rest */
    if (kind == P4RA_NOTICE_UNLOCK || kind == P4RA_NOTICE_PROGRESS || kind == P4RA_NOTICE_GAME || kind == P4RA_NOTICE_LOGIN) {
        snprintf(buffer, sizeof buffer, "%s", title != NULL ? title : "");
    } else {
        snprintf(buffer, sizeof buffer, "%s", (text != NULL && text[0] != '\0') ? text : (title != NULL ? title : ""));
    }
    p4ra_ui_fold(t->body, sizeof t->body, buffer, LINE_GLYPHS);
    if (t->body[0] == '\0') {
        memcpy(t->body, "-", 2);
    }
}

static void clear_shown(void)
{
    if (head_item >= 0) {
        p4_ui_overlay_remove(P4RA_UI_OWNER, head_item);
    }
    if (body_item >= 0) {
        p4_ui_overlay_remove(P4RA_UI_OWNER, body_item);
    }
    head_item = body_item = -1;
    shown = -1;
}

void p4ra_ui_release(void)
{
    p4_ui_overlay_release_owner(P4RA_UI_OWNER);
    head_item = body_item = -1;
    shown = -1;
    queue_count = 0;
}

void p4ra_ui_update(int ticks)
{
    if (shown >= 0) {
        ticks_left -= ticks;
        if (ticks_left <= 0) {
            clear_shown();
            if (queue_count > 0) {
                queue_count--;
                memmove(&queue[0], &queue[1], queue_count * sizeof queue[0]);
            }
        }
        return;
    }
    if (queue_count > 0) {
        P4UiOverlayItem item;
        Toast *t = &queue[0];

        memset(&item, 0, sizeof item);
        item.kind = P4_UI_ITEM_TEXT;
        item.context = P4_UI_CONTEXT_SCREEN;
        item.x = 320.0f;
        item.y = 28.0f;
        item.align = P4_UI_ALIGN_CENTER;
        item.rgb = t->rgb;
        item.alpha = 255;
        item.scale = 1.0f;
        item.plate = 1;
        item.fade = 1;
        item.text = t->head;
        head_item = p4_ui_overlay_add(P4RA_UI_OWNER, &item);
        item.y = 52.0f;
        item.rgb = 0xFFFFFF;
        item.text = t->body;
        body_item = p4_ui_overlay_add(P4RA_UI_OWNER, &item);
        if (head_item < 0 || body_item < 0) {
            clear_shown();
            queue_count--;
            memmove(&queue[0], &queue[1], queue_count * sizeof queue[0]);
            return;
        }
        shown = 0;
        ticks_left = TOAST_TICKS;
    }
}
