/* The widescreen layout table: where a drawing group (p4gl_layout_group.h) goes at a wide aspect, as plain numbers, one row per (screen, component).
 *
 * Persona 4 Golden's 16:9 screens are measured once (positions and sizes only, from the owner's captures; docs/platform/widescreen_anchors.md keeps the prose and the
 * measurements, E:/p4pc-out/Issue44Wide/ the pictures), and the measured numbers live here, like src/platform/golden/golden_camp_layout.c's. The row says what the group
 * does; nothing in it is derived from a draw's bounds, raster or position in the 4:3 canvas. It is resolved once, when the group's scope opens (p4g_layout_resolve), into the
 * P4GroupXform the group carries, and every draw of the group (a deferred one too) uses that transform: a piece of a group can no more take another piece's side than
 * a shared vertex of a fill can take another offset.
 *
 * A screen Golden has no capture of hangs from its authored edge (the edge the 4:3 game cuts or hugs it by) and is named in E:/p4pc-out/WideGroups2/NEEDS-GOLDEN.md until it is
 * measured: the `source` of such a row says "authored edge".
 *
 *   anchor  LEFT / RIGHT   the group keeps its 4:3 size and hangs from that edge of the wide picture (identity at 4:3)
 *           CENTER         the 4:3 picture's own place
 *           FILL           the whole target (a fade, a mesh, a backdrop)
 *   clip    1: clipped to the 4:3 canvas (the pieces the game cuts at the screen's edge), 0: not clipped
 *   extend  P4G_EDGE_*     the outer boundaries a FILL group carries out to the target's edge, once for the group (the sub-cell offset that covers the first native
 *                          column), so that the shared vertices and the sibling pieces of one fill stay one fill
 *
 * Header only: no GL and no guest memory, so the tests build it. */
#ifndef P4GL_LAYOUT_TABLE_H
#define P4GL_LAYOUT_TABLE_H

#include "p4gl_layout_group.h"

enum { P4G_ANCHOR_CENTER = 0, P4G_ANCHOR_LEFT, P4G_ANCHOR_RIGHT, P4G_ANCHOR_FILL };
enum { P4G_EDGE_NONE = 0, P4G_EDGE_LEFT = 1, P4G_EDGE_RIGHT = 2, P4G_EDGE_BOTH = 3 };

typedef struct P4LayoutRow {
    uint16_t screen, component;
    uint8_t anchor, clip, extend;
    const char *source; /* the capture and the measurement the numbers came from, or "authored edge" */
} P4LayoutRow;

static const P4LayoutRow kP4LayoutRows[] = {
    /* The enemy analysis cut-in (callbacks 00219790 and 0021a7b0): the panel and the shade bar hang from the left edge, the diamond with the enemy from the right edge, where the 4:3 game cuts them.
     * No Golden 16:9 capture of this screen exists: authored edge. */
    {P4G_SCREEN_ANALYSIS, P4G_COMP_ANALYSIS_INFO, P4G_ANCHOR_LEFT, 1, P4G_EDGE_NONE, "authored edge (the tab and the name plate start at x -10): no Golden capture"},
    {P4G_SCREEN_ANALYSIS, P4G_COMP_ANALYSIS_SHADE, P4G_ANCHOR_LEFT, 1, P4G_EDGE_NONE, "authored edge (the bar starts at x -10): no Golden capture"},
    {P4G_SCREEN_ANALYSIS, P4G_COMP_ANALYSIS_DIAMOND, P4G_ANCHOR_RIGHT, 1, P4G_EDGE_NONE, "authored edge (the diamond's right tip is cut by the screen at x 640): no Golden capture"},
    /* The scene-change fades (callback 001221a0, CalendarFade: the mode the phase reader reads decides the component): a flat alpha rectangle over the whole screen (modes 1 and 4), the
     * sine-eased horizontal wipe (mode 2: one 640 x 480 rectangle whose edge moves) and the radial mesh (mode 3: 36 abutting quads on a ring). Each covers the target whole: a fill whose both outer
     * boundaries are carried to the target's edge once, for every piece (the radial fade's quads around the top and the bottom have all their x inside the screen, and took the offset or not by it:
     * a dotted seam along the spokes, public issue 44). */
    {P4G_SCREEN_FADE, P4G_COMP_NONE, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "a fade whose state cannot be read is still a full-picture fill"},
    {P4G_SCREEN_FADE, P4G_COMP_FADE_FLAT, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "a full-picture fill: it spans the target at every aspect, no capture to measure"},
    {P4G_SCREEN_FADE, P4G_COMP_FADE_WIPE, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "a full-picture fill: it spans the target at every aspect, no capture to measure"},
    {P4G_SCREEN_FADE, P4G_COMP_FADE_RADIAL, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "a full-picture fill: it spans the target at every aspect, no capture to measure"},
    /* The scene's colour filter (queue 0x00794960): 8 x 7 cells of 80 x 64 that abut over the whole picture. One fill: one transform for all 56, both outer boundaries carried to the
     * target's edge (the first and the last column used to take the offset on their own account and left a sixth of a native cell between them and the six columns between). */
    {P4G_SCREEN_FILTER, P4G_COMP_FILTER_CELLS, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "a full-picture fill: it spans the target at every aspect, no capture to measure"},
};

static inline const P4LayoutRow *p4g_layout_row(unsigned screen, unsigned component)
{
    for (size_t i = 0; i < sizeof kP4LayoutRows / sizeof kP4LayoutRows[0]; i++)
        if (kP4LayoutRows[i].screen == screen && kP4LayoutRows[i].component == component) return &kP4LayoutRows[i];
    return NULL;
}

/* The group's transform, from its row (xf.valid stays 0 when no row names the group: the legacy rules decide). Called when the scope opens. `edgeExtend` is how far a boundary
 * a fill carries out is moved past the edge of the canvas map at this aspect (the sub-cell geometry offset that covers the first native column; 0 when none is wanted). */
static inline void p4g_layout_resolve(P4LayoutGroup *group, float edgeExtend)
{
    const P4LayoutRow *row = p4g_layout_row(group->screen, group->component);

    memset(&group->xf, 0, sizeof group->xf);
    if (row == NULL) return;
    group->xf.valid = 1;
    group->xf.anchor = row->anchor;
    group->xf.clip = row->clip;
    group->xf.extend = row->extend;
    group->xf.extLo = (row->extend & P4G_EDGE_LEFT) ? edgeExtend : 0.0f;
    group->xf.extHi = (row->extend & P4G_EDGE_RIGHT) ? edgeExtend : 0.0f;
}

/* How far (in the target's -1..1 width, to the right when positive) a 3D piece of the group moves so that the widened (Hor+) projection puts it where the group's 2D pieces are: the projection
 * narrows the retail frame's x by 1/ratio about the centre (a piece the game placed at NDC n stands at n / ratio), and a RIGHT group's 2D pieces hang from the right edge, which moves them
 * by 1 - 1/ratio (a LEFT group's by the same to the left). 0 at 4:3, for CENTER and FILL, and for a group no row names. ratio is p4gl_aspect_width(): 1 at 4:3. */
static inline float p4g_layout_anchor_ndc_shift(unsigned screen, unsigned component, float ratio)
{
    const P4LayoutRow *row = p4g_layout_row(screen, component);
    const float edge = ratio > 1.0f ? 1.0f - 1.0f / ratio : 0.0f;

    if (row == NULL) return 0.0f;
    return row->anchor == P4G_ANCHOR_RIGHT ? edge : row->anchor == P4G_ANCHOR_LEFT ? -edge : 0.0f;
}

#endif
