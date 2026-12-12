/* RetroAchievements notices: see p4ra_ui.h. */
#include "p4ra_ui.h"

#include <stdio.h>
#include <string.h>

#include "p4pc/mod_services.h"
#include "p4pc/ui_overlay.h"

#define TOAST_TICKS 150      /* 5 s at the PS2's 30 ticks a second */
#define COMPLETED_TICKS 240  /* 8 s */
#define QUIET_TICKS 90       /* 3 s */
#define PROGRESS_TICKS 150
#define QUEUE_MAX 12
#define CHALLENGES_MAX 8
#define LINE_GLYPHS 40       /* of the overlay's 47: room for the plate's margin */
#define CORNER_GLYPHS 36
#define LABEL "RETROACHIEVEMENTS"

static int sShownBefore; /* whether the game services were last told that an item is on screen */
static void sShownBefore_release(void);

typedef struct Toast {
    char head[P4_UI_OVERLAY_TEXT_MAX];
    char body[P4_UI_OVERLAY_TEXT_MAX];
    uint32_t rgb;
    int ticks;
    float scale;
} Toast;

typedef struct Challenge {
    unsigned id;
    char title[P4_UI_OVERLAY_TEXT_MAX];
} Challenge;

static Toast queue[QUEUE_MAX];
static unsigned queue_count;
static int shown = -1, head_item = -1, body_item = -1;
static int ticks_left;

static int progress_item = -1, progress_left;
static char progress_text[P4_UI_OVERLAY_TEXT_MAX];
static int progress_dirty;

static Challenge challenges[CHALLENGES_MAX];
static unsigned challenge_count;
static int challenge_item = -1;
static int challenge_dirty;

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

static void enqueue(const char *head, const char *body, uint32_t rgb, int ticks, float scale)
{
    Toast *t;

    if (queue_count >= QUEUE_MAX) {
        return; /* a burst of notices: the newest are dropped, the log has them */
    }
    t = &queue[queue_count++];
    memset(t, 0, sizeof *t);
    t->rgb = rgb;
    t->ticks = ticks;
    t->scale = scale;
    p4ra_ui_fold(t->head, sizeof t->head, head, LINE_GLYPHS);
    p4ra_ui_fold(t->body, sizeof t->body, body, LINE_GLYPHS);
    if (t->body[0] == '\0') {
        memcpy(t->body, "-", 2);
    }
}

static void challenge_changed(const Challenge *c, int add)
{
    unsigned i;

    for (i = 0; i < challenge_count; i++) {
        if (challenges[i].id == c->id) {
            break;
        }
    }
    if (add) {
        if (i == challenge_count) {
            if (challenge_count >= CHALLENGES_MAX) {
                return;
            }
            challenges[challenge_count++] = *c;
        } else {
            challenges[i] = *c;
        }
    } else if (i < challenge_count) {
        memmove(&challenges[i], &challenges[i + 1], (challenge_count - i - 1) * sizeof challenges[0]);
        challenge_count--;
    }
    challenge_dirty = 1;
}

void p4ra_ui_push(const P4RaNotice *n)
{
    char head[96], body[160], title[64];

    switch (n->kind) {
    case P4RA_NOTICE_SIGNED_IN:
        snprintf(body, sizeof body, "Signed in as %s", n->title);
        enqueue(LABEL, body, 0xA8E8FF, TOAST_TICKS, 1.0f);
        break;
    case P4RA_NOTICE_SIGN_IN_FAILED:
        enqueue(LABEL " SIGN-IN FAILED", n->text, 0xFF8080, TOAST_TICKS, 1.0f);
        break;
    case P4RA_NOTICE_SIGN_IN_AGAIN:
        enqueue(LABEL, n->text[0] != '\0' ? n->text : "Sign in again", 0xFFC070, TOAST_TICKS, 1.0f);
        break;
    case P4RA_NOTICE_GAME_READY:
        enqueue(LABEL, n->text, 0xA8E8FF, TOAST_TICKS, 1.0f);
        break;
    case P4RA_NOTICE_GAME_NOT_FOUND:
        enqueue(LABEL, n->text, 0xB8B8B8, QUIET_TICKS, 1.0f);
        break;
    case P4RA_NOTICE_UNLOCK:
        snprintf(head, sizeof head, "RETROACHIEVEMENT UNLOCKED (%u)", n->points);
        enqueue(head, n->title, 0xFFD84C, TOAST_TICKS, 1.0f);
        break;
    case P4RA_NOTICE_COMPLETED:
        enqueue(LABEL ": SET COMPLETED", n->title, 0xFFD84C, COMPLETED_TICKS, 1.25f);
        break;
    case P4RA_NOTICE_SERVER_ERROR:
        enqueue(LABEL " ERROR", n->text, 0xFF8080, TOAST_TICKS, 1.0f);
        break;
    case P4RA_NOTICE_DISCONNECTED:
        enqueue(LABEL " OFFLINE", n->text, 0xFFC070, TOAST_TICKS, 1.0f);
        break;
    case P4RA_NOTICE_RECONNECTED:
        enqueue(LABEL " ONLINE", n->text, 0xA8E8FF, TOAST_TICKS, 1.0f);
        break;
    case P4RA_NOTICE_PROGRESS:
        p4ra_ui_fold(title, sizeof title, n->title, CORNER_GLYPHS - 2 - strlen(n->text) > 8 ? CORNER_GLYPHS - 2 - strlen(n->text) : 8);
        snprintf(body, sizeof body, "%s %s", title, n->text);
        p4ra_ui_fold(progress_text, sizeof progress_text, body, CORNER_GLYPHS);
        progress_left = PROGRESS_TICKS;
        progress_dirty = 1;
        break;
    case P4RA_NOTICE_PROGRESS_HIDE:
        progress_left = 0;
        progress_dirty = 1;
        break;
    case P4RA_NOTICE_CHALLENGE_SHOW: {
        Challenge c;

        memset(&c, 0, sizeof c);
        c.id = n->id;
        p4ra_ui_fold(c.title, sizeof c.title, n->title, CORNER_GLYPHS - 11);
        challenge_changed(&c, 1);
        break;
    }
    case P4RA_NOTICE_CHALLENGE_HIDE: {
        Challenge c;

        memset(&c, 0, sizeof c);
        c.id = n->id;
        challenge_changed(&c, 0);
        break;
    }
    default:
        break;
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
    head_item = body_item = progress_item = challenge_item = -1;
    shown = -1;
    queue_count = 0;
    progress_left = 0;
    progress_dirty = 0;
    progress_text[0] = '\0';
    challenge_count = 0;
    challenge_dirty = 0;
    sShownBefore_release();
}

int p4ra_ui_challenges(void)
{
    return (int)challenge_count;
}

int p4ra_ui_progress_shown(void)
{
    return progress_item >= 0;
}

int p4ra_ui_queued(void)
{
    return (int)queue_count;
}

static int add_text(float x, float y, int align, uint32_t rgb, float scale, const char *text)
{
    P4UiOverlayItem item;

    memset(&item, 0, sizeof item);
    item.kind = P4_UI_ITEM_TEXT;
    item.context = P4_UI_CONTEXT_SCREEN;
    item.x = x;
    item.y = y;
    item.align = align;
    item.rgb = rgb;
    item.alpha = 255;
    item.scale = scale;
    item.plate = 1;
    item.fade = 1;
    item.width = 620;
    item.text = text;
    return p4_ui_overlay_add(P4RA_UI_OWNER, &item);
}

/* The corner lines are kept in step with their state once per update: an item is added when its text appears, removed when it goes. */
static void sync_corners(int ticks)
{
    if (progress_item >= 0 && progress_left > 0) {
        progress_left -= ticks;
    }
    if (progress_item >= 0 && (progress_left <= 0 || progress_dirty)) {
        p4_ui_overlay_remove(P4RA_UI_OWNER, progress_item);
        progress_item = -1;
    }
    if (progress_item < 0 && progress_left > 0 && progress_text[0] != '\0') {
        progress_item = add_text(632.0f, 396.0f, P4_UI_ALIGN_RIGHT, 0xFFFFFF, 0.85f, progress_text);
    }
    progress_dirty = 0;
    if (challenge_dirty) {
        char line[P4_UI_OVERLAY_TEXT_MAX];

        if (challenge_item >= 0) {
            p4_ui_overlay_remove(P4RA_UI_OWNER, challenge_item);
            challenge_item = -1;
        }
        if (challenge_count == 1) {
            snprintf(line, sizeof line, "CHALLENGE: %s", challenges[0].title);
        } else if (challenge_count > 1) {
            snprintf(line, sizeof line, "CHALLENGES: %u", challenge_count);
        }
        if (challenge_count > 0) {
            challenge_item = add_text(8.0f, 396.0f, P4_UI_ALIGN_LEFT, 0xFFA040, 0.85f, line);
        }
        challenge_dirty = 0;
    }
}

static void ui_update(int ticks)
{
    sync_corners(ticks);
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
        Toast *t = &queue[0];

        head_item = add_text(320.0f, 28.0f, P4_UI_ALIGN_CENTER, t->rgb, t->scale, t->head);
        body_item = add_text(320.0f, 28.0f + 24.0f * t->scale, P4_UI_ALIGN_CENTER, 0xFFFFFF, t->scale, t->body);
        if (head_item < 0 || body_item < 0) {
            clear_shown();
            queue_count--;
            memmove(&queue[0], &queue[1], queue_count * sizeof queue[0]);
            return;
        }
        shown = 0;
        ticks_left = t->ticks;
    }
}

/* The overlay is drawn by the frame seam of the game services (src/platform/mods/game_services.c), which is only hooked and switched on for a user of the
 * overlay that tells it so: a Lua mod does, through the mod VM's start and its overlay calls. RetroAchievements adds its toasts natively, so it tells the
 * services itself whenever it has the first item on screen or the last one is gone; without it the toasts of a player with no mod were queued, timed and
 * never drawn. */
static void overlay_changed(void)
{
    const int any = head_item >= 0 || body_item >= 0 || progress_item >= 0 || challenge_item >= 0;

    if (any != sShownBefore) {
        sShownBefore = any;
        p4_mod_services_prepare();
        p4_mod_hud_status_changed();
    }
}

void p4ra_ui_update(int ticks)
{
    ui_update(ticks);
    overlay_changed();
}

static void sShownBefore_release(void)
{
    if (sShownBefore) {
        sShownBefore = 0;
        p4_mod_hud_status_changed();
    }
}
