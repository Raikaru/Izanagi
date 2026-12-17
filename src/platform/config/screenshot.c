/* See screenshot.h and docs/platform/diagnostics.md ("Screenshots"). */
#include "screenshot.h"

#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include <SDL3/SDL.h>

#include "p4cfg.h"
#include "../pad/pad_sdl.h"
#include "p4pc/hostpath.h"
#include "p4pc/mod_services.h"
#include "p4pc/os.h"
#include "p4pc/prefpath.h"
#include "p4pc/ui_overlay.h"
#include "../../viewer/p4png.h"
#include "../../render/p4gl.h"

extern void (*p4dt_update_hook)(void); /* src/platform/dt.c */

#define SHOT_UI_OWNER 0x46310002u
#define SHOT_NOTICE_MS 3000u
#define SHOT_LINE_GLYPHS 40

typedef struct ShotJob {
    char path[1300];
    uint32_t w, h;
    uint8_t *rgba;
    int ok;
    struct ShotJob *next;
} ShotJob;

static int sInstalled;
static char sPendingPath[1300];
static int sPending;
static void (*sPrevUpdateHook)(void);
static SDL_Mutex *sDoneMu;
static ShotJob *sDone;
static int sHeadItem = -1, sBodyItem = -1;
static uint64_t sToastUntil;
static uint64_t (*sNowMs)(void);

static uint64_t real_now_ms(void)
{
    return p4_os_now_ns() / 1000000u;
}

static void fold(char *out, size_t cap, const char *text)
{
    size_t n = 0, limit = SHOT_LINE_GLYPHS < cap - 1 ? SHOT_LINE_GLYPHS : cap - 1;

    for (size_t i = 0; text != NULL && text[i] != '\0'; i++) {
        unsigned char c = (unsigned char)text[i];

        if (c >= 0x80 && (c & 0xC0) == 0x80) continue;
        if (n >= limit) break;
        out[n++] = (c >= 0x20 && c < 0x7F) ? (char)c : '?';
    }
    out[n] = '\0';
}

static void overlay_changed(void)
{
    p4_mod_services_prepare();
    p4_mod_hud_status_changed();
}

static void clear_toast(void)
{
    if (sHeadItem >= 0) p4_ui_overlay_remove(SHOT_UI_OWNER, sHeadItem);
    if (sBodyItem >= 0) p4_ui_overlay_remove(SHOT_UI_OWNER, sBodyItem);
    sHeadItem = sBodyItem = -1;
    overlay_changed();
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
    return p4_ui_overlay_add(SHOT_UI_OWNER, &item);
}

static void toast(const char *head, const char *body, int error)
{
    char h[P4_UI_OVERLAY_TEXT_MAX], b[P4_UI_OVERLAY_TEXT_MAX];

    fold(h, sizeof h, head);
    fold(b, sizeof b, body != NULL ? body : "-");
    if (sHeadItem >= 0 || sBodyItem >= 0) clear_toast();
    sHeadItem = add_text(64.0f, error ? 0xFF8080 : 0xFFD84C, h);
    sBodyItem = add_text(88.0f, 0xFFFFFF, b);
    if (sHeadItem < 0 || sBodyItem < 0) {
        clear_toast();
        return;
    }
    sToastUntil = (sNowMs != NULL ? sNowMs() : real_now_ms()) + SHOT_NOTICE_MS;
    overlay_changed();
}

static void pump_toast(void)
{
    if ((sHeadItem >= 0 || sBodyItem >= 0) && (sNowMs != NULL ? sNowMs() : real_now_ms()) >= sToastUntil) clear_toast();
}

int p4_screenshot_folder(char *out, size_t cap)
{
    const char *override = p4_host_getenv("P4PC_SCREENSHOT_DIR");
    const char *ini;
    char base[1100];

    if (override != NULL && override[0] != '\0') {
        if (snprintf(out, cap, "%s", override) >= (int)cap) return -1;
        return 0;
    }
    ini = p4cfg_path();
    if (ini != NULL && ini[0] != '\0') {
        char *slash;
        if (snprintf(base, sizeof base, "%s", ini) >= (int)sizeof base) return -1;
        slash = strrchr(base, '/');
        {
            char *back = strrchr(base, '\\');
            if (back != NULL && (slash == NULL || back > slash)) slash = back;
        }
        if (slash != NULL) *slash = '\0';
        else base[0] = '\0';
    } else {
        char *pref = p4_pref_path("Persona4");
        if (pref == NULL) return -1;
        if (snprintf(base, sizeof base, "%s", pref) >= (int)sizeof base) {
            SDL_free(pref);
            return -1;
        }
        SDL_free(pref);
        while (base[0] != '\0' && (base[strlen(base) - 1] == '/' || base[strlen(base) - 1] == '\\')) base[strlen(base) - 1] = '\0';
    }
    if (base[0] == '\0') {
        if (snprintf(out, cap, "screenshots") >= (int)cap) return -1;
    } else if (snprintf(out, cap, "%s/screenshots", base) >= (int)cap) {
        return -1;
    }
    return 0;
}

static int make_path(char *out, size_t cap)
{
    char folder[1200], name[96], stamp[32];
    time_t now = time(NULL);
    struct tm *tm = localtime(&now);

    if (p4_screenshot_folder(folder, sizeof folder) != 0) return -1;
    (void)p4_os_mkdir(folder);
    if (tm == NULL || strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", tm) == 0) {
        snprintf(stamp, sizeof stamp, "%llu", (unsigned long long)now);
    }
    if (snprintf(name, sizeof name, "p4pc-screenshot-%s.png", stamp) >= (int)sizeof name) return -1;
    if (snprintf(out, cap, "%s/%s", folder, name) >= (int)cap) return -1;
    {
        P4HostStat st;
        int suffix = 2;
        while (p4_host_stat(out, &st) == 0) {
            if (snprintf(name, sizeof name, "p4pc-screenshot-%s-%d.png", stamp, suffix++) >= (int)sizeof name) return -1;
            if (snprintf(out, cap, "%s/%s", folder, name) >= (int)cap) return -1;
        }
    }
    return 0;
}

static int SDLCALL writer(void *arg)
{
    ShotJob *job = arg;
    const size_t rowBytes = (size_t)job->w * 4u;
    const size_t bytes = rowBytes * (size_t)job->h;
    uint8_t *row = malloc(rowBytes);

    if (row != NULL) {
        for (uint32_t y = 0; y < job->h / 2u; y++) {
            uint8_t *a = job->rgba + (size_t)y * rowBytes;
            uint8_t *b = job->rgba + (size_t)(job->h - 1u - y) * rowBytes;
            memcpy(row, a, rowBytes);
            memcpy(a, b, rowBytes);
            memcpy(b, row, rowBytes);
        }
        free(row);
    }
    for (size_t i = 3; i < bytes; i += 4) job->rgba[i] = 0xFF; /* GS alpha is blend state, not PNG coverage */
    job->ok = p4png_write_rgba(job->path, job->w, job->h, job->rgba) == 0;
    if (job->ok) fprintf(stderr, "p4pc screenshot: saved %s (%ux%u)\n", job->path, (unsigned)job->w, (unsigned)job->h);
    else fprintf(stderr, "p4pc screenshot: writing %s failed\n", job->path);
    free(job->rgba);
    job->rgba = NULL;
    SDL_LockMutex(sDoneMu);
    job->next = sDone;
    sDone = job;
    SDL_UnlockMutex(sDoneMu);
    return 0;
}

static void start_writer(const char *path, uint32_t w, uint32_t h, uint8_t *rgba)
{
    ShotJob *job = calloc(1, sizeof *job);
    SDL_Thread *thread;

    if (job == NULL) {
        free(rgba);
        toast("SCREENSHOT FAILED", "out of memory", 1);
        return;
    }
    snprintf(job->path, sizeof job->path, "%s", path);
    job->w = w;
    job->h = h;
    job->rgba = rgba;
    thread = SDL_CreateThread(writer, "screenshot", job);
    if (thread == NULL) {
        free(rgba);
        free(job);
        toast("SCREENSHOT FAILED", "could not start the writer", 1);
        return;
    }
    SDL_DetachThread(thread);
}

void p4_screenshot_request(void)
{
    if (!sInstalled || sPending) return;
    if (p4gl_context_screenshot_state() != 0) return;
    if (make_path(sPendingPath, sizeof sPendingPath) != 0) {
        toast("SCREENSHOT FAILED", "cannot name the file", 1);
        return;
    }
    if (p4gl_context_screenshot_request() != 0) return;
    sPending = 1;
}

static void frame_hook(void)
{
    static int read, fired;
    static unsigned target;

    if (!read) {
        const char *spec = p4_host_getenv("P4PC_SCREENSHOT_FRAME");
        read = 1;
        target = spec != NULL ? (unsigned)strtoul(spec, NULL, 10) : 0;
    }
    if (target == 0 || fired) return;
    if (p4gl_context_presented_frames() >= target) {
        fired = 1;
        p4_screenshot_request();
    }
}

void p4_screenshot_update(void)
{
    int state;

    if (!sInstalled) return;
    frame_hook();
    for (;;) {
        ShotJob *job;
        char body[96];

        SDL_LockMutex(sDoneMu);
        job = sDone;
        if (job != NULL) sDone = job->next;
        SDL_UnlockMutex(sDoneMu);
        if (job == NULL) break;
        {
            const char *slash = strrchr(job->path, '/');
            const char *back = strrchr(job->path, '\\');
            const char *name = slash != NULL ? slash + 1 : back != NULL ? back + 1 : job->path;
            if (slash != NULL && back != NULL && back > slash) name = back + 1;
            snprintf(body, sizeof body, "%s", name);
        }
        if (job->ok) toast("SCREENSHOT SAVED", body, 0);
        else toast("SCREENSHOT FAILED", body, 1);
        free(job);
    }
    state = p4gl_context_screenshot_state();
    if (state == 3 && sPending) {
        uint32_t w = 0, h = 0;
        uint8_t *rgba = NULL;
        if (p4gl_context_screenshot_take(&w, &h, &rgba) == 0) {
            sPending = 0;
            start_writer(sPendingPath, w, h, rgba);
        }
    } else if (state < 0 && sPending) {
        p4gl_context_screenshot_cancel();
        sPending = 0;
        toast("SCREENSHOT FAILED", "the frame could not be read", 1);
    }
    pump_toast();
}

static void after_update(void)
{
    if (sPrevUpdateHook != NULL) sPrevUpdateHook();
    p4_screenshot_update();
}

void p4_screenshot_install(void)
{
    const char *dir = p4_host_getenv("P4PC_SCREENSHOT_DIR");

    if (sInstalled) return;
    if (!p4cfg_player_run() && (dir == NULL || dir[0] == '\0')) return;
    sDoneMu = SDL_CreateMutex();
    if (sDoneMu == NULL) return;
    sInstalled = 1;
    sPrevUpdateHook = p4dt_update_hook;
    p4dt_update_hook = after_update;
    p4pc_pad_set_screenshot_hook(p4_screenshot_request);
}
