/* RenderWare camera and frame handlers for the OpenGL device (stdFunc slots 1, 10, 20, 21).
 * Updates nest: camera textures keep their guest dimensions while physical storage and
 * viewports follow rendering density, then the enclosing camera and target are restored. */
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <math.h>

#include "p4gl.h"
#include "p4pc/platform.h"
#include "p4pc/dt.h"
#include "p4pc/capture_state.h"
#include "p4pc/battle_live.h"
#include "p4gl_gl.h"
#include "p4gl_readback.h"
#include "../platform/config/p4cfg.h"
#if defined(P4_MOD_GAME_BINDINGS) && defined(P4_MOD_LUAU)
#include "p4pc/mod_services.h"
#endif

/* RwCameraClearMode bits (rwcore.h:4584-4585). */
#define P4_CAMERA_CLEAR_IMAGE 0x1u
#define P4_CAMERA_CLEAR_Z 0x2u

/* RwCamera fields (retail layout; decomp rwcore.h). */
#define P4_CAMERA_PROJECTION 20   /* RwObjectHasFrame (including sync callback) is 20 bytes */
#define P4_PROJECTION_PARALLEL 2u    /* RwCameraProjection rwPARALLEL; rwPERSPECTIVE is 1 */
#define P4_CAMERA_VIEWWINDOW 104   /* RwCamera.viewWindow (RwV2d) */
#define P4_CAMERA_VIEWOFFSET 120   /* RwCamera.viewOffset (RwV2d), after recipViewWindow at 112 */
#define P4_CAMERA_NEAR 128         /* RwCamera.nearPlane */
#define P4_CAMERA_FAR 132          /* RwCamera.farPlane */

/* Mirror of RwRGBA: four bytes, r g b a. */
typedef struct P4RwRGBA {
    uint8_t red;
    uint8_t green;
    uint8_t blue;
    uint8_t alpha;
} P4RwRGBA;

/* Camera between BEGIN and END; NULL outside an update. */
static const void *sCurrentCamera;
/* The camera-texture raster the open update renders into (RwCamera.frameBuffer of the field's shadow camera); NULL for the main target. */
static P4RwRaster *sTextureTarget;
#define P4_CAMERA_STACK 8
static struct {
    const void *camera;
    P4RwRaster *target;
} sStack[P4_CAMERA_STACK];
static int sDepth;
#define P4_CAMERA_FRAMEBUFFER 96   /* RwCamera.frameBuffer */
#define P4_RASTER_TYPE_MASK 0x0Fu
#define P4_RASTER_TYPE_CAMERATEXTURE 5

static float sAspectWidth = 1.0f;
static uint32_t sAspectNativeWidth = 640;
static struct {
    void *camera;
    float viewX, recipX;
    int changed;
    uint32_t worldDraws; /* sWorldDraws at BEGIN */
} sAspectStack[P4_CAMERA_STACK];
static unsigned sAspectDepth;

/* The 3D draws (atomics, Im3D and PTank primitives) the renderer has made: the widescreen void fill runs after a camera update only if the update drew some of them (a loading
 * screen's camera update draws none, and what the fill would find in its margins is the interface of the frame, public issue 43). */
static uint32_t sWorldDraws;

void p4gl_world_draw_note(void)
{
    sWorldDraws++;
}

void p4gl_aspect_set(float relativeWidth)
{
    sAspectWidth = relativeWidth;
    const uint32_t width = (uint32_t)(640.0f * relativeWidth + 0.5f);
    sAspectNativeWidth = width ? width : 1u;
}

float p4gl_aspect_width(void)
{
    return sAspectWidth;
}

uint32_t p4gl_aspect_native_width(void)
{
    return sAspectNativeWidth;
}

/* P4PC_SCENE_FOV_LOG=1: one stderr line per change of an event camera's FOV (the widescreen scene-FOV gate reads them). */
static __attribute__((noinline)) void scene_fov_log(float fov, float out, float aspect)
{
    static int enabled = -1;
    static float lastIn, lastOut;
    const char *value;

    if (enabled < 0) {
        value = getenv("P4PC_SCENE_FOV_LOG");
        enabled = value != NULL && *value != '\0' && *value != '0';
    }
    if (!enabled || (fov == lastIn && out == lastOut)) return;
    lastIn = fov;
    lastOut = out;
    fprintf(stderr, "p4gl: event camera fov %.4f -> %.4f (aspect %.4f)\n", fov, out, aspect);
}

/* The retail float libm cores that include/p4pc/libc_rename.h binds tanf and atanf to: a camera value the game reads must not
 * come from the host's libm (tools/crt_guard.py). */
extern float func_0044b868(float x); /* tanf */
extern float func_0044b340(float x); /* atanf */

static float scene_fov(float fov);
static float sEventViewRatio;   /* the last event camera's horizontal extent against the 4:3 game's (p4gl_scene_fov) */
static uint32_t sEventViewFlip; /* the flip it was set in */

/* The event camera's field of view (degrees) for the wide picture. Event scenes were staged for a 4:3 frame: the game parks
 * characters just outside it, and a wider camera shows them walking in place. PCSX2's widescreen patch (SLUS-21782
 * "zoom fix", 0x0026c620..0x0026c658) divides the FOV that MT_Scene_UpdateCameraResource (0x0026c310) passes to
 * K_View_SetFov by 1.2578125 (0x3fa10000) at 16:9, where the camera is Hor+ (aspect 16/9): the sides show 1.02..1.05 times the 4:3
 * width, the top and bottom are cropped. The same width is kept at every other aspect A: the vertical half-extent (tan of half
 * the FOV) is scaled by (16/9)/A, so 16:10 crops less and 21:9 / 32:9 more; a scene is never made wider than its own FOV
 * (aspects below about 1.39 are plain Hor+), nor changed at 4:3. Field and battle cameras do not come through here.
 * video.cutscene_fov = wide leaves event cameras as every other camera. */
float p4gl_scene_fov(float fov)
{
    const float out = scene_fov(fov);

    scene_fov_log(fov, out, sAspectWidth * (4.0f / 3.0f));
    if (sAspectWidth > 1.0f && fov > 0.0f && fov < 170.0f && out > 0.0f) {
        const float retail = func_0044b868(fov * (3.14159265358979f / 360.0f)); /* the retail tanf core, as scene_fov uses it */

        if (retail > 0.0f) {
            sEventViewRatio = sAspectWidth * func_0044b868(out * (3.14159265358979f / 360.0f)) / retail;
            sEventViewFlip = p4pc_flip_count();
        }
    }
    return out;
}

/* How much wider than the 4:3 game's own view the event camera shows (1.02 to 1.05 at 16:9: the event cameras keep nearly the width of the 4:3 view and crop the height; the whole
 * widening with video.cutscene_fov = wide), or 0 when no event camera has been set within the last few flips. A character at a clip x beyond 1 / ratio is outside the 4:3 view. */
static const void *sMatteCamera; /* the scene camera of this scene-manager update when its shot is drawn matted (p4gl_scene_camera), else NULL */

float p4gl_event_view_ratio(void)
{
    const uint32_t flip = p4pc_flip_count();

    if (sMatteCamera != NULL) return 0.0f; /* a matted shot shows nothing outside the 4:3 picture: there is no strip to park anybody in */
    return sEventViewRatio > 1.0f && flip - sEventViewFlip <= 12u ? sEventViewRatio : 0.0f;
}

/* ---- Staged event shots (docs/platform/video_presentation.md, "Event shots") ----
 * An event's camera is a track of commands (PM2 camera node, kind 0x21; overrides/00288af0.c evtNodeCameraMove). A shot is one command's run: major:minor@N, N = 0 for the camera
 * the event places at its first frame, 1 + the command's index in the track otherwise. The staging of a shot was made for the 4:3 frame, so what a wide camera shows beside it is
 * unreviewed (characters waiting at the edge, set ends, nothing behind a prop). A shot the sweep has not certified (config/widescreen_event_certified.txt, P4PC_EVENT_CERTIFIED) is drawn
 * with the ORIGINAL 4:3 projection and field of view in the middle of the wide target, the two side margins opaque black (the 3D draws of the shot are scissored to the 4:3 rectangle:
 * p4gl_matte_begin; the 2D layers are not). The decision is made where the scene manager updates the enabled scene camera, once per game tick (p4gl_scene_camera), so the picture changes on
 * exactly the frame a cut starts, with no blend. video.event_shots = wide draws every shot wide. Field, battle and menu cameras never come through here. */
typedef struct P4EventShot {
    int valid;
    uint32_t major, minor, sub, camera;
    int32_t frame; /* the event's frame when the shot began */
} P4EventShot;

static P4EventShot sShotCurrent;
static struct { int valid; uint32_t major, minor, sub; int32_t frame; uint64_t tick; } sClock; /* the event's clock, as the track node last reported it */
static uint32_t sPlaced; /* camera placements so far */
static struct { int valid, updated; uint32_t camera, signature, placed; } sTrack; /* the camera track state at the last scene-camera update */
static unsigned sMatteDepth; /* nested draws inside a scissored one (a draw that draws) */
static uint32_t sMatteFlip = 0xFFFFFFFFu; /* the flip the margins were last painted in */
#define P4_CERT_EXTRA 64
static const int32_t kCertified[][3] = {
#include "p4gl_event_certified.inc"
};
static int32_t sCertExtra[P4_CERT_EXTRA][3];
static unsigned sCertExtraCount;
static int sCertEnvRead;
static int sCertOnly; /* P4PC_EVENT_CERTIFIED_MODE=only: P4PC_EVENT_CERTIFIED replaces the compiled list (the cut gate's fixture) */

static int cert_number(const char **at, int32_t *out)
{
    int32_t n = 0;
    int digits = 0;

    while (**at >= '0' && **at <= '9') {
        n = n * 10 + (**at - '0');
        if (n > 99999) return 0;
        digits++;
        (*at)++;
    }
    *out = n;
    return digits != 0;
}

/* "850:6" or "850:6@3", separated by commas, semicolons or blanks. Malformed entries are skipped. NULL clears the additions and lets the environment be read again. */
void p4gl_event_shot_certify_list(const char *list)
{
    sCertExtraCount = 0;
    sCertEnvRead = list != NULL;
    while (list != NULL && *list != '\0') {
        int32_t major = 0, minor = 0, shot = -1;
        int ok;

        while (*list == ',' || *list == ';' || *list == ' ') list++;
        if (*list == '\0') break;
        ok = cert_number(&list, &major) && *list == ':';
        if (ok) {
            list++;
            ok = cert_number(&list, &minor);
        }
        if (ok && *list == '@') {
            list++;
            ok = cert_number(&list, &shot);
        }
        ok = ok && (*list == '\0' || *list == ',' || *list == ';' || *list == ' ');
        if (ok && sCertExtraCount < P4_CERT_EXTRA) {
            sCertExtra[sCertExtraCount][0] = major;
            sCertExtra[sCertExtraCount][1] = minor;
            sCertExtra[sCertExtraCount][2] = shot;
            sCertExtraCount++;
        }
        while (*list != '\0' && *list != ',' && *list != ';' && *list != ' ') list++;
    }
}

static int cert_mode_only(const char *mode)
{
    /* "only" without a libc call: game code is renamed and the CRT guard refuses an unrenamed strcmp */
    return mode != NULL && mode[0] == 'o' && mode[1] == 'n' && mode[2] == 'l' && mode[3] == 'y' && mode[4] == 0;
}

static __attribute__((noinline)) void certify_env(void)
{
    const char *mode = getenv("P4PC_EVENT_CERTIFIED_MODE");
    const char *value = getenv("P4PC_EVENT_CERTIFIED");

    sCertOnly = cert_mode_only(mode);
    p4gl_event_shot_certify_list(value);
}

int p4gl_event_shot_certified(uint32_t major, uint32_t minor, int32_t shot)
{
    if (!sCertEnvRead) certify_env();
    if (!sCertOnly) {
        for (unsigned i = 0; i < sizeof kCertified / sizeof kCertified[0]; i++) {
            if (kCertified[i][0] == (int32_t)major && kCertified[i][1] == (int32_t)minor && (kCertified[i][2] < 0 || kCertified[i][2] == shot)) return 1;
        }
    }
    for (unsigned i = 0; i < sCertExtraCount; i++) {
        if (sCertExtra[i][0] == (int32_t)major && sCertExtra[i][1] == (int32_t)minor && (sCertExtra[i][2] < 0 || sCertExtra[i][2] == shot)) return 1;
    }
    return 0;
}

/* P4PC_EVENT_SHOT_LOG=1: one stderr line per shot the scene camera starts (the gates and the sweep read them). */
static __attribute__((noinline)) void event_shot_log(const P4EventShot *shot, int matted, float fov, float out, int newShot)
{
    static int enabled = -1;

    if (enabled < 0) {
        const char *value = getenv("P4PC_EVENT_SHOT_LOG");

        enabled = value != NULL && *value != '\0' && *value != '0';
    }
    if (!enabled) return;
    if (!newShot) { /* a heartbeat every 30 flips while the scene camera is updated: the sweep tells an event that ended from one that is still playing */
        static uint32_t lastBeat = 0xFFFFFFFFu;
        const uint32_t flip = p4pc_flip_count();

        if (flip % 30u == 0 && flip != lastBeat) {
            lastBeat = flip;
            fprintf(stderr, "p4gl: event camera flip %u event %u:%u frame %d\n", (unsigned)flip, shot != NULL ? (unsigned)shot->major : 0u, shot != NULL ? (unsigned)shot->minor : 0u,
                    sClock.valid ? (int)sClock.frame : -1);
        }
        return;
    }
    if (shot != NULL) {
        fprintf(stderr, "p4gl: event shot %u:%u@%d sub %u camera %04x tick %llu flip %u -> %s fov %.4f -> %.4f (aspect %.4f)\n", (unsigned)shot->major, (unsigned)shot->minor, (int)shot->frame, (unsigned)shot->sub,
                (unsigned)shot->camera, (unsigned long long)p4dt_game_ticks(), (unsigned)p4pc_flip_count(), matted ? "matte" : "wide", fov, out, sAspectWidth * (4.0f / 3.0f));
    } else {
        fprintf(stderr, "p4gl: event shot unknown camera tick %llu flip %u -> %s fov %.4f -> %.4f (aspect %.4f)\n", (unsigned long long)p4dt_game_ticks(), (unsigned)p4pc_flip_count(),
                matted ? "matte" : "wide", fov, out, sAspectWidth * (4.0f / 3.0f));
    }
}

/* The event's camera track node runs (every game tick while the event has its camera node): the event's own clock, which names a shot when one starts. */
void p4gl_event_clock(uint32_t major, uint32_t minor, uint32_t sub, int32_t frame)
{
    sClock.valid = 1;
    sClock.major = major;
    sClock.minor = minor;
    sClock.sub = sub;
    sClock.frame = frame;
    sClock.tick = p4dt_game_ticks();
}

/* A scene resource is placed: a camera's placement is an instant cut (no motion parameter changes with it). */
void p4gl_camera_placed(uint32_t resourceId)
{
    (void)resourceId;
    sPlaced++;
}

/* The scene manager's update begins: no scene camera is updated yet in this tick. When the previous update reached none, the camera track starts over. */
void p4gl_scene_camera_tick(void)
{
    if (!sTrack.updated) sTrack.valid = 0;
    sTrack.updated = 0;
    sMatteCamera = NULL;
}

/* A checksum of the parameters of the commands a scene camera resource was given: the targets and durations of its motion, rotation, orbit and field-of-view changes, the look-at mode bit and the anchor.
 * What changes when the event's track gives the camera a new command, and nothing while a command runs (the positions and elapsed counters are left out). Offsets of the guest's ResrcHeader (decomp
 * include/resrc_manager_internal.h) and ResrcRecord's camera tail (0x144 anchor distance, 0x14c anchor resource id). */
static uint32_t camera_signature(const void *resource)
{
    static const struct { uint16_t offset, words; } kParams[] = {
        {0x30, 3}, {0x3C, 3}, {0x64, 1},  /* timed move: start, end, duration */
        {0x68, 3}, {0x74, 3}, {0x84, 1},  /* rotation */
        {0x90, 3}, {0x9C, 3}, {0xA8, 6}, {0xC0, 1}, /* orbit: centres, yaw / pitch / distance, duration */
        {0x104, 3},                       /* field of view: start, end, duration */
        {0x144, 1}, {0x14C, 1},           /* anchor distance, anchor resource */
    };
    uint32_t hash = 2166136261u, word;

    for (unsigned i = 0; i < sizeof kParams / sizeof kParams[0]; i++) {
        for (unsigned n = 0; n < kParams[i].words; n++) {
            memcpy(&word, (const uint8_t *)resource + kParams[i].offset + 4u * n, sizeof word);
            hash = (hash ^ word) * 16777619u;
        }
    }
    memcpy(&word, (const uint8_t *)resource + 0x28, sizeof word);
    return (hash ^ (word & 0x08000000u)) * 16777619u; /* flags: the look-at mode */
}

/* The scene manager updates the enabled scene camera (`resource`, MT_Scene_UpdateCameraResource, once per game tick): the field of view to set, and the decision whether this shot is matted until the next
 * update. A change of the camera, its command parameters or a placement is a cut and starts a shot. */
float p4gl_scene_camera(const void *camera, const void *resource, float fov)
{
    const P4EventShot *shot = NULL;
    const uint32_t signature = camera_signature(resource);
    uint32_t resourceId = 0;
    int matted, newShot;
    float out;

    {
        uint16_t id;

        memcpy(&id, resource, sizeof id);
        resourceId = id;
    }

    newShot = !sTrack.valid || sTrack.camera != resourceId || sTrack.signature != signature || sTrack.placed != sPlaced ||
              (sClock.valid && (sClock.major != sShotCurrent.major || sClock.minor != sShotCurrent.minor));
    sTrack.valid = 1;
    sTrack.updated = 1;
    sTrack.camera = resourceId;
    sTrack.signature = signature;
    sTrack.placed = sPlaced;
    if (newShot) {
        const uint64_t ticks = p4dt_game_ticks();

        sShotCurrent.valid = sClock.valid && ticks - sClock.tick <= 2u; /* the event's clock must be live: a camera that no event track drives has no known shot */
        if (sShotCurrent.valid) {
            sShotCurrent.major = sClock.major;
            sShotCurrent.minor = sClock.minor;
            sShotCurrent.sub = sClock.sub;
            sShotCurrent.frame = sClock.frame;
        }
        sShotCurrent.camera = resourceId;
    }
    if (sShotCurrent.valid) shot = &sShotCurrent;
    matted = sAspectWidth > 1.0f && fov > 0.0f && !p4cfg_video()->eventShots &&
             (shot == NULL || !p4gl_event_shot_certified(shot->major, shot->minor, shot->frame));
    sMatteCamera = matted ? camera : NULL;
    out = matted ? fov : p4gl_scene_fov(fov);
    if (sAspectWidth > 1.0f) event_shot_log(shot, matted, fov, out, newShot);
    return out;
}

int p4gl_matte_active(void)
{
    return sMatteCamera != NULL && sCurrentCamera == sMatteCamera && sTextureTarget == NULL && sAspectWidth > 1.0f;
}

/* Before a 3D draw of the current camera: in a matted shot, paints the margins black (once a frame) and limits the draw to the centred 4:3 rectangle. */
int p4gl_matte_begin(void)
{
    uint32_t w, h;
    unsigned fb;
    int margin;

    if (!p4gl_matte_active() || p4gl_layout_model_scale() != 1.0f) return 0; /* a screen model (a cut-in) is interface: placed by its layout scope, never scissored */
    fb = p4gl_readback_framebuffer();
    p4gl_readback_pixel_size(&w, &h);
    if (fb == 0 || w == 0 || h == 0) return 0;
    margin = (int)(((float)w - (float)w / sAspectWidth) * 0.5f + 0.5f);
    if (margin <= 0 || (int)w - 2 * margin <= 0) return 0;
    if (sMatteDepth == 0) p4gl_im2d_flush(); /* what is queued is drawn without the box */
    if (sMatteFlip != p4pc_flip_count()) {
        sMatteFlip = p4pc_flip_count();
        p4gl_gl_matte(fb, (int)w, (int)h, margin, margin);
    }
    if (sMatteDepth++ == 0) p4gl_gl_scissor(1, margin, 0, (int)w - 2 * margin, (int)h);
    return 1;
}

void p4gl_matte_end(void)
{
    if (sMatteDepth > 0 && --sMatteDepth == 0) p4gl_gl_scissor(0, 0, 0, 0, 0);
}

static float scene_fov(float fov)
{
    const float divisor = 1.2578125f;
    const float aspect = sAspectWidth * (4.0f / 3.0f);
    const float patchAspect = 16.0f / 9.0f;
    float half, extent, patched;

    if (sAspectWidth <= 1.0f || fov <= 0.0f || fov >= 170.0f || !p4cfg_video()->cutsceneFov) return fov;
    half = fov * (3.14159265358979f / 360.0f);
    if (fabsf(aspect - patchAspect) < 1.0e-3f) return fov / divisor;
    extent = func_0044b868(half);
    patched = func_0044b868(half / divisor) * (patchAspect / aspect);
    if (patched >= extent) return fov;
    return func_0044b340(patched) * (360.0f / 3.14159265358979f);
}

static void camera_dirty(void *camera)
{
    uint32_t frame;
    extern void *func_003e9680(void *);

    memcpy(&frame, (uint8_t *)camera + 4, sizeof frame);
    if (frame != 0) {
        func_003e9680(P4_G2H(frame));
    }
}

/* Run before RenderWare synchronises the frame, not at the device BEGIN slot:
 * that slot is too late to rebuild the CPU frustum. Preserve the retail window
 * outside Begin/End, so camera setup and repeated FOV queries never accumulate
 * the aspect multiplier. The view matrix, clip planes, corners and bounding box
 * are all built by the unchanged RW synchronisation from this wider window. */
void p4gl_aspect_camera_begin(void *camera)
{
    uint32_t frameBuffer, projection;
    P4RwRaster *raster;
    float x;

#if defined(P4_MOD_GAME_BINDINGS) && defined(P4_MOD_LUAU)
    /* A mod camera lease replaces the view first; the Hor+ window below then
     * widens the leased view like any other. Restored in reverse at END. */
    if (p4_mod_camera_override) p4_mod_camera_view(camera, 1);
#endif
    if (sAspectWidth == 1.0f) return;
    if (sAspectDepth == P4_CAMERA_STACK) {
        fprintf(stderr, "p4gl: widescreen camera nesting exceeds device stack\n");
        abort();
    }
    sAspectStack[sAspectDepth].camera = camera;
    sAspectStack[sAspectDepth].changed = 0;
    sAspectStack[sAspectDepth].worldDraws = sWorldDraws;
    memcpy(&frameBuffer, (uint8_t *)camera + P4_CAMERA_FRAMEBUFFER, sizeof frameBuffer);
    memcpy(&projection, (uint8_t *)camera + P4_CAMERA_PROJECTION, sizeof projection);
    raster = P4_G2H(frameBuffer);
    if (projection == 1 && (raster == NULL || (raster->cType & 7u) != P4_RASTER_TYPE_CAMERATEXTURE)) {
        memcpy(&sAspectStack[sAspectDepth].viewX, (uint8_t *)camera + 104, sizeof(float));
        memcpy(&sAspectStack[sAspectDepth].recipX, (uint8_t *)camera + 112, sizeof(float));
        x = sAspectStack[sAspectDepth].viewX * sAspectWidth;
        memcpy((uint8_t *)camera + 104, &x, sizeof x);
        x = 1.0f / x;
        memcpy((uint8_t *)camera + 112, &x, sizeof x);
        sAspectStack[sAspectDepth].changed = 1;
        camera_dirty(camera);
    }
    sAspectDepth++;
}

/* The clear colour of the main target's last colour clear (CAMERACLEAR): the colour the void fill (p4gl_gl_void_fill) recognises a pixel no draw wrote by. */
static float sClearRgba[4];
static int sClearValid;

/* Widescreen void fill after the world pass of a widened camera: in the two margins outside the 4:3 picture, the pixels no draw wrote take the colour of the nearest
 * written pixel towards the middle of the row (src/render/p4gl_gl.c). A picture at 4:3 is never touched. A cut-in drawn as a screen model keeps its black margins
 * (p4gl_layout_model_scope_take). A camera update that drew no 3D primitive has no geometry whose end the fill could extend: the margins' "written" pixels are then
 * interface drawn earlier (the loading screen's spinner, which the fill smeared to the edge of the wide picture: public issue 43), so it does nothing.
 * P4PC_VOID_FILL=0 turns it off. */
static void camera_void_fill(uint32_t worldDraws)
{
    static int enabled = -1;
    uint32_t w, h;
    unsigned fb;
    int margin;

    if (enabled < 0) enabled = p4gl_gl_feature("P4PC_VOID_FILL");
    if (worldDraws == 0) return;
    if (sMatteCamera != NULL) return; /* a matted shot has no void to fill: its margins are black */
    if (p4gl_layout_model_scope_take() || !enabled || !sClearValid || sAspectWidth <= 1.0f) return;
    fb = p4gl_readback_framebuffer();
    p4gl_readback_pixel_size(&w, &h);
    if (fb == 0 || w == 0 || h == 0) return;
    margin = (int)(((float)w - (float)w / sAspectWidth) * 0.5f + 0.5f);
    if (margin <= 0) return;
    p4gl_im2d_flush();
    p4gl_gl_void_fill(fb, (int)w, (int)h, sClearRgba, margin, margin);
}

void p4gl_aspect_camera_end(void *camera)
{
    if (sAspectWidth != 1.0f) {
        if (sAspectDepth == 0 || sAspectStack[sAspectDepth - 1].camera != camera) {
            fprintf(stderr, "p4gl: unbalanced widescreen camera update\n");
            abort();
        }
        sAspectDepth--;
        if (sAspectStack[sAspectDepth].changed) {
            memcpy((uint8_t *)camera + 104, &sAspectStack[sAspectDepth].viewX, sizeof(float));
            memcpy((uint8_t *)camera + 112, &sAspectStack[sAspectDepth].recipX, sizeof(float));
            camera_dirty(camera);
            camera_void_fill(sWorldDraws - sAspectStack[sAspectDepth].worldDraws);
        }
    }
#if defined(P4_MOD_GAME_BINDINGS) && defined(P4_MOD_LUAU)
    if (p4_mod_camera_override) p4_mod_camera_view(camera, 0);
#endif
}

/* The camera whose update is open (src/render/p4gl_atomic.c reads its view matrix). */
const void *p4gl_camera_current(void)
{
    return sCurrentCamera;
}

/* RwMatrix element at (row, col): row 0 right, 1 up, 2 at, 3 pos; column c at byte 4c. A NULL
 * matrix is the identity. */
static float rw_mat_at(const void *m, int row, int col)
{
    float value;

    if (m == NULL) {
        return row == col ? 1.0f : 0.0f;
    }
    memcpy(&value, (const uint8_t *)m + row * 16 + col * 4, sizeof value);
    return value;
}

static float camera_f32(const void *camera, size_t off)
{
    float value;

    memcpy(&value, (const uint8_t *)camera + off, sizeof value);
    return value;
}

/* The view window and view offset an open camera update projects with. RenderWare builds the camera's view matrix from them when the update begins; a
 * RwCameraSetViewWindow / RwCameraSetViewOffset from inside the update only marks the frame dirty, and the matrix is rebuilt at the next update. The game
 * does exactly that around its 3D Persona model (y_fclModel.c fclModelBeginDraw sets FOV 40 and the model's view offset, fclModelRestoreDrawState puts the
 * FOV back and never the offset): in the retail frame of the Compendium's description page the model is drawn with the camera's own 55 degrees, 1.43 times
 * smaller than the 40 the callback sets, and with the offset set by the update before. Reading the fields at draw time instead gave 40 degrees at once.
 * A camera outside an update (the viewer, a mod lease) reads its fields live. */
static struct {
    const void *camera;
    float view[2];
    float offset[2];
} sUpdateView[P4_CAMERA_STACK];

static void camera_update_view(const void *camera, float view[2], float offset[2])
{
    for (unsigned i = (unsigned)sDepth; i != 0; ) {
        --i;
        if (sUpdateView[i].camera == camera) {
            view[0] = sUpdateView[i].view[0];
            view[1] = sUpdateView[i].view[1];
            offset[0] = sUpdateView[i].offset[0];
            offset[1] = sUpdateView[i].offset[1];
            return;
        }
    }
    view[0] = camera_f32(camera, P4_CAMERA_VIEWWINDOW);
    view[1] = camera_f32(camera, P4_CAMERA_VIEWWINDOW + 4);
    offset[0] = camera_f32(camera, P4_CAMERA_VIEWOFFSET);
    offset[1] = camera_f32(camera, P4_CAMERA_VIEWOFFSET + 4);
}

/* RwCamera.projectionType: rwPERSPECTIVE (1) or rwPARALLEL (2). */
static uint32_t camera_projection(const void *camera)
{
    uint32_t projection;

    memcpy(&projection, (const uint8_t *)camera + P4_CAMERA_PROJECTION, sizeof projection);
    return projection;
}

/* PSC's 2D panel matrix normalises pixel aspect from viewWindow.y/x.
 * The live camera must stay Hor+ for projection and culling, but this layout
 * calculation needs the retail X or it squashes card heights by the width. */
float p4gl_camera_retail_view_x(const void *camera)
{
    for (unsigned i = sAspectDepth; i != 0; ) {
        --i;
        if (sAspectStack[i].camera == camera && sAspectStack[i].changed)
            return sAspectStack[i].viewX;
    }
    return camera_f32(camera, P4_CAMERA_VIEWWINDOW);
}

/* The factor p4gl_aspect_camera_begin applies to the view window of this camera inside its update: the aspect multiplier for the main perspective camera, 1 for a
 * parallel camera or a camera texture. Game code that sizes something from the view window OUTSIDE an update (the field rain's columns) reads the retail window,
 * because the update's end restores it; this is the factor to the window the same camera is drawn with. */
float p4gl_camera_wide_scale(const void *camera)
{
    uint32_t frameBuffer;
    const P4RwRaster *raster;

    if (camera == NULL || camera_projection(camera) != 1u) return 1.0f;
    memcpy(&frameBuffer, (const uint8_t *)camera + P4_CAMERA_FRAMEBUFFER, sizeof frameBuffer);
    raster = P4_G2H(frameBuffer);
    if (raster != NULL && (raster->cType & 7u) == P4_RASTER_TYPE_CAMERATEXTURE) return 1.0f;
    return sAspectWidth;
}

/* RwCamera.object.parent: the camera's RwFrame; RwFrame.ltm (RwMatrix) sits at +80. */
#define P4_CAMERA_FRAME 4
#define P4_FRAME_LTM_OFFSET 80

static float dot3(const void *a, int ra, const void *b, int rb)
{
    return rw_mat_at(a, ra, 0) * rw_mat_at(b, rb, 0) + rw_mat_at(a, ra, 1) * rw_mat_at(b, rb, 1) +
           rw_mat_at(a, ra, 2) * rw_mat_at(b, rb, 2);
}

/* Column-vector object-to-camera matrix m[row][col] (x right, y up, z along the view) from the
 * row-vector object frame LTM and the camera's own frame LTM (a NULL camera frame is the
 * identity): a world point is p * L.B + L.pos, and a camera coordinate is that point minus the
 * camera position dotted with the camera's right, up and at. The camera's viewMatrix field is not
 * used: RenderWare's RwCameraBeginUpdate stores in it the view matrix already scaled by the view
 * window and mapped to the unit square (right.x = -0.5 / viewWindow.x, at.x = 0.5, ...). */
static void object_to_camera(const void *ltm, const void *camera, float m[4][4])
{
    const void *frame;
    uint32_t frameAddr;
    const void *cam = NULL;
    float d[3];
    int i;
    int j;

    memcpy(&frameAddr, (const uint8_t *)camera + P4_CAMERA_FRAME, sizeof frameAddr);
    frame = P4_G2H(frameAddr);
    if (frame != NULL) {
        cam = (const uint8_t *)frame + P4_FRAME_LTM_OFFSET;
    }
    for (j = 0; j < 3; j++) {
        for (i = 0; i < 3; i++) {
            m[j][i] = dot3(ltm, i, cam, j);
        }
        for (i = 0; i < 3; i++) {
            d[i] = rw_mat_at(ltm, 3, i) - rw_mat_at(cam, 3, i);
        }
        m[j][3] = d[0] * rw_mat_at(cam, j, 0) + d[1] * rw_mat_at(cam, j, 1) + d[2] * rw_mat_at(cam, j, 2);
    }
    m[3][0] = 0.0f;
    m[3][1] = 0.0f;
    m[3][2] = 0.0f;
    m[3][3] = 1.0f;
}

/* Object-to-camera matrix m (for normals and lighting) and the column-major clip matrix
 * mvpCol = P * M, with P the RenderWare perspective from viewWindow and the near/far planes
 * (camera +z is the view direction; GL clip depth). RenderWare maps a camera-space point to the
 * screen as x = 0.5 - 0.5 * cx / (viewWindow.x * cz) and y = 0.5 - 0.5 * cy / (viewWindow.y * cz) in
 * the unit square with y down (RwCameraBeginUpdate, bacamera.c), so camera +x is the screen's LEFT:
 * the clip x here is -cx / viewWindow.x and the image is the mirror of a right-handed one. A NULL ltm
 * is the identity. Returns 0 for a degenerate camera. */
int p4gl_camera_object_matrix(const void *ltm, const void *camera, float m[4][4], float mvpCol[16])
{
    float view[2];
    float offset[2];
    float vwX;
    float vwY;
    float nearPlane = p4gl_wide_near(camera, camera_f32(camera, P4_CAMERA_NEAR));
    float farPlane = camera_f32(camera, P4_CAMERA_FAR);
    float mvp[4][4];
    float a;
    float b;
    float bigA;
    float bigB;
    float fit;
    int r;
    int c;

    camera_update_view(camera, view, offset);
    vwX = view[0];
    vwY = view[1];
    if (!(vwX > 0.0f) || !(vwY > 0.0f) || !(nearPlane > 0.0f) || !(farPlane > nearPlane)) {
        fprintf(stderr, "p4gl_camera: degenerate camera (view window %g x %g, near %g, far %g)\n",
                (double)vwX, (double)vwY, (double)nearPlane, (double)farPlane);
        return 0;
    }

    object_to_camera(ltm, camera, m);

    a = -1.0f / vwX;
    b = 1.0f / vwY;
    fit = p4gl_layout_model_scale();
    if (fit != 1.0f) {
        a *= fit;
        b *= fit;
    }
    if (camera_projection(camera) == P4_PROJECTION_PARALLEL) {
        /* A parallel camera (the field's shadow camera: k_shadow.c FldShadow_CreateCaster, RwCameraSetProjectionType(camera, 2)) does not divide
         * by depth: x and y are the camera-space coordinates over the view window, w stays 1 and depth is linear from the near to the far plane.
         * Through the perspective rows below, the camera half a far plane from the player shrank the whole 128x128 shadow map to one texel. */
        const float depthScale = 2.0f / (farPlane - nearPlane);
        const float depthShift = -(farPlane + nearPlane) / (farPlane - nearPlane);

        for (c = 0; c < 4; c++) {
            mvp[0][c] = a * m[0][c];
            mvp[1][c] = b * m[1][c];
            mvp[2][c] = depthScale * m[2][c] + depthShift * m[3][c];
            mvp[3][c] = m[3][c];
        }
    } else {
        bigA = (farPlane + nearPlane) / (farPlane - nearPlane);
        bigB = -2.0f * farPlane * nearPlane / (farPlane - nearPlane);
        for (c = 0; c < 4; c++) {
            mvp[0][c] = a * m[0][c];
            mvp[1][c] = b * m[1][c];
            mvp[2][c] = bigA * m[2][c] + bigB * m[3][c];
            mvp[3][c] = m[2][c];
        }
        /* RwCamera.viewOffset moves the apex of the view volume sideways while the view window keeps its edges (bacamera.c, the "offset eye" matrix of
         * RwCameraBeginUpdate): the eye is shifted by the offset at depth 1, so the clip coordinates gain (offset / viewWindow) * (z - 1) in x and in y
         * (from the view matrix RwCameraBeginUpdate builds: at.x = 0.5 + 0.5 * offX / viewWindow.x, at.y = 0.5 - 0.5 * offY / viewWindow.y). The
         * Compendium and fusion pages stand their 3D Persona model right of the text box with it (y_fclModel.c, the model table's 200, -30 of 640x448). */
        if (offset[0] != 0.0f || offset[1] != 0.0f) {
            const float kx = fit * offset[0] / vwX;
            const float ky = fit * offset[1] / vwY;

            for (c = 0; c < 4; c++) {
                mvp[0][c] += kx * (m[2][c] - m[3][c]);
                mvp[1][c] += ky * (m[2][c] - m[3][c]);
            }
        }
    }
    {
        /* a 3D piece of a drawing group that hangs from a screen edge with its 2D pieces (the Analysis enemy beside its diamond: p4gl_layout_model_shift_begin) moves sideways by the group's shift */
        const float shift = p4gl_layout_model_shift();

        if (shift != 0.0f) {
            for (c = 0; c < 4; c++) mvp[0][c] += shift * mvp[3][c];
        }
    }
    {
        int width = 0;
        int height = 0;

        /* GS pixel centres are at integer coordinates, GL's at +0.5: the same coordinates land half a pixel
         * further right and down here. */
        if (p4gl_target_size(&width, &height)) {
            /* Kept at every internal resolution, as is Im2D's: the picture at N x is the 1x picture's geometry on a finer grid, not a shifted one (a polygon
             * lands half a pixel, of the logical size, right and down of where its coordinates say; docs/platform/video_presentation.md "Rendering resolution"). */
            for (c = 0; c < 4; c++) {
                mvp[0][c] += mvp[3][c] / (float)width;
                mvp[1][c] -= mvp[3][c] / (float)height;
            }
        }
    }
    for (c = 0; c < 4; c++) {
        for (r = 0; r < 4; r++) {
            mvpCol[c * 4 + r] = mvp[r][c];
        }
    }
    return 1;
}

/* The projection constants that turn a camera-space point (x, y, z) into clip space: clip =
 * (x * out[0] + z * out[4] + out[6], y * out[1] + z * out[5] + out[7], z * out[2] + out[3], z). The same
 * perspective as the matrix above: out[0] = -1 / viewWindow.x (camera +x is the screen's left), out[1] =
 * 1 / viewWindow.y, out[2], out[3] map the near and far planes to GL depth, and out[4], out[5] are
 * the half-pixel GS-centre shift (right and down, as in p4gl_camera_object_matrix). A camera with a view
 * offset (the Compendium and fusion pages stand their 3D Persona right of the text box with it) also has
 * (offset / viewWindow) * (z - 1) in x and y, as the matrix has: out[4], out[5] gain the slope and out[6],
 * out[7] hold the constant, so that billboards (PTank: the Persona's fire, sparks) land where the model does.
 * Returns 0 for a degenerate camera. */
int p4gl_camera_projection(const void *camera, float out[8])
{
    float view[2];
    float offset[2];
    float vwX;
    float vwY;
    float nearPlane = p4gl_wide_near(camera, camera_f32(camera, P4_CAMERA_NEAR));
    float farPlane = camera_f32(camera, P4_CAMERA_FAR);

    camera_update_view(camera, view, offset);
    vwX = view[0];
    vwY = view[1];

    if (!(vwX > 0.0f) || !(vwY > 0.0f) || !(nearPlane > 0.0f) || !(farPlane > nearPlane)) {
        fprintf(stderr, "p4gl_camera: degenerate camera (view window %g x %g, near %g, far %g)\n",
                (double)vwX, (double)vwY, (double)nearPlane, (double)farPlane);
        return 0;
    }
    out[0] = -1.0f / vwX;
    out[1] = 1.0f / vwY;
    {
        const float fit = p4gl_layout_model_scale();
        if (fit != 1.0f) {
            out[0] *= fit;
            out[1] *= fit;
        }
    }
    out[2] = (farPlane + nearPlane) / (farPlane - nearPlane);
    out[3] = -2.0f * farPlane * nearPlane / (farPlane - nearPlane);
    out[4] = 0.0f;
    out[5] = 0.0f;
    out[4] = out[5] = out[6] = out[7] = 0.0f;
    {
        int width = 0;
        int height = 0;

        if (p4gl_target_size(&width, &height)) {
            out[4] = 1.0f / (float)width;
            out[5] = -1.0f / (float)height;
        }
        out[4] += p4gl_layout_model_shift(); /* clip.x gains shift * w = shift * z: the same sideways move as the matrix above */
    }
    if (camera_projection(camera) != P4_PROJECTION_PARALLEL && (offset[0] != 0.0f || offset[1] != 0.0f)) {
        const float fit = p4gl_layout_model_scale();
        const float kx = fit * offset[0] / vwX;
        const float ky = fit * offset[1] / vwY;

        out[4] += kx;
        out[5] += ky;
        out[6] = -kx;
        out[7] = -ky;
    }
    return 1;
}

/* CAMERABEGINUPDATE (stdFunc 1): RwCameraBeginUpdate(camera) calls (NULL, camera, 0).
 * The GL context is current from OPEN. */
int32_t func_003f6a10(void *pOut, void *pInOut, int32_t nI)
{
    P4RwRaster *fb;
    uint32_t fbAddr;
    int w = 0;
    int h = 0;

    (void)pOut;
    (void)nI;
    if (pInOut == NULL || sDepth >= P4_CAMERA_STACK) {
        return 0;
    }
    memcpy(&fbAddr, (const uint8_t *)pInOut + P4_CAMERA_FRAMEBUFFER, sizeof fbAddr);
    fb = (P4RwRaster *)P4_G2H(fbAddr);
    if (fb != NULL && (fb->cType & P4_RASTER_TYPE_MASK) == P4_RASTER_TYPE_CAMERATEXTURE) {
        /* A failed scaled target must not become a successful main-target
         * draw or consume a camera-stack entry. Prepare preserves prior state. */
        if (!p4gl_raster_target_begin(fb, &w, &h)) return 0;
    } else {
        fb = NULL;
    }
    /* Updates nest: retain the enclosing camera/target only after preparation succeeds. */
    sStack[sDepth].camera = sCurrentCamera;
    sStack[sDepth].target = sTextureTarget;
    sDepth++;
    sCurrentCamera = pInOut;
    sTextureTarget = fb;
    sUpdateView[sDepth - 1].camera = pInOut;
    memcpy(sUpdateView[sDepth - 1].view, (const uint8_t *)pInOut + P4_CAMERA_VIEWWINDOW, sizeof sUpdateView[0].view);
    memcpy(sUpdateView[sDepth - 1].offset, (const uint8_t *)pInOut + P4_CAMERA_VIEWOFFSET, sizeof sUpdateView[0].offset);
    return 1;
}

/* CAMERAENDUPDATE (stdFunc 10): calls (NULL, camera, 0). Leaves the render target of a camera-texture camera and returns to
 * the enclosing update's camera and target. */
int32_t func_003f73d0(void *pOut, void *pInOut, int32_t nI)
{
    P4RwRaster *left;
    int w = 0;
    int h = 0;

    (void)pOut;
    (void)nI;
    if (pInOut == NULL || sDepth == 0) {
        return 0;
    }
    left = sTextureTarget;
    sDepth--;
    sCurrentCamera = sStack[sDepth].camera;
    sTextureTarget = sStack[sDepth].target;
    if (left != NULL) {
        p4gl_target_override(0, 0, 0, 0);
        p4gl_raster_target_end(left);
        if ((sTextureTarget == NULL || !p4gl_raster_target_begin(sTextureTarget, &w, &h)) &&
            p4gl_target_pixel_size(&w, &h)) {
            p4gl_glViewport(0, 0, w, h);
        }
    }
    return 1;
}

/* CAMERACLEAR (stdFunc 21): called as (camera, color, clearMode). Clears the default
 * framebuffer, or the render target of a camera whose frame buffer is a camera-texture raster. */
int32_t func_003f7490(void *pOut, void *pInOut, int32_t nI)
{
    const P4RwRGBA *color = pInOut;
    uint32_t mode = (uint32_t)nI;
    GLbitfield bits = 0;

    uint32_t fbAddr;
    P4RwRaster *fb;
    float rgba[4] = { 0.0f, 0.0f, 0.0f, 0.0f };

    if (pOut == NULL) {
        return 0;
    }
    if (mode & P4_CAMERA_CLEAR_IMAGE) {
        if (color != NULL) {
            rgba[0] = color->red / 255.0f;
            rgba[1] = color->green / 255.0f;
            rgba[2] = color->blue / 255.0f;
            rgba[3] = color->alpha / 255.0f;
        }
        bits |= GL_COLOR_BUFFER_BIT;
    }
    if (mode & P4_CAMERA_CLEAR_Z) {
        bits |= GL_DEPTH_BUFFER_BIT;
    }
    if (bits == 0) {
        return 1;
    }
    memcpy(&fbAddr, (const uint8_t *)pOut + P4_CAMERA_FRAMEBUFFER, sizeof fbAddr);
    fb = (P4RwRaster *)P4_G2H(fbAddr);
    if (fb != NULL && (fb->cType & P4_RASTER_TYPE_MASK) == P4_RASTER_TYPE_CAMERATEXTURE) {
        p4gl_raster_target_clear(fb, bits, rgba);   /* a camera-texture camera clears its own target */
        return 1;
    }
    p4gl_im2d_flush();
    if (bits & GL_COLOR_BUFFER_BIT) {
        p4gl_glClearColor(rgba[0], rgba[1], rgba[2], rgba[3]);
        memcpy(sClearRgba, rgba, sizeof sClearRgba);
        sClearValid = 1;
        sMatteFlip = 0xFFFFFFFFu; /* a matted shot paints its margins again before its next 3D draw */
    }
    p4gl_glClear(bits);
    return 1;
}

/* RASTERSHOWRASTER (stdFunc 20): called as (raster, dev, flags). Presents the window, then waits for the next
 * 60 Hz tick like the retail flip waits for the GS vsync: the game loop (kwlnMainLoop) never blocks anywhere else, so
 * this is where its worker threads (async model and file loads) get the CPU. */
void p4pc_heap_verify(void);                      /* src/platform/kernel_heap.c, P4PC_HEAP_CHECK */
void p4pc_battle_harness_frame(unsigned frame);   /* src/platform/battle_harness.c */
void p4pc_menu_harness_frame(unsigned frame);     /* src/platform/menu_harness.c */
void p4pc_newgame_gate_frame(unsigned frame);     /* src/platform/newgame_gate.c */
void p4pc_title_driver_frame(unsigned frame);     /* src/platform/title_driver.c, P4PC_AUTOPRESS_NEWGAME */
void p4pc_battle_driver_frame(unsigned frame);    /* src/platform/battle_driver.c, P4PC_BATTLE_DRIVER */
void p4pc_profile_flip(unsigned frame);           /* src/platform/profile.c, P4PC_PROFILE */
void p4pc_state_dump_flip(unsigned frame);        /* src/platform/state_dump.c, P4PC_DUMP_RAM_AT */
void p4pc_state_dump_request(unsigned frame);
void p4pc_lockstep_frame(void (*capture)(const char *));
void p4pc_lockstep_presented(void);
void p4gl_context_capture_next(const char *path);
int32_t func_003f79b0(void *pOut, void *pInOut, int32_t nI)
{
    (void)pOut;
    (void)pInOut;
    (void)nI;
    static unsigned flips;
    if (p4_battle_live_active) p4_battle_live_before_present();

    p4pc_heap_verify();
    p4pc_battle_harness_frame(++flips);
    p4pc_menu_harness_frame(flips);
    p4pc_title_driver_frame(flips);
    p4pc_battle_driver_frame(flips);
    p4pc_capture_state_flip(flips);
    if (p4pc_capture_state_wanted(flips)) p4pc_state_dump_request(flips);
    p4pc_newgame_gate_frame(flips);
    p4pc_profile_flip(flips);
    p4pc_state_dump_flip(flips);
    p4pc_lockstep_frame(p4gl_context_capture_next);
    p4gl_context_present();
    p4pc_lockstep_presented();
    p4dt_flip();
    return 1;
}
