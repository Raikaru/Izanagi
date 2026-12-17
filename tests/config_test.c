/* The settings (src/platform/config/p4cfg.c): the INI parser, the environment's precedence over the file, the video policy that keeps the renderer gates
 * exact by default, and the first-run template. SDL is linked only for SDL_GetPrefPath (never called here: the tests name their text)
 * and the launcher's data folder (include/p4pc/prefpath.h). */
#include <stdio.h>
#include <math.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <windows.h>
#endif

#include "../src/platform/config/p4cfg.h"
#include "p4pc/os.h"
#include "p4pc/prefpath.h"

static int failures;

#ifdef _WIN32
#define P4_TEST_SEP '\\'
#else
#define P4_TEST_SEP '/'
#endif

/* A phone's window is the whole screen: the video settings come out fullscreen there (p4cfg.c readVideo), not on the desktop. */
#ifdef __ANDROID__
#define PHONE_FULLSCREEN 1
#else
#define PHONE_FULLSCREEN 0
#endif

#define CHECK(c)                                                         \
    do {                                                                 \
        if (!(c)) {                                                      \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); \
            failures++;                                                  \
        }                                                                \
    } while (0)

#ifdef _WIN32
/* Another process (the real-time scanner, the indexer) holds the settings file for a moment: a save waits for it (p4cfg_set_batch retries) instead of
 * failing, which flaked settings_render64w on the PC's GPU (a land check's first attempt, 6 of 40). */
static DWORD WINAPI releaseLater(LPVOID handle)
{
    Sleep(250);
    CloseHandle((HANDLE)handle);
    return 0;
}

static void busySettingsFile(void)
{
    char ini[96], text[256];
    FILE *f;
    size_t n;
    HANDLE hold, thread;

    snprintf(ini, sizeof ini, "p4cfg_busy_%lu.ini", (unsigned long)GetTickCount());
    f = fopen(ini, "wb");
    CHECK(f != NULL);
    if (f == NULL) return;
    fputs("[video]\nresolution = scale:2\n", f);
    fclose(f);
    p4_os_setenv("P4PC_CONFIG", ini, 1);
    p4cfg_clear();
    p4cfg_load();                                                      /* before the lock: the load is not retried */
    CHECK(strcmp(p4cfg_str("video.resolution", ""), "scale:2") == 0);

    hold = CreateFileA(ini, GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL); /* shares nothing: reads and renames over it fail */
    CHECK(hold != INVALID_HANDLE_VALUE);
    thread = CreateThread(NULL, 0, releaseLater, hold, 0, NULL);
    CHECK(thread != NULL);
    CHECK(p4cfg_set_str("video.resolution", "scale:3") == 0);          /* waits for the 250 ms lock */
    if (thread != NULL) {
        WaitForSingleObject(thread, INFINITE);
        CloseHandle(thread);
    }
    CHECK(strcmp(p4cfg_str("video.resolution", ""), "scale:3") == 0);
    f = fopen(ini, "rb");
    n = f != NULL ? fread(text, 1, sizeof text - 1, f) : 0;
    if (f != NULL) fclose(f);
    text[n] = '\0';
    CHECK(strstr(text, "resolution = scale:3") != NULL);

    hold = CreateFileA(ini, GENERIC_READ, 0, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL); /* a lock that outlasts the retries is a real failure */
    CHECK(hold != INVALID_HANDLE_VALUE);
    CHECK(p4cfg_set_str("video.resolution", "scale:4") == -1);
    CHECK(strcmp(p4cfg_str("video.resolution", ""), "scale:3") == 0);  /* nothing half applied */
    if (hold != INVALID_HANDLE_VALUE) CloseHandle(hold);
    CHECK(p4cfg_set_str("video.resolution", "scale:4") == 0);
    CHECK(strcmp(p4cfg_str("video.resolution", ""), "scale:4") == 0);
    snprintf(text, sizeof text, "%s.tmp", ini);
    CHECK(GetFileAttributesA(text) == INVALID_FILE_ATTRIBUTES);        /* no temporary left behind */
    remove(ini);
    p4_os_setenv("P4PC_CONFIG", "", 1);
    p4cfg_clear();
}
#endif

static void unsetAll(void)
{
    static const char *const names[] = {"P4PC_FULLSCREEN", "P4PC_WINDOW_W", "P4PC_WINDOW_H", "P4PC_VSYNC", "P4PC_RESOLUTION", "P4PC_PRESENT_FIT", "P4PC_PRESENT", "P4PC_VOLUME",
                                        "P4PC_STICK_DEADZONE", "P4PC_ASPECT", "P4PC_MOVIE_FIT", "P4PC_DYNRES", "P4PC_FEEDBACK", "P4PC_HUD_FILTER", "P4PC_MOVIE_FILTER", "P4PC_EVENT_SHOTS"};
    size_t i;

    for (i = 0; i < sizeof names / sizeof names[0]; i++) {
        p4_os_setenv(names[i], "", 1); /* an empty variable is no setting */
    }
    p4_os_setenv("P4PC_CUTSCENE_FOV", "", 1);
}

int main(void)
{
    const P4CfgVideo *v;

    unsetAll();
    /* A test run (an unattended run asks SDL for the dummy audio driver): the original size, whatever else the environment says. */
    p4_os_setenv("SDL_AUDIODRIVER", "dummy", 1);

    /* Parser: sections, comments, spaces, case of keys, a later duplicate wins. */
    p4cfg_parse_text("# a comment\n[Video]\n Resolution = scale:3 \n; another\nfit=integer\n[audio]\nvolume = 40.5\nlatency = Safe\n[input]\nkb.cross = Z, Space\nbad line\n");
    CHECK(strcmp(p4cfg_str("video.resolution", ""), "scale:3") == 0);
    CHECK(p4cfg_video()->scale == 3);
    CHECK(strcmp(p4cfg_str("video.fit", ""), "integer") == 0);
    CHECK(p4cfg_float("audio.volume", 100.0) > 40.4 && p4cfg_float("audio.volume", 100.0) < 40.6);
    CHECK(strcmp(p4cfg_str("input.kb.cross", ""), "Z, Space") == 0);
    CHECK(strcmp(p4cfg_str("audio.latency", ""), "Safe") == 0); /* the mixer reads the word without regard to case (mixer_latency) */
    CHECK(p4cfg_get("video.width") == NULL);
    CHECK(p4cfg_int("video.width", 7) == 7);
    CHECK(p4cfg_int("audio.volume", 7) == 40);
    p4cfg_parse_text("[video]\nresolution = scale:2\nresolution = scale:4\nwidth = abc\n");
    CHECK(strcmp(p4cfg_str("video.resolution", ""), "scale:4") == 0);
    CHECK(p4cfg_int("video.width", 640) == 640); /* malformed: the default */

    /* Private audio setting: only the dedicated numeric API exposes it. */
    uint64_t key;
    p4cfg_parse_text("[golden]\nhca_key =\n");
    CHECK(p4cfg_hca_key(&key) == 0 && key == 0);
    p4cfg_parse_text("[GOLDEN]\nHCA_KEY = 0x123456789abcdef0\n");
    CHECK(p4cfg_hca_key(&key) == 1 && key == UINT64_C(0x123456789abcdef0));
    CHECK(!strcmp(p4cfg_get("golden.hca_key"), "[redacted]"));
    CHECK(p4cfg_int("golden.hca_key", -1) == -1);
    p4cfg_parse_text("[golden]\nhca_key = not-a-key\n");
    CHECK(p4cfg_hca_key(&key) == -1 && key == 0);
    p4cfg_parse_text("[golden]\nhca_key = 12345678901234567\n");
    CHECK(p4cfg_hca_key(&key) == -1 && key == 0);
    p4cfg_parse_text("[golden]\nhca_key = 0000000000000000\n");
    CHECK(p4cfg_hca_key(&key) == 0 && key == 0);
    p4cfg_parse_text("[video]\nresolution = scale:4\n");

    /* The environment overrides the file. */
    p4_os_setenv("P4PC_RESOLUTION", "1920x1080", 1);
    CHECK(strcmp(p4cfg_str("video.resolution", ""), "1920x1080") == 0);
    p4_os_setenv("P4PC_RESOLUTION", "", 1);
    CHECK(strcmp(p4cfg_str("video.resolution", ""), "scale:4") == 0);
    p4cfg_parse_text("[video]\nresolution = scale:1 ; keep inline\nfit = 4:3 # keep fit\n"
        "[input]\nkb.cross = K, Space ; keep binding\n"
        "[future]\npath = C:/cards/a#b;v\nmarker = #literal\n");
    CHECK(!strcmp(p4cfg_str("video.resolution", ""), "scale:1"));
    CHECK(!strcmp(p4cfg_str("video.fit", ""), "4:3"));
    CHECK(!strcmp(p4cfg_str("input.kb.cross", ""), "K, Space"));
    CHECK(!strcmp(p4cfg_str("future.path", ""), "C:/cards/a#b;v"));
    CHECK(!strcmp(p4cfg_str("future.marker", ""), "#literal"));

    /* A mod that no longer ships (the PS2-mode Golden overlay, p4pc.golden) is dropped from the saved mod lists; the rest of each list is kept as written. */
    p4cfg_parse_text("[mods]\nenabled = p4pc.qol, p4pc.golden ,p4pc.hardmode\nload_order = p4pc.golden,p4pc.hardmode,p4pc.qol\n");
    CHECK(!strcmp(p4cfg_str("mods.enabled", ""), "p4pc.qol,p4pc.hardmode"));
    CHECK(!strcmp(p4cfg_str("mods.load_order", ""), "p4pc.hardmode,p4pc.qol"));
    p4cfg_parse_text("[mods]\nenabled = p4pc.golden\nload_order=p4pc.golden\n");
    CHECK(!strcmp(p4cfg_get("mods.enabled"), "") && !strcmp(p4cfg_get("mods.load_order"), ""));
    p4cfg_parse_text("[mods]\nenabled = p4pc.golden, p4pc.golden2 , p4pc.goldenx\n");
    CHECK(!strcmp(p4cfg_str("mods.enabled", ""), "p4pc.golden2,p4pc.goldenx")); /* only the exact id */
    p4cfg_parse_text("[mods]\nenabled = p4pc.qol , p4pc.hardmode\n");
    CHECK(!strcmp(p4cfg_str("mods.enabled", ""), "p4pc.qol , p4pc.hardmode")); /* an untouched list is not rewritten */
    p4cfg_parse_text("[video]\nresolution = scale:4\n");
    CHECK(p4cfg_get("mods.enabled") == NULL);

    /* Defaults: no file, no environment: the 640x448 window drawn into directly at scale 1 (what the gates measure). */
    p4cfg_clear();
    p4cfg_parse_text("");
    v = p4cfg_video();
#if !defined(__ANDROID__)
    CHECK(!v->blit && v->scale == 1 && !!v->fullscreen == PHONE_FULLSCREEN && v->width == 640 && v->height == 448);
#endif
    CHECK(v->vsync == 2);
    CHECK(v->aspect == P4CFG_ASPECT_4_3);
    CHECK(v->resolution == P4CFG_RESOLUTION_SCALE);
    {
        P4CfgVideo candidate;
        p4cfg_parse_text("[video]\nresolution = scale:1\n");
        p4cfg_video_preview_resolution("1920x1080", &candidate);
        CHECK(candidate.resolution == P4CFG_RESOLUTION_EXPLICIT && candidate.blit);
        CHECK(candidate.renderWidth == 1920 && candidate.renderHeight == 1080);
        CHECK(!strcmp(p4cfg_str("video.resolution", ""), "scale:1"));
        v = p4cfg_video();
        CHECK(v->resolution == P4CFG_RESOLUTION_SCALE && v->scale == 1);
        p4cfg_video_preview_resolution("native", &candidate);
        CHECK(candidate.resolution == P4CFG_RESOLUTION_NATIVE && candidate.blit);
        CHECK(p4cfg_video() == v && v->resolution == P4CFG_RESOLUTION_SCALE);
        p4_os_setenv("P4PC_RESOLUTION", "scale:4", 1);
        p4cfg_video_preview_resolution("native", &candidate);
        CHECK(candidate.resolution == P4CFG_RESOLUTION_SCALE && candidate.scale == 4);
        p4_os_setenv("P4PC_RESOLUTION", "", 1);
        CHECK(v->scale == 1 && !strcmp(p4cfg_str("video.resolution", ""), "scale:1"));
    }

    p4cfg_clear();
    p4cfg_parse_text("[video]\nresolution = native\npresent = direct\n");
    CHECK(p4cfg_video()->resolution == P4CFG_RESOLUTION_NATIVE && p4cfg_video()->blit);
    {
        static const char *const sizes[] = {"1366x768", "1920x1080", "2560x1440", "3840x2160", "1x1"};
        static const int widths[] = {1366, 1920, 2560, 3840, 1};
        static const int heights[] = {768, 1080, 1440, 2160, 1};
        for (unsigned i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
            char text[128];
            snprintf(text, sizeof text, "[video]\nresolution=%s\n", sizes[i]);
            p4cfg_clear();
            p4cfg_parse_text(text);
            v = p4cfg_video();
            CHECK(v->resolution == P4CFG_RESOLUTION_EXPLICIT && v->blit);
            CHECK(v->renderWidth == widths[i] && v->renderHeight == heights[i]);
        }
    }
    {
        static const char *const invalid[] = {"0x1080", "-1x720", "1920x0", "1920x1080junk",
            "999999999999999999999x720", "16385x720", "nativejunk", "scale:0", "scale:9",
            "scale:2junk", "scale:02", "native#bad", "1920x1080;bad"};
        for (unsigned i = 0; i < sizeof invalid / sizeof invalid[0]; i++) {
            char text[128];
            snprintf(text, sizeof text, "[video]\nresolution=%s\n", invalid[i]);
            p4cfg_clear();
            p4cfg_parse_text(text);
            CHECK(p4cfg_video()->resolution == P4CFG_RESOLUTION_SCALE && p4cfg_video()->scale == 1);
        }
    }
    {
        /* native:N: native storage, at most N times the original */
        static const char *const good[] = {"native:1", "native:2", "native:8 ; keep inline"};
        static const int caps[] = {1, 2, 8};
        static const char *const bad[] = {"native:", "native:0", "native:9", "native:12", "native:2x", "native:2#x", "native:-1", "native:two"};
        for (unsigned i = 0; i < sizeof good / sizeof good[0]; i++) {
            char text[128];
            snprintf(text, sizeof text, "[video]\nresolution=%s\n", good[i]);
            p4cfg_clear();
            p4cfg_parse_text(text);
            v = p4cfg_video();
            CHECK(v->resolution == P4CFG_RESOLUTION_NATIVE && v->nativeCap == caps[i] && v->blit);
        }
        for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            char text[128];
            snprintf(text, sizeof text, "[video]\nresolution=%s\n", bad[i]);
            p4cfg_clear();
            p4cfg_parse_text(text);
            CHECK(p4cfg_video()->resolution == P4CFG_RESOLUTION_SCALE && p4cfg_video()->scale == 1 && p4cfg_video()->nativeCap == 0);
        }
        p4cfg_clear();
        p4cfg_parse_text("[video]\nresolution = native\n");
        CHECK(p4cfg_video()->resolution == P4CFG_RESOLUTION_NATIVE && p4cfg_video()->nativeCap == 0);
    }
    {
        static const char *const modes[] = {"native ; keep inline", "1920x1080 # keep inline", "scale:2 ; keep inline"};
        static const int kinds[] = {P4CFG_RESOLUTION_NATIVE, P4CFG_RESOLUTION_EXPLICIT, P4CFG_RESOLUTION_SCALE};
        for (unsigned i = 0; i < 3; i++) {
            char text[128];
            p4cfg_clear();
            snprintf(text, sizeof text, "[video]\nresolution=%s\n", modes[i]);
            p4cfg_parse_text(text);
            v = p4cfg_video();
            CHECK(v->resolution == kinds[i] && v->blit);
            if (i == 1) CHECK(v->renderWidth == 1920 && v->renderHeight == 1080);
            if (i == 2) CHECK(v->scale == 2);
        }
    }
    CHECK(v->movieFit == P4CFG_MOVIE_BARS);

    /* Aspect is a camera/layout request, independent of fit. It needs the
     * offscreen target even at the old window size; malformed values stay retail. */
    p4cfg_clear();
    p4cfg_parse_text("[video]\naspect = 16:9\npresent = direct\n");
    CHECK(p4cfg_video()->aspect == P4CFG_ASPECT_16_9 && p4cfg_video()->blit);
    p4cfg_clear();
    p4cfg_parse_text("[video]\naspect = auto\nfit = integer\n");
    CHECK(p4cfg_video()->aspect == P4CFG_ASPECT_AUTO && p4cfg_video()->blit);
    CHECK(p4cfg_video()->fit == P4CFG_FIT_INTEGER);
    p4cfg_clear();
    p4cfg_parse_text("[video]\naspect = invalid\n");
    CHECK(p4cfg_video()->aspect == P4CFG_ASPECT_4_3);
    /* Any N:M is a fixed aspect; 4:3 and 16:9 spelled another way are those modes; unknown or out-of-range values stay 4:3. */
    p4cfg_clear();
    p4cfg_parse_text("[video]\naspect = 21:9\npresent = direct\n");
    CHECK(p4cfg_video()->aspect == P4CFG_ASPECT_FIXED && p4cfg_video()->blit);
    CHECK(fabsf(p4cfg_video()->aspectRatio - 21.0f / 9.0f) < 1e-5f);
    p4cfg_clear();
    p4cfg_parse_text("[video]\naspect = 16:10\n");
    CHECK(p4cfg_video()->aspect == P4CFG_ASPECT_FIXED && fabsf(p4cfg_video()->aspectRatio - 1.6f) < 1e-5f);
    p4cfg_clear();
    p4cfg_parse_text("[video]\naspect = 2.39:1\n");
    CHECK(p4cfg_video()->aspect == P4CFG_ASPECT_FIXED && fabsf(p4cfg_video()->aspectRatio - 2.39f) < 1e-5f);
    p4cfg_clear();
    p4cfg_parse_text("[video]\naspect = 32:18\n");
    CHECK(p4cfg_video()->aspect == P4CFG_ASPECT_16_9 && p4cfg_video()->aspectRatio == 0.0f);
    p4cfg_clear();
    p4cfg_parse_text("[video]\naspect = 12:9\n");
    CHECK(p4cfg_video()->aspect == P4CFG_ASPECT_4_3 && p4cfg_video()->aspectRatio == 0.0f);
    {
        static const char *const bad[] = {"21:", ":9", "0:9", "21:0", "-21:9", "21:9x", "21/9", "100:1", "1:100", "21 : 9", "21:9:1", "nan:1", "wide"};
        for (unsigned i = 0; i < sizeof bad / sizeof bad[0]; i++) {
            char text[64];
            snprintf(text, sizeof text, "[video]\naspect = %s\n", bad[i]);
            p4cfg_clear();
            p4cfg_parse_text(text);
            CHECK(p4cfg_video()->aspect == P4CFG_ASPECT_4_3 && p4cfg_video()->aspectRatio == 0.0f);
        }
    }
    p4_os_setenv("P4PC_ASPECT", "21:9", 1);
    p4cfg_clear();
    p4cfg_parse_text("[video]\naspect = 4:3\n");
    CHECK(p4cfg_video()->aspect == P4CFG_ASPECT_FIXED && fabsf(p4cfg_video()->aspectRatio - 21.0f / 9.0f) < 1e-5f);
    unsetAll();
    p4_os_setenv("P4PC_ASPECT", "16:9", 1);
    p4cfg_clear();
    p4cfg_parse_text("[video]\naspect = 4:3\n");
    CHECK(p4cfg_video()->aspect == P4CFG_ASPECT_16_9);
    unsetAll();

    /* Movie policy is independent of camera aspect and defaults to bars.
     * The shorter, retail-letterboxed movie uses the same three choices. */
    p4cfg_clear();
    p4cfg_parse_text("[video]\nmovie_fit = zoom\n");
    CHECK(p4cfg_video()->movieFit == P4CFG_MOVIE_ZOOM);
    CHECK(p4cfg_video()->aspect == P4CFG_ASPECT_4_3);
    {
        const P4CfgVideo *live = p4cfg_video();
        P4CfgVideo candidate;
        p4cfg_video_preview_resolution("native", &candidate);
        CHECK(candidate.movieFit == P4CFG_MOVIE_ZOOM);
        CHECK(p4cfg_video() == live && live->movieFit == P4CFG_MOVIE_ZOOM);
    }
    p4cfg_clear();
    p4cfg_parse_text("[video]\nmovie_fit = stretch\n");
    CHECK(p4cfg_video()->movieFit == P4CFG_MOVIE_STRETCH);
    p4_os_setenv("P4PC_MOVIE_FIT", "bars", 1);
    p4cfg_clear();
    p4cfg_parse_text("[video]\nmovie_fit = stretch\n");
    CHECK(p4cfg_video()->movieFit == P4CFG_MOVIE_BARS);
    p4_os_setenv("P4PC_MOVIE_FIT", "zoom", 1);
    p4cfg_clear();
    CHECK(p4cfg_video()->movieFit == P4CFG_MOVIE_ZOOM);
    p4_os_setenv("P4PC_MOVIE_FIT", "stretch", 1);
    p4cfg_clear();
    CHECK(p4cfg_video()->movieFit == P4CFG_MOVIE_STRETCH);
    p4_os_setenv("P4PC_MOVIE_FIT", "fill", 1);
    p4cfg_clear();
    CHECK(p4cfg_video()->movieFit == P4CFG_MOVIE_FILL);
    p4_os_setenv("P4PC_MOVIE_FIT", "crop", 1);
    p4cfg_clear();
    CHECK(p4cfg_video()->movieFit == P4CFG_MOVIE_CROP);
    p4cfg_parse_text("[video]\nmovie_fit = crop\n");
    CHECK(p4cfg_video()->movieFit == P4CFG_MOVIE_CROP);
    unsetAll();
    p4cfg_clear();
    p4cfg_parse_text("[video]\nmovie_fit = invalid\n");
    CHECK(p4cfg_video()->movieFit == P4CFG_MOVIE_BARS);

    /* video.movie_filter: pixel in a test/harness run (the gates' cell transport), smooth for a player; the file and P4PC_MOVIE_FILTER choose, an unknown value is pixel. */
    CHECK(strcmp(p4cfg_default_movie_filter(0), "pixel") == 0 && strcmp(p4cfg_default_movie_filter(1), "smooth") == 0);
    p4cfg_clear();
    p4cfg_parse_text("");
    CHECK(p4cfg_video()->movieFilter == P4CFG_MOVIE_FILTER_PIXEL); /* the test run: a player's default is checked below */
    p4cfg_clear();
    p4cfg_parse_text("[video]\nmovie_filter = smooth\n");
    CHECK(p4cfg_video()->movieFilter == P4CFG_MOVIE_FILTER_SMOOTH);
    p4cfg_clear();
    p4cfg_parse_text("[video]\nmovie_filter = Cubic\n");
    CHECK(p4cfg_video()->movieFilter == P4CFG_MOVIE_FILTER_CUBIC);
    p4cfg_clear();
    p4cfg_parse_text("[video]\nmovie_filter = bogus\n");
    CHECK(p4cfg_video()->movieFilter == P4CFG_MOVIE_FILTER_PIXEL);
    p4_os_setenv("P4PC_MOVIE_FILTER", "pixel", 1);
    p4cfg_clear();
    p4cfg_parse_text("[video]\nmovie_filter = cubic\n");
    CHECK(p4cfg_video()->movieFilter == P4CFG_MOVIE_FILTER_PIXEL); /* the environment wins */
    p4_os_setenv("P4PC_MOVIE_FILTER", "smooth", 1);
    p4cfg_clear();
    CHECK(p4cfg_video()->movieFilter == P4CFG_MOVIE_FILTER_SMOOTH);
    unsetAll();
    p4cfg_clear();

    /* Event-scene camera: matched (PCSX2 widescreen look) unless the file or P4PC_CUTSCENE_FOV says wide. */
    p4cfg_clear();
    CHECK(p4cfg_video()->cutsceneFov == 1);
    p4cfg_clear();
    p4cfg_parse_text("[video]\ncutscene_fov = wide\n");
    CHECK(p4cfg_video()->cutsceneFov == 0);
    p4_os_setenv("P4PC_CUTSCENE_FOV", "matched", 1);
    p4cfg_clear();
    p4cfg_parse_text("[video]\ncutscene_fov = wide\n");
    CHECK(p4cfg_video()->cutsceneFov == 1);
    unsetAll();
    p4cfg_clear();
    p4cfg_parse_text("[video]\ncutscene_fov = bogus\n");
    CHECK(p4cfg_video()->cutsceneFov == 1);

    /* Event shots: safe (an unchecked shot is 4:3 with black mattes) unless the file or P4PC_EVENT_SHOTS says wide. */
    p4cfg_clear();
    CHECK(p4cfg_video()->eventShots == 0);
    p4cfg_clear(); /* parse_text replaces entries, not the cached typed video policy */
    p4cfg_parse_text("[video]\nevent_shots = wide\n");
    CHECK(p4cfg_video()->eventShots == 1);
    p4cfg_clear();
    p4cfg_parse_text("[video]\nevent_shots = bogus\n");
    CHECK(p4cfg_video()->eventShots == 0);
    p4_os_setenv("P4PC_EVENT_SHOTS", "wide", 1);
    p4cfg_clear();
    CHECK(p4cfg_video()->eventShots == 1);
    p4cfg_clear();
    p4cfg_parse_text("[video]\nevent_shots = safe\n");
    CHECK(p4cfg_video()->eventShots == 1);
    unsetAll();
    p4cfg_clear();

    /* A request that needs the offscreen picture selects it; direct is overridden with a message. */
    p4cfg_clear();
    p4cfg_parse_text("[video]\nresolution = scale:3\nfit = 4:3\n");
    v = p4cfg_video();
    CHECK(v->blit && v->scale == 3 && v->fit == P4CFG_FIT_4_3);
    p4cfg_clear();
    p4cfg_parse_text("[video]\npresent = direct\nresolution = scale:2\n");
    CHECK(p4cfg_video()->blit && p4cfg_video()->scale == 2);
    p4cfg_clear();
    p4cfg_parse_text("[video]\nwidth = 1280\nheight = 960\nfullscreen = 1\nvsync = off\nresolution = scale:8\n");
    v = p4cfg_video();
    CHECK(v->blit && v->width == 1280 && v->height == 960 && v->fullscreen && v->vsync == 0 && v->scale == 8);
    /* Direct at the plain size ignores the window knobs. */
    p4cfg_clear();
    p4cfg_parse_text("[video]\npresent = blit\nfit = integer\n");
    v = p4cfg_video();
    CHECK(v->blit && v->fit == P4CFG_FIT_INTEGER && v->scale == 1);

    /* Environment: P4PC_PRESENT=blit as the Android runs and the tools always spelled it. */
    p4cfg_clear();
    p4cfg_parse_text("");
    p4_os_setenv("P4PC_PRESENT", "blit", 1);
    p4_os_setenv("P4PC_PRESENT_FIT", "4:3", 1);
    v = p4cfg_video();
    CHECK(v->blit && v->fit == P4CFG_FIT_4_3 && v->scale == 1);
    unsetAll();

    /* The first-run file parses to the player's defaults, and is a blit setup. */
    p4cfg_clear();
    p4cfg_parse_text(p4cfg_template());
    CHECK(p4cfg_int("video.width", 0) == 1280 && p4cfg_int("video.height", 0) == 960);
    CHECK(strcmp(p4cfg_str("input.pad.cross", ""), "south") == 0);
    CHECK(strcmp(p4cfg_str("input.kb.up", ""), "Up, W") == 0);
    v = p4cfg_video();
    CHECK(v->blit && v->fit == P4CFG_FIT_4_3 && v->scale == 1 && !!v->fullscreen == PHONE_FULLSCREEN);
    CHECK(v->aspect == P4CFG_ASPECT_4_3);
    CHECK(v->movieFit == P4CFG_MOVIE_BARS);
    CHECK(v->feedbackNative);
    p4cfg_clear();
    p4cfg_parse_text("[video]\nfeedback = full\n");
    CHECK(!p4cfg_video()->feedbackNative);
    p4cfg_clear();
    p4cfg_parse_text("[video]\nfeedback = native\n");
    CHECK(p4cfg_video()->feedbackNative);
    p4_os_setenv("P4PC_FEEDBACK", "full", 1);
    p4cfg_clear();
    p4cfg_parse_text("[video]\nfeedback = native\n");
    CHECK(!p4cfg_video()->feedbackNative);
    p4_os_setenv("P4PC_FEEDBACK", "", 1);
    p4cfg_clear();
    v = p4cfg_video();

    /* video.dynamic / P4PC_DYNRES (dynamic resolution, removed): a saved setting or variable is ignored, nothing else changes. */
    {
        p4cfg_clear();
        p4cfg_parse_text("[video]\nresolution = scale:3\ndynamic = on\n");
        CHECK(p4cfg_video()->resolution == P4CFG_RESOLUTION_SCALE && p4cfg_video()->scale == 3);
        p4_os_setenv("P4PC_DYNRES", "on", 1);
        p4cfg_clear();
        p4cfg_parse_text("[video]\nresolution = scale:4\ndynamic = on\n");
        CHECK(p4cfg_video()->resolution == P4CFG_RESOLUTION_SCALE && p4cfg_video()->scale == 4);
        p4_os_setenv("P4PC_DYNRES", "", 1);
        unsetAll();
    }

    {
        unsigned w = 1440, h = 1080;
        p4cfg_cap_native(0, 640, &w, &h);
        CHECK(w == 1440 && h == 1080);                                     /* no cap */
        p4cfg_cap_native(2, 640, &w, &h);
        CHECK(w == 1280 && h == 896);                                      /* a 1080p phone: 4:3 fitted 1440x1080 is above 2x */
        w = 1066; h = 800;
        p4cfg_cap_native(2, 640, &w, &h);
        CHECK(w == 1066 && h == 800);                                      /* a 1280x800 handheld: below the cap, native */
        w = 2880; h = 2160;
        p4cfg_cap_native(3, 640, &w, &h);
        CHECK(w == 1920 && h == 1344);                                     /* a 4K screen's 4:3 picture: 3x */
        w = 3840; h = 2160;
        p4cfg_cap_native(3, 853, &w, &h);
        CHECK(w == 2559 && h == 1344);                                     /* 16:9 view: 853 wide at 1x */
        w = 1600; h = 900;
        p4cfg_cap_native(3, 640, &w, &h);
        CHECK(w == 1600 && h == 900);
    }

    /* video.hud_filter: pixel in a test/harness run (the gates' cell transport), sharp for a player; the file and P4PC_HUD_FILTER choose, an unknown value is pixel. */
    CHECK(strcmp(p4cfg_default_hud_filter(0), "pixel") == 0 && strcmp(p4cfg_default_hud_filter(1), "sharp") == 0);
    p4cfg_clear();
    p4cfg_parse_text("");
    CHECK(p4cfg_video()->hudFilter == P4CFG_HUD_PIXEL); /* the test run: a player's default is checked below */
    p4cfg_clear();
    p4cfg_parse_text("[video]\nhud_filter = smooth\n");
    CHECK(p4cfg_video()->hudFilter == P4CFG_HUD_SMOOTH);
    p4cfg_clear();
    p4cfg_parse_text("[video]\nhud_filter = Sharp\n");
    CHECK(p4cfg_video()->hudFilter == P4CFG_HUD_SHARP);
    p4cfg_clear();
    p4cfg_parse_text("[video]\nhud_filter = bogus\n");
    CHECK(p4cfg_video()->hudFilter == P4CFG_HUD_PIXEL);
    p4_os_setenv("P4PC_HUD_FILTER", "pixel", 1);
    p4cfg_clear();
    p4cfg_parse_text("[video]\nhud_filter = sharp\n");
    CHECK(p4cfg_video()->hudFilter == P4CFG_HUD_PIXEL); /* the environment wins */
    p4_os_setenv("P4PC_HUD_FILTER", "smooth", 1);
    p4cfg_clear();
    CHECK(p4cfg_video()->hudFilter == P4CFG_HUD_SMOOTH);
    unsetAll();
    p4cfg_clear();

    /* The default of a run that names no resolution: only a player's run gets one (a test or harness run keeps the original size, the gates' baseline). */
    CHECK(p4cfg_default_resolution(0, 0) == NULL && p4cfg_default_resolution(0, 1) == NULL);
    CHECK(strcmp(p4cfg_default_resolution(1, 0), "native:" P4CFG_DESKTOP_RESOLUTION_CAP_STR) == 0);
    CHECK(strcmp(p4cfg_default_resolution(1, 1), "native:" P4CFG_PHONE_RESOLUTION_CAP_STR) == 0);
    p4cfg_clear();
    p4cfg_parse_text("");
    CHECK(p4cfg_video()->resolution == P4CFG_RESOLUTION_SCALE && p4cfg_video()->scale == 1 && p4cfg_video()->nativeCap == 0); /* the test run above */
    p4_os_setenv("SDL_AUDIODRIVER", "", 1);
    p4_os_setenv("SDL_VIDEODRIVER", "", 1);
    if (p4cfg_player_run()) { /* (an environment with a test switch set cannot make this run a player's: skip rather than fail) */
        const P4CfgVideo *p;
        p4cfg_clear();
        p4cfg_parse_text("");
        p = p4cfg_video();
        CHECK(p->resolution == P4CFG_RESOLUTION_NATIVE && p->blit);
        CHECK(p->hudFilter == P4CFG_HUD_SHARP); /* a player's default; the template names it only in a comment */
        CHECK(p->movieFilter == P4CFG_MOVIE_FILTER_SMOOTH); /* likewise the movie filter */
        p4cfg_clear();
        p4cfg_parse_text("[video]\nhud_filter = pixel\n");
        CHECK(p4cfg_video()->hudFilter == P4CFG_HUD_PIXEL);
        p4cfg_clear();
        p4cfg_parse_text("[video]\nhud_filter =\n");
        CHECK(p4cfg_video()->hudFilter == P4CFG_HUD_SHARP);
        p4cfg_clear();
        p4cfg_parse_text("");
        p = p4cfg_video();
#ifdef __ANDROID__
        CHECK(p->nativeCap == atoi(P4CFG_PHONE_RESOLUTION_CAP_STR));
#else
        CHECK(p->nativeCap == atoi(P4CFG_DESKTOP_RESOLUTION_CAP_STR));
#endif
        p4cfg_clear(); /* an empty entry is none; the first-run file leaves the key out */
        p4cfg_parse_text("[video]\nresolution =\n");
        CHECK(p4cfg_video()->resolution == P4CFG_RESOLUTION_NATIVE);
        p4cfg_clear();
        p4cfg_parse_text(p4cfg_template());
        CHECK(p4cfg_get("video.resolution") == NULL && p4cfg_video()->resolution == P4CFG_RESOLUTION_NATIVE);
        p4cfg_clear(); /* a user's setting always wins, scale:1 included */
        p4cfg_parse_text("[video]\nresolution = scale:1\n");
        CHECK(p4cfg_video()->resolution == P4CFG_RESOLUTION_SCALE && p4cfg_video()->scale == 1);
        p4cfg_clear();
        p4cfg_parse_text("[video]\nresolution = scale:3\n");
        CHECK(p4cfg_video()->resolution == P4CFG_RESOLUTION_SCALE && p4cfg_video()->scale == 3);
        p4_os_setenv("P4PC_RESOLUTION", "scale:1", 1);
        p4cfg_clear();
        p4cfg_parse_text("");
        CHECK(p4cfg_video()->resolution == P4CFG_RESOLUTION_SCALE && p4cfg_video()->scale == 1);
        unsetAll();
    } else {
        fprintf(stderr, "config_test: skipped the player-run defaults (a test switch is set in this environment)\n");
    }
    {
        /* RecompLauncher's data folder (include/p4pc/prefpath.h): only the RECOMPLAUNCHER_DATA branch runs, so no real per-user folder is made. */
        char data[256], want[300];
        char *p;
        SDL_PathInfo info;

        p4_os_setenv("RECOMPLAUNCHER", "", 1);
        CHECK(!p4_launcher_managed());
        p4_os_setenv("RECOMPLAUNCHER", "0", 1);
        CHECK(!p4_launcher_managed());
        p4_os_setenv("RECOMPLAUNCHER", "1", 1);
        CHECK(p4_launcher_managed());
        p4_os_setenv("RECOMPLAUNCHER", "", 1);

        snprintf(data, sizeof data, "p4cfg_data_test_%u", (unsigned)SDL_GetTicks());
        p4_os_setenv("RECOMPLAUNCHER_DATA", data, 1);
        p = p4_pref_path("Persona4"); /* the settings folder is the data folder itself, with its separator */
        snprintf(want, sizeof want, "%s%c", data, P4_TEST_SEP);
        CHECK(p != NULL && strcmp(p, want) == 0 && SDL_GetPathInfo(data, &info) && info.type == SDL_PATHTYPE_DIRECTORY);
        SDL_free(p);
        p = p4_pref_path("Persona4Image"); /* the other apps are folders in it */
        snprintf(want, sizeof want, "%s%cPersona4Image%c", data, P4_TEST_SEP, P4_TEST_SEP);
        CHECK(p != NULL && strcmp(p, want) == 0);
        SDL_free(p);
        snprintf(want, sizeof want, "%s%cPersona4Image", data, P4_TEST_SEP);
        CHECK(SDL_GetPathInfo(want, &info) && info.type == SDL_PATHTYPE_DIRECTORY);
        SDL_RemovePath(want);
        snprintf(want, sizeof want, "%s%c", data, P4_TEST_SEP); /* a trailing separator is not doubled */
        p4_os_setenv("RECOMPLAUNCHER_DATA", want, 1);
        p = p4_pref_path("Persona4");
        CHECK(p != NULL && strcmp(p, want) == 0);
        SDL_free(p);
        p4_os_setenv("RECOMPLAUNCHER_DATA", "", 1);
        SDL_RemovePath(data);
    }
    /* The GPU class of the one-time first-launch resolution (public issue 24) and its write-once rule. */
    {
        static const char *const low[] = {"Adreno (TM) 506", "Adreno (TM) 610", "Adreno (TM) 612", "Adreno (TM) 613", "Adreno (TM) 616", "Adreno (TM) 618", "Adreno (TM) 619",
                                          "Adreno (TM) 619L", "Adreno (TM) 620", "Adreno (TM) 702", "Turnip Adreno (TM) 619", "adreno 619",
                                          "ANGLE (Qualcomm, Adreno (TM) 619, OpenGL ES 3.2 V@0502.0)", "Mali-G31", "Mali-G51 MP4", "Mali-G52 MC2", "Mali-G57 MC2",
                                          "Mali-G57 MC3", "Mali-G68 MC2", "Mali-G610 MC2", "Mali-T830"};
        static const char *const keep[] = {"Adreno (TM) 630", "Adreno (TM) 640", "Adreno (TM) 642L", "Adreno (TM) 643", "Adreno (TM) 650", "Adreno (TM) 660",
                                           "Adreno (TM) 710", "Adreno (TM) 730", "Adreno (TM) 740", "Turnip Adreno (TM) 650", "Adreno (TM)", "Adreno", "Mali-G57 MC4",
                                           "Mali-G57", "Mali-G68 MC4", "Mali-G610 MC6", "Mali-G72 MP12", "Mali-G76 MC4", "Mali-G78 MP20", "Mali-G715 MC7", "Mali-",
                                           "Mali-X", "Normalized 619", "Apple GPU", "NVIDIA GeForce RTX 4080/PCIe/SSE2", "llvmpipe (LLVM 15.0.7, 256 bits)", ""};
        char ini[96], text[1024];
        FILE *f;
        size_t n, i;

        for (i = 0; i < sizeof low / sizeof low[0]; i++) {
            if (!p4cfg_low_tier_gpu(low[i])) fprintf(stderr, "not low tier: %s\n", low[i]);
            CHECK(p4cfg_low_tier_gpu(low[i]));
        }
        for (i = 0; i < sizeof keep / sizeof keep[0]; i++) {
            if (p4cfg_low_tier_gpu(keep[i])) fprintf(stderr, "low tier: %s\n", keep[i]);
            CHECK(!p4cfg_low_tier_gpu(keep[i]));
        }
        CHECK(!p4cfg_low_tier_gpu(NULL));

        snprintf(ini, sizeof ini, "p4cfg_first_launch_%u.ini", (unsigned)SDL_GetTicks());
        p4_os_setenv("P4PC_CONFIG", ini, 1);
        f = fopen(ini, "wb");
        CHECK(f != NULL);
        if (f != NULL) {
            fputs("[video]\nhud_filter = sharp\n", f);
            fclose(f);
        }
        p4cfg_clear();
        CHECK(p4cfg_first_launch_resolution(0, 1, "Adreno (TM) 619") == 0);         /* not a player's run */
        CHECK(p4cfg_first_launch_resolution(1, 0, "Adreno (TM) 619") == 0);         /* not a phone */
        CHECK(p4cfg_first_launch_resolution(1, 1, "Adreno (TM) 650") == 0);         /* the S20+ keeps the 2x default */
        CHECK(p4cfg_first_launch_resolution(1, 1, "") == 0 && p4cfg_get("video.resolution") == NULL);
        p4_os_setenv("P4PC_RESOLUTION", "scale:2", 1);                              /* an entry of the environment is an entry */
        CHECK(p4cfg_first_launch_resolution(1, 1, "Adreno (TM) 619") == 0);
        p4_os_setenv("P4PC_RESOLUTION", "", 1);
        p4cfg_clear();
        CHECK(p4cfg_first_launch_resolution(1, 1, "Adreno (TM) 619") == 1);         /* the one write */
        CHECK(strcmp(p4cfg_str("video.resolution", ""), P4CFG_LOW_TIER_RESOLUTION) == 0 && strcmp(p4cfg_str("video.hud_filter", ""), "sharp") == 0);
        v = p4cfg_video();                                                           /* read after the write, so the first frame already uses it */
        CHECK(v->resolution == P4CFG_RESOLUTION_EXPLICIT && v->renderWidth == 960 && v->renderHeight == 672 && v->blit);
        f = fopen(ini, "rb");
        n = f != NULL ? fread(text, 1, sizeof text - 1, f) : 0;
        if (f != NULL) fclose(f);
        text[n] = '\0';
        CHECK(strstr(text, "resolution = 960x672") != NULL && strstr(text, "hud_filter = sharp") != NULL);
        CHECK(p4cfg_first_launch_resolution(1, 1, "Adreno (TM) 619") == 0);         /* never again: an entry exists */
        p4cfg_clear();
        CHECK(p4cfg_first_launch_resolution(1, 1, "Adreno (TM) 619") == 0);         /* nor after a restart */
        CHECK(p4cfg_set_str("video.resolution", "native:2") == 0);                  /* the player's change stays */
        p4cfg_clear();
        CHECK(p4cfg_first_launch_resolution(1, 1, "Adreno (TM) 619") == 0 && strcmp(p4cfg_str("video.resolution", ""), "native:2") == 0);
        p4cfg_clear();
        f = fopen(ini, "wb");
        if (f != NULL) {
            fputs("[video]\nresolution =\n", f); /* an empty entry is none */
            fclose(f);
        }
        CHECK(p4cfg_first_launch_resolution(1, 1, "Mali-G52 MC2") == 1 && strcmp(p4cfg_str("video.resolution", ""), P4CFG_LOW_TIER_RESOLUTION) == 0);
        remove(ini);
        p4cfg_clear();
        CHECK(p4cfg_first_launch_resolution(1, 1, "Adreno (TM) 619") == 0);         /* no settings file to write: no change, no crash */
        p4_os_setenv("P4PC_CONFIG", "", 1);
        p4cfg_clear();
    }

#ifdef _WIN32
    busySettingsFile();
#endif
    p4_os_setenv("SDL_AUDIODRIVER", "dummy", 1);

    if (failures == 0) {
        printf("config_test: ok\n");
    }
    return failures != 0;
}
