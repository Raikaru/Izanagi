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
 *           TV             Persona 4 Golden's battle TV frame: 629 canvas units wide at every aspect (its straight edges grown, its corner pieces unscaled), moved left to Golden's place at 16:9 and
 *                          clear of the party portraits (src/render/p4gl_im2d.c TV_* constants, the numbers of the Golden measurement)
 *           PARTY          the battle party portraits at Golden's size (1.3 x), hung from the right edge at Golden's pitch (PARTY_* constants), each piece placed from the portrait's own sprite state
 *   clip    1: clipped to the 4:3 canvas (the pieces the game cuts at the screen's edge), 0: not clipped
 *   extend  P4G_EDGE_*     the outer boundaries a FILL group carries out to the target's edge, once for the group (the sub-cell offset that covers the first native
 *                          column), so that the shared vertices and the sibling pieces of one fill stay one fill
 *   restX   canvas units   where the group rests, from its anchor (to the right when positive), at 16:9 and wider: 0 at 4:3 and in proportion to the extra width up to 16:9
 *                          (Golden's pictures put some pieces further in from the edge than the 4:3 game does); the group's own entrance tween (the phase the producer
 *                          reads from the game's state, P4G_PHASE_ONE at its start, 0 at rest) leads there from the anchor's own place
 *   enter   P4G_ENTER_*    the edge a sliding group comes in from beyond: at a wide aspect its start is moved out by the extra width (and a margin), in proportion to the
 *                          phase, so that it starts beyond the wide picture's edge and not inside it
 *
 * Header only: no GL and no guest memory, so the tests build it. */
#ifndef P4GL_LAYOUT_TABLE_H
#define P4GL_LAYOUT_TABLE_H

#include "p4gl_layout_group.h"

enum { P4G_ANCHOR_CENTER = 0, P4G_ANCHOR_LEFT, P4G_ANCHOR_RIGHT, P4G_ANCHOR_FILL, P4G_ANCHOR_TV, P4G_ANCHOR_PARTY };
enum { P4G_EDGE_NONE = 0, P4G_EDGE_LEFT = 1, P4G_EDGE_RIGHT = 2, P4G_EDGE_BOTH = 3 };

enum { P4G_ENTER_NONE = 0, P4G_ENTER_FROM_RIGHT, P4G_ENTER_FROM_LEFT };

typedef struct P4LayoutRow {
    uint16_t screen, component;
    uint8_t anchor, clip, extend;
    const char *source; /* the capture and the measurement the numbers came from, or "authored edge" */
    int16_t restX;      /* canvas units at 16:9 and wider, 0 at 4:3 (see above) */
    uint8_t enter;      /* P4G_ENTER_* */
} P4LayoutRow;

static const P4LayoutRow kP4LayoutRows[] = {
    /* The battle Result page (callback 0021fea0, btlResultSimpleDraw: one callback draws all of it; the producer's mirror rows open one scope per component). Persona 4 Golden's 16:9 Result
     * page (E:/p4pc-out/Issue44Wide/golden_result_169_owner.png, positions only): the EXP / MONEY / ITEM column's icons stand at 2 % to 9 % of the picture's width (canvas 17 to 77: their place
     * at the 4:3 game's left edge), Plv, the name and the word Result at 7 % to 43 % (canvas 60 to 367, their 4:3 place from the left edge), and the portrait's art at 63.7 % to 94.4 % with the
     * backdrop showing to its right. The PS2 portrait stands flush with the right edge (its art reaches canvas 641 at the 4:3 scale), so at 16:9 it rests 58 canvas units in from it: its art then spans
     * 64.7 % to 93.3 %, centred in Golden's band (the PS2 art is 2 % narrower than Golden's at the same height; 58 units puts both ends within 1.1 % of Golden's 63.7 % and 94.4 %), in proportion to the
     * extra width up to 16:9 and held beyond. The lettering comes in from beyond the right edge, the particles and thin lines from beyond the left: each starts beyond the wide picture. */
    {P4G_SCREEN_RESULT, P4G_COMP_RESULT_BACKGROUND, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "a full-picture cover: the page's first big rectangle in its own yellow hides the screen the page replaces, at every aspect (no capture to measure)", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_RESULT, P4G_COMP_RESULT_PANEL, P4G_ANCHOR_LEFT, 1, P4G_EDGE_NONE, "Golden 16:9 golden_result_169_owner.png: the column and the panel behind it hang from the left edge as in the 4:3 game", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_RESULT, P4G_COMP_RESULT_COLUMN, P4G_ANCHOR_LEFT, 1, P4G_EDGE_NONE, "Golden 16:9 golden_result_169_owner.png: icons at 2 % to 9 % of the width (canvas 17 to 77), the 4:3 place from the left edge", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_RESULT, P4G_COMP_RESULT_LETTERING, P4G_ANCHOR_LEFT, 0, P4G_EDGE_NONE, "Golden 16:9 golden_result_169_owner.png: Plv, the name and Result at 7 % to 43 % (canvas 60 to 367), the 4:3 place from the left edge; enters from beyond the right edge", 0, P4G_ENTER_FROM_RIGHT},
    {P4G_SCREEN_RESULT, P4G_COMP_RESULT_BACKDROP, P4G_ANCHOR_RIGHT, 1, P4G_EDGE_NONE, "authored edge (the shape and the strip are cut by the right edge of the 4:3 screen): Golden's backdrop is a different drawing, only the portrait's place is measured", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_RESULT, P4G_COMP_RESULT_PORTRAIT, P4G_ANCHOR_RIGHT, 0, P4G_EDGE_NONE, "Golden 16:9 golden_result_169_owner.png: the dark art spans 63.7 % to 94.4 % (centre 79 %): 58 canvas units in from the right edge at 16:9 (the PS2 art then spans 64.7 % to 93.3 %, centred in that band)", -58, P4G_ENTER_NONE},
    {P4G_SCREEN_RESULT, P4G_COMP_RESULT_LINES, P4G_ANCHOR_RIGHT, 0, P4G_EDGE_NONE, "Golden 16:9 golden_result_169_owner.png: the lines rest beside the portrait (the same 58 units in from the right edge); enter from beyond the left edge", -58, P4G_ENTER_FROM_LEFT},
    {P4G_SCREEN_RESULT, P4G_COMP_RESULT_MASK, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "a screen-wide depth mask: spans the target at every aspect, no capture to measure", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_RESULT, P4G_COMP_RESULT_BANNERS, P4G_ANCHOR_CENTER, 0, P4G_EDGE_NONE, "authored edge (the banners run past both edges of the 4:3 screen and keep the 4:3 place): no Golden capture", 0, P4G_ENTER_NONE},
    /* The enemy analysis cut-in (callbacks 00219790 and 0021a7b0): the panel and the shade bar hang from the left edge, the diamond with the enemy from the right edge, where the 4:3 game cuts them.
     * No Golden 16:9 capture of this screen exists: authored edge. */
    {P4G_SCREEN_ANALYSIS, P4G_COMP_ANALYSIS_INFO, P4G_ANCHOR_LEFT, 1, P4G_EDGE_NONE, "authored edge (the tab and the name plate start at x -10): no Golden capture", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_ANALYSIS, P4G_COMP_ANALYSIS_SHADE, P4G_ANCHOR_LEFT, 1, P4G_EDGE_NONE, "authored edge (the bar starts at x -10): no Golden capture", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_ANALYSIS, P4G_COMP_ANALYSIS_DIAMOND, P4G_ANCHOR_RIGHT, 1, P4G_EDGE_NONE, "authored edge (the diamond's right tip is cut by the screen at x 640): no Golden capture", 0, P4G_ENTER_NONE},
    /* The scene-change fades (callback 001221a0, CalendarFade: the mode the phase reader reads decides the component): a flat alpha rectangle over the whole screen (modes 1 and 4), the
     * sine-eased horizontal wipe (mode 2: one 640 x 480 rectangle whose edge moves) and the radial mesh (mode 3: 36 abutting quads on a ring). Each covers the target whole: a fill whose both outer
     * boundaries are carried to the target's edge once, for every piece (the radial fade's quads around the top and the bottom have all their x inside the screen, and took the offset or not by it:
     * a dotted seam along the spokes, public issue 44). */
    {P4G_SCREEN_FADE, P4G_COMP_NONE, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "a fade whose state cannot be read is still a full-picture fill", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_FADE, P4G_COMP_FADE_FLAT, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "a full-picture fill: it spans the target at every aspect, no capture to measure", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_FADE, P4G_COMP_FADE_WIPE, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "a full-picture fill: it spans the target at every aspect, no capture to measure", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_FADE, P4G_COMP_FADE_RADIAL, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "a full-picture fill: it spans the target at every aspect, no capture to measure", 0, P4G_ENTER_NONE},
    /* The scene's colour filter (queue 0x00794960): 8 x 7 cells of 80 x 64 that abut over the whole picture. One fill: one transform for all 56, both outer boundaries carried to the
     * target's edge (the first and the last column used to take the offset on their own account and left a sixth of a native cell between them and the six columns between). */
    {P4G_SCREEN_FILTER, P4G_COMP_FILTER_CELLS, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "a full-picture fill: it spans the target at every aspect, no capture to measure", 0, P4G_ENTER_NONE},
    /* The battle encounter cut-in (callback 00212270, btlEncounterDrawTransition): the fan and the horizontal bar strip are full-picture solids that reach both edges of the 4:3 screen
     * (the producer's own scope names them shuffle/backdrop; a fill at every aspect); the rotating bars and the two words are centred and unclipped (shuffle/cutin, below). No Golden 16:9
     * capture exists (authored edge: the whole shape shows). */
    {P4G_SCREEN_SHUFFLE, P4G_COMP_SHUFFLE_BACKDROP, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "authored edge (the fan and the bar strip span the 4:3 screen's width from edge to edge; a full-picture fill at every aspect): no Golden capture", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_SHUFFLE, P4G_COMP_SHUFFLE_CUTIN, P4G_ANCHOR_CENTER, 0, P4G_EDGE_NONE, "authored edge (the cut-in's bars run past the 4:3 canvas; unclipped, their whole shape shows): no Golden capture", 0, P4G_ENTER_NONE},
    /* The shuffle card screen's black Decline / Start band (callback 0038cd70, btlShuffleDrawCardForeground: the band, its button icons and its words, which slide in together from beyond the
     * screen's right edge): hangs from the right edge, clipped to the 4:3 canvas, as in the 4:3 game (centred and open, the icons showed inside the wide picture before the band had reached
     * them: public issue 44). Authored edge: Golden's card screen is a different drawing; no capture to measure. */
    {P4G_SCREEN_SHUFFLE, P4G_COMP_SHUFFLE_BAND, P4G_ANCHOR_RIGHT, 1, P4G_EDGE_NONE, "authored edge (the band is cut by the 4:3 screen's right edge and slides in from beyond it): no Golden capture", 0, P4G_ENTER_NONE},
    /* The TV entry tunnel (callback 00268230, cldDungeonInDrawFrame: rotating nested frames over solid backdrops): its quads run past the 4:3 canvas, so the sides used to show only the backdrop
     * colour, changing every frame. No Golden 16:9 capture exists (authored edge: the tunnel fills the picture). */
    {P4G_SCREEN_TV_TUNNEL, P4G_COMP_TV_TUNNEL, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "authored edge (the tunnel's nested frames run past the 4:3 canvas; a full-picture fill at every aspect): no Golden capture", 0, P4G_ENTER_NONE},
    /* The new-Persona page of the Shuffle Time (callback 003889b0, btlShuffleDrawViewForeground: the door to the Discard prompt when the stock is full): the black and red band with the words
     * Persona New, from the producer's own scope in btlShuffleDrawRoster, passes the top-left corner of the 4:3 screen; it hangs from that corner, clipped to the 4:3 canvas (public issue 44: it
     * ended in a vertical line at the canvas's left edge). The card and its name bar stay centred. Authored edge: no Golden 16:9 capture. */
    {P4G_SCREEN_SHUFFLE, P4G_COMP_SHUFFLE_NEWPERSONA, P4G_ANCHOR_LEFT, 1, P4G_EDGE_NONE, "authored edge (the band is cut by the 4:3 screen's top-left corner and slides in from beyond it): no Golden capture", 0, P4G_ENTER_NONE},
    /* The party member's level-up page (callback 00222d20, btlLogoDraw / btlLogoDrawTitle: one callback; the producer's own scopes in btlLogoDraw name each component, mirror rows in
     * config/mirror_fixes.txt). Persona 4 Golden has no 16:9 capture of it (authored edges): the decorative backdrop set fills the picture; the red wedge and band and the LEVEL UP!!
     * lettering hang from the right edge; the name plate, the bars, the numbers AND the portrait reveal (Yu stands beside the HP/SP panel and overlaps it: the 4:3 composition is kept)
     * hang from the left edge. */
    {P4G_SCREEN_RESULT, P4G_COMP_LEVELUP_BACKDROP, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "authored edge (the decorative backdrop set spans the 4:3 screen): no Golden capture", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_RESULT, P4G_COMP_LEVELUP_LOGO, P4G_ANCHOR_RIGHT, 1, P4G_EDGE_NONE, "authored edge (the red wedge and the LEVEL UP!! lettering are cut by the 4:3 screen's right edge): no Golden capture", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_RESULT, P4G_COMP_LEVELUP_PORTRAIT, P4G_ANCHOR_LEFT, 1, P4G_EDGE_NONE, "authored edge (the portrait reveal is composed with the HP/SP panel at the 4:3 screen's left edge: Yu stands beside it): no Golden capture", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_RESULT, P4G_COMP_LEVELUP_PANEL, P4G_ANCHOR_LEFT, 1, P4G_EDGE_NONE, "authored edge (the name plate and the bars hug the 4:3 screen's left edge): no Golden capture", 0, P4G_ENTER_NONE},
    /* The Persona stat / level-up screen (callback 00119e10, shdPersonaDrawPanels; the producer's own scopes in shdPersonaDrawSlidingPanels and shdPersonaDrawPanelsStep name the wedge, the
     * LEVEL UP!! lettering and the left panel, mirror rows in config/mirror_fixes.txt). The red wedge overhangs the 4:3 screen's right edge and fills the wide target; the lettering tiles, which
     * run past that edge, are centred and unclipped. The left panel (arcana plate and name, the "Next LV" row, the affinity icons and stat bars, the skill list and the Next LV box) hugs the
     * 4:3 screen's left edge and is cut by it, so it hangs from the left edge clipped to the 4:3 canvas (centred, it stood 12.5 % in from the wide picture's edge with background beside it);
     * the Persona art and its glow silhouette are composed with that panel (she stands beside it and overlaps its right part) and hang from the left edge with it, unclipped and
     * entering from beyond the wide picture's right edge (the art's own slide-in tween is the group's phase), so the entrance stays at the right edge as at 4:3. */
    {P4G_SCREEN_PERSONA_LVUP, P4G_COMP_PERSONA_LVUP_WEDGE, P4G_ANCHOR_FILL, 0, P4G_EDGE_NONE, "authored edge (the red wedge overhangs the 4:3 screen's right edge): no Golden capture", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_PERSONA_LVUP, P4G_COMP_PERSONA_LVUP_LETTERING, P4G_ANCHOR_CENTER, 0, P4G_EDGE_NONE, "authored edge (the LEVEL UP!! lettering runs past the 4:3 canvas's right edge): no Golden capture", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_PERSONA_LVUP, P4G_COMP_PERSONA_LVUP_PANEL, P4G_ANCHOR_LEFT, 1, P4G_EDGE_NONE, "authored edge (the arcana plate, stats, skill list and Next LV box hug and are cut by the 4:3 screen's left edge): no Golden capture", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_PERSONA_LVUP, P4G_COMP_PERSONA_LVUP_ART, P4G_ANCHOR_LEFT, 0, P4G_EDGE_NONE, "authored edge (the Persona art is composed with the left panel at rest and slides in from the screen's right edge: hung from the left edge with the panel, entering from beyond the wide picture's right edge): no Golden capture", 0, P4G_ENTER_FROM_RIGHT},
    /* The memory-card screen (callback 002a6650, mcDrawDispatch): its screen-wide solids (the 640 x 448 alpha clear and the 640-wide bands above and below the list) fill the wide target; the
     * circles, dials, card rows and text keep their centred 4:3 place, unclipped (they ran into the 4:3 clip before). Authored edge: no Golden 16:9 capture. */
    {P4G_SCREEN_CARD, P4G_COMP_NONE, P4G_ANCHOR_CENTER, 0, P4G_EDGE_NONE, "authored edge (the circles, dials, card rows and text keep their 4:3 place, unclipped): no Golden capture", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_CARD, P4G_COMP_CARD_FILL, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "authored edge (the screen-wide alpha clears and bands span the 4:3 screen): no Golden capture", 0, P4G_ENTER_NONE},
    /* The date-change calendar (callbacks 00263cb0 calDrawDayStripCallback and 00266690 cldDayChangeDrawFrame): the weekday row, the weather columns, the month outline and its
     * marker slide in from, and run past, the 4:3 screen's edges; at the wide target their 4:3 scale and centre are kept, unclipped, so the extra width shows the next days instead of a
     * cut at the 4:3 canvas. The day-strip outro's full-screen fade and exit rectangles (0,0)-(640,480) are named calendar/fill by a producer scope (mirror rows in
     * config/mirror_fixes.txt): they fill the wide target instead of ending at the 4:3 canvas. Authored edge: no Golden 16:9 capture. */
    {P4G_SCREEN_CALENDAR, P4G_COMP_NONE, P4G_ANCHOR_CENTER, 0, P4G_EDGE_NONE, "authored edge (the days slide in from, and run past, the 4:3 screen's edges; the extra width shows the next days instead of a cut at the 4:3 canvas): no Golden capture", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_CALENDAR, P4G_COMP_CALENDAR_FILL, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "authored edge (the day-strip outro's full-screen fade spans the 4:3 screen): no Golden capture", 0, P4G_ENTER_NONE},
    /* The camp menu's pages. Persona 4 Golden's 16:9 pages (E:/p4pc-out/GoldenWide/camp_cmp.png; docs/platform/widescreen_anchors.md "Camp menu pages"): the per-page backdrop fills the picture, its coloured stripes
     * stand at the picture's right edge; the PS2 backdrop is the nLine layer (nLineDrawOriginCallback, callback 0034b950: stripes, sheen and the screen-wide quads), which is one fill, so the stripes move out with
     * the quads they belong to. The pages' own pieces (lists, panels, portrait, flower) keep their 4:3 place; the art that runs past the 4:3 screen's right edge is still told apart by the per-draw rule (RULE_EDGE_ART). */
    {P4G_SCREEN_CAMP, P4G_COMP_CAMP_BACKDROP, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "Golden 16:9 camp pages: the per-page backdrop fills the picture (the stripes stand at its right edge)", 0, P4G_ENTER_NONE},
    /* The title menu's closing hallway photograph (a 512 x 512 photograph drawn over the whole 4:3 screen, its jagged mask in the backdrop's yellow): it hangs from the right edge, which it touches in the 4:3 screen, and the
     * backdrop's yellow fills the rest; the logo and the menu keep their 4:3 place (public issue 44). Authored edge: Golden's title is its own art. */
    {P4G_SCREEN_TITLE, P4G_COMP_TITLE_PHOTO, P4G_ANCHOR_RIGHT, 1, P4G_EDGE_NONE, "authored edge (the photograph touches the 4:3 screen's right edge; the backdrop's yellow fills the rest): Golden's title screen is its own art", 0, P4G_ENTER_NONE},
    /* The town map's interface (FldLmapUpdate: the corner marks of the ring around the preview photograph, the district list's slot backgrounds, markers, icons and panels, queued sprites). Persona 4 Golden's 16:9 town map
     * (docs/platform/widescreen_anchors.md "Town map"): the ring hangs from the left edge, its edge crossing the list rows at x 21 to 23 %, the district list at x 22.5 to 46 %; the PS2 interface hangs from the left edge of
     * its 4:3 screen, clipped there as the game does (the ring is cut by it). */
    {P4G_SCREEN_TOWNMAP, P4G_COMP_NONE, P4G_ANCHOR_LEFT, 1, P4G_EDGE_NONE, "Golden 16:9 town map: the preview ring and the district list hang from the left edge (list at 21 % to 47 %, as the PS2 frame)", 0, P4G_ENTER_NONE},
    /* The battle command interface (callbacks 0020b1a0, 0020b3a0, 0020b5b0, selection bar) and the party portraits (callback 002167f0). Persona 4 Golden's 16:9 battle (docs/platform/widescreen_anchors.md "Battle TV frame", "Battle
     * party portraits"): the TV frame is 629 canvas units wide (73.7 % of the picture), 10.5 % to 84.2 % of the width, its top 4 units higher than the PS2's; the party portraits are 1.3 to 1.5 x the PS2's art, slot pitch 102.7,
     * hung from the right edge. The TV set is one group (its frame outlines, backdrop disc and static tile grid, named by the producers' own scopes), the screen-wide fills and the help bar another; the wheel and its list
     * stay in the callbacks' own scope at the left edge. */
    {P4G_SCREEN_BTLUI, P4G_COMP_BTLUI_TV, P4G_ANCHOR_TV, 1, P4G_EDGE_NONE, "Golden 16:9 battle TV frame: 629 canvas units wide, 10.5 % to 84.2 % of the picture, top 4 units higher (TV_* constants)", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_BTLUI, P4G_COMP_BTLUI_FILL, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "the screen-wide fills and the help bar span the target at every aspect (Golden's frame shows its backdrop edge to edge)", 0, P4G_ENTER_NONE},
    {P4G_SCREEN_BTLUI, P4G_COMP_BTLUI_PARTY, P4G_ANCHOR_PARTY, 1, P4G_EDGE_NONE, "Golden 16:9 battle party portraits: 1.3 x the PS2 art, slot pitch 96.5 (Golden 102.7: the fourth circle stays above the help bar), right edge 4 units in (PARTY_* constants)", 0, P4G_ENTER_NONE},
    /* The scene's additive effect layer (queue 00794ba0: the blush glow of event 850:6 and the scene's other glows): a screen-wide effect the scene lays over the picture. The alpha-mask quad and the colour quad are one
     * glow: they fill the wide target together, both outer boundaries carried to its edge, one transform for both. No capture to measure (an effect, not interface). */
    {P4G_SCREEN_GLOW, P4G_COMP_GLOW_PAIR, P4G_ANCHOR_FILL, 0, P4G_EDGE_BOTH, "a screen-wide scene effect: the mask and the colour quad of a glow span the target at every aspect, one transform (no capture to measure)", 0, P4G_ENTER_NONE},
};

static inline const P4LayoutRow *p4g_layout_row(unsigned screen, unsigned component)
{
    for (size_t i = 0; i < sizeof kP4LayoutRows / sizeof kP4LayoutRows[0]; i++)
        if (kP4LayoutRows[i].screen == screen && kP4LayoutRows[i].component == component) return &kP4LayoutRows[i];
    return NULL;
}

/* The group's transform, from its row (xf.valid stays 0 when no row names the group: the legacy rules decide). Called when the scope opens. `edgeExtend` is how far a boundary
 * a fill carries out is moved past the edge of the canvas map at this aspect (the sub-cell geometry offset that covers the first native column; 0 when none is wanted). */
static inline void p4g_layout_resolve(P4LayoutGroup *group, float edgeExtend, float ratio)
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
    if (ratio > 1.0f) {
        /* ratio is p4gl_aspect_width(): 1 at 4:3. The extra canvas width of a picture `ratio` times as wide as 4:3 is 640 * (ratio - 1) units; 16:9 (ratio 4/3) has 213 and is where the rest offset is whole. */
        const float extra = 640.0f * (ratio - 1.0f) + 40.0f; /* a piece that slides in from beyond the edge starts this much further out */
        const float t = (ratio - 1.0f) * 3.0f > 1.0f ? 1.0f : (ratio - 1.0f) * 3.0f;
        const float left = (float)(group->phase > P4G_PHASE_ONE ? P4G_PHASE_ONE : group->phase) * (1.0f / (float)P4G_PHASE_ONE); /* how much of the entrance is still to come: 1 at its start, 0 at rest */

        group->xf.shift = (float)row->restX * t * (1.0f - left);
        if (row->enter == P4G_ENTER_FROM_RIGHT) group->xf.shift += extra * left;
        if (row->enter == P4G_ENTER_FROM_LEFT) group->xf.shift -= extra * left;
    }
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
