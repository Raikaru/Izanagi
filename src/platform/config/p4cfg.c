/* See p4cfg.h. */
#include "p4cfg.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifndef P4CFG_CONSOLE
#include <SDL3/SDL.h>
#endif
#include "p4pc/hostpath.h"
#include "p4pc/prefpath.h"

#define MAX_ENTRIES 96
#define KEY_LEN 40
#define VAL_LEN 600

typedef struct {
    char key[KEY_LEN];
    char val[VAL_LEN];
} Entry;

static Entry sEntries[MAX_ENTRIES];
static int sCount;
static int sLoaded;
static char sPath[1024];

/* The settings that have an environment variable. */
static const struct {
    const char *key;
    const char *env;
} kEnv[] = {
    {"video.renderer", "P4PC_GFX"}, {"video.fullscreen", "P4PC_FULLSCREEN"}, {"video.width", "P4PC_WINDOW_W"}, {"video.height", "P4PC_WINDOW_H"}, {"video.vsync", "P4PC_VSYNC"},
    {"video.resolution", "P4PC_RESOLUTION"}, {"video.fit", "P4PC_PRESENT_FIT"}, {"video.present", "P4PC_PRESENT"}, {"audio.volume", "P4PC_VOLUME"},
    {"audio.latency", "P4PC_AUDIO_LATENCY"},
    {"video.cutscene_fov", "P4PC_CUTSCENE_FOV"}, {"video.event_shots", "P4PC_EVENT_SHOTS"},
    {"input.deadzone", "P4PC_STICK_DEADZONE"}, {"input.axis_scale", "P4PC_AXIS_SCALE"},
    {"video.aspect", "P4PC_ASPECT"},
    {"video.movie_fit", "P4PC_MOVIE_FIT"}, {"video.feedback", "P4PC_FEEDBACK"}, {"video.hud_filter", "P4PC_HUD_FILTER"}, {"video.movie_filter", "P4PC_MOVIE_FILTER"}, {"video.framerate", "P4PC_FRAMERATE"},
    {"lockstep.directory", "P4PC_LOCKSTEP_DIR"}, {"lockstep.hotkey", "P4PC_LOCKSTEP_HOTKEY"}, {"lockstep.interval", "P4PC_LOCKSTEP_INTERVAL"},
    {"game.mode", "P4PC_MODE"},
    {"movie.hwdecode", "P4PC_MOVIE_HWDECODE"}, {"movie.hwverify", "P4PC_MOVIE_HWVERIFY"}, {"movie.gpuscale", "P4PC_MOVIE_GPUSCALE"},
    {"movie.gpu", "P4PC_MOVIE_GPU"},
    {"updates.check", "P4PC_UPDATE_CHECK"},
    {"retroachievements.enabled", "P4PC_RA"},
};

#ifndef P4CFG_CONSOLE
const char *p4cfg_template(void)
{
    return "# Persona 4 PC settings. Delete a line to get its default; P4PC_* environment variables override this file (docs/platform/settings.md).\n"
           "\n"
           "[game]\n"
           "# The path of your own Persona 4 (USA) disc image (.iso). The game asks for it on the first run and writes it here; delete the line to be asked again.\n"
           "\n"
           "[golden]\n"
           "# Private HCA audio key supplied by you, in hexadecimal (up to 16 digits). Empty refuses keyed audio. Do not share this file.\n"
           "hca_key =\n"
           "\n"
           "[retroachievements]\n"
           "# RetroAchievements (Casual mode only, the original game's set; docs/platform/retroachievements.md). 1 turns it on. It runs only in plain PS2 mode with no mod\n"
           "# or pack enabled. Log in once with: p4pc --ra-login (it asks for your RetroAchievements user name and password and stores the user and a token here).\n"
           "# Do not share this file: the token acts as your login.\n"
           "enabled = 0\n"
           "user =\n"
           "token =\n"
           "\n"
           "[video]\n"
           "# 1: borderless fullscreen on the desktop. F11 or Alt+Enter switch it while playing.\n"
           "fullscreen = 0\n"
           "# The window's size in pixels when not fullscreen (it can be resized).\n"
           "width = 1280\n"
           "height = 960\n"
           "# auto: wait for the display's vertical blank when it runs at 60 Hz, else pace by the clock; on: always wait for the display; off: never.\n"
           "vsync = auto\n"
           "# The renderer: gl (OpenGL, the default) or vulkan (experimental, only in builds made with it: it needs a Vulkan 1.1 driver; where the driver or its start-up\n"
           "# self-test fails the game does not start, set gl again). Takes effect at the next start.\n"
           "# renderer = gl\n"
           "# Game updates per second, 30 to 144 (delta time: docs/platform/delta_time.md). 30 is the original PS2 update everywhere. Above 30 the parts of the game that run on\n"
           "# delta time (the field so far) update at this rate and the rest stays at 30. Left out (the default): 60.\n"
           "# framerate = 60\n"
           "# Internal rendering resolution: native (fitted output pixels), native:N (native, at most N times the original), WxH, or scale:N (1 to 8 times the original).\n"
           "# Left out (the default): native:3 on a computer, native:2 on a phone (the first launch on a low-tier phone GPU writes 960x672, 1.5x, here once). Test and harness runs always draw at scale:1.\n"
           "# resolution = native:3\n"
           "# How the interface (menus, text, icons) is drawn when the picture is larger than the original 640x448: pixel (each original pixel a hard block, as a PS2 picture scaled up),\n"
           "# smooth (continuous at the output resolution: no stair-steps) or sharp (smooth with crisp texel edges). Left out (the default): sharp. No effect at the original size.\n"
           "# hud_filter = sharp\n"
           "# 4:3: original picture; 16:9: wider horizontal view; auto: match the window without stretching the interface.\n"
           "aspect = 4:3\n"
           "# Wide aspects only: an event (cutscene) shot is staged for a 4:3 frame. safe (the default): a shot not yet checked for the wide picture is drawn as the original 4:3 picture with black bars at its sides, and goes wide once it is checked; wide: every event shot is drawn wide.\n"
           "# event_shots = safe\n"
           "# Movies only: bars keeps the original picture; zoom fills uniformly and crops centrally; stretch fills non-uniformly; fill keeps the whole picture and fills the bars with a blurred copy of it (subtitles stay whole).\n"
           "# crop cuts only the movie's own black bars inside the picture, scales the content to the screen height and fills the sides with a blurred copy.\n"
           "movie_fit = bars\n"
           "# Movies only, when the picture is larger than the original 640x448: pixel (hard blocks, as a PS2 picture scaled up), smooth (bilinear, the default) or cubic (bicubic, sharper). No effect at the original size.\n"
           "# movie_filter = smooth\n"
           "# Enhanced resolutions only: native keeps the previous-frame copy that the afterimage and haze effects blend in at the original 640x448 sample grid (as the PS2 drew it, and cheaper); full copies it at the render resolution.\n"
           "feedback = native\n"
           "# How the picture fills the window: 4:3 (bars), integer (4:3 at a whole multiple of 640x480 that fits, bars), stretch (the whole window).\n"
           "fit = 4:3\n"
           "# blit: draw offscreen and fit to the window (needed for scale, resizing, fit); direct: draw into the window as is; auto: blit when this file asks for it.\n"
           "present = blit\n"
           "\n"
           "[audio]\n"
           "# 0 to 100.\n"
           "volume = 100\n"
           "# normal: the ordinary output path with the system's own buffer (the default). low: the fastest path the phone offers, the least delay; some phones crackle on it.\n"
           "# safe: normal plus extra audio queued ahead of the speaker (a little more delay).\n"
           "# latency = normal\n"
           "\n"
           "[input]\n"
           "# Optional extra stick dead zone (0 to 50 percent); the game already has its own.\n"
           "deadzone = 0\n"
           "# Stick sensitivity (0.5 to 2.0): 1.33 is PCSX2's default, the full stick range at 75 percent of the physical travel; 1.0 is a DualShock 2's linear range, where the game's\n"
           "# own camera and walking thresholds sit further out.\n"
           "axis_scale = 1.33\n"
           "# Keyboard: up to two keys per button (SDL key names: https://wiki.libsdl.org/SDL3/SDL_Scancode), comma separated. Defaults shown.\n"
           "kb.up = Up, W\n"
           "kb.down = Down, S\n"
           "kb.left = Left, A\n"
           "kb.right = Right, D\n"
           "kb.cross = Z\n"
           "kb.circle = X\n"
           "kb.triangle = C\n"
           "kb.square = V\n"
           "kb.start = Return\n"
           "kb.select = Backspace\n"
           "kb.l1 = Q\n"
           "kb.r1 = E\n"
           "kb.l2 = 1\n"
           "kb.r2 = 3\n"
           "kb.l3 = Left Shift\n"
           "kb.r3 = Right Shift\n"
           "# Screenshot: the key (F8 by default; the diagnostics report on F12 is separate) and the gamepad combo below.\n"
           "kb.screenshot = F8\n"
           "# Gamepad: the SDL button for each PS2 button (south, east, west, north, back, start, leftshoulder, rightshoulder, leftstick, rightstick, dpup, dpdown,\n"
           "# dpleft, dpright, misc1, touchpad ...; a, b, x, y are read as south, east, west, north). L2 and R2 are the analog triggers (pad.l2 / pad.r2 = none keeps them there). Defaults shown.\n"
           "pad.cross = south\n"
           "pad.circle = east\n"
           "pad.square = west\n"
           "pad.triangle = north\n"
           "pad.start = start\n"
           "pad.select = back\n"
           "pad.l1 = leftshoulder\n"
           "pad.r1 = rightshoulder\n"
           "pad.l3 = leftstick\n"
           "pad.r3 = rightstick\n"
           "pad.up = dpup\n"
           "pad.down = dpdown\n"
           "pad.left = dpleft\n"
           "pad.right = dpright\n"
           "# Screenshot combo: gamepad buttons held together, joined with +, or none (unset by default; the screenshots folder is beside this file).\n"
           "pad.screenshot = none\n"
           "\n"
           "[mods]\n"
           "# Opt-in package ids, comma separated. Empty keeps retail behavior; P4PC_MODS=0 overrides this list.\n"
           "enabled =\n"
           "# Optional enabled mod order; later mods win. Changes take effect on restart.\n"
           "load_order =\n"
           "# Packages default to mods/ beside this file. See docs/modding/files.md.\n"
           "\n"
           "[packs]\n"
           "# Opt-in engine-pack ids, comma separated. P4PC_PACKS=0 disables this selector.\n"
           "enabled =\n"
           "# Packages default to packs/ beside this file; P4PC_PACK_DIR overrides packs.directory.\n"
           "\n"
           "[updates]\n"
           "# 1: look on GitHub once a day for a newer release and say so in the in-game Config (SUPPORT). One request, nothing about you is sent; 0 never asks.\n"
           "check = 1\n"
           "\n"
           "[lockstep]\n"
           "# Sessions are started by the lockstep developer tooling. F9 marks the exact game frame for both sides.\n"
           "# directory is set by the launcher; leave unset for normal play without recording.\n"
           "hotkey = F9\n"
           "interval = 60\n";
}

static int sVideoDone;
static P4CfgVideo sVideo;
#endif

void p4cfg_clear(void)
{
#ifndef P4CFG_CONSOLE
    sVideoDone = 0;
#endif
    sCount = 0;
    sLoaded = 0;
    sPath[0] = '\0';
}

static char *trim(char *s)
{
    char *e;

    while (*s != '\0' && isspace((unsigned char)*s)) {
        s++;
    }
    e = s + strlen(s);
    while (e > s && isspace((unsigned char)e[-1])) {
        *--e = '\0';
    }
    return s;
}
/* Match the writer's convention: only whitespace-separated ;/# starts an
 * inline comment. Embedded path/key characters remain literal. */
static const char *inlineComment(const char *value, const char *end)
{
    for (const char *c = value; c < end; ++c) {
        if ((*c == ';' || *c == '#') && c > value && isspace((unsigned char)c[-1])) {
            while (c > value && (c[-1] == ' ' || c[-1] == '\t')) --c;
            return c;
        }
    }
    return end;
}

static void put(const char *key, const char *val)
{
    int i;

    for (i = 0; i < sCount; i++) {
        if (strcmp(sEntries[i].key, key) == 0) {
            snprintf(sEntries[i].val, VAL_LEN, "%s", val);
            return;
        }
    }
    if (sCount < MAX_ENTRIES) {
        snprintf(sEntries[sCount].key, KEY_LEN, "%s", key);
        snprintf(sEntries[sCount].val, VAL_LEN, "%s", val);
        sCount++;
    }
}

/* Mod ids that no longer ship. A settings file (or a saved mod list) may still
 * name one in mods.enabled or mods.load_order; it is dropped as the file is
 * read, so such a file loads as if the mod had never been enabled. The file is
 * rewritten without it the next time the player changes the mod list. */
static const char *const kRetiredMods[] = {"p4pc.golden"};

static int retiredMod(const char *id, size_t size)
{
    size_t i;

    for (i = 0; i < sizeof kRetiredMods / sizeof kRetiredMods[0]; i++) {
        if (strlen(kRetiredMods[i]) == size && memcmp(kRetiredMods[i], id, size) == 0) {
            return 1;
        }
    }
    return 0;
}

static void dropRetiredMods(const char *key)
{
    int k;

    for (k = 0; k < sCount; k++) {
        char kept[VAL_LEN];
        size_t used = 0;
        int dropped = 0;
        const char *c;

        if (strcmp(sEntries[k].key, key) != 0) {
            continue;
        }
        for (c = sEntries[k].val; *c != '\0';) {
            const char *end = strchr(c, ',');
            const char *first = c, *last;

            end = end != NULL ? end : c + strlen(c);
            last = end;
            while (first < last && isspace((unsigned char)*first)) {
                first++;
            }
            while (last > first && isspace((unsigned char)last[-1])) {
                last--;
            }
            if (last > first && retiredMod(first, (size_t)(last - first))) {
                dropped = 1;
            } else if (last > first) {
                size_t size = (size_t)(last - first);

                if (used != 0) {
                    kept[used++] = ',';
                }
                memcpy(kept + used, first, size);
                used += size;
            }
            c = *end != '\0' ? end + 1 : end;
        }
        kept[used] = '\0';
        if (dropped) {
            fprintf(stderr, "p4pc: settings: %s: dropped a mod that no longer ships\n", key);
            snprintf(sEntries[k].val, VAL_LEN, "%s", kept);
        }
        return;
    }
}

void p4cfg_parse_text(const char *text)
{
    char section[KEY_LEN] = "";
    const char *p = text;

    sCount = 0;
    sLoaded = 1;
    while (*p != '\0') {
        char line[1200];
        size_t n = strcspn(p, "\n");
        char *s, *eq;

        snprintf(line, sizeof line, "%.*s", (int)(n < sizeof line - 1 ? n : sizeof line - 1), p);
        p += n;
        if (*p == '\n') {
            p++;
        }
        s = trim(line);
        if (*s == '\0' || *s == '#' || *s == ';') {
            continue;
        }
        if (*s == '[') {
            char *close = strchr(s, ']');

            if (close != NULL) {
                *close = '\0';
                snprintf(section, sizeof section, "%s", trim(s + 1));
                for (char *c = section; *c != '\0'; c++) {
                    *c = (char)tolower((unsigned char)*c);
                }
            }
            continue;
        }
        eq = strchr(s, '=');
        if (eq == NULL) {
            continue;
        }
        *eq = '\0';
        {
            char *k = trim(s);
            char *v = trim(eq + 1);
            char full[KEY_LEN];
            *(char *)inlineComment(v, v + strlen(v)) = '\0';

            for (char *c = k; *c != '\0'; c++) {
                *c = (char)tolower((unsigned char)*c);
            }
            snprintf(full, sizeof full, "%s%s%s", section, section[0] != '\0' ? "." : "", k);
            put(full, v);
        }
    }
    dropRetiredMods("mods.enabled");
    dropRetiredMods("mods.load_order");
}

#ifndef P4CFG_CONSOLE
int p4cfg_player_run(void)
{
    static const char *const kTest[] = {"P4PC_TURBO",      "P4PC_VIRTUAL_CLOCK", "P4PC_HIDDEN_WINDOW", "P4PC_AUTOPRESS", "P4PC_AUTOPRESS_NEWGAME",
                                        "P4PC_AUTOPRESS_LOAD", "P4PC_CAPTURE_FRAMES", "P4PC_CAPTURE_STATE", "P4PC_START_BATTLE", "P4PC_START_MENU", "P4PC_CONFIG",
                                        "P4PC_WALK_SCRIPT",   "P4PC_BATTLE_DRIVER",   "P4PC_TITLE_FRAME"};
    const char *drv = getenv("SDL_VIDEODRIVER");
    const char *audio = getenv("SDL_AUDIODRIVER"); /* every unattended run asks for the dummy driver */
    size_t i;

    if (audio != NULL && audio[0] != '\0') {
        return 0;
    }

    for (i = 0; i < sizeof kTest / sizeof kTest[0]; i++) {
        if (getenv(kTest[i]) != NULL) {
            return 0;
        }
    }
    return !(drv != NULL && (strcmp(drv, "offscreen") == 0 || strcmp(drv, "dummy") == 0));
}

#endif
void p4cfg_load(void)
{
    const char *over;
    FILE *f;

    if (sLoaded) {
        return;
    }
    sLoaded = 1;
    sCount = 0;
    over = p4_host_getenv("P4PC_CONFIG");
    if (over != NULL && strcmp(over, "none") == 0) {
        return;
    }
    if (over != NULL && over[0] != '\0') {
        snprintf(sPath, sizeof sPath, "%s", over);
    } else {
#ifndef P4CFG_CONSOLE
        char *pref = p4_pref_path("Persona4");

        if (pref == NULL) {
            return;
        }
        snprintf(sPath, sizeof sPath, "%sp4pc.ini", pref);
        SDL_free(pref);
#else
        return; /* The console entry point owns explicit configuration selection. */
#endif
    }
    f = p4_host_fopen(sPath, "rb");
    if (f != NULL) {
        char *text = (char *)malloc(1u << 16);
        size_t n = text != NULL ? fread(text, 1, (1u << 16) - 1, f) : 0;

        fclose(f);
        if (text != NULL) {
            text[n] = '\0';
            p4cfg_parse_text(text);
            free(text);
            sLoaded = 1;
        }
        return;
    }
#ifndef P4CFG_CONSOLE
    if (over == NULL && p4cfg_player_run()) {
        /* the first run of a player: write the file (and use it), so the settings can be found */
        f = p4_host_fopen(sPath, "wb");
        if (f != NULL) {
            const char *t = p4cfg_template();

            fwrite(t, 1, strlen(t), f);
            fclose(f);
            fprintf(stderr, "p4pc: wrote the settings file %s\n", sPath);
            p4cfg_parse_text(t);
            return;
        }
    }
#endif
    sPath[0] = '\0';
}

int p4cfg_refresh_startup(void)
{
    if(!sLoaded||!sPath[0])return -1;
    FILE *file=p4_host_fopen(sPath,"rb");
    if(!file)return -1;
    char *text=malloc(1u<<16);
    if(!text){fclose(file);return -1;}
    size_t size=fread(text,1,(1u<<16)-1,file);
    int extra=size==(1u<<16)-1?fgetc(file):EOF;
    int failed=ferror(file)||extra!=EOF;
    if(fclose(file))failed=1;
    if(failed){free(text);return -1;}
    text[size]=0;p4cfg_parse_text(text);
#ifndef P4CFG_CONSOLE
    sVideoDone=0;
#endif
    free(text);
    return 0;
}

const char *p4cfg_path(void)
{
    return sPath[0] != '\0' ? sPath : NULL;
}

const char *p4cfg_get(const char *key)
{
    size_t i;
    int k;

    for (i = 0; i < sizeof kEnv / sizeof kEnv[0]; i++) {
        if (strcmp(kEnv[i].key, key) == 0) {
            const char *e = p4_host_getenv(kEnv[i].env);

            if (e != NULL && e[0] != '\0') {
                return e;
            }
        }
    }
    for (k = 0; k < sCount; k++) {
        if (strcmp(sEntries[k].key, key) == 0) {
            if ((!strcmp(key, "golden.hca_key") || !strcmp(key, "retroachievements.token")) && sEntries[k].val[0])
                return "[redacted]";
            return sEntries[k].val;
        }
    }
    return NULL;
}

int p4cfg_ra_token(char *out, size_t cap)
{
    if (!out || cap == 0) return -1;
    out[0] = 0;
    p4cfg_load();
    for (int i = 0; i < sCount; ++i) {
        if (!strcmp(sEntries[i].key, "retroachievements.token")) {
            size_t n = strlen(sEntries[i].val);
            if (n == 0 || n >= cap) return 0;
            memcpy(out, sEntries[i].val, n + 1);
            return 1;
        }
    }
    return 0;
}

int p4cfg_hca_key(uint64_t *key)
{
    const char *value = "";
    uint64_t parsed = 0;
    size_t digits = 0;
    if (!key) return -1;
    *key = 0;
    p4cfg_load();
    for (int i = 0; i < sCount; ++i) {
        if (!strcmp(sEntries[i].key, "golden.hca_key")) {
            value = sEntries[i].val;
            break;
        }
    }
    if (value[0] == '0' && (value[1] == 'x' || value[1] == 'X')) {
        value += 2;
        if (!*value) return -1;
    }
    for (; *value; ++value) {
        unsigned digit;
        if (*value >= '0' && *value <= '9') digit = (unsigned)(*value - '0');
        else if (*value >= 'a' && *value <= 'f') digit = (unsigned)(*value - 'a' + 10);
        else if (*value >= 'A' && *value <= 'F') digit = (unsigned)(*value - 'A' + 10);
        else { *(volatile uint64_t *)&parsed = 0; return -1; }
        if (++digits > 16) { *(volatile uint64_t *)&parsed = 0; return -1; }
        parsed = (parsed << 4) | digit;
    }
    *key = parsed;
    int present = parsed != 0;
    *(volatile uint64_t *)&parsed = 0;
    return present;
}

int p4cfg_int(const char *key, int def)
{
    const char *v = p4cfg_get(key);
    char *end;
    long n;

    if (v == NULL || v[0] == '\0') {
        return def;
    }
    n = strtol(v, &end, 10);
    return end != v ? (int)n : def;
}

double p4cfg_float(const char *key, double def)
{
    const char *v = p4cfg_get(key);
    char *end;
    double d;

    if (v == NULL || v[0] == '\0') {
        return def;
    }
    d = strtod(v, &end);
    return end != v ? d : def;
}

const char *p4cfg_str(const char *key, const char *def)
{
    const char *v = p4cfg_get(key);

    return v != NULL && v[0] != '\0' ? v : def;
}


#ifndef P4CFG_CONSOLE
static int clampInt(int v, int lo, int hi)
{
    return v < lo ? lo : (v > hi ? hi : v);
}

static int boolValue(const char *v, int def)
{
    if (v == NULL || v[0] == '\0') {
        return def;
    }
    if (strcmp(v, "0") == 0 || SDL_strcasecmp(v, "off") == 0 || SDL_strcasecmp(v, "false") == 0 || SDL_strcasecmp(v, "no") == 0) {
        return 0;
    }
    if (strcmp(v, "1") == 0 || SDL_strcasecmp(v, "on") == 0 || SDL_strcasecmp(v, "true") == 0 || SDL_strcasecmp(v, "yes") == 0) {
        return 1;
    }
    return def;
}

/* The atomic INI writer preserves whitespace-separated inline comments.
 * Validate the whole mode token without interpreting that comment as junk. */
static int resolutionEnd(const char *end)
{
    if (*end == '\0') return 1;
    if (!isspace((unsigned char)*end)) return 0;
    do { end++; } while (isspace((unsigned char)*end));
    return *end == '\0' || *end == ';' || *end == '#';
}

/* The resolution of a run that names none (no file entry, no P4PC_RESOLUTION). Only a player gets a better one: a test or harness run keeps
 * scale:1, the baseline the gates measure. A player follows the drawable (native) up to a cap: a computer P4CFG_DESKTOP_RESOLUTION_CAP_STR times the original,
 * a phone P4CFG_PHONE_RESOLUTION_CAP_STR, because the GPU is the budget (docs/platform/video_presentation.md has the measurements behind the numbers). */
const char *p4cfg_default_resolution(int player, int device)
{
    if (!player) return NULL;
    return device ? "native:" P4CFG_PHONE_RESOLUTION_CAP_STR : "native:" P4CFG_DESKTOP_RESOLUTION_CAP_STR;
}

/* Case-insensitive search of the word `word` (lower case) in `text`; the pointer after the match, or NULL. */
static const char *afterWord(const char *text, const char *word)
{
    const size_t n = strlen(word);
    const char *start = text;

    for (; *text != '\0'; text++) {
        size_t i = 0;
        if (text != start && isalpha((unsigned char)text[-1])) continue; /* a word, not the middle of one ("normalized") */
        while (i < n && text[i] != '\0' && tolower((unsigned char)text[i]) == word[i]) i++;
        if (i == n) return text + n;
    }
    return NULL;
}

/* The first run of digits within `reach` characters of non-digits at `s` ("(TM) " sits between Adreno and its number): the number, -1 when there is none. */
static long numberWithin(const char *s, int reach, const char **end)
{
    char *stop;
    long value;

    while (reach-- > 0 && *s != '\0' && !isdigit((unsigned char)*s)) s++;
    if (!isdigit((unsigned char)*s)) return -1;
    value = strtol(s, &stop, 10);
    if (end != NULL) *end = stop;
    return value;
}

/* The unit count a Mali renderer names after its model ("Mali-G52 MC2", "Mali-G72 MP3"): 0 when it names none. */
static long maliCores(const char *after)
{
    const char *p = after;

    for (; *p != '\0'; p++) {
        if ((p[0] == 'M' || p[0] == 'm') && (p[1] == 'C' || p[1] == 'c' || p[1] == 'P' || p[1] == 'p') && isdigit((unsigned char)p[2])) return strtol(p + 2, NULL, 10);
    }
    return 0;
}

/* 1 when GL_RENDERER (or a Vulkan device name, an ANGLE description) names a low-tier phone GPU, the class that cannot hold 30 fps at the 2x phone default in the
 * heaviest full-screen scenes (public issue 24: the Steamy Bathhouse hall costs 7.9 ms a frame at 1280x896 on an Adreno 650; the Adreno 619 is estimated at 2 to
 * 2.5 times that). The list, by the number the vendor's own string carries:
 *   Adreno: every part numbered 620 or below (5xx, 610, 612, 613, 615, 616, 618, 619, 619L, 620) and the 7xx entry part 702. Adreno 630 and up (630, 640, 642L, 643,
 *     644, 650, 660, 685, 690, 7xx above 702) keep the 2x default.
 *   Mali: the Midgard T series, G31, G51, G52, G57 up to 3 cores, G68 up to 2 cores, G610 up to 2 cores. A G57 / G68 / G610 that names no core count, and every
 *     other Mali (G72 and up, G76, G77, G78, G710, Immortalis), keep 2x.
 * Not classified: desktop GPUs, software renderers, Apple, PowerVR. */
int p4cfg_low_tier_gpu(const char *renderer)
{
    const char *after;

    if (renderer == NULL || renderer[0] == '\0') return 0;
    if ((after = afterWord(renderer, "adreno")) != NULL) {
        const long model = numberWithin(after, 8, NULL);
        return model > 0 && (model <= 620 || model == 702);
    }
    if ((after = afterWord(renderer, "mali")) != NULL) {
        const char *rest;
        long model;

        while (*after == '-' || *after == ' ') after++;
        if (*after == 'T' || *after == 't') return isdigit((unsigned char)after[1]) != 0;
        if (*after != 'G' && *after != 'g') return 0;
        model = numberWithin(after + 1, 0, &rest);
        if (model == 31 || model == 51 || model == 52) return 1;
        if (model == 57 || model == 68 || model == 610) {
            const long cores = maliCores(rest);
            return cores > 0 && cores <= (model == 57 ? 3 : 2);
        }
    }
    return 0;
}

int p4cfg_first_launch_resolution(int player, int device, const char *renderer)
{
    const char *entry;

    if (!player || !device || !p4cfg_low_tier_gpu(renderer)) return 0;
    p4cfg_load();
    entry = p4cfg_get("video.resolution"); /* the environment, then the file: any entry (a scale:1 from an older build included) is the player's */
    if (entry != NULL && entry[0] != '\0') return 0;
    if (p4cfg_path() == NULL || p4cfg_set_str("video.resolution", P4CFG_LOW_TIER_RESOLUTION) != 0) {
        fprintf(stderr, "p4pc: low-tier GPU (%s): could not write video.resolution = %s to the settings file, drawing at the default\n", renderer, P4CFG_LOW_TIER_RESOLUTION);
        return 0;
    }
    fprintf(stderr, "p4pc: first launch on a low-tier GPU (%s): video.resolution = %s (1.5x) written to the settings file once; change it in Config > Resolution\n", renderer,
            P4CFG_LOW_TIER_RESOLUTION);
    return 1;
}

/* The call of p4gl_context_open: p4cfg_first_launch_resolution for this run (a player's, on a phone) with the renderer the context reports. P4PC_FIRST_LAUNCH_GPU is the
 * witness hook: "auto" runs the step in a harness run with the real renderer on a phone, any other value classifies that string instead (as a phone, on any host); the
 * decision is printed. Its own function in this file: the game-side CRT guard reviews every libc call of p4gl_context.c by function. */
int p4cfg_first_launch(const char *renderer)
{
    const char *hook = p4_host_getenv("P4PC_FIRST_LAUNCH_GPU");
    int player = p4cfg_player_run(), device = 0, wrote;
    const char *now;

#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
    device = 1;
#endif
    if (hook != NULL && hook[0] != '\0') {
        player = 1;
        if (strcmp(hook, "auto") != 0) {
            renderer = hook;
            device = 1;
        }
    }
    wrote = p4cfg_first_launch_resolution(player, device, renderer);
    if (hook != NULL && hook[0] != '\0') {
        now = p4cfg_get("video.resolution");
        fprintf(stderr, "p4pc: first-launch resolution (witness hook): renderer '%s' low-tier %d, wrote %d, video.resolution now '%s'\n", renderer != NULL ? renderer : "",
                p4cfg_low_tier_gpu(renderer), wrote, now != NULL ? now : "(none)");
    }
    return wrote;
}

/* The HUD filter of a run that names none: only a player gets the smoothed interface; a test or harness run keeps the GS-cell transport, which the gates measure. */
const char *p4cfg_default_hud_filter(int player)
{
    return player ? "sharp" : "pixel";
}

/* The movie filter of a run that names none: a player gets the smoothed picture; a test or harness run keeps the GS cells, which the gates measure. */
const char *p4cfg_default_movie_filter(int player)
{
    return player ? "smooth" : "pixel";
}

void p4cfg_cap_native(int cap, unsigned baseWidth, unsigned *w, unsigned *h)
{
    if (cap <= 0) return;
    if (*w > baseWidth * (unsigned)cap) *w = baseWidth * (unsigned)cap;
    if (*h > 448u * (unsigned)cap) *h = 448u * (unsigned)cap;
}

static void videoResolution(P4CfgVideo *video, const char *v)
{
    char *end;
    unsigned long w, h;

    video->resolution = P4CFG_RESOLUTION_SCALE;
    video->scale = 1;
    video->nativeCap = 0;
    video->renderWidth = video->renderHeight = 0;
    if (v == NULL || v[0] == '\0') return;
    if (strncmp(v, "native", 6) == 0 && resolutionEnd(v + 6)) {
        video->resolution = P4CFG_RESOLUTION_NATIVE;
        return;
    }
    if (strncmp(v, "native:", 7) == 0) {
        w = strtoul(v + 7, &end, 10);
        if (v[7] >= '1' && v[7] <= '8' && end == v + 8 && resolutionEnd(end)) {
            video->resolution = P4CFG_RESOLUTION_NATIVE;
            video->nativeCap = (int)w;
            return;
        }
    }
    if (strncmp(v, "scale:", 6) == 0) {
        w = strtoul(v + 6, &end, 10);
        if (v[6] >= '1' && v[6] <= '8' && end == v + 7 && resolutionEnd(end)) {
            video->scale = (int)w;
            return;
        }
    } else if (v[0] >= '1' && v[0] <= '9') {
        w = strtoul(v, &end, 10);
        if (*end == 'x' || *end == 'X') {
            const char *second = end + 1;
            h = strtoul(second, &end, 10);
            if (second[0] >= '1' && second[0] <= '9' && resolutionEnd(end) &&
                w >= 1 && w <= 16384 && h >= 1 && h <= 16384) {
                video->resolution = P4CFG_RESOLUTION_EXPLICIT;
                video->renderWidth = (int)w;
                video->renderHeight = (int)h;
                return;
            }
        }
    }
    fprintf(stderr, "p4pc: invalid video.resolution '%s': expected native, native:1..8, WxH (1..16384), or scale:1..8; using scale:1\n", v);
}

/* digits with at most one '.', at least one digit (strtod alone would take hex, exponents, inf and nan) */
static int plainNumber(const char *s, const char *end)
{
    int digits = 0, dots = 0;
    for (; s < end; s++) {
        if (isdigit((unsigned char)*s)) digits++;
        else if (*s == '.') dots++;
        else return 0;
    }
    return digits > 0 && dots <= 1;
}

/* video.aspect: 4:3 (the default), 16:9, auto (the drawable's), or any fixed N:M ratio (decimals allowed: 21:9, 16:10, 32:9, 2.39:1; each
 * number above 0, the ratio between 1:2 and 8:1). 4:3 and 16:9 spelled as N:M (12:9, 32:18) are those modes. Anything else is reported
 * once and stays 4:3. */
static void videoAspect(P4CfgVideo *video, const char *v)
{
    static char warned[64];
    char *end;
    double n, m;

    video->aspect = P4CFG_ASPECT_4_3;
    video->aspectRatio = 0.0f;
    if (v == NULL || v[0] == '\0' || strcmp(v, "4:3") == 0) return;
    if (strcmp(v, "16:9") == 0) {
        video->aspect = P4CFG_ASPECT_16_9;
        return;
    }
    if (SDL_strcasecmp(v, "auto") == 0) {
        video->aspect = P4CFG_ASPECT_AUTO;
        return;
    }
    n = strtod(v, &end);
    if (end != v && *end == ':' && plainNumber(v, end) && plainNumber(end + 1, end + 1 + strlen(end + 1))) {
        m = strtod(end + 1, &end);
        if (*end == '\0' && n > 0.0 && m > 0.0 && n / m >= 0.5 && n / m <= 8.0) {
            const double ratio = n / m;
            if (fabs(ratio - 4.0 / 3.0) < 1e-6) return;
            if (fabs(ratio - 16.0 / 9.0) < 1e-6) {
                video->aspect = P4CFG_ASPECT_16_9;
                return;
            }
            video->aspect = P4CFG_ASPECT_FIXED;
            video->aspectRatio = (float)ratio;
            return;
        }
    }
    if (strncmp(warned, v, sizeof warned) != 0) {
        snprintf(warned, sizeof warned, "%s", v);
        fprintf(stderr, "p4pc: invalid video.aspect '%s': expected 4:3, 16:9, auto, or N:M (e.g. 21:9, 16:10, between 1:2 and 8:1); using 4:3\n", v);
    }
}

static void readVideo(P4CfgVideo *video, const char *resolution)
{
    const char *v;
    int device = 0;
    int want; /* -1 auto, 0 direct, 1 blit */

#if defined(SDL_PLATFORM_ANDROID) || defined(SDL_PLATFORM_IOS)
    device = 1; /* a phone's window is the whole screen: the picture is fitted into it */
#endif
    video->fullscreen = device || boolValue(p4cfg_get("video.fullscreen"), 0);
    video->width = clampInt(p4cfg_int("video.width", 640), 160, 16384);
    video->height = clampInt(p4cfg_int("video.height", 448), 112, 16384);
    videoResolution(video, resolution != NULL && resolution[0] != '\0' ? resolution : p4cfg_default_resolution(p4cfg_player_run(), device));
    v = p4cfg_get("video.aspect");
    videoAspect(video, v);
    v = p4cfg_get("video.movie_fit");
    video->movieFit = v != NULL && strcmp(v, "zoom") == 0 ? P4CFG_MOVIE_ZOOM :
                      v != NULL && strcmp(v, "stretch") == 0 ? P4CFG_MOVIE_STRETCH :
                      v != NULL && strcmp(v, "fill") == 0 ? P4CFG_MOVIE_FILL :
                      v != NULL && strcmp(v, "crop") == 0 ? P4CFG_MOVIE_CROP : P4CFG_MOVIE_BARS;
    v = p4cfg_get("video.movie_filter");
    if (v == NULL || v[0] == '\0') v = p4cfg_default_movie_filter(p4cfg_player_run());
    video->movieFilter = P4CFG_MOVIE_FILTER_PIXEL;
    if (SDL_strcasecmp(v, "smooth") == 0) video->movieFilter = P4CFG_MOVIE_FILTER_SMOOTH;
    else if (SDL_strcasecmp(v, "cubic") == 0) video->movieFilter = P4CFG_MOVIE_FILTER_CUBIC;
    else if (SDL_strcasecmp(v, "pixel") != 0) {
        static char warnedMovie[32];
        if (strncmp(warnedMovie, v, sizeof warnedMovie) != 0) {
            snprintf(warnedMovie, sizeof warnedMovie, "%s", v);
            fprintf(stderr, "p4pc: invalid video.movie_filter '%s': expected pixel, smooth or cubic; using pixel\n", v);
        }
    }
    v = p4cfg_get("video.cutscene_fov");
    video->cutsceneFov = v == NULL || strcmp(v, "wide") != 0;
    v = p4cfg_get("video.event_shots");
    video->eventShots = v != NULL && SDL_strcasecmp(v, "wide") == 0;
    v = p4cfg_get("video.vsync");
    video->vsync = v == NULL || SDL_strcasecmp(v, "auto") == 0 ? 2 : boolValue(v, 2);
    v = p4cfg_get("video.hud_filter");
    if (v == NULL || v[0] == '\0') v = p4cfg_default_hud_filter(p4cfg_player_run());
    video->hudFilter = P4CFG_HUD_PIXEL;
    if (SDL_strcasecmp(v, "sharp") == 0) video->hudFilter = P4CFG_HUD_SHARP;
    else if (SDL_strcasecmp(v, "smooth") == 0) video->hudFilter = P4CFG_HUD_SMOOTH;
    else if (SDL_strcasecmp(v, "pixel") != 0) {
        static char warned[32];
        if (strncmp(warned, v, sizeof warned) != 0) {
            snprintf(warned, sizeof warned, "%s", v);
            fprintf(stderr, "p4pc: invalid video.hud_filter '%s': expected pixel, smooth or sharp; using pixel\n", v);
        }
    }
    v = p4cfg_get("video.feedback");
    video->feedbackNative = v == NULL || SDL_strcasecmp(v, "full") != 0;
    v = p4cfg_get("video.fit");
    video->fit = device ? P4CFG_FIT_4_3 : P4CFG_FIT_STRETCH;
    if (v != NULL) {
        if (strcmp(v, "4:3") == 0) {
            video->fit = P4CFG_FIT_4_3;
        } else if (strcmp(v, "integer") == 0) {
            video->fit = P4CFG_FIT_INTEGER;
        } else if (strcmp(v, "stretch") == 0) {
            video->fit = P4CFG_FIT_STRETCH;
        }
    }
    v = p4cfg_get("video.present");
    want = v == NULL || strcmp(v, "auto") == 0 ? -1 : (strcmp(v, "blit") == 0);
    {
        const int needs = video->resolution != P4CFG_RESOLUTION_SCALE || video->scale > 1 || video->fullscreen ||
                          video->width != 640 || video->height != 448 || video->aspect != P4CFG_ASPECT_4_3;

        if (device) {
            /* A mobile drawable is presentation-only: resolution, fit and GS
             * feedback require the retained RGBA8 target even for direct. */
            video->blit = 1;
        } else if (want < 0) {
            video->blit = needs;
        } else {
            video->blit = want;
            if (!want && needs) {
                fprintf(stderr, "p4pc: video.present = direct cannot do scale %d / fullscreen / a %dx%d window: drawing offscreen and fitting instead\n", video->scale,
                        video->width, video->height);
                video->blit = 1;
            }
        }
    }
    if (!video->blit) {
        video->width = 640;
        video->height = 448;
        video->fullscreen = 0;
        video->scale = 1;
    }
}

const P4CfgVideo *p4cfg_video(void)
{
    if (!sVideoDone) {
        p4cfg_load();
        readVideo(&sVideo, p4cfg_get("video.resolution"));
        sVideoDone = 1;
    }
    return &sVideo;
}

void p4cfg_video_preview_resolution(const char *value, P4CfgVideo *video)
{
    const char *override = getenv("P4PC_RESOLUTION");
    p4cfg_load();
    readVideo(video, override && override[0] ? override : value);
}

static int writeBytes(SDL_IOStream *out, const char *text, size_t length) { return SDL_WriteIO(out, text, length) == length ? 0 : -1; }

static int writeKey(SDL_IOStream *out, const char *name, const char *value)
{
    return writeBytes(out, name, strlen(name)) || writeBytes(out, " = ", 3) || writeBytes(out, value, strlen(value)) ||
           writeBytes(out, "\n", 1);
}

/* A save that could not touch the file (read, open the temporary, rename it over the file) fails with SETBATCH_BUSY and `why` names the step and
 * SDL's reason; the caller retries it. A file that Windows lets go of a moment later (the real-time scanner or indexer that opened the file we
 * just wrote, a sharing violation) is not a refusal, an invalid change or a failed write is (-1: never retried). */
#define SETBATCH_BUSY (-2)

static int setBatchBusy(char *why, size_t capacity, const char *step)
{
    snprintf(why, capacity, "%s: %s", step, SDL_GetError());
    return SETBATCH_BUSY;
}

static int setBatchOnce(const P4CfgChange *changes, size_t count, char *why, size_t whyCapacity)
{
    char sections[MAX_ENTRIES][KEY_LEN], current[KEY_LEN] = "", tmp[1100];
    const char *names[MAX_ENTRIES];
    size_t nameLengths[MAX_ENTRIES];
    unsigned char wrote[MAX_ENTRIES] = {0};
    size_t length = 0;
    int failed = 0;
    char *text;
    SDL_IOStream *out;

    p4cfg_load();
    if (!changes || count == 0 || count > MAX_ENTRIES || p4cfg_path() == NULL)
        return -1;
    for (size_t i = 0; i < count; i++) {
        const char *key = changes[i].key, *value = changes[i].value;
        if (!key || !value)
            return -1;
        const char *dot = strchr(key, '.');
        if (!dot || dot == key || !dot[1] || strlen(key) >= KEY_LEN || strlen(value) >= VAL_LEN || strpbrk(value, "\r\n"))
            return -1;
        snprintf(sections[i], KEY_LEN, "%.*s", (int)(dot - key), key);
        names[i] = dot + 1;
        nameLengths[i] = strlen(names[i]);
    }
    text = SDL_LoadFile(sPath, &length);
    if (!text) {
        SDL_PathInfo info;
        if (SDL_GetPathInfo(sPath, &info))
            return setBatchBusy(why, whyCapacity, "read the file");
        text = SDL_strdup("");
    }
    if (!text)
        return -1;
    snprintf(tmp, sizeof tmp, "%s.tmp", sPath);
    out = SDL_IOFromFile(tmp, "wb");
    if (!out) {
        SDL_PathInfo info;
        const int blocked = SDL_GetPathInfo(tmp, &info) && info.type == SDL_PATHTYPE_DIRECTORY; /* a directory in the way does not go away by waiting */
        if (!blocked)
            setBatchBusy(why, whyCapacity, "create the temporary file");
        SDL_free(text);
        return blocked ? -1 : SETBATCH_BUSY;
    }
    for (const char *p = text; *p && !failed;) {
        size_t n = strcspn(p, "\n"), bytes = n + (p[n] == '\n');
        const char *s = p, *end = p + n, *eq;
        while (s < end && isspace((unsigned char)*s))
            s++;
        int replacement = -1;
        if (s < end && *s == '[') {
            const char *close = memchr(s, ']', (size_t)(end - s));
            if (close) {
                for (size_t i = 0; i < count; i++)
                    if (!wrote[i] && !SDL_strcasecmp(current, sections[i])) {
                        failed |= writeKey(out, names[i], changes[i].value);
                        wrote[i] = 1;
                    }
                snprintf(current, sizeof current, "%.*s", (int)(close - s - 1), s + 1);
                char *trimmed = trim(current);
                if (trimmed != current)
                    memmove(current, trimmed, strlen(trimmed) + 1);
            }
        } else if (s < end && *s != '#' && *s != ';' && (eq = memchr(s, '=', (size_t)(end - s))) != NULL) {
            const char *ke = eq;
            while (ke > s && isspace((unsigned char)ke[-1]))
                ke--;
            for (size_t i = 0; i < count; i++)
                if (!SDL_strcasecmp(current, sections[i]) && (size_t)(ke - s) == nameLengths[i] &&
                    !SDL_strncasecmp(s, names[i], nameLengths[i]))
                    replacement = (int)i;
            if (replacement >= 0) {
                const char *v = eq + 1, *comment = end;
                while (v < end && (*v == ' ' || *v == '\t'))
                    v++;
                comment = inlineComment(v, end);
                if (comment == end && end > p && end[-1] == '\r')
                    comment--;
                failed |= writeBytes(out, p, (size_t)(v - p));
                failed |= writeBytes(out, changes[replacement].value, strlen(changes[replacement].value));
                failed |= writeBytes(out, comment, (size_t)(p + bytes - comment));
                wrote[replacement] = 1;
            }
        }
        if (replacement < 0)
            failed |= writeBytes(out, p, bytes);
        p += bytes;
    }
    int separated = length == 0 || text[length - 1] == '\n';
    for (size_t i = 0; i < count && !failed; i++)
        if (!wrote[i]) {
            if (!separated) {
                failed |= writeBytes(out, "\n", 1);
                separated = 1;
            }
            if (SDL_strcasecmp(current, sections[i])) {
                failed |= writeBytes(out, "\n[", 2) || writeBytes(out, sections[i], strlen(sections[i])) || writeBytes(out, "]\n", 2);
                snprintf(current, sizeof current, "%s", sections[i]);
            }
            failed |= writeKey(out, names[i], changes[i].value);
        }
    failed |= !SDL_FlushIO(out);
    failed |= !SDL_CloseIO(out);
    SDL_free(text);
    if (failed) {
        SDL_RemovePath(tmp);
        return -1;
    }
    if (!SDL_RenamePath(tmp, sPath)) {
        setBatchBusy(why, whyCapacity, "replace the file");
        SDL_RemovePath(tmp);
        return SETBATCH_BUSY;
    }
    for (size_t i = 0; i < count; i++)
        put(changes[i].key, changes[i].value);
    sVideoDone = 0;
    return 0;
}

int p4cfg_set_batch(const P4CfgChange *changes, size_t count)
{
#ifdef _WIN32
    enum { RETRIES = 24 }; /* 10, 20, 40, 80, 160, then 200 ms apart: about 4 s at most before the save is reported as failed */
#else
    enum { RETRIES = 0 };
#endif
    char why[512] = "";
    unsigned delay = 10;
    int result;

    for (int attempt = 0;; attempt++) {
        result = setBatchOnce(changes, count, why, sizeof why);
        if (result != SETBATCH_BUSY) {
            if (result == 0 && attempt > 0)
                fprintf(stderr, "p4cfg: saved %s after %d retries (%s)\n", sPath, attempt, why);
            return result;
        }
        if (attempt >= RETRIES) {
            fprintf(stderr, "p4cfg: could not save %s after %d retries (%s)\n", sPath, attempt, why);
            return -1;
        }
        SDL_Delay(delay);
        delay = delay < 160 ? delay * 2 : 200;
    }
}

int p4cfg_set_str(const char *key, const char *value)
{
    const P4CfgChange change = {key, value};
    return p4cfg_set_batch(&change, 1);
}
#endif
