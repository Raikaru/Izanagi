/* The player's settings (docs/platform/settings.md).
 *
 * A plain INI file, `p4pc.ini`, in the platform's per-user data folder (SDL_GetPrefPath("p4pc", "Persona4"): %APPDATA% on Windows, ~/.local/share on
 * Linux, ~/Library/Application Support on macOS, the app's files directory on Android and iOS), or the file named by P4PC_CONFIG (P4PC_CONFIG=none: no file at all,
 * which is how the tests run). Every setting has a built-in default that keeps the renderer gates exact (a 640x448 window drawn directly, scale 1, no
 * file), and an environment variable that overrides the file, so a test or a launch script never depends on what a player saved.
 *
 * Keys are "section.name" (`[video]` + `resolution` is "video.resolution"); a key the table below names has its environment variable, the others (the
 * key and button bindings, "input.kb.cross") are file only. Values are text; p4cfg_int and p4cfg_float parse them, with the default for a
 * missing or malformed one.
 *
 * First run of a player (no test switch in the environment, p4cfg_player_run): the file is written with the defaults of a player (p4cfg_template), so that the
 * settings can be found and edited. */
/* P4CFG_CONSOLE retains this module's shared parser/read/key state without SDL
 * preference, settings-write or video APIs. Its console entry point must select
 * an explicit P4PC_CONFIG path or "none" before calling the read APIs. */
#ifndef P4PC_PLATFORM_CONFIG_P4CFG_H
#define P4PC_PLATFORM_CONFIG_P4CFG_H

#include <stddef.h>
#include <stdint.h>

/* Finds and parses the file (once; later calls do nothing). Safe to call from any thread before the game starts. */
void p4cfg_load(void);
/* Startup-only, after owning the actual settings-directory lease and before
 * consumers retain values. Re-read the SAME existing file; no path reselection
 * or file creation. Invalidates borrowed values only on success.0/-1. */
int p4cfg_refresh_startup(void);

/* The value of `key`: its environment variable if set and not empty, else the file's, else NULL. */
const char *p4cfg_get(const char *key);
int p4cfg_int(const char *key, int def);
double p4cfg_float(const char *key, double def);
const char *p4cfg_str(const char *key, const char *def);

/* Private Golden HCA key, entered only in [golden] hca_key as 1..16 hex digits
 * (optional 0x prefix). 1 present, 0 empty/zero, -1 invalid; never a diagnostic
 * string. Generic getters return "[redacted]" for a nonempty private key. */
int p4cfg_hca_key(uint64_t *key);

/* The RetroAchievements connect token (`[retroachievements] token`), the only reader: the generic getters return "[redacted]" for it. 1 and the token in out,
 * 0 when there is none (or it does not fit cap), -1 on bad arguments. Never log it. */
int p4cfg_ra_token(char *out, size_t cap);

/* The file in use, or NULL (none found, or P4PC_CONFIG=none). */
const char *p4cfg_path(void);

/* 1 for a run a person plays (no test, harness, capture or headless switch in the environment); the first such run writes the file. */
int p4cfg_player_run(void);

/* The video.resolution of a run that names none (no file entry, no P4PC_RESOLUTION): NULL (the original size, scale:1, which the gates measure) unless the run
 * is a player's; a player gets "native:N", native up to N times the original (N differs for a computer and a phone). */
const char *p4cfg_default_resolution(int player, int device);

/* 1 when a GL_RENDERER / Vulkan device string names a low-tier phone GPU (the list is in p4cfg.c: Adreno 620 and below, 702, the small Mali parts). */
int p4cfg_low_tier_gpu(const char *renderer);

/* The one-time first-launch resolution (public issue 24): only a player's run on a phone (player and device nonzero) whose GPU p4cfg_low_tier_gpu names, and only while
 * neither the file nor P4PC_RESOLUTION holds a video.resolution entry, writes P4CFG_LOW_TIER_RESOLUTION into the settings file. Returns 1 when it wrote. It never
 * runs again once an entry exists, never changes the resolution of a run in progress (the cached video policy is read after it), and the player may change it in Config. */
int p4cfg_first_launch_resolution(int player, int device, const char *renderer);

/* What p4gl_context_open calls once the GL renderer is known: p4cfg_first_launch_resolution for this run (player_run, a phone build) and the witness hook
 * P4PC_FIRST_LAUNCH_GPU (docs/platform/video_presentation.md). Returns 1 when it wrote the entry. */
int p4cfg_first_launch(const char *renderer);

/* The video.hud_filter of a run that names none (no file entry, no P4PC_HUD_FILTER): "pixel" (the GS-cell transport the gates measure) unless the run is a
 * player's; a player gets "sharp". It only acts where the HUD is drawn above the native sample grid (see P4CfgVideo.hudFilter). */
const char *p4cfg_default_hud_filter(int player);
/* The video.movie_filter of a run that names none: "pixel" for a test or harness run (what the gates measure), "smooth" for a player. It only acts where the movie is drawn
 * above the native sample grid (see P4CfgVideo.movieFilter). */
const char *p4cfg_default_movie_filter(int player);

/* native:N (cap > 0) limits the storage of the fitted drawable (*w x *h) to cap times the original, 448 high and baseWidth (640, or 853 at 16:9) wide, per axis; the
 * blit stretches it back over the fitted rectangle. cap 0 leaves it alone. */
void p4cfg_cap_native(int cap, unsigned baseWidth, unsigned *w, unsigned *h);

/* The text of a new file: every key, with the player defaults and a comment each. */
const char *p4cfg_template(void);

/* Cached video policy (invalidated by a settings write). Resolution chooses exact
 * physical storage; aspect and game coordinates are independent. Native or WxH,
 * scale above1, a larger window or fullscreen select the blit path. With no
 * settings, desktop gates retain direct640x448 at scale:1. */
typedef struct {
    int fullscreen;
    int width, height; /* the window's size in pixels when not fullscreen */
    int vsync;         /* 0 off, 1 on, 2 auto (on unless the display runs below 59 Hz) */
    int scale;         /* scale:N parameter, 1 to 8; physical sizes need not be integer multiples */
    int resolution;    /* P4CFG_RESOLUTION_* */
    int nativeCap;     /* native:N (N 1 to 8): native storage, but at most N times the original; 0 no limit */
    int renderWidth, renderHeight; /* physical target dimensions for WxH */
    int fit;           /* the picture in the window: P4CFG_FIT_* */
    int aspect;        /* P4CFG_ASPECT_*: projection and layout, independent of presentation fit */
    float aspectRatio; /* width / height of a P4CFG_ASPECT_FIXED aspect (any N:M, e.g. 21:9, 16:10, 32:9); 0 for the other modes */
    int movieFit;      /* P4CFG_MOVIE_*: movie-only fit, applied immediately */
    int movieFilter;   /* video.movie_filter: P4CFG_MOVIE_FILTER_*, how a movie is drawn when the target is larger than the native sample grid; a no-op at native:1 / scale:1 */
    int cutsceneFov;   /* video.cutscene_fov: 1 matched (default), 0 wide: event cameras zoom as PCSX2's widescreen patch does (p4gl_scene_fov) */
    int eventShots;    /* video.event_shots: 0 safe (default): an event shot the sweep has not certified wide is the original 4:3 picture with black side mattes; 1 wide: every event shot is drawn wide (p4gl_scene_camera) */
    int blit;
    int feedbackNative; /* video.feedback: 1 (native, the default) keeps the frame-feedback copy (the afterimage) at the native sample grid at an enhanced resolution; 0 (full): the target's size */
    int hudFilter;     /* video.hud_filter: P4CFG_HUD_*, how the 640x448 interface is drawn when the target is larger than the native sample grid; a no-op at native:1 / scale:1 */
} P4CfgVideo;

enum { P4CFG_FIT_STRETCH = 0, P4CFG_FIT_4_3 = 1, P4CFG_FIT_INTEGER = 2 };
enum { P4CFG_ASPECT_4_3 = 0, P4CFG_ASPECT_16_9 = 1, P4CFG_ASPECT_AUTO = 2, P4CFG_ASPECT_FIXED = 3 };
enum { P4CFG_RESOLUTION_SCALE = 0, P4CFG_RESOLUTION_NATIVE = 1, P4CFG_RESOLUTION_EXPLICIT = 2 };
/* The most a player's default resolution goes above the original (native:N), see p4cfg_default_resolution: 3 is 1920x1344, which an integrated GPU still draws with
 * headroom; a phone's sustained budget is smaller, 2 is 1280x896. */
#define P4CFG_DESKTOP_RESOLUTION_CAP_STR "3"
#define P4CFG_PHONE_RESOLUTION_CAP_STR "2"
/* The 1.5x choice (960x672) of the Config Resolution row, and what the first launch on a low-tier phone GPU writes (p4cfg_first_launch_resolution). */
#define P4CFG_LOW_TIER_RESOLUTION "960x672"
/* pixel: every GS sample fills its whole physical cell (an exact area upscale; what the gates measure). smooth: the interface is drawn continuously at the output
 * resolution with the game's own sampler (no stair-steps, no uneven 2/3 pixel blocks). sharp: smooth with sharp-bilinear sampling (texel edges stay crisp, the
 * transition is one output pixel wide). */
enum { P4CFG_HUD_PIXEL = 0, P4CFG_HUD_SMOOTH = 1, P4CFG_HUD_SHARP = 2 };
/* video.movie_fit. bars: the picture as authored. zoom: covers the canvas uniformly, cropping its top and bottom (or sides). stretch: fills it non-uniformly.
 * fill: the whole picture as in bars, and the bars filled with a dimmed, blurred copy of the picture itself (nothing is cropped: burned-in subtitles stay whole).
 * crop: the movie's own black bars inside the picture are cut and the content is scaled to fill the screen height (contained, never cropped),
 * with the remaining sides filled by the dimmed, blurred picture (like fill). */
enum { P4CFG_MOVIE_BARS = 0, P4CFG_MOVIE_ZOOM = 1, P4CFG_MOVIE_STRETCH = 2, P4CFG_MOVIE_FILL = 3, P4CFG_MOVIE_CROP = 4 };
/* video.movie_filter. pixel: every GS sample fills its whole physical cell (hard blocks; what the gates measure). smooth: the picture is sampled at the output pixel with a
 * bilinear filter. cubic: sampled at the output pixel with a Catmull-Rom bicubic filter (sharper than smooth, no stair-steps). */
enum { P4CFG_MOVIE_FILTER_PIXEL = 0, P4CFG_MOVIE_FILTER_SMOOTH = 1, P4CFG_MOVIE_FILTER_CUBIC = 2 };

const P4CfgVideo *p4cfg_video(void);
/* Resolves a candidate through the same video policy without changing the file,
 * table or cache. Environment overrides retain priority over the proposed value. */
void p4cfg_video_preview_resolution(const char *value, P4CfgVideo *video);

/* Test hooks: replaces the table with the keys of `text` (no file, no environment lookups are skipped), and empties it. */
void p4cfg_parse_text(const char *text);
void p4cfg_clear(void);

/* Atomically replaces a key on disk, preserving other keys and comments, then updates
 * the in-memory value and video cache. Environment overrides still win. 0 or -1.
 * P4PC_CONFIG=none refuses writes. */
int p4cfg_set_str(const char *key, const char *value);

typedef struct P4CfgChange { const char *key, *value; } P4CfgChange;
/* One atomic user operation, including conflict resolution/reset's multiple
 * binding keys. No in-memory values change unless the entire write commits. */
int p4cfg_set_batch(const P4CfgChange *changes, size_t count);

#endif
