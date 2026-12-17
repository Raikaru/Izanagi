/* Widescreen drawing groups: the unit a layout is decided for.
 *
 * A PS2 screen is drawn by producers (an ordering-table queue, a node callback, a task's render function), and the pieces one producer
 * draws for one thing on screen (an analysis panel, a fade, a mask and its colour quad) move together or not at all. Deciding a layout per
 * triangle from its bounds or its raster (what p4gl_layout_element does for the screens not yet migrated) cannot know that two glyphs
 * of one name belong to one panel; the group says so. A group is
 *
 *   screen     which screen/task the producer belongs to (P4G_SCREEN_*), 0 for a producer no table row names
 *   component  the named part of the screen (P4G_COMP_*), 0 when the row names only the screen
 *   queue      the retail ordering-table queue the producer's node is in
 *   callback   the retail node callback (0: a draw of the queue itself)
 *   instance   the callback's argument (the guest address of the work it draws for), told apart from a second instance of the same callback
 *   phase      what the game's own state says about the animation (a counter, a mode), read once at the scope's start; 0 when no reader exists
 *
 * and is assigned at submission (p4gl_layout_queue_begin / p4gl_layout_node_begin), inherited by everything the scope draws (text, icons, shadows,
 * masks, clips; a nested scope that no row names keeps its parent's group), carried by the batches that defer a draw, and resolved once with
 * the draw's transform before anything batches it. It changes nothing a draw looks like; it names the draws that must look as one.
 *
 * What the table promises (class):
 *   P4G_FREE   no promise: the legacy per-piece rules decide (the draws are still logged with their group)
 *   P4G_RIGID  every draw of the group in one flip has one transform (layout, scale, offset, clip) and one set of vertex warps
 *   P4G_MESH   RIGID, and the draws are sibling pieces of one fill: vertices they share map to identical target positions, and the pieces
 *              cover the pixels their canvas-space union covers exactly once (no seam, no overlap)
 *
 * The audit below states those promises as code. The tests (tests/layout_group_test.c, the fixtures of tests/render_smoke.c) and the sweeps
 * (P4PC_GROUP_AUDIT=1) run the same functions. Header only, no GL and no guest memory, so a test can build it from synthetic draws. */
#ifndef P4GL_LAYOUT_GROUP_H
#define P4GL_LAYOUT_GROUP_H

#include <stdint.h>
#include <string.h>

/* No libm: the header is compiled into the port's own objects, whose C library references the CRT guard reviews one by one (config/crt_host_adapters.json). */
static inline float p4g_absf(float v) { return v < 0.0f ? -v : v; }
static inline float p4g_maxf(float a, float b) { return a > b ? a : b; }
static inline int p4g_floor_i(double v)
{
    const int i = (int)v;

    return v < (double)i ? i - 1 : i;
}

enum { P4G_FREE = 0, P4G_RIGID = 1, P4G_MESH = 2 };

enum {
    P4G_SCREEN_NONE = 0,
    P4G_SCREEN_FADE,     /* the scene-change fades (flat, wipe, radial mesh) */
    P4G_SCREEN_ANALYSIS, /* the enemy analysis cut-in */
    P4G_SCREEN_RESULT,   /* the battle Result page, the party member's level-up page */
    P4G_SCREEN_GLOW,     /* a glow the scene draws over the picture (the blush of event 850:6): an alpha mask and its colour quad */
    P4G_SCREEN_FILTER,   /* the scene's colour filter: a grid of cells laid over the picture */
    P4G_SCREEN_SHUFFLE,  /* the battle encounter cut-in, the shuffle card screen's Decline / Start band and the new-Persona page's corner band */
    P4G_SCREEN_TV_TUNNEL, /* the TV entry tunnel (cldDungeonInDrawFrame): rotating nested frames over solid backdrops, a full-picture fill */
    P4G_SCREEN_PERSONA_LVUP, /* the Persona stat / level-up screen (shdPersonaDrawPanels, callback 00119e10): the red overhang wedge and the LEVEL UP!! lettering */
    P4G_SCREEN_CARD,     /* the memory-card screen (mcDrawDispatch, callback 002a6650): the circles, dials, cards and text centred unclipped over screen-wide fills */
    P4G_SCREEN_CALENDAR, /* the date-change calendar (calDrawDayStripCallback / cldDayChangeDrawFrame, callbacks 00263cb0 / 00266690): the days, weather and month outline centred unclipped over the outro's screen-wide fade */
    P4G_SCREEN_CAMP,     /* the camp menu's pages: their backdrop of nLine stripes (nLineDrawOriginCallback, callback 0034b950); the pages' own art stays with the per-draw rule until its producers are named */
    P4G_SCREEN_TITLE,    /* the title menu's hallway photograph (titleDrawTaskView, callback 001265a0) */
    P4G_SCREEN_TOWNMAP,  /* the town map's interface (FldLmapUpdate): the ring around the preview photograph, the list of districts and their markers, queued sprites of ordering-table queue 00795e60 */
    P4G_SCREEN_BTLUI,    /* the battle command interface: the TV set's frame and backdrop, its screen-wide fills and help bar, and the party portraits (callbacks 0020b1a0..0020b5b0, 002167f0) */
    P4G_SCREEN_COUNT
};

enum {
    P4G_COMP_NONE = 0,
    P4G_COMP_FADE_FLAT,       /* mode 1 and 4: one alpha-faded rectangle over the whole screen */
    P4G_COMP_FADE_WIPE,       /* mode 2: the sine-eased horizontal wipe */
    P4G_COMP_FADE_RADIAL,     /* mode 3: 36 abutting quads on a ring (fadeDrawMesh) */
    P4G_COMP_ANALYSIS_INFO,   /* the panel: tab, name, level, HP/SP, affinity row, skill grid (btlPanelAnimate) */
    P4G_COMP_ANALYSIS_DIAMOND, /* the diamond with the enemy and its left-edge shade (the cut-in callback) */
    P4G_COMP_GLOW_PAIR,        /* the mask quad that writes the destination alpha and the colour quad the alpha test lets through: one place, one transform */
    P4G_COMP_FILTER_CELLS,     /* the colour filter's 80 x 64 cells (queue 0x00794960): 8 columns by 7 rows that abut */
    P4G_COMP_ANALYSIS_SHADE,   /* the dark bar behind the panel that hangs from the screen's left edge (drawn by the diamond's callback, named by the producer's own scope) */
    P4G_COMP_RESULT_PANEL,     /* the Result page's yellow panel behind the column (btlResultSimpleDraw, hangs from the left edge) */
    P4G_COMP_RESULT_BACKDROP,  /* the two big rotated rectangles and the strip at the right edge (hang from the right edge) */
    P4G_COMP_RESULT_PORTRAIT,  /* the portrait, and the rectangle that hides the lettering behind it: hung from the right edge, at rest where Golden puts it */
    P4G_COMP_RESULT_LINES,     /* the five particles and the thin lines: in from beyond the left edge to rest beside the portrait */
    P4G_COMP_RESULT_LETTERING, /* Plv, the level, the name and the word Result: in from beyond the right edge to the lower left */
    P4G_COMP_RESULT_COLUMN,    /* the EXP / MONEY / ITEM icons, labels, values and item rows */
    P4G_COMP_RESULT_MASK,      /* the screen-wide depth mask drawn before the lettering */
    P4G_COMP_RESULT_BANNERS,   /* the pulse banners of the page's flag-4 form: unclipped, they run past the edges of the 4:3 screen */
    P4G_COMP_RESULT_BACKGROUND, /* the big rectangle in the page's own yellow that covers the screen the page replaces */
    P4G_COMP_SHUFFLE_CUTIN,     /* the battle encounter cut-in's rotating fan, bars and two words (btlEncounterDrawTransition, callback 00212270): centred, unclipped */
    P4G_COMP_SHUFFLE_BAND,      /* the shuffle card screen's black Decline / Start band, its button icons and its words (btlShuffleDrawCardForeground, callback 0038cd70): hung from the right edge, clipped */
    P4G_COMP_SHUFFLE_BACKDROP,  /* the encounter cut-in's fan and horizontal bar strip (btlEncounterDrawTransition, producer scope): a full-picture fill */
    P4G_COMP_TV_TUNNEL,         /* the TV entry tunnel's nested frames and backdrops (cldDungeonInDrawFrame, callback 00268230): a full-picture fill */
    P4G_COMP_SHUFFLE_NEWPERSONA, /* the new-Persona page's black and red band with the words Persona New (btlShuffleDrawRoster, producer scope): hung from the top-left corner, clipped */
    P4G_COMP_LEVELUP_BACKDROP,  /* the party member's level-up page's decorative backdrop set (nLineDrawSet in btlLogoDraw, callback 00222d20): a full-picture fill */
    P4G_COMP_LEVELUP_LOGO,      /* its red wedge and band triangles and the LEVEL UP!! lettering (btlLogoDrawTitle): hung from the right edge */
    P4G_COMP_LEVELUP_PORTRAIT,  /* its portrait reveal, the 256 x 512 quads of datScreenWipeDraw and the overlay shdDrawColourQuad (btlLogoDraw): hung from the right edge */
    P4G_COMP_LEVELUP_PANEL,     /* its name plate, bars, numbers and text (sflDataDrawEntry in btlLogoDraw): hung from the left edge */
    P4G_COMP_PERSONA_LVUP_WEDGE, /* the Persona stat / level-up screen's red wedge (shdPersonaDrawSlidingPanels, callback 00119e10): fills the wide target */
    P4G_COMP_PERSONA_LVUP_LETTERING, /* its LEVEL UP!! lettering tiles (shdPersonaDrawPanelSprites): centred, unclipped */
    P4G_COMP_CARD_FILL,         /* the memory-card screen's screen-wide stencil clears, bands and dark header band (mcSetSkyRenderState, mcDrawFadedColor, mcAnimateTransition, the 0x22 header sprite): a full-picture fill */
    P4G_COMP_PERSONA_LVUP_PANEL, /* the Persona stat / level-up screen's left panel: the arcana plate and name, the "Next LV" row, the affinity and stat panels, the skill list and the Next LV box (shdPersonaDrawPanelsStep, callback 00119e10): hung from the left edge */
    P4G_COMP_PERSONA_LVUP_ART,   /* the Persona stat / level-up screen's Persona art (the 256 x 512 strips of shdPersonaDrawSineQuad) and its glow silhouette (shdDrawColourQuad) and gauge bar (shdPersonaDrawSmoothBar): composed with the left panel, hung from the left edge with it */
    P4G_COMP_CALENDAR_FILL,     /* the date-change calendar's full-screen fade and exit rectangles of the day-strip outro (calDrawDayStripCallback, callback 00263cb0): a full-picture fill */
    P4G_COMP_CAMP_BACKDROP,     /* the camp pages' backdrop: the whole nLine layer (nLineDrawOriginCallback, callback 0034b950), its stripes and sheen with its screen-wide quads: a full-picture fill */
    P4G_COMP_TITLE_PHOTO,       /* the title menu's closing hallway photograph (titleVisualSubmitSprite in titleDrawTaskView): hung from the right edge it touches in the 4:3 screen */
    P4G_COMP_BTLUI_TV,          /* the battle TV set: the frame outlines (btlPanelDrawOutlineFill), the backdrop disc (btlPanelDrawCircle) and the 3 x 5 grid of static tiles (btlPanelDrawSpriteGrid): one frame, as Golden's, in the middle of the picture */
    P4G_COMP_BTLUI_FILL,        /* the battle interface's screen-wide fills: the backdrop's darkening rectangle, the screen colour of btlPanelDrawSkyFrame and the help bar (btlSelectionDrawBar): span the target */
    P4G_COMP_BTLUI_PARTY        /* the battle party portraits (callback 002167f0): Golden's size and spacing, hung from the right edge */
};

/* How a row's phase is read from the game's own state (src/render/p4gl_im2d.c group_read). */
enum { P4G_PH_NONE = 0, P4G_PH_FADE, P4G_PH_ANALYSIS };

/* A producer that tells its own phase (p4gl_group_begin's last argument) passes, for a group that slides in, how far from its resting place the game's own tween has it: 0 at rest, 65536 at the start. */
#define P4G_PHASE_ONE 65536u

/* What the layout table (p4gl_layout_table.h) decided for a group, resolved once when its scope opens and carried with the group (a deferred draw resolves with the
 * group's transform, not with whatever scope is open when it is flushed). valid 0: no row names the group and the legacy per-piece rules decide. */
typedef struct P4GroupXform {
    uint8_t valid;
    uint8_t anchor; /* P4G_ANCHOR_* */
    uint8_t clip;   /* 1: clipped to the 4:3 canvas, 0: unclipped */
    uint8_t extend; /* P4G_EDGE_*: the outer boundaries of a fill that are carried to the target's edge, once for the whole group */
    float extLo, extHi; /* how far (in the target's -1..1 width) the left and the right boundary are carried past the canvas map's edge: resolved from extend and the aspect */
    float shift;    /* canvas units (the game's 640-wide frame; to the right when positive) the group is moved from its anchor: the row's rest offset and the entrance from beyond an edge, resolved from the aspect and the phase */
} P4GroupXform;

typedef struct P4LayoutGroup {
    uint16_t screen, component;
    uint8_t klass; /* the promise the table makes for the group (P4G_*) */
    uint8_t pad[3];
    uint32_t queue, callback, instance, phase;
    P4GroupXform xf;
} P4LayoutGroup;

typedef struct P4GroupRow {
    uint32_t first, last; /* retail callback range, or queue range when byQueue */
    uint16_t screen, component;
    uint8_t klass, phase;
    uint8_t byQueue; /* the row names an ordering-table queue (draws of the queue itself and of its unnamed nodes), not a node callback */
} P4GroupRow;

/* The producers the groups name so far; every other producer is a group of its own (queue, callback, instance) with class P4G_FREE. The rows grow screen
 * family by screen family (docs/platform/video_presentation.md, "Drawing groups"). */
static const P4GroupRow kP4GroupRows[] = {
    /* callback 001221a0: the shared fade renderer; the reader refines component and class from the fade's mode (1/4 flat, 2 wipe, 3 radial) */
    {0x001221a0u, 0x001221a0u, P4G_SCREEN_FADE, P4G_COMP_NONE, P4G_RIGID, P4G_PH_FADE, 0},
    /* the analysis cut-in: the panel and the diamond are two components of one screen */
    {0x00219790u, 0x00219790u, P4G_SCREEN_ANALYSIS, P4G_COMP_ANALYSIS_INFO, P4G_RIGID, P4G_PH_ANALYSIS, 0},
    {0x0021a7b0u, 0x0021a7b0u, P4G_SCREEN_ANALYSIS, P4G_COMP_ANALYSIS_DIAMOND, P4G_RIGID, P4G_PH_NONE, 0},
    /* the Result page (btlResultSimpleDraw) is named by its callback; its components (result/panel, column, lettering, backdrop, background, portrait, lines, mask, banners) are named by the producer's own scopes
     * (mirror rows of config/mirror_fixes.txt, p4gl_group_begin). The party member's level-up page: named, not promised yet (its pieces still slide by their own place) */
    {0x0021fea0u, 0x0021fea0u, P4G_SCREEN_RESULT, P4G_COMP_NONE, P4G_FREE, P4G_PH_NONE, 0},
    {0x00222d20u, 0x00222d20u, P4G_SCREEN_RESULT, P4G_COMP_NONE, P4G_FREE, P4G_PH_NONE, 0},
    /* queue 0x00794960: the scene's colour filter, a grid of 80 x 64 cells (the first drawn from callback 00160680, the others straight from the queue) over the whole picture */
    {0x00794960u, 0x00794960u, P4G_SCREEN_FILTER, P4G_COMP_FILTER_CELLS, P4G_MESH, P4G_PH_NONE, 1},
    /* queue 0x00794ba0: the scene's additive effect layer (retail draw order 70 of the scene queue table, its callback mainDrawSetSkyAdditiveBlendState): the glows the scene lays over the picture, the blush of
     * event 850:6 among them (an alpha-mask quad that writes the destination alpha and the colour quad the alpha test lets through). Whatever the producer, the layer is one fill: the mask and the colour quad of
     * a glow that reaches the picture's edge take one transform, not each its own sub-cell offset (public issue 44: the thin salmon line beside the glow) */
    {0x00794ba0u, 0x00794ba0u, P4G_SCREEN_GLOW, P4G_COMP_GLOW_PAIR, P4G_FREE, P4G_PH_NONE, 1},
    /* the battle encounter cut-in (btlEncounterDrawTransition) and the shuffle card screen's Decline / Start band (btlShuffleDrawCardForeground): each callback draws its one component, whose
     * place the layout table decides (shuffle/cutin centred unclipped, shuffle/band right clipped), replacing the per-draw element rules */
    {0x00212270u, 0x00212270u, P4G_SCREEN_SHUFFLE, P4G_COMP_SHUFFLE_CUTIN, P4G_RIGID, P4G_PH_NONE, 0},
    {0x0038cd70u, 0x0038cd70u, P4G_SCREEN_SHUFFLE, P4G_COMP_SHUFFLE_BAND, P4G_RIGID, P4G_PH_NONE, 0},
    /* the TV entry tunnel (cldDungeonInDrawFrame): one callback, one full-picture fill group */
    {0x00268230u, 0x00268230u, P4G_SCREEN_TV_TUNNEL, P4G_COMP_TV_TUNNEL, P4G_RIGID, P4G_PH_NONE, 0},
    /* the new-Persona page's foreground view (btlShuffleDrawViewForeground, callback 003889b0): the callback's own draws (the card and its name bar) stay centred; its roster's corner band
     * (the words Persona New) is named shuffle/newpersona by the producer's own scope (a mirror row of config/mirror_fixes.txt) */
    {0x003889b0u, 0x003889b0u, P4G_SCREEN_SHUFFLE, P4G_COMP_NONE, P4G_FREE, P4G_PH_NONE, 0},
    /* the Persona stat / level-up screen's foreground view (shdPersonaDrawPanels, callback 00119e10): the red wedge, the LEVEL UP!! lettering, the left panel (arcana plate, stats, skills,
     * Next LV box) and the Persona art with its glow silhouette (composed with the panel) are named by the producer's own scopes (mirror rows in config/mirror_fixes.txt); the small
     * corner triangles stay centred */
    {0x00119e10u, 0x00119e10u, P4G_SCREEN_PERSONA_LVUP, P4G_COMP_NONE, P4G_FREE, P4G_PH_NONE, 0},
    /* the memory-card screen (mcDrawDispatch): the callback draws the whole screen centred and unclipped (card/-), its screen-wide clears and bands are named card/fill by the producer's own
     * scopes (mirror rows in config/mirror_fixes.txt) */
    {0x002a6650u, 0x002a6650u, P4G_SCREEN_CARD, P4G_COMP_NONE, P4G_RIGID, P4G_PH_NONE, 0},
    /* the date-change calendar (calDrawDayStripCallback and cldDayChangeDrawFrame): the days slide in from, and run past, the 4:3 screen's edges; the layout table keeps their 4:3 place
     * centred and unclipped (calendar/-), and the full-screen fade rectangles of the day-strip outro are named calendar/fill by a producer scope (mirror rows in config/mirror_fixes.txt) */
    {0x00263cb0u, 0x00263cb0u, P4G_SCREEN_CALENDAR, P4G_COMP_NONE, P4G_RIGID, P4G_PH_NONE, 0},
    {0x00266690u, 0x00266690u, P4G_SCREEN_CALENDAR, P4G_COMP_NONE, P4G_RIGID, P4G_PH_NONE, 0},
    /* the camp menu: the nLine layer that is the pages' backdrop is one fill (its stripes and sheen belong with its screen-wide quads); the pages' own art (callback 0012cd90) keeps the per-draw rule */
    {0x0034b950u, 0x0034b950u, P4G_SCREEN_CAMP, P4G_COMP_CAMP_BACKDROP, P4G_RIGID, P4G_PH_NONE, 0},
    /* the battle party portraits: one callback, Golden's size and spacing hung from the right edge (the portraits' own sprite state places each piece, p4gl_layout_party_point); the battle command interface's
     * TV set and its screen-wide fills are named by the producers' own scopes (mirror rows in config/mirror_fixes.txt) */
    {0x002167f0u, 0x002167f0u, P4G_SCREEN_BTLUI, P4G_COMP_BTLUI_PARTY, P4G_FREE, P4G_PH_NONE, 0},
};

static inline const P4GroupRow *p4g_row_find(uint32_t callback)
{
    if (callback == 0) return NULL;
    for (size_t i = 0; i < sizeof kP4GroupRows / sizeof kP4GroupRows[0]; i++)
        if (!kP4GroupRows[i].byQueue && callback >= kP4GroupRows[i].first && callback <= kP4GroupRows[i].last) return &kP4GroupRows[i];
    return NULL;
}

static inline const P4GroupRow *p4g_queue_row_find(uint32_t queue)
{
    if (queue == 0) return NULL;
    for (size_t i = 0; i < sizeof kP4GroupRows / sizeof kP4GroupRows[0]; i++)
        if (kP4GroupRows[i].byQueue && queue >= kP4GroupRows[i].first && queue <= kP4GroupRows[i].last) return &kP4GroupRows[i];
    return NULL;
}

/* Two draws belong to one group (phase is state, not identity). */
static inline int p4g_group_same(const P4LayoutGroup *a, const P4LayoutGroup *b)
{
    return a->screen == b->screen && a->component == b->component && a->queue == b->queue && a->callback == b->callback && a->instance == b->instance;
}

/* One draw as it was resolved: its group and the transform it was given, with its vertices in canvas units (the game's 640 x 448) before any per-layout warp. */
#define P4G_MAX_VERTS 16
typedef struct P4GroupDraw {
    P4LayoutGroup group;
    uint32_t flip, seq;
    int32_t layout; /* P4GL_LAYOUT_* */
    int32_t clip;
    float canvas[4];  /* sx, sy, dx, dy of the canvas -> -1..1 map (im2d_canvas) */
    float bounds[4];  /* the clip box in the same units when clip */
    int32_t mode;     /* 0 unknown, 1 triangle list, 2 strip, 3 fan (the draw's primitive) */
    int32_t rasterW, rasterH;
    uint32_t nverts;  /* the draw's vertex count; the first P4G_MAX_VERTS are kept */
    float vx[P4G_MAX_VERTS], vy[P4G_MAX_VERTS];
    float box[4];     /* canvas bounding box of every vertex */
} P4GroupDraw;

enum { P4G_PRIM_UNKNOWN = 0, P4G_PRIM_LIST = 1, P4G_PRIM_STRIP = 2, P4G_PRIM_FAN = 3 };

static inline int p4g_transform_same(const P4GroupDraw *a, const P4GroupDraw *b)
{
    if (a->layout != b->layout || a->clip != b->clip) return 0;
    for (int i = 0; i < 4; i++)
        if (p4g_absf(a->canvas[i] - b->canvas[i]) > 1e-6f) return 0;
    if (a->clip)
        for (int i = 0; i < 4; i++)
            if (p4g_absf(a->bounds[i] - b->bounds[i]) > 1e-6f) return 0;
    return 1;
}

/* Where a canvas point lands on a target `w` x `h` pixels (y down): the audit's own geometry, the map im2d_canvas hands the vertex shader. */
static inline void p4g_to_target(const float canvas[4], float x, float y, float w, float h, float *tx, float *ty)
{
    *tx = ((x / 320.0f - 1.0f) * canvas[0] + canvas[2] + 1.0f) * 0.5f * w;
    *ty = ((y / 224.0f - 1.0f) * canvas[1] + canvas[3] + 1.0f) * 0.5f * h;
}

enum {
    P4G_V_TRANSFORM = 1, /* a RIGID/MESH group drew with two transforms in one flip */
    P4G_V_EDGE,          /* a MESH group's shared vertex maps to two target positions */
    P4G_V_MISSING,       /* a MESH group leaves pixels its canvas-space union covers uncovered */
    P4G_V_DOUBLE         /* a MESH group covers pixels twice that its canvas-space union covers once */
};

typedef struct P4GroupViolation {
    uint8_t kind;
    P4LayoutGroup group;
    uint32_t flip;
    uint32_t a, b;   /* the two draws (sequence numbers) that disagree, for TRANSFORM and EDGE */
    uint32_t count;  /* pixels, for MISSING and DOUBLE */
    float x, y;      /* a witness: the vertex (EDGE) or the target pixel (MISSING, DOUBLE) */
    float delta;     /* EDGE: the distance on the target in pixels; TRANSFORM: the largest canvas difference */
} P4GroupViolation;

#define P4G_MAX_VIOLATIONS 32
#define P4G_MAX_OWNERS 32
typedef struct P4GroupAudit {
    unsigned draws, groups, freeDraws, untabledDraws;
    unsigned violationCount;
    P4GroupViolation violations[P4G_MAX_VIOLATIONS];
    unsigned ownerCount; /* distinct (queue, callback) producers no row names (capped), the sweeps' "unclassified owners" */
    uint32_t ownerQueue[P4G_MAX_OWNERS], ownerCallback[P4G_MAX_OWNERS];
} P4GroupAudit;

static inline void p4g_violation(P4GroupAudit *out, const P4GroupViolation *v)
{
    if (out->violationCount < P4G_MAX_VIOLATIONS) out->violations[out->violationCount] = *v;
    out->violationCount++;
}

/* Pixel-centre coverage of a triangle with the top-left rule (a pixel whose centre lies on a shared edge belongs to exactly one of the two triangles). */
static inline void p4g_cover_triangle(uint8_t *count, int w, int h, const float p[3][2])
{
    double ax = p[0][0], ay = p[0][1], bx = p[1][0], by = p[1][1], cx = p[2][0], cy = p[2][1];
    double area = (bx - ax) * (cy - ay) - (by - ay) * (cx - ax);
    double minx = ax < bx ? (ax < cx ? ax : cx) : (bx < cx ? bx : cx), maxx = ax > bx ? (ax > cx ? ax : cx) : (bx > cx ? bx : cx);
    double miny = ay < by ? (ay < cy ? ay : cy) : (by < cy ? by : cy), maxy = ay > by ? (ay > cy ? ay : cy) : (by > cy ? by : cy);
    int x0, x1, y0, y1;

    if (area == 0.0) return;
    if (area < 0.0) { /* make the winding the same for every triangle */
        double t = bx; bx = cx; cx = t;
        t = by; by = cy; cy = t;
        area = -area;
    }
    x0 = p4g_floor_i(minx - 0.5); x1 = p4g_floor_i(maxx - 0.5) + 1;
    y0 = p4g_floor_i(miny - 0.5); y1 = p4g_floor_i(maxy - 0.5) + 1;
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x1 > w - 1) x1 = w - 1;
    if (y1 > h - 1) y1 = h - 1;
    {
        const double ex[3] = {cx - bx, ax - cx, bx - ax}, ey[3] = {cy - by, ay - cy, by - ay};
        const double vx[3] = {bx, cx, ax}, vy[3] = {by, cy, ay};
        int topleft[3];

        for (int e = 0; e < 3; e++) topleft[e] = (ey[e] == 0.0 && ex[e] < 0.0) || ey[e] < 0.0; /* a top edge (flat, going left) or a left edge (going up) with this winding */
        for (int y = y0; y <= y1; y++) {
            for (int x = x0; x <= x1; x++) {
                const double px = (double)x + 0.5, py = (double)y + 0.5;
                int inside = 1;

                for (int e = 0; e < 3 && inside; e++) {
                    const double w2 = ex[e] * (py - vy[e]) - ey[e] * (px - vx[e]);

                    if (w2 < 0.0 || (w2 == 0.0 && !topleft[e])) inside = 0;
                }
                if (inside && count[(size_t)y * (size_t)w + (size_t)x] < 255) count[(size_t)y * (size_t)w + (size_t)x]++;
            }
        }
    }
}

/* Covers one draw's triangles with `canvas` as the transform (the draw's own, or the group's reference). */
static inline void p4g_cover_draw(uint8_t *count, int w, int h, const P4GroupDraw *d, const float canvas[4])
{
    float t[P4G_MAX_VERTS][2];
    const uint32_t n = d->nverts < P4G_MAX_VERTS ? d->nverts : P4G_MAX_VERTS;

    for (uint32_t i = 0; i < n; i++) p4g_to_target(canvas, d->vx[i], d->vy[i], (float)w, (float)h, &t[i][0], &t[i][1]);
    if (d->mode == P4G_PRIM_STRIP) {
        for (uint32_t i = 0; i + 2 < n; i++) {
            const float tri[3][2] = {{t[i][0], t[i][1]}, {t[i + 1][0], t[i + 1][1]}, {t[i + 2][0], t[i + 2][1]}};

            p4g_cover_triangle(count, w, h, tri);
        }
    } else if (d->mode == P4G_PRIM_FAN) {
        for (uint32_t i = 1; i + 1 < n; i++) {
            const float tri[3][2] = {{t[0][0], t[0][1]}, {t[i][0], t[i][1]}, {t[i + 1][0], t[i + 1][1]}};

            p4g_cover_triangle(count, w, h, tri);
        }
    } else if (d->mode == P4G_PRIM_LIST) {
        for (uint32_t i = 0; i + 2 < n; i += 3) {
            const float tri[3][2] = {{t[i][0], t[i][1]}, {t[i + 1][0], t[i + 1][1]}, {t[i + 2][0], t[i + 2][1]}};

            p4g_cover_triangle(count, w, h, tri);
        }
    }
}

/* The promises of every RIGID and MESH group among `draws` (one flip's draws, in draw order), stated as code. `scratch` is 2 * n unsigned words. `plane` is
 * 2 * w * h bytes for the coverage check, which rasterizes on a w x h target (NULL or w <= 0: skip it; a 1280 x 720 target shows a sixth of a native cell of a
 * 16:9 picture as a fifth of a pixel along every row of a seam). The caller owns the memory: the engine's audit has no allocator to call. Returns the number of
 * violations. */
static inline unsigned p4g_audit(const P4GroupDraw *draws, unsigned n, int w, int h, uint8_t *plane, unsigned *scratch, P4GroupAudit *out)
{
    uint8_t *actual = NULL, *ideal = NULL;
    unsigned *first = scratch;
    unsigned *seen = scratch + n; /* the first draw of every distinct group */
    unsigned groups = 0;

    memset(out, 0, sizeof *out);
    out->draws = n;
    for (unsigned i = 0; i < n; i++) {
        unsigned g;

        for (g = 0; g < groups; g++)
            if (p4g_group_same(&draws[seen[g]].group, &draws[i].group)) break;
        if (g == groups) seen[groups++] = i;
        first[i] = seen[g];
        if (draws[i].group.klass == P4G_FREE) out->freeDraws++;
        if (draws[i].group.screen == P4G_SCREEN_NONE) {
            unsigned o;

            out->untabledDraws++;
            for (o = 0; o < out->ownerCount; o++)
                if (out->ownerQueue[o] == draws[i].group.queue && out->ownerCallback[o] == draws[i].group.callback) break;
            if (o == out->ownerCount && o < P4G_MAX_OWNERS) {
                out->ownerQueue[o] = draws[i].group.queue;
                out->ownerCallback[o] = draws[i].group.callback;
                out->ownerCount++;
            }
        }
    }
    out->groups = groups;
    if (plane != NULL && w > 0 && h > 0) {
        actual = plane;
        ideal = plane + (size_t)w * (size_t)h;
    }
    for (unsigned g = 0; g < groups; g++) {
        const P4GroupDraw *ref = &draws[seen[g]];
        unsigned members = 0;

        if (ref->group.klass == P4G_FREE) continue;
        for (unsigned i = 0; i < n; i++)
            if (first[i] == seen[g]) members++;
        /* one transform per rigid group */
        for (unsigned i = 0; i < n; i++) {
            if (first[i] != seen[g] || &draws[i] == ref) continue;
            if (!p4g_transform_same(ref, &draws[i])) {
                P4GroupViolation v;
                float worst = 0.0f;

                memset(&v, 0, sizeof v);
                v.kind = P4G_V_TRANSFORM;
                v.group = ref->group;
                v.flip = ref->flip;
                v.a = ref->seq;
                v.b = draws[i].seq;
                for (int c = 0; c < 4; c++) {
                    const float d = p4g_absf(ref->canvas[c] - draws[i].canvas[c]);

                    if (d > worst) worst = d;
                }
                v.delta = worst;
                p4g_violation(out, &v);
                break; /* one report per group: the rest differ the same way */
            }
        }
        if (ref->group.klass != P4G_MESH || members < 2) continue;
        /* shared edges: vertices the pieces have in common map to one target position */
        {
            int reported = 0;

            for (unsigned i = 0; i < n && !reported; i++) {
                if (first[i] != seen[g]) continue;
                for (unsigned j = i + 1; j < n && !reported; j++) {
                    if (first[j] != seen[g]) continue;
                    for (uint32_t a = 0; a < draws[i].nverts && a < P4G_MAX_VERTS && !reported; a++) {
                        for (uint32_t b = 0; b < draws[j].nverts && b < P4G_MAX_VERTS; b++) {
                            float ax, ay, bx, by, d;

                            if (p4g_absf(draws[i].vx[a] - draws[j].vx[b]) > 1e-3f || p4g_absf(draws[i].vy[a] - draws[j].vy[b]) > 1e-3f) continue;
                            p4g_to_target(draws[i].canvas, draws[i].vx[a], draws[i].vy[a], 1920.0f, 1080.0f, &ax, &ay);
                            p4g_to_target(draws[j].canvas, draws[j].vx[b], draws[j].vy[b], 1920.0f, 1080.0f, &bx, &by);
                            d = p4g_maxf(p4g_absf(ax - bx), p4g_absf(ay - by));
                            if (d > 1e-3f) {
                                P4GroupViolation v;

                                memset(&v, 0, sizeof v);
                                v.kind = P4G_V_EDGE;
                                v.group = ref->group;
                                v.flip = ref->flip;
                                v.a = draws[i].seq;
                                v.b = draws[j].seq;
                                v.x = draws[i].vx[a];
                                v.y = draws[i].vy[a];
                                v.delta = d;
                                p4g_violation(out, &v);
                                reported = 1;
                                break;
                            }
                        }
                    }
                }
            }
        }
        /* coverage: what the group covers, against what its canvas-space union would cover under the group's one transform */
        if (actual != NULL && ideal != NULL) {
            unsigned missing = 0, doubled = 0;
            float mx = 0.0f, my = 0.0f, dx = 0.0f, dy = 0.0f;
            int haveM = 0, haveD = 0;

            memset(actual, 0, (size_t)w * (size_t)h);
            memset(ideal, 0, (size_t)w * (size_t)h);
            for (unsigned i = 0; i < n; i++) {
                if (first[i] != seen[g]) continue;
                p4g_cover_draw(actual, w, h, &draws[i], draws[i].canvas);
                p4g_cover_draw(ideal, w, h, &draws[i], ref->canvas);
            }
            for (int y = 0; y < h; y++) {
                for (int x = 0; x < w; x++) {
                    const uint8_t a = actual[(size_t)y * (size_t)w + (size_t)x], b = ideal[(size_t)y * (size_t)w + (size_t)x];

                    if (a == 0 && b >= 1) {
                        if (!haveM) { mx = (float)x; my = (float)y; haveM = 1; }
                        missing++;
                    } else if (a >= 2 && b == 1) {
                        if (!haveD) { dx = (float)x; dy = (float)y; haveD = 1; }
                        doubled++;
                    }
                }
            }
            if (missing) {
                P4GroupViolation v;

                memset(&v, 0, sizeof v);
                v.kind = P4G_V_MISSING;
                v.group = ref->group;
                v.flip = ref->flip;
                v.count = missing;
                v.x = mx;
                v.y = my;
                p4g_violation(out, &v);
            }
            if (doubled) {
                P4GroupViolation v;

                memset(&v, 0, sizeof v);
                v.kind = P4G_V_DOUBLE;
                v.group = ref->group;
                v.flip = ref->flip;
                v.count = doubled;
                v.x = dx;
                v.y = dy;
                p4g_violation(out, &v);
            }
        }
    }
    return out->violationCount;
}

static inline const char *p4g_violation_name(int kind)
{
    switch (kind) {
    case P4G_V_TRANSFORM: return "transform";
    case P4G_V_EDGE: return "edge";
    case P4G_V_MISSING: return "missing";
    case P4G_V_DOUBLE: return "double";
    default: return "?";
    }
}

static inline const char *p4g_screen_name(int screen)
{
    static const char *const names[] = {"none", "fade", "analysis", "result", "glow", "filter", "shuffle", "tvtunnel", "personalvup", "card", "calendar", "camp", "title", "townmap", "btlui"};

    return screen >= 0 && screen < P4G_SCREEN_COUNT ? names[screen] : "?";
}

static inline const char *p4g_component_name(int component)
{
    static const char *const names[] = {"-", "flat", "wipe", "radial", "info", "diamond", "pair", "cells", "shade", "panel", "backdrop", "portrait", "lines", "lettering", "column", "mask", "banners", "background", "cutin", "band", "shbackdrop", "tvtunnel", "newpersona", "lvbackdrop", "lvlogo", "lvportrait", "lvpanel", "pswedge", "pslettering", "cardfill", "pspanel", "psart", "calfill", "campbackdrop", "titlephoto", "tv", "fill", "party"};

    return component >= 0 && component <= P4G_COMP_BTLUI_PARTY ? names[component] : "?";
}

#endif
