/* The drawing-group audit (src/render/p4gl_layout_group.h) against synthetic draws: the promises it states, the way it can fail, and the shapes it was written
 * for (the radial scene-change fade's 36 abutting quads, a rigid panel whose pieces were sorted by their middles). No GL, no game, no retail input. */
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "p4gl_layout_group.h"
#include "p4gl_layout_table.h"

static int failures;

#define CHECK(cond, what) \
    do { \
        if (!(cond)) { \
            fprintf(stderr, "layout_group_test: FAIL %s (line %d)\n", what, __LINE__); \
            failures++; \
        } \
    } while (0)

enum { W = 1280, H = 720 };
static uint8_t plane[2 * W * H];
static unsigned scratch[2 * 256];

/* P4GL_LAYOUT_* of the layouts this test uses (src/render/p4gl.h). */
enum { LAYOUT_CENTER = 0, LAYOUT_LEFT = 1, LAYOUT_RIGHT = 2, LAYOUT_FILL = 3 };

static void canvas_for(int layout, float ratio, float canvas[4])
{
    const float sx = layout != LAYOUT_FILL && ratio > 1.0f ? 1.0f / ratio : 1.0f;

    canvas[0] = sx;
    canvas[1] = 1.0f;
    canvas[2] = layout == LAYOUT_LEFT ? sx - 1.0f : layout == LAYOUT_RIGHT ? 1.0f - sx : 0.0f;
    canvas[3] = 0.0f;
}

static P4GroupDraw quad(const P4LayoutGroup *group, uint32_t seq, int layout, const float canvas[4], const float v[4][2])
{
    P4GroupDraw d;

    memset(&d, 0, sizeof d);
    d.group = *group;
    d.seq = seq;
    d.flip = 1;
    d.layout = layout;
    memcpy(d.canvas, canvas, sizeof d.canvas);
    d.mode = P4G_PRIM_STRIP;
    d.nverts = 4;
    for (int i = 0; i < 4; i++) {
        d.vx[i] = v[i][0];
        d.vy[i] = v[i][1];
    }
    return d;
}

/* fadeDrawMesh (decomp/src/unplaced/unplaced_inferred_00121af0.c): 36 quads on a ring of radius 600 around (320, 224), squeezed to the 1.066 pixel aspect, from the inner
 * radius `scale` (600 - 600 sin(pi/2 * counter / duration)) to the outer; a strip of inner0, outer0, inner1, outer1. */
static void radial_quads(int counter, int duration, float quads[36][4][2])
{
    const double rad = 3.14159265358979323846 / 180.0;
    const double scale = 600.0 - 600.0 * sin(1.57079632679489661923 * counter / duration);
    float inner[37][2], outer[37][2];

    for (int i = 0; i < 37; i++) {
        const double a = rad * 10.0 * i, c = cos(a), s = sin(a);

        inner[i][0] = (float)(scale * c * 1066.0 / 1000.0 + 320.0);
        inner[i][1] = (float)(scale * s + 224.0);
        outer[i][0] = (float)(c * 600.0 * 1066.0 / 1000.0 + 320.0);
        outer[i][1] = (float)(s * 600.0 + 224.0);
    }
    for (int i = 0; i < 36; i++) {
        quads[i][0][0] = inner[i][0];     quads[i][0][1] = inner[i][1];
        quads[i][1][0] = outer[i][0];     quads[i][1][1] = outer[i][1];
        quads[i][2][0] = inner[i + 1][0]; quads[i][2][1] = inner[i + 1][1];
        quads[i][3][0] = outer[i + 1][0]; quads[i][3][1] = outer[i + 1][1];
    }
}

/* The solid offset FILL draws take at a wide target (im2d_canvas): geometry expanded by a sixth of a native cell, for a draw whose own vertices reach x <= 0 or x >= 640. */
static float solid_offset(float ratio)
{
    const float nativeWidth = floorf(448.0f * ratio + 0.5f);

    return 1.0f / nativeWidth - 1.0f / 640.0f;
}

static void test_rows(void)
{
    const P4GroupRow *row = p4g_row_find(0x001221a0u);

    CHECK(row != NULL && row->screen == P4G_SCREEN_FADE, "the fade callback is a named producer");
    CHECK(p4g_row_find(0u) == NULL, "callback 0 is no producer");
    CHECK(p4g_row_find(0x00123450u) == NULL, "an unlisted callback has no row");
    row = p4g_queue_row_find(0x00794960u);
    CHECK(row != NULL && row->screen == P4G_SCREEN_FILTER && row->klass == P4G_MESH && row->byQueue, "the colour filter's queue names a mesh");
    row = p4g_queue_row_find(0x00794ba0u);
    CHECK(row != NULL && row->screen == P4G_SCREEN_GLOW && row->component == P4G_COMP_GLOW_PAIR && row->byQueue, "the scene's additive effect queue names the glow pair");
    CHECK(p4g_queue_row_find(0x00794b00u) == NULL && p4g_row_find(0x00794960u) == NULL && p4g_row_find(0x00794ba0u) == NULL, "queue rows and callback rows are two namespaces");
    row = p4g_row_find(0x00219790u);
    CHECK(row != NULL && row->screen == P4G_SCREEN_ANALYSIS && row->component == P4G_COMP_ANALYSIS_INFO && row->klass == P4G_RIGID, "the analysis panel is a rigid component");
    row = p4g_row_find(0x003889b0u);
    CHECK(row != NULL && row->screen == P4G_SCREEN_SHUFFLE && row->component == P4G_COMP_NONE && row->klass == P4G_FREE, "the new-Persona page view callback is named, its corner band component by the producer's own scope");
    row = p4g_row_find(0x00119e10u);
    CHECK(row != NULL && row->screen == P4G_SCREEN_PERSONA_LVUP && row->component == P4G_COMP_NONE && row->klass == P4G_FREE, "the Persona stat / level-up callback is named; its wedge, lettering and left panel are named by the producer's own scopes");
    row = p4g_row_find(0x002a6650u);
    CHECK(row != NULL && row->screen == P4G_SCREEN_CARD && row->component == P4G_COMP_NONE && row->klass == P4G_RIGID, "the memory-card screen callback is a rigid named producer; its screen-wide fills are named by the producer's own scopes");
    row = p4g_row_find(0x00263cb0u);
    CHECK(row != NULL && row->screen == P4G_SCREEN_CALENDAR && row->component == P4G_COMP_NONE && row->klass == P4G_RIGID, "the date-change calendar's day-strip callback is a rigid named producer; its full-screen fade is named by the producer's own scope");
    row = p4g_row_find(0x0034b950u);
    CHECK(row != NULL && row->screen == P4G_SCREEN_CAMP && row->component == P4G_COMP_CAMP_BACKDROP && row->klass == P4G_RIGID, "the camp pages' nLine backdrop callback is a rigid named producer");
    row = p4g_row_find(0x002167f0u);
    CHECK(row != NULL && row->screen == P4G_SCREEN_BTLUI && row->component == P4G_COMP_BTLUI_PARTY && row->klass == P4G_FREE, "the battle party portraits' callback is a named producer");
    row = p4g_row_find(0x00266690u);
    CHECK(row != NULL && row->screen == P4G_SCREEN_CALENDAR && row->component == P4G_COMP_NONE && row->klass == P4G_RIGID, "the date-change calendar's month-outline callback is a rigid named producer");
}

/* The pixel-centre fill rule: triangles that share an edge cover each pixel they cover between them exactly once, for any placement of the edge. */
static void test_fill_rule(void)
{
    unsigned seed = 12345u;
    P4LayoutGroup g;
    float canvas[4];

    memset(&g, 0, sizeof g);
    g.screen = P4G_SCREEN_FADE;
    g.component = P4G_COMP_FADE_RADIAL;
    g.klass = P4G_MESH;
    canvas_for(LAYOUT_FILL, 16.0f / 9.0f, canvas);
    for (int round = 0; round < 40; round++) {
        P4GroupDraw d[4];
        P4GroupAudit audit;
        float xs[3], ys[3];

        for (int i = 0; i < 3; i++) {
            seed = seed * 1664525u + 1013904223u;
            xs[i] = (float)(seed >> 8 & 0xffff) / 65535.0f * 640.0f;
            seed = seed * 1664525u + 1013904223u;
            ys[i] = (float)(seed >> 8 & 0xffff) / 65535.0f * 448.0f;
        }
        /* a quad split along its diagonal in both ways, plus a neighbour sharing a whole side: a tiling with no gap and no overlap */
        {
            const float a[4][2] = {{xs[0], ys[0]}, {xs[1], ys[0]}, {xs[0], ys[1]}, {xs[1], ys[1]}};
            const float b[4][2] = {{xs[1], ys[0]}, {xs[2], ys[0] + 1.0f}, {xs[1], ys[1]}, {xs[2], ys[1] + 1.0f}};

            d[0] = quad(&g, 0, LAYOUT_FILL, canvas, a);
            d[1] = quad(&g, 1, LAYOUT_FILL, canvas, b);
        }
        p4g_audit(d, 2, W, H, plane, scratch, &audit);
        CHECK(audit.violationCount == 0, "two quads sharing a side tile without a seam or an overlap");
    }
}

/* The ring at every tick with ONE transform for all 36 pieces (what the fill is meant to be): no violation of any kind at a 16:9 target. */
static void test_radial_one_transform(void)
{
    P4LayoutGroup g;
    float canvas[4];

    memset(&g, 0, sizeof g);
    g.screen = P4G_SCREEN_FADE;
    g.component = P4G_COMP_FADE_RADIAL;
    g.klass = P4G_MESH;
    canvas_for(LAYOUT_FILL, 16.0f / 9.0f, canvas);
    for (int counter = 1; counter <= 30; counter++) {
        float quads[36][4][2];
        P4GroupDraw d[36];
        P4GroupAudit audit;

        radial_quads(counter, 30, quads);
        for (int i = 0; i < 36; i++) d[i] = quad(&g, (uint32_t)i, LAYOUT_FILL, canvas, quads[i]);
        p4g_audit(d, 36, W, H, plane, scratch, &audit);
        if (audit.violationCount != 0) fprintf(stderr, "  tick %d: %u violations, first kind %s\n", counter, audit.violationCount, p4g_violation_name(audit.violations[0].kind));
        CHECK(audit.violationCount == 0, "the radial fade drawn with one transform has no seam, overlap or edge mismatch (ticks 1..30)");
    }
}

/* The ring as the per-piece rule draws it: each quad takes the solid offset only if its own vertices reach x <= 0 or x >= 640. The audit must name it at every tick
 * (the quads around the top and the bottom have all their x inside the screen, so part of the ring moves and part does not), as transform, edge and coverage failures. */
static void test_radial_per_piece_offset(void)
{
    P4LayoutGroup g;
    const float ratio = 16.0f / 9.0f;
    float plain[4], shifted[4];
    int named = 0, ticks = 0;

    memset(&g, 0, sizeof g);
    g.screen = P4G_SCREEN_FADE;
    g.component = P4G_COMP_FADE_RADIAL;
    g.klass = P4G_MESH;
    canvas_for(LAYOUT_FILL, ratio, plain);
    memcpy(shifted, plain, sizeof shifted);
    shifted[2] = solid_offset(ratio);
    for (int counter = 2; counter <= 29; counter++) {
        float quads[36][4][2];
        P4GroupDraw d[36];
        P4GroupAudit audit;
        int kinds = 0;

        radial_quads(counter, 30, quads);
        for (int i = 0; i < 36; i++) {
            int reaches = 0;

            for (int k = 0; k < 4; k++)
                if (quads[i][k][0] <= 0.0f || quads[i][k][0] >= 640.0f) reaches = 1;
            d[i] = quad(&g, (uint32_t)i, LAYOUT_FILL, reaches ? shifted : plain, quads[i]);
        }
        p4g_audit(d, 36, W, H, plane, scratch, &audit);
        ticks++;
        for (unsigned v = 0; v < audit.violationCount && v < P4G_MAX_VIOLATIONS; v++) kinds |= 1 << audit.violations[v].kind;
        if ((kinds & (1 << P4G_V_TRANSFORM)) && (kinds & (1 << P4G_V_EDGE))) named++;
        /* the seam is a coverage failure once it crosses the picture: from tick 12 of 30 (inner radius 247 units) on; before it, the ring's inner end lies where the seam is hidden */
        if (counter >= 12) {
            CHECK((kinds & (1 << P4G_V_MISSING)) || (kinds & (1 << P4G_V_DOUBLE)), "the per-piece offset's seam is a coverage failure once the ring is on screen");
        }
    }
    CHECK(named == ticks, "the per-piece solid offset is caught at every tick as a transform and an edge failure");
}

/* A rigid group drawn with two layouts: the analysis panel's name split at the middle of its draws. */
static void test_rigid_split(void)
{
    P4LayoutGroup g;
    P4GroupDraw d[3];
    P4GroupAudit audit;
    float left[4], right[4];
    const float glyph[4][2] = {{300, 140}, {330, 140}, {300, 160}, {330, 160}};

    memset(&g, 0, sizeof g);
    g.screen = P4G_SCREEN_ANALYSIS;
    g.component = P4G_COMP_ANALYSIS_INFO;
    g.klass = P4G_RIGID;
    g.callback = 0x00219790u;
    g.instance = 0x00400000u;
    canvas_for(LAYOUT_LEFT, 16.0f / 9.0f, left);
    canvas_for(LAYOUT_RIGHT, 16.0f / 9.0f, right);
    d[0] = quad(&g, 0, LAYOUT_LEFT, left, glyph);
    d[1] = quad(&g, 1, LAYOUT_LEFT, left, glyph);
    d[2] = quad(&g, 2, LAYOUT_RIGHT, right, glyph);
    p4g_audit(d, 2, 0, 0, NULL, scratch, &audit);
    CHECK(audit.violationCount == 0, "a rigid group with one layout passes");
    p4g_audit(d, 3, 0, 0, NULL, scratch, &audit);
    CHECK(audit.violationCount == 1 && audit.violations[0].kind == P4G_V_TRANSFORM && audit.violations[0].b == 2, "a rigid group drawn LEFT and RIGHT is one transform violation naming the odd draw");
    d[2].group.instance = 0x00500000u; /* a second instance of the same callback is its own group */
    p4g_audit(d, 3, 0, 0, NULL, scratch, &audit);
    CHECK(audit.violationCount == 0 && audit.groups == 2, "two instances of a callback are two groups");
    d[2].group.instance = 0x00400000u;
    d[2].group.klass = P4G_FREE;
    d[0].group.klass = P4G_FREE;
    d[1].group.klass = P4G_FREE;
    p4g_audit(d, 3, 0, 0, NULL, scratch, &audit);
    CHECK(audit.violationCount == 0, "a free group makes no promise");
}

/* A producer no row names is counted once as an owner, not asserted. */
static void test_owners(void)
{
    P4LayoutGroup g;
    P4GroupDraw d[3];
    P4GroupAudit audit;
    float canvas[4];
    const float v[4][2] = {{0, 0}, {10, 0}, {0, 10}, {10, 10}};

    memset(&g, 0, sizeof g);
    g.queue = 0x00794ba0u;
    canvas_for(LAYOUT_CENTER, 16.0f / 9.0f, canvas);
    d[0] = quad(&g, 0, LAYOUT_CENTER, canvas, v);
    d[1] = quad(&g, 1, LAYOUT_CENTER, canvas, v);
    g.callback = 0x00123450u;
    d[2] = quad(&g, 2, LAYOUT_CENTER, canvas, v);
    p4g_audit(d, 3, 0, 0, NULL, scratch, &audit);
    CHECK(audit.untabledDraws == 3 && audit.ownerCount == 2 && audit.violationCount == 0, "unnamed producers are counted as owners");
}

/* The table resolves a group's transform once, from numbers: the same row gives every draw of a group one anchor, and a group no row names keeps the legacy rules. */
static void test_table(void)
{
    P4LayoutGroup g;

    memset(&g, 0, sizeof g);
    g.screen = P4G_SCREEN_ANALYSIS;
    g.component = P4G_COMP_ANALYSIS_INFO;
    p4g_layout_resolve(&g, 0.0004f, 1.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_LEFT && g.xf.clip == 1 && g.xf.extLo == 0.0f && g.xf.extHi == 0.0f, "the analysis panel hangs from the left edge, clipped to the 4:3 canvas");
    g.component = P4G_COMP_ANALYSIS_SHADE;
    p4g_layout_resolve(&g, 0.0004f, 1.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_LEFT, "the analysis shade hangs from the left edge");
    g.component = P4G_COMP_ANALYSIS_DIAMOND;
    p4g_layout_resolve(&g, 0.0004f, 1.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_RIGHT, "the analysis diamond hangs from the right edge");
    CHECK(p4g_layout_anchor_ndc_shift(P4G_SCREEN_ANALYSIS, P4G_COMP_ANALYSIS_DIAMOND, 1.0f) == 0.0f, "no shift at 4:3");
    CHECK(fabsf(p4g_layout_anchor_ndc_shift(P4G_SCREEN_ANALYSIS, P4G_COMP_ANALYSIS_DIAMOND, 16.0f / 9.0f / (4.0f / 3.0f)) - 0.25f) < 1e-5f, "the diamond's model moves right by a quarter of the 16:9 target's width");
    CHECK(fabsf(p4g_layout_anchor_ndc_shift(P4G_SCREEN_ANALYSIS, P4G_COMP_ANALYSIS_DIAMOND, 1.75f) - (1.0f - 1.0f / 1.75f)) < 1e-5f, "and by 1 - 1/ratio at 21:9");
    CHECK(p4g_layout_anchor_ndc_shift(P4G_SCREEN_ANALYSIS, P4G_COMP_ANALYSIS_INFO, 1.3333f) < 0.0f && p4g_layout_anchor_ndc_shift(P4G_SCREEN_FADE, P4G_COMP_FADE_FLAT, 1.3333f) == 0.0f &&
          p4g_layout_anchor_ndc_shift(P4G_SCREEN_RESULT, P4G_COMP_NONE, 1.3333f) == 0.0f, "a LEFT group's 3D piece moves left, a fill's and an unnamed screen's stay");
    g.screen = P4G_SCREEN_FILTER;
    g.component = P4G_COMP_FILTER_CELLS;
    p4g_layout_resolve(&g, 0.0004f, 1.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_FILL && g.xf.clip == 0 && g.xf.extLo == 0.0004f && g.xf.extHi == 0.0004f, "the colour filter's grid is a fill that both of its outer boundaries carry to the target's edge");
    /* the Result page: the portrait rests 58 units in from the right edge at 16:9, in proportion below and held above; the lettering and the lines start beyond the wide picture's edges */
    g.screen = P4G_SCREEN_RESULT;
    g.component = P4G_COMP_RESULT_PORTRAIT;
    g.phase = 0;
    p4g_layout_resolve(&g, 0.0004f, 1.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_RIGHT && g.xf.clip == 0 && g.xf.shift == 0.0f, "the Result portrait stands where the 4:3 game has it at 4:3");
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(fabsf(g.xf.shift + 58.0f) < 1e-3f, "and rests 58 canvas units in from the right edge at 16:9 (both ends of the PS2 art in Persona 4 Golden's 63.7 % to 94.4 % band)");
    p4g_layout_resolve(&g, 0.0004f, 1.0f + 1.0f / 6.0f);
    CHECK(fabsf(g.xf.shift + 29.0f) < 1e-3f, "half way there at half the extra width");
    p4g_layout_resolve(&g, 0.0004f, 1.75f);
    CHECK(fabsf(g.xf.shift + 58.0f) < 1e-3f, "and keeps that distance at 21:9");
    g.phase = P4G_PHASE_ONE;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.shift == 0.0f, "at the start of its entrance the portrait is on the edge's own line (it comes in from beyond the right edge as at 4:3)");
    g.component = P4G_COMP_RESULT_LETTERING;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(fabsf(g.xf.shift - (640.0f / 3.0f + 40.0f)) < 1e-3f, "the lettering's start is moved out by the extra width and a margin at 16:9");
    g.phase = P4G_PHASE_ONE / 2;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(fabsf(g.xf.shift - 0.5f * (640.0f / 3.0f + 40.0f)) < 1e-3f, "in proportion to how far from its resting place it is");
    g.phase = 0;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.shift == 0.0f, "and not at all at rest");
    g.component = P4G_COMP_RESULT_LINES;
    g.phase = P4G_PHASE_ONE;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(fabsf(g.xf.shift + (640.0f / 3.0f + 40.0f)) < 1e-3f, "the lines come in from beyond the left edge");
    g.phase = 0;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(fabsf(g.xf.shift + 58.0f) < 1e-3f, "and rest beside the portrait");
    g.component = P4G_COMP_RESULT_COLUMN;
    p4g_layout_resolve(&g, 0.0004f, 1.75f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_LEFT && g.xf.shift == 0.0f, "the column hangs from the left edge and does not move");
    /* the Shuffle Time callbacks: the battle encounter cut-in centred and unclipped, the card screen's Decline / Start band hung from the right edge and clipped to the 4:3 canvas */
    g.screen = P4G_SCREEN_SHUFFLE;
    g.component = P4G_COMP_SHUFFLE_CUTIN;
    g.phase = 0;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_CENTER && g.xf.clip == 0 && g.xf.shift == 0.0f, "the battle encounter cut-in is centred and unclipped");
    g.component = P4G_COMP_SHUFFLE_BAND;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_RIGHT && g.xf.clip == 1 && g.xf.shift == 0.0f, "the shuffle card screen's Decline / Start band hangs from the right edge, clipped to the 4:3 canvas");
    g.component = P4G_COMP_SHUFFLE_BACKDROP;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_FILL && g.xf.clip == 0 && g.xf.extend == P4G_EDGE_BOTH && g.xf.extLo == 0.0004f && g.xf.extHi == 0.0004f, "the encounter cut-in's fan and bar strip are a fill that carries both outer boundaries to the target's edge");
    g.screen = P4G_SCREEN_TV_TUNNEL;
    g.component = P4G_COMP_TV_TUNNEL;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_FILL && g.xf.clip == 0 && g.xf.extend == P4G_EDGE_BOTH && g.xf.extLo == 0.0004f && g.xf.extHi == 0.0004f, "the TV entry tunnel is a full-picture fill that carries both outer boundaries to the target's edge");
    g.screen = P4G_SCREEN_SHUFFLE;
    g.component = P4G_COMP_SHUFFLE_NEWPERSONA;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_LEFT && g.xf.clip == 1 && g.xf.shift == 0.0f, "the new-Persona page's band hangs from the top-left corner, clipped to the 4:3 canvas");
    /* the party member's level-up page components (callback 00222d20, screen RESULT): the backdrop fills; logo and portrait hang from the right, panel from the left, clipped */
    g.screen = P4G_SCREEN_RESULT;
    g.component = P4G_COMP_LEVELUP_BACKDROP;
    g.phase = 0;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_FILL && g.xf.clip == 0 && g.xf.extend == P4G_EDGE_BOTH && g.xf.extLo == 0.0004f && g.xf.extHi == 0.0004f, "the level-up page's backdrop is a fill that carries both outer boundaries to the target's edge");
    g.component = P4G_COMP_LEVELUP_LOGO;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_RIGHT && g.xf.clip == 1 && g.xf.shift == 0.0f, "the level-up page's wedge and lettering hang from the right edge, clipped to the 4:3 canvas");
    g.component = P4G_COMP_LEVELUP_PORTRAIT;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_LEFT && g.xf.clip == 1 && g.xf.shift == 0.0f, "the level-up page's portrait reveal hangs from the left edge with the HP/SP panel, clipped to the 4:3 canvas (Yu stands beside the panel at 4:3)");
    g.component = P4G_COMP_LEVELUP_PANEL;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_LEFT && g.xf.clip == 1 && g.xf.shift == 0.0f, "the level-up page's panel hangs from the left edge, clipped to the 4:3 canvas");
    /* the Persona stat / level-up screen (callback 00119e10, screen PERSONA_LVUP): the red wedge fills; the lettering is centred unclipped */
    g.screen = P4G_SCREEN_PERSONA_LVUP;
    g.component = P4G_COMP_PERSONA_LVUP_WEDGE;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_FILL && g.xf.clip == 0 && g.xf.extend == P4G_EDGE_NONE && g.xf.shift == 0.0f, "the Persona level-up screen's red wedge fills the wide target");
    g.component = P4G_COMP_PERSONA_LVUP_LETTERING;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_CENTER && g.xf.clip == 0 && g.xf.shift == 0.0f, "the Persona level-up screen's LEVEL UP!! lettering is centred and unclipped");
    g.component = P4G_COMP_PERSONA_LVUP_PANEL;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_LEFT && g.xf.clip == 1 && g.xf.shift == 0.0f, "the Persona level-up screen's left panel (arcana plate, stats, skills and Next LV box) hangs from the left edge, clipped to the 4:3 canvas");
    g.component = P4G_COMP_PERSONA_LVUP_ART;
    g.phase = 0;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_LEFT && g.xf.clip == 0 && g.xf.shift == 0.0f, "the Persona level-up screen's Persona art and glow silhouette hang from the left edge with the panel, unclipped (the 4:3 composition is kept; its entrance needs the wide margins)");
    g.phase = P4G_PHASE_ONE;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(fabsf(g.xf.shift - (640.0f * (4.0f / 3.0f - 1.0f) + 40.0f)) < 1e-2f, "the Persona level-up screen's Persona art enters from beyond the right edge of the wide picture (its slide tween's phase carries it out by the extra width)");
    g.phase = 0;
    /* the memory-card screen (callback 002a6650): the circles and list centred unclipped; the screen-wide clears and bands a fill */
    g.screen = P4G_SCREEN_CARD;
    g.component = P4G_COMP_NONE;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_CENTER && g.xf.clip == 0 && g.xf.shift == 0.0f, "the memory-card screen's circles and list keep their centred 4:3 place, unclipped");
    g.component = P4G_COMP_CARD_FILL;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_FILL && g.xf.clip == 0 && g.xf.extend == P4G_EDGE_BOTH && g.xf.extLo == 0.0004f && g.xf.extHi == 0.0004f, "the memory-card screen's screen-wide clears are a fill that carries both outer boundaries to the target's edge");
    /* the date-change calendar (callbacks 00263cb0, 00266690, screen CALENDAR): the days keep their 4:3 scale centred and unclipped; the outro's fade fills the target */
    g.screen = P4G_SCREEN_CALENDAR;
    g.component = P4G_COMP_NONE;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_CENTER && g.xf.clip == 0 && g.xf.shift == 0.0f, "the date-change calendar's days keep their 4:3 place centred, unclipped (the days slide in from and run past the edges)");
    g.component = P4G_COMP_CALENDAR_FILL;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_FILL && g.xf.clip == 0 && g.xf.extend == P4G_EDGE_BOTH && g.xf.extLo == 0.0004f && g.xf.extHi == 0.0004f, "the date-change calendar's outro fade is a fill that carries both outer boundaries to the target's edge");
    /* the camp pages' backdrop (callback 0034b950), the title menu's closing photograph and the town map */
    g.screen = P4G_SCREEN_CAMP;
    g.component = P4G_COMP_CAMP_BACKDROP;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_FILL && g.xf.clip == 0 && g.xf.extend == P4G_EDGE_BOTH && g.xf.extLo == 0.0004f && g.xf.extHi == 0.0004f, "the camp pages' backdrop is a fill that carries both outer boundaries to the target's edge");
    g.screen = P4G_SCREEN_TITLE;
    g.component = P4G_COMP_TITLE_PHOTO;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_RIGHT && g.xf.clip == 1, "the title menu's closing photograph hangs from the right edge, clipped at the 4:3 canvas");
    g.screen = P4G_SCREEN_TOWNMAP;
    g.component = P4G_COMP_NONE;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_LEFT && g.xf.clip == 1, "the town map's interface hangs from the left edge, clipped at the 4:3 canvas");
    /* the battle command interface: the TV set (Golden's one frame), its screen-wide fills and the party portraits */
    g.screen = P4G_SCREEN_BTLUI;
    g.component = P4G_COMP_BTLUI_TV;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_TV && g.xf.clip == 1, "the battle TV set is Golden's one frame, clipped at the 4:3 canvas");
    g.component = P4G_COMP_BTLUI_FILL;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_FILL && g.xf.clip == 0 && g.xf.extend == P4G_EDGE_BOTH, "the battle screen-wide fills carry both outer boundaries to the target's edge");
    g.component = P4G_COMP_BTLUI_PARTY;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_PARTY && g.xf.clip == 1, "the battle party portraits hang from the right edge at Golden's size and spacing");
    /* the scene's additive effect layer (queue 00794ba0): the glow's mask and colour quad are one fill */
    g.screen = P4G_SCREEN_GLOW;
    g.component = P4G_COMP_GLOW_PAIR;
    p4g_layout_resolve(&g, 0.0004f, 4.0f / 3.0f);
    CHECK(g.xf.valid && g.xf.anchor == P4G_ANCHOR_FILL && g.xf.clip == 0 && g.xf.extend == P4G_EDGE_BOTH && g.xf.extLo == 0.0004f && g.xf.extHi == 0.0004f, "the glow pair is a fill that carries both outer boundaries to the target's edge");
    g.screen = P4G_SCREEN_NONE;
    g.component = P4G_COMP_NONE;
    p4g_layout_resolve(&g, 0.0004f, 1.0f);
    CHECK(!g.xf.valid, "a group no row names keeps the legacy rules (and a resolve clears a stale transform)");
    for (size_t i = 0; i < sizeof kP4LayoutRows / sizeof kP4LayoutRows[0]; i++) {
        CHECK(kP4LayoutRows[i].source != NULL && kP4LayoutRows[i].source[0] != '\0', "every row says where its numbers came from");
        for (size_t j = i + 1; j < sizeof kP4LayoutRows / sizeof kP4LayoutRows[0]; j++)
            CHECK(kP4LayoutRows[i].screen != kP4LayoutRows[j].screen || kP4LayoutRows[i].component != kP4LayoutRows[j].component, "one row per (screen, component)");
    }
}

int main(void)
{
    test_rows();
    test_table();
    test_fill_rule();
    test_radial_one_transform();
    test_radial_per_piece_offset();
    test_rigid_split();
    test_owners();
    if (failures != 0) return 1;
    printf("layout_group_test: ok\n");
    return 0;
}
