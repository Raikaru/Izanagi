# Video and presentation

[Platform index](../platform.md) · [INI persistence](settings.md) · [Renderer](../renderer_port.md)

## Settings

Defaults below are desktop defaults; Android/iOS use fullscreen and 4:3 fitting.
Environment overrides take precedence over the INI file.

- `video.fullscreen` / `P4PC_FULLSCREEN`: default 0 (mobile 1), borderless fullscreen.
  F11 or Alt+Enter toggles it during ordinary player input.
- `video.width`, `video.height` / `P4PC_WINDOW_W`, `P4PC_WINDOW_H`: default 640, 448;
  the resizable window's dimensions when not fullscreen.
- `video.resolution` / `P4PC_RESOLUTION`: accepts `native`, `native:N` (native, at most N
  times the original; N from 1 to 8), `WxH` (each dimension 1..16384, also subject to GPU
  limits), or `scale:N` (N from 1 to 8). Left out, a player run draws at `native:3` on a
  computer and `native:2` on a phone; a test or harness run at `scale:1`
  ([default resolution](#default-resolution)).
- `video.aspect` / `P4PC_ASPECT`: default `4:3`; `16:9` gives a horizontal-plus camera
  view with an unstretched interface, and `auto` follows drawable aspect, including ultrawide.
  Any other `N:M` is a fixed aspect of that ratio (`21:9`, `16:10`, `32:9`, `2.39:1`; decimals allowed,
  between `1:2` and `8:1`); `12:9` and `32:18` are the 4:3 and 16:9 modes. An unknown value
  (`21/9`, `wide`) is reported on stderr and stays `4:3`.
  Aspect and physical resolution are independent policies.
- `video.cutscene_fov` / `P4PC_CUTSCENE_FOV`: default `matched`; only matters with a wide `video.aspect`. Event scenes (cutscenes,
  the cameras of `MT_Scene_UpdateCameraResource`) were staged for a 4:3 frame: the game parks characters just outside it, and a
  wider camera shows them walking in place: a character (an NPC or party member model, never the scenery's animated models such as the school route's road) outside the 4:3 view of an event camera that has not moved for a moment while its pose swings like a walk
  is not drawn until it moves (`P4PC_PARK=0` draws it; `P4PC_PARK_LOG=1` logs the test; Daisuke at the Okina mall, event 850:6). `matched` frames those scenes as PCSX2's widescreen patch does (its "zoom fix"
  divides the event camera's field of view by 1.2578125 at 16:9: the sides show the 4:3 picture's width plus about 4 %, the top
  and bottom are cropped). The factor is derived from the aspect so the width shown stays that of the 16:9 patch: the vertical
  view is `tan(fov/2 / 1.2578125) * (16/9) / aspect` (never wider than the scene's own), so 16:10 crops less, 21:9 and 32:9 crop
  more. `wide` keeps the full wide view for event scenes too. Field and battle cameras are never affected.
- `video.event_shots` / `P4PC_EVENT_SHOTS`: default `safe`; only matters with a wide `video.aspect`. `safe`: a shot of an event that is not in the certified list is drawn as the original 4:3 picture with
  opaque black side mattes; `wide`: every event shot is drawn wide (the pre-matte behaviour, framed by `video.cutscene_fov`). The Config row **Event shots** (player runs) flips it. See [Event shots](#event-shots).
- `video.dynamic` / `P4PC_DYNRES` (dynamic resolution) no longer exist: the render scale is always the one `video.resolution` names. A `dynamic` line left in an older `p4pc.ini` is ignored.
- `video.feedback` / `P4PC_FEEDBACK`: default `native`. At an enhanced resolution (anything above the native sample grid: `scale:2` and up, `native:N`) the
  previous-frame copy that the afterimage and haze effects blend in, and that the blur effects read, is kept at the native sample grid (640x448, 853x448 at 16:9) by a LINEAR
  reduction, and the draws that read it sample it stretched, as the PS2 did with its 640x448 frame; `full` keeps the copy at the render resolution. The picture is the same
  with the afterimage and haze edges a little softer (Galaxy S20+ at `scale:2`, the Shopping District and Yukiko's Castle: against `full`, 1 to 3% of the pixels differ by more than 2 of 255,
  at most 58 at a haze edge), and the whole-target copy and the full-screen blended draws read a fraction of the memory (the copy at 4x is 1/16 of the pixels). `scale:1` is unaffected (the copy is the frame itself). Recorded as a divergence from "scaled modes are the original picture at N times".
- `video.hud_filter` / `P4PC_HUD_FILTER`: `pixel`, `smooth` or `sharp`. Left out, a player run uses `sharp` and a test or harness run `pixel` (the gates' baseline). How the
  interface is drawn above the native sample grid ([HUD filter](#hud-filter)); no effect at the original size (`native:1`, `scale:1`). The Config row **HUD filter** (player runs) cycles the three and applies at once.
- `video.movie_fit` / `P4PC_MOVIE_FIT`: default `bars`, retaining the original movie
  picture and bars. `zoom` fills the selected aspect uniformly with centred cropping
  (top/bottom for a wider target); `stretch` fills non-uniformly; `fill` draws the whole
  picture as `bars` does over a dimmed, blurred copy of itself that covers the bars, so
  nothing is cropped (the burned-in subtitles of an undubbed movie stay whole); `crop`
  cuts only the movie's own black letterbox bars inside the 640x448 picture, scales the
  content to the screen height and fills the remaining sides with the dimmed, blurred
  picture (see [Movie fit: crop](#movie-fit-crop)). The native Config
  **Movie fit** row (bars, zoom, stretch, fill, crop) applies immediately, independently of
  the camera/aspect setting.
- `video.movie_filter` / `P4PC_MOVIE_FILTER`: `pixel`, `smooth` or `cubic`. Left out, a player run uses `smooth` and a test or harness run
  `pixel` (the gates' baseline). How a movie is drawn above the native sample grid ([Movie filter](#movie-filter)); no effect at the original size
  (`native:1`, `scale:1`, `bars`). The Config row **Movie filter** (player runs) cycles the three and applies at once.
- `video.fit` / `P4PC_PRESENT_FIT`: desktop default `stretch`, mobile `4:3`.
  `4:3` adds bars; `integer` fits the largest whole multiple of 640x480 with bars.
- `video.present` / `P4PC_PRESENT`: default `auto`. `blit` renders offscreen and fits to
  the drawable; `direct` draws into the window; `auto` selects the required path.
- `video.framerate` / `P4PC_FRAMERATE`: default 60 in a player run, 30 in every other run; 30 to 144. Above 30 the parts of the game that run on delta time (the field's free roam so far, [delta time](delta_time.md)) update at this rate, the rest stays at the PS2's 30; at 30 nothing changes.
- `video.vsync` / `P4PC_VSYNC`: `on`, `off`, or default `auto` (on unless the display is
  known to run below 59 Hz). See pacing below.

A test or harness run with no file/environment override leaves the 640x448 window and
target drawn directly at `scale:1`, the baseline the gates measure. Native/exact resolution,
scale above one, nondefault aspect, a larger window or fullscreen selects offscreen/blit
presentation (a player's default `native:N` therefore draws offscreen and fits).
An incompatible `present=direct` is overridden with a diagnostic. The game retains
640x448 main virtual coordinates. Widescreen presentation preserves camera aspect,
rather than stretching its interface.

## Widescreen layouts

The interface keeps its 640x448 coordinates, so at a wider aspect each 2D draw is placed by a layout (`src/render/p4gl_im2d.c`),
chosen from the ordering-table queue or node callback that issues it: `CENTER` (4:3 scale, centred, clipped to the 4:3 canvas),
`LEFT` / `RIGHT` (edge-anchored, clipped to the 4:3 canvas), `FILL` (stretched over the whole target: fades, noise, fog, frame
copies), `ZOOM` (covers the target uniformly), `OPEN` (the 4:3 scale and centre, but not clipped to the canvas, for decoration
and list animations that run past the original edges) and `TV` (the battle TV frame: `CENTER`, moved left to where Persona 4 Golden puts it at 16:9) and `PARTY` (the battle party portraits: hung from the right edge like `RIGHT`, drawn at Golden's size) and `BOX` (the conversation window: centred at the 4:3 scale, unclipped, its ends stretched to the edges of the screen). A solid rectangle that spans 640 pixels is a fade or a letterbox bar
and always fills.

Some producers draw a full-screen effect and ordinary interface from one callback, so their scope cannot tell them apart.
`p4gl_layout_element()` then looks at the draw itself (raster size, size and position of the quad; it refines the default `CENTER` scope and, for the battle rows, the `LEFT` scope); each row of its table
names the callback and the screen it was found on:

| Callback | Screen | Rule |
|---|---|---|
| `00268230` (`cldDungeonInDrawFrame`) | TV entry tunnel | the drawing group `tv_tunnel/tvtunnel` of the layout table: `FILL`, both outer boundaries carried to the target's edge (the sides used to show only the backdrop colour, changing every frame) |
| `002a6650` (`mcDrawDispatch`, queue `00796370`) | memory-card screen | two drawing groups of the layout table: `card/fill` (the producer's own scopes in `mcSetSkyRenderState`, `mcDrawFadedColor`, `mcAnimateTransition` and around the 0x22 dark header-band sprite, mirror rows in `config/mirror_fixes.txt`: the 640x448 stencil clear, the 640-wide bands above and below the list and the selected-row header band) `FILL`, so the clears span the wide target and the margins never keep the stencil of the rows drawn before (a circle's colour showed there as blocks); `card/-` (everything else: circles, dials, card rows and text) centred, unclipped (they ran into the 4:3 clip) |
| `00283490` | weather-forecast window | 126-pixel noise tiles of a 128x128 texture `FILL`; the 256x256 ring sprite at the top-left corner `LEFT` |
| `00263cb0`, `00266690` (`calDrawDayStripCallback`, `cldDayChangeDrawFrame`) | date-change calendar, its weekday row and month outline | two drawing groups of the layout table: `calendar/-` `CENTER`, unclipped, for both callbacks (the days slide in from, and run past, the screen edges; the extra width shows the next days instead of a cut at the 4:3 canvas); `calendar/fill` `FILL`, both outer boundaries carried to the target's edge, for the day-strip outro's full-screen fade and exit rectangles (producer scope in `calDrawDayStripCallback`, mirror rows in `config/mirror_fixes.txt`) |
| `00796460` (queue) | conversation bust (Igor, party members, ...) | the 511-pixel-wide bust `RIGHT` (`LEFT` when it is centred left of the middle): the 4:3 game cuts it at the edge of the screen, so it hangs from the edge it is cut by instead of ending in the middle of the picture. The same sprite callback draws the shops' rotating chain (a stack of 254 x 509 sprites) in the scene queues (retail layers 0 to 0x49, behind the interface): a draw of a scene queue is never a bust, it stays centred (it flipped between the right and the left edge from frame to frame and took the conversation window's left end with it, public issue 44, Daidara's shop) |
| `0025ec10` | Velvet Room Fusion Forecast | the 512-pixel bust texture (Margaret) `RIGHT`/`LEFT` as the conversation bust; the room's frame, gears and banner stay centred |
| `0045e310` | conversation window (name tab and dark box, two ordering-table layers around the bust) | `BOX`: the 4:3 game draws it from the left of the screen to past the right edge (x 37 to 737), under the bust's lower half; the part past x 500 moves right by the width the screen has beyond the 4:3 canvas (the retail edge, x 640, lands on the screen's edge) and the left end (x 37) moves left to stand 20 canvas units (Persona 4 Golden's 2.4 % of the 16:9 picture's width) from the screen's left edge, with the bust on either side. The text and the name (the glyph callback `0027b5a0` in the layer after the window's, queue `007964c0`, in a flip with a window) hang from the left edge: Golden's text starts at 6 % of the width. The button prompt (the 28-pixel ring, the sprite callback `0025ec10` of the layer after the window, queue `00796490`, at canvas x 592 to 620) is `PROMPT`: shifted rigidly by what the window's right part moves at its place (0.757 of the width beyond the 4:3 canvas), so it stays round and lands at 93.0 % of a 16:9 picture (centre x 793 of 853), Golden's 93 %; the same sprite callback's other draws stay where they were |
| `0045e310` (panel ending short of x 650), `0025ec10` (its layer) | choice list (Go outside / Where will you go?, Yes / No) | the dark panel (starts at the screen's left edge, x -5, and ends at x 443..599; the conversation window ends at x 737) `LEFT`, and the bars and text of its layer's sprite callback with it: Golden's list panel runs from x 0 to 55 % of the picture (at the 4:3 place it stood 12.5 % in) |
| `002167f0` (queue) | battle party portraits (head, gauge bars, HP/SP digits, the spinning COMMAND lettering) | the drawing group `btlui/party` of the layout table (a callback row), anchor `PARTY`: hung from the right edge like `RIGHT`, and every vertex is moved 1.3 times as large (Golden's art is 1.3 to 1.5 times the PS2's) and lower, so that the circle the COMMAND lettering spins on (radius 54 around the portrait, 4 canvas units from the right edge, 6 below the top) stays on the screen at every angle; the members are 96.5 canvas units apart (retail 85, Golden 102.7), each draw belonging to the slot its centre lies in, and all four members' circles end above the bottom of the screen. Rush (the auto-battle) draws the same pieces 1.25 times larger and 105 units apart, and the game blends the menu's geometry and Rush's over six frames when a member is chosen or let go, so the layout does not guess the geometry from a draw's box (a gauge bar that is short because the member is hurt, or a piece in a blend, was taken for the other geometry and drawn away from its portrait: public issue 12, Kanji's HP bar, the party's SP bars and the COMMAND lettering): it reads the portrait's sprite state the game has set (origin and factor of the sprite rectangle, the node's callback data minus 0x80c) and puts every point where the menu's geometry draws it, at every stage of the blend and while the portrait slides in; the party's rows are found from the origin |
| `0020b1a0`..`0020b5b0` (`btlPanelDrawFrame`, `btlPanelDrawBackdropGrid`, `btlPanelDrawSkyFrame`, `btlSelectionDrawBar`) | battle command interface (scope `LEFT`) | two drawing groups of the layout table, named by the producers' own scopes (mirror rows in `config/mirror_fixes.txt`): the TV set (`btlui/tv`: the frame outlines of `btlPanelDrawOutlineFill`, the backdrop disc of `btlPanelDrawCircle` and the 3 x 5 grid of static tiles of `btlPanelDrawSpriteGrid`) is one frame `TV`, as wide as Persona 4 Golden's (629 canvas units, 73.7 % of a 16:9 picture, at every aspect: the straight edges are 54 units longer than the retail frame's and its top 4 units higher, the corner pieces and the side edges' slant keep their size), centred, and at 16:9 moved left to Golden's place (10.5 % to 84.2 % of the picture, outside the party portraits; 21:9 and wider stay centred); the 3D scene shows around it. The screen-wide fills (`btlui/fill`: the backdrop's darkening rectangle, the screen colour, the selection's help bar) `FILL`, both outer boundaries carried to the target's edge. Nothing is told apart by its size any more (the old rules took a 128-pixel list icon for a static tile and a 300-pixel-high list bar for the frame); the command wheel and its text stay `LEFT`, over the frame's lower-left corner. In the retail frame the portraits sit inside the frame. |
| `0021a7b0`, `00219790` | enemy analysis cut-in (layout table rows `analysis/info`, `analysis/shade`, `analysis/diamond`) | the panel (callback `00219790`, `btlPanelAnimate`: the class tab, the name, HP and SP, the affinity row, the skill grid) is one group, every draw of it `LEFT`; the diamond with the enemy (callback `0021a7b0`) `RIGHT`, its shade bar `LEFT` (the 4:3 game cuts the diamond at the right edge of the screen; centred it was cut in the middle of the wide picture). The diamond's callback draws two components, so the producer names them: the mirror rows of `datCalc_inferred_0021a7b0.c` open a group scope (`p4gl_group_begin`) around the shade bar and around the diamond's rotating quad and outline; no per-draw rule decides any of it any more The panel was once sorted by the middle of each draw, which tore a long name in two ("Monopolizing Cupi" at the left, the "d" far to the right) and left the skill grid's right column and end caps at their 4:3 place (public issue 44); the `analysis` effect gate holds the last letter of that name at its 4:3 place. No Persona 4 Golden 16:9 capture of this screen exists yet to measure it against |
| `001265a0` (`titleDrawTaskView`, queue `00795e60`) | title menu (Load game, New game, Config) | the closing hallway photograph (one six-vertex polygon of a 512 x 512 raster over the whole 4:3 screen, its jagged mask in the backdrop's yellow) is the drawing group `title/photo` of the layout table, `RIGHT` clipped to the 4:3 canvas (producer scope around its `titleVisualSubmitSprite`, a mirror row in `config/mirror_fixes.txt`): it touches the right edge in the 4:3 screen, so it hangs from it and the backdrop's yellow fills the rest; the "Press any button" screen draws the photograph with the cover layout and was already wide, the menu's was cut at the 4:3 canvas and left a vertical edge in the middle of the picture (public issue 44). The logo and the menu keep their 4:3 place |
| `0025ec10`, `0025ec50` (queue `00795e60`), queued by `FldLmapUpdate` | town map (Go into town) | the drawing group `townmap` of the layout table, `LEFT` clipped to the 4:3 canvas: the whole draw block of `FldLmapUpdate` (corner marks of the ring around the preview photograph, slot rows, markers, icons and panels) is one producer scope (mirror rows in `config/mirror_fixes.txt`), and the queued sprites carry its group to the shared sprite callbacks: `PrimAppendNode` stamps every node it queues with the drawing group of the scope it is called in (`p4gl_group_stamp`, kept in the node's spare word `OtPrimitiveNode::reserved28[0]` (`reserved1A` holds the model walker's draw-skip flags); a mirror row in `config/mirror_fixes.txt`) and the node's begin (`p4gl_layout_node_begin`) resumes that group around its draws, so a node belongs to the screen that queued it and not to whatever the shared callback draws in the same layer (the sprite flush, the primitive batch, the glyph flush). The ring is cut by the left edge of the 4:3 screen and the list of districts hangs from it, so centred they stood in the middle of the wide picture with the ring cut at the 4:3 canvas (public issue 44: the map interface on the left). The map photograph itself is a frame-sized raster and fills the target; the callbacks also draw the Velvet Room's forecast bust (see above), which stays in the legacy rules |
| `0034b950` (`nLineDrawOriginCallback`, backdrop), `0012cd90` (`cmpMainUpdateMenus`, everything the pages draw) | camp menu pages (queues `00795f80`, `00795fb0`) | the backdrop is the drawing group `camp/backdrop` of the layout table: `FILL`, both outer boundaries carried to the target's edge, for the whole nLine layer (its screen-wide quads and its stripes and sheen are one backdrop, so the stripes move out with the quads they belong to; the Status page's quad runs from x -4 to 636, so centred it left the margins with the field's wall colour and the weather HUD over it, public issue 44). The Social Link page's portrait (256x512 and its silhouette) and its rotating flower (512x256 and its shadow), sprites 100 to 400 pixels wide that run past x 640, are still told apart by the per-draw rule (`OPEN`: kept beside the list, the title and the stripes, not cut at the 4:3 canvas; the flower turned inside the cut on the detail pages too); a group for the whole page would lose the pages' screen-wide lines (a 640-wide solid fills the target through the generic rule only outside a group), so the page's art waits for its producers to be named. The list, the title, the bars and the prompts stay centred |
| `00119e10` (`shdPersonaDrawPanels`, queue `00795f20`) | Persona stat / level-up screen | four drawing groups of the layout table, named by the producer's own scopes in `shdPersonaDrawSlidingPanels` and `shdPersonaDrawPanelsStep` (mirror rows in `config/mirror_fixes.txt`): `persona_lvup/wedge` (the red overhang triangle) `FILL`, so it reaches the edge of the wide screen instead of ending in a vertical line at the canvas; `persona_lvup/lettering` (the LEVEL UP!! 256 and 128-pixel glyph tiles, which run past x 640) `CENTER`, unclipped, so the line goes on into the wide picture as one piece instead of ending at the 4:3 canvas; `persona_lvup/panel` (the arcana plate and name, the "Next LV" row, the affinity icons and stat bars, the skill list and the Next LV box, which hug and are cut by the 4:3 screen's left edge) `LEFT`, clipped to the 4:3 canvas, so the whole panel hangs from the left edge instead of standing 12.5 % in with background beside it; `persona_lvup/art` (the Persona art's 256 x 512 strips of `shdPersonaDrawSineQuad`, its glow silhouette of `shdDrawColourQuad` and gauge bar: at 4:3 she stands beside the panel and overlaps its right part) `LEFT`, unclipped, hanging from the left edge with the panel at rest and entering from beyond the wide picture's right edge (its own slide-in tween, `p4gl_slide_phase`, is the group's phase), so the entrance stays at the right edge as at 4:3 and the 4:3 composition is kept; the small corner triangles stay centred (public issue 44) |
| `00212270` (`btlEncounterDrawTransition`) | battle encounter cut-in (the rotating fan, the horizontal bar strips and the two words) | two drawing groups of the layout table: the fan and the bar strips (full-width solids) `shuffle/backdrop` `FILL`, both outer boundaries carried to the target's edge; the rotating bars and the two words `shuffle/cutin` `CENTER`, unclipped (the bars run past the original screen edges; the whole shape shows) |
| `0038cd70` (`btlShuffleDrawCardForeground`) | shuffle card screen's Decline / Start band (the black band, its button icons and its words slide in together from beyond the right edge) | the drawing group `shuffle/band` of the layout table: `RIGHT`, clipped to the 4:3 canvas (it hangs from the right edge as in the 4:3 game; centred and open, the icons showed inside the wide picture before the band had reached them: public issue 44) |
| `0021fea0` (queue `00795f20`, `btlResultSimpleDraw`) | battle Result page (EXP / MONEY / ITEM, the word Result, the portrait) | a set of drawing groups of the layout table, not per-draw rules: the producer's mirror rows (`config/mirror_fixes.txt`, unit `src/Battle/btlResultSimple.c`) open one `p4gl_group_begin` scope per component and the table hangs each from its edge. `result/panel` (the yellow panel) and `result/column` (the EXP / MONEY / ITEM icons, labels, values and item rows) `LEFT`; `result/lettering` (Plv, the level, the name, the word Result) `LEFT`, unclipped, coming in from beyond the right edge; `result/background` (the first big rotated rectangle, in the page's own yellow: it covers the screen the page replaces) `FILL`, so no margin of a 21:9 picture shows the scene behind the page; `result/backdrop` (the orange rotated rectangle and the strip at the right edge) `RIGHT`; `result/portrait` (the portrait and the rectangle that hides the lettering behind it) `RIGHT`, unclipped, at rest where Persona 4 Golden's 16:9 Result page puts it (Golden's dark art spans 63.7 % to 94.4 % of the picture, the PS2's was flush with the right edge): 58 canvas units in from the right edge at 16:9 (the PS2 art then spans 64.7 % to 93.3 %, centred in Golden's band; the row's `restX`, in proportion to the extra width below 16:9, constant above); `result/lines` (the five particles and the thin lines) `RIGHT`, unclipped, in from beyond the left edge to rest beside the portrait; `result/mask` (the screen-wide depth mask) `FILL`; `result/banners` (the flag-4 pulse banners) `CENTER`, unclipped. The phase of a sliding component is how far the game's own entrance tween (the `animation[]` records of the page's work, `p4gl_anim_remaining`) still has to go: the group's shift is `restX * (1 - phase)` plus, for a row that enters from beyond an edge, `640 * (ratio - 1) + 40` canvas units times the phase, the same for every draw of the group, so a word's tiles cannot tear apart (public issue 44) |
| `00222d20` (`btlLogoDraw`, queue `00795f20`) | party member's level-up page (HP / SP, the portrait, LEVEL UP!!) | four drawing groups of the layout table, named by the producer's own scopes in `btlLogoDraw` (mirror rows in `config/mirror_fixes.txt`): `levelup_backdrop` (the decorative line set: the yellow background and the coloured stripes) `FILL`; `levelup_logo` (the red wedge and band triangles and the LEVEL UP!! lettering sprites) `RIGHT`, clipped to the 4:3 canvas; `levelup_panel` (the name plate, bars, numbers and text of `sflDataDrawEntry`) and `levelup_portrait` (the 256 x 512 portrait reveal of `datScreenWipeDraw` and its overlay: Yu stands beside and overlaps the HP/SP panel at 4:3) `LEFT`, clipped, so the portrait keeps its 4:3 composition with the panel (public issue 44: the red wedge ended in a vertical line at the 4:3 canvas's right edge) |
| `003889b0` (`btlShuffleDrawViewForeground`) | new-Persona page of the Shuffle Time (Persona New, with the Discard prompt when the stock is full) | the drawing group `shuffle/newpersona` of the layout table: the black and red band with the words Persona New (from the producer's scope in `btlShuffleDrawRoster`, mirror rows in `config/mirror_fixes.txt`) hangs from the top-left corner, clipped to the 4:3 canvas (public issue 44: it ended in a vertical line at the canvas's left edge); the card and its name bar stay centred |

The All-Out Attack cut-in's panels (queue `00795050`, a screen model) are covered over the wide picture and their faces keep their size and place by inverting the cover in texture space (`model_portrait_uv`). The faces scroll in their panels by the material's UV transform (RpMatFX), which the normal vertex path applies before anything else; the widened path left it out, so a face stood still where the 4:3 face drifted, and the glasses glint (a 3D mesh, which does move) left its lens by the distance the face had drifted (public issue 44: at 16:9 the face stood 15 to 21 pixels of 896 from where the 4:3 face drifted to over eight flips). The transform now comes first in both paths, on the GPU and in the fit.

The anchors that decide where each screen's pieces sit at 16:9 (measured from retail Persona 4 Golden, numbers only) are tabulated per screen in `widescreen_anchors.md` (a private development table: it is not part of the public tree).

`P4PC_LAYOUT_LOG=<flip>` prints every draw of that presented frame (the raster size is added), and `P4PC_LAYOUT_FORCE=<hex key>=<LAYOUT>[,...]` (diagnostic) gives the draws of a queue/callback a layout to try without rebuilding.
`P4PC_LAYOUT_LOG=1` prints, once per distinct combination, the queue/callback (and its parents), the layout chosen, whether it
is clipped, textured or solid, and the draw's bounding box: `p4gl: layoutlog flip 2195 key 00283490 <00796490 layout LEFT clip 1
textured bbox (-75,-119)-(215,171) x4`. A draw that is `CENTER` with `clip 1` and a box past 0..640 (or a full-width textured
box) is the signature of an effect cut off at the 4:3 edge. Capture it at 16:9 with `P4PC_CAPTURE_WINDOW=1` and add a row.
`tests/widescreen_effect_gate.sh` holds the screens above: it measures the side margins of the retained window capture
(noise present, ring in the left margin, circles in the margins, no flat margin in the tunnel; `camp-status`: the Status page's margins are the page's yellow; `camp-slink`: the Social Link page's flower and portrait run past the 4:3 canvas's right edge; `title-menu`: the title menu's photograph reaches the right margin; `town-map`: the map's ring reaches the left edge).

### Drawing groups

A layout that is decided per piece (the raster, the bounds, the middle of a draw: `p4gl_layout_element`) cannot know that the 18 glyphs of an enemy's name, its plate and its skill grid are one panel, or
that the 36 quads of a radial fade are one fill. A **drawing group** is the unit a layout is decided for: the pieces one producer draws for one thing on screen, which move together or not at all
(`src/render/p4gl_layout_group.h`). A group is named at submission and carried to every draw it makes:

| field | what it is |
|---|---|
| screen | the screen or task (`P4G_SCREEN_*`: fade, analysis, result, glow); 0 for a producer no table row names |
| component | the named part of the screen (`P4G_COMP_*`: the analysis panel and its diamond, the fade's flat, wipe and radial forms, a glow's mask-and-colour pair) |
| queue, callback | the retail ordering-table queue and node callback of the producer (callback 0: a draw of the queue itself) |
| instance | the node's argument, the guest address of the work it draws for, so two instances of one callback are two groups |
| phase | what the game's own state says about the animation, read once when the scope opens: the fade's mode, state and counter; the analysis panel's flags and frame; for a group that slides in, how far its entrance tween still has to go (0 at rest, 65536 at the start; the Result page reads the work's animation records); 0 where no reader exists yet |
| class | the promise the row makes: `P4G_FREE` (none: the legacy per-piece rules decide), `P4G_RIGID` (every draw of the group in a flip has one transform: layout, scale, offset, clip), `P4G_MESH` (rigid, and the pieces are siblings of one fill: shared vertices land on identical target positions, and the pieces cover the pixels their union covers exactly once) |

**The layout table** (`src/render/p4gl_layout_table.h`) is where a group goes: one row per (screen, component) with plain numbers (anchor `LEFT`/`RIGHT`/`CENTER`/`FILL`, clip, the outer boundaries a fill carries to the target's edge, a rest offset `restX` (canvas units at 16:9 and wider, in proportion below) and the edge a sliding group `enter`s from beyond, and the source: the Golden capture the numbers were measured from, or "authored edge" for a screen Golden has no capture of, which is also listed in the private needs-Golden-measurement list). It is resolved once when the group's scope opens into the transform the group carries (`P4GroupXform`); `im2d_canvas` uses it for every draw of such a group, a deferred one too, and skips the per-piece rules (`p4gl_layout_element`'s bounds and raster tests) for it. A group no row names keeps the legacy rules until its screen family moves to the table. A fill's `extend` names the outer boundaries it carries to the target's edge: the group's one transform widens the canvas map by the sub-cell geometry offset (a fraction of a native cell, `group_edge_extend`) on those sides, so the whole group covers the target and its pieces keep sharing their vertices; a piece never takes the offset on its own account by whether its own vertices reach an edge (`im2d_reaches_x_edge`, which the groups not yet in the table still use). Moved so far: the analysis cut-in, the scene's colour filter (queue `00794960`, 8 x 7 cells: `FILL`, both boundaries), the battle Result page (`result/*`), the battle encounter cut-in (`shuffle/backdrop`, `shuffle/cutin`), the shuffle card screen's Decline / Start band (`shuffle/band`), the new-Persona page's corner band (`shuffle/newpersona`) the TV entry tunnel (`tv_tunnel/tvtunnel`), the memory-card screen (`card/fill`, `card/-`) and the level-up pages (`levelup_backdrop`, `levelup_logo`, `levelup_portrait`, `levelup_panel`, `persona_lvup/wedge`, `persona_lvup/lettering`, `persona_lvup/panel`, `persona_lvup/art`), the date-change calendar (`calendar/-`, `calendar/fill`), the camp pages' backdrop (`camp/backdrop`), the title menu's closing photograph (`title/photo`) and the town map (`townmap`), the battle TV set and its fills (`btlui/tv`, `btlui/fill`) and the party portraits (`btlui/party`).

**No new per-draw decisions.** `tests/layout_heuristics_lint.py` (ctest `layout_heuristics_lint`) counts, per function of `src/render/p4gl_im2d.c`, the tests of a draw's own bounds, raster or vertex count (`box[`, `width >= 400`, `vertexCount == 4`, `rasterWidth == 256`) and the rows of the per-draw element table `kElementRules`, and compares them with `tests/layout_heuristics_baseline.txt`: a new function with such a test, a function that has more of them, or a new row fails; a function or row that is gone or shrank fails until `--update` writes it down, so the baseline only shrinks as the screen families move to the table. A new screen is a row of `p4gl_layout_table.h` (and, when the producer draws several components, a `p4gl_group_begin` scope).

`p4gl_layout_queue_begin`, `p4gl_layout_node_begin` and `p4gl_group_begin` (a producer that names its own component) assign the group; a scope no row names inherits the group of the scope around it, so
the text, icons, shadows, masks and clips of a named producer are its members; the deferred paths (the pending mask and the quad batches) carry it with the rest of the scope state, and two quads of
different groups never share a batch. A group the table names is laid out by its row; for every other group nothing a draw looks like depends on it yet: it names the draws that must look as one, and the audit holds them to it.

`P4PC_LAYOUT_LOG` lines end with the group (`group fade/radial cls 2 q 00796340 cb 001221a0 inst 00bb1240 ph 03020011`), the scope's own layout and the canvas map the draw was given
(`canvas sx sy dx`, and the clip box of a clipped draw). `P4PC_GROUP_AUDIT=1` audits each flip's draws when the flip ends (`p4g_audit`: a transform per rigid group; shared vertices and exact pixel-centre
coverage, on a 1280x720 target, per mesh) and logs `p4gl: groupaudit flip N VIOLATION <kind> group <screen>/<component> ...`, and once per producer `OWNER unnamed q <queue> cb <callback>` for a producer
no row names (the sweeps' list of unclassified owners; a new one blocks promotion); `=2` also logs every named group once. The tests use the same functions: `layout_group_test` builds the audit from synthetic draws (the radial fade's 36 quads at every tick, with one transform and with the per-piece offset; a
panel split across two layouts); `render_smoke` draws what the analysis panel, the diamond, the radial fade, the scene's colour-filter grid and the glow's mask pair draw, through the scopes the
ordering-table walker opens for them, and audits what was recorded; the `analysis` and `wipe-seam` scenes of `tests/widescreen_effect_gate.sh` run with `P4PC_GROUP_AUDIT=2` and
`tests/group_audit_log.py` judges the wide run's log against `tests/widescreen_group_open.txt` (the groups a scene is about must have been drawn: analysis/info, analysis/shade and analysis/diamond; fade/radial;
unvisited is not a pass). The fixtures and entries that fail on purpose are listed (`kGroupOpen` in `tests/render_smoke.c`, empty since the glow entry: it listed a glow whose mask reaches the
picture's edge and whose colour quad does not; the open list: empty) and shrink as the screen families move to the table: an entry that passes is
reported ("take it off the list") and fails the test (strict is the default; `P4PC_GROUP_OPEN_STRICT=0` only reports it), so a fix cannot land with its fixture still open; one that is not listed and fails is a regression.

## Rendering resolution

`native` follows actual fitted drawable pixels across resizing, fullscreen and DPI changes.
Explicit `WxH` allocates exactly those physical pixels; `scale:N` scales the original or
aspect-adjusted storage. There is one resolution policy, not a separate scale setting.

`p4gl_readback_configure` consumes physical dimensions. Im2D coordinates, projection and
the GS half-pixel convention remain virtual. Frame feedback/DATE copies use the full
target and normalized UVs. Camera-texture targets, including shadows, scale on both axes
at the main picture's virtual-pixel density without changing guest dimensions.

### Default resolution

A player run (`p4cfg_player_run`: no test, harness, capture or headless switch in the
environment) that names no resolution, in neither the INI nor `P4PC_RESOLUTION`, draws at
`native:3` on a computer (at most 1920x1344) and at `native:2` on a phone (at most
1280x896). `native:N` is `native` with each axis limited to N times the 640x448 original
(853 wide at 16:9); the blit stretches the capped target over the fitted rectangle, so the
picture is laid out as at native. Where the fitted picture is smaller than the cap (a
1280x800 handheld, a 720p phone, a 1080p screen on a computer) the target is exactly native.
Test and harness runs keep `scale:1`, the baseline the gates measure. Any entry wins, an
explicit `scale:1` included. The first-run INI leaves the key out (a comment names the
default); an INI written by an earlier build still holds `resolution = scale:1`, which
stays in force until the line is deleted. The Config **Resolution** row shows what is in
effect and cycles `scale:1`, `960x672` (1.5x), `scale:2`..`scale:8`, `native:2`, `native`, then fixed sizes.

The caps come from measurements, with the render thread on, carry pacing, and the heavy
areas of the game (North Shopping, class 2-2, castle floor, a battle). Real time is the
30 Hz cap; flat out (virtual clock, no cap) is the headroom, the lowest area shown.

Galaxy S20+ (Snapdragon 865, Adreno 650), 1080x2400 landscape, so the 4:3 picture is fitted
as 1440x1080 and `native` there is 1.56 Mpixel. "Little cores" pins every thread of the app
to cpu0-3 (4 x Cortex-A55), the stand-in for a budget phone's CPU (`P4PC_CPU_MASK=f`):

| resolution | real time, all cores | real time, little cores | flat out, castle / battle / North / class |
|---|---|---|---|
| `scale:1` 640x448 (0.29 Mpx) | 30.0 fps, p99 35 ms | 29.9-30.0 fps, p99 35-37 ms | 455 / 309 / 399 / 341 fps |
| `scale:2` 1280x896 (1.15 Mpx) | 30.0 fps, p99 35 ms | 29.9-30.0 fps, p99 34-37 ms | 75 / 80 / 190 / 200 fps |
| `native` 1440x1080 (1.56 Mpx) | 29.9-30.0 fps, p99 35-36 ms | 29.9 fps, p99 37-38 ms | 56 / 56 / 152 / 148 fps |
| `scale:3` 1920x1344 (2.58 Mpx) | 29.2-29.4 fps, p99 57-60 ms, 4-5% of flips over 40 ms | 29.1-29.3 fps, same | 34 / 34 / 100 / 90 fps |

On the little cores the game thread needs 7-11 ms of CPU per flip (5 ms on all cores) and
flat out North Shopping runs at 116-125 fps at every resolution up to native: the CPU,
not the resolution, bounds it there. A 10-minute castle run at `scale:2` and at `native`
held 30.0 fps in every minute after the first, with the hottest CPU/GPU thermal zone at 45-59
C and the battery at 34-38 C: no throttling. `scale:3` already drops frames in the open
areas, `native` leaves 1.9x of GPU headroom and `scale:2` 2.5x, which is what a phone with a
GPU twice as slow still needs; hence `native:2`.

Radeon Vega (Renoir integrated GPU, Mesa radeonsi, offscreen context so the display's
present is not included), flat out, lowest per area; each real-time run at 1920x1080 and
2560x1440 held 30.0 fps with the same pacing:

| target | battle | castle floor | North | class 2-2 |
|---|---|---|---|---|
| 640x448 (`scale:1`) | 406 | 964 | 646 | 737 |
| 1280x896 (`scale:2`) | 62 | 103 | 245 | 247 |
| 1440x1080 (a 1080p screen, 4:3 fitted) | 54 | 78 | 223 | 236 |
| 1920x1080 | 52 | 86 | 223 | 219 |
| 1920x1344 (`native:3`'s limit) | 35 | 51 | 161 | 156 |
| 1920x1440 (a 1440p screen, 4:3 fitted) | 33 | 49 | 132 | 145 |
| 2560x1440 | 33 | 46 | 140 | 131 |
| 2880x2160 (a 4K screen, 4:3 fitted) | - | 25 | 64 | 60 |

A weak integrated GPU keeps 30 fps up to about 2.6 Mpixel and loses it at 4K, so an
uncapped `native` default would break the weakest class on a 4K screen; `native:3` keeps
every desktop at or above 1.17x of headroom in the heaviest area measured and is exactly
native on a 1080p screen. Anyone with a GPU to spare sets `resolution = native`.

The game's NEAREST/LINEAR sampler is retained on fractional grids. Smoothing nearest
atlas texels can erase glyph stems or alter alpha/depth/DATE results; resolution must not
silently change sampler rules. Axis-aligned 2D coverage follows GS pixel cells: a covered
1x sample fills its physical cell, including frame edges and letterboxes. The active
native sample grid is normally 640x448, or 853x448 at 16:9, while guest coordinates remain
640x448. Retail sprite sampling stays attached to the 1x sample through the UI canvas;
enhanced camera/frame feedback keeps continuous detail and virtual-center interpolation.
3D coverage stays continuous. Do not replace this with a global physical half-pixel offset.
Im3D line widths are virtual; non-native densities expand clipped segments to quads,
not optional GLES wide lines.

Captures retain physical dimensions. Canonical 640x448 references compare by exact area
reduction, not skipped checks; physical-size references compare directly.
`tools/scale_diff.py base.png scaled.png --json` reports per-axis ratios, reduced MAD
and physical-shift search without wrapping edges. Only its full-frame accelerator needs
NumPy; native gates and the fog metric do not.

### 1.5x and the first-launch default on low-tier phone GPUs

Public issue 24 (a Snapdragon 695, Adreno 619, cannot hold 30 fps at the 2x phone default in
the Steamy Bathhouse hall, a scene of about six full-screen steam passes and 220 blended
quads: fill and bandwidth bound, so it scales with the pixels drawn). Galaxy S20+, GPU held
at 305 MHz (about half its top clock), flat out, the cost of one frame in the hall:

| render size | hall frame | battle frame | GPU busy at 30 fps, hall / battle |
|---|---|---|---|
| `scale:1` 640x448 | 3.3 ms | 3.3 ms | 15 % / 16 % |
| `960x672` (1.5x) | 5.2 ms | 4.5 ms | 25 % / 30 % |
| `native:2` 1280x896 (default) | 7.9 ms | 6.2 ms | 40 % / 36 % |

The Adreno 619 is estimated at 2 to 2.5 times the S20+ cost (shader throughput and bandwidth;
an estimate from a different GPU, not a measurement), which puts the hall at or above 100 %
busy at 2x and at about 50 to 60 % at 1.5x.

The Config Resolution row therefore has a fixed 1.5x choice, `960x672` (an explicit size, so
it is the same 960x672 target at 4:3 and, anamorphic like every explicit size, at 16:9, where
the blit stretches it over the picture; the HUD filter and the margins are those of any
explicit size). `p4cfg_first_launch_resolution` (src/platform/config/p4cfg.c, through `p4cfg_first_launch`), called once
when the GL context is created and before the video policy is read, writes `resolution =
960x672` into the settings file when ALL of these hold:

- the run is a player's on a phone (`p4cfg_player_run`, Android or iOS);
- neither the settings file nor `P4PC_RESOLUTION` holds a `video.resolution` entry (an
  empty value counts as none; an entry written by an earlier build, `scale:1` included,
  or by the player in Config, is the player's and is never touched);
- `GL_RENDERER` (the Vulkan runtime's device name, an ANGLE description) names a low-tier
  GPU, `p4cfg_low_tier_gpu`: any Adreno numbered 620 or below (5xx, 610, 612, 613, 615, 616,
  618, 619, 619L, 620) and Adreno 702; Mali T-series, G31, G51, G52, G57 with up to 3 cores,
  G68 and G610 with up to 2 cores. Adreno 630 and up (630, 640, 642L, 643, 644, 650, 660, 685,
  690, 7xx above 702, so the S20+'s Adreno 650) and every other renderer keep `native:2`.

After the write the row shows `960x672`, the player may pick anything else, and nothing
changes the resolution during play (there is no dynamic resolution, DIV-VIDEO-RESOLUTION).
Once the entry exists the step never runs again, whatever the GPU. `P4PC_FIRST_LAUNCH_GPU`
is the witness hook: `auto` runs the step in a harness run with the real renderer, any other
value classifies that string as a phone's renderer on any host (the settings file named by
`P4PC_CONFIG` must exist).

### Movie filter

<!-- divergence: DIV-VIDEO-MOVIE-FILTER -->
A movie is a 640x448 (or 640x368) picture drawn by the game with a NEAREST sampler into the 640x448 canvas. Above the native sample grid the HUD's `pixel` transport made it blocks
(each picture pixel a hard 2 or 3 pixel block at 1080p). `video.movie_filter` chooses:

| value | what is drawn | look |
|---|---|---|
| `pixel` | the exact-cell transport: every GS sample fills its whole physical cell with the game's NEAREST sample | hard blocks, uneven at a fractional ratio. What the gates pin |
| `smooth` (a player's default) | continuous at the output pixel, the hardware's bilinear filter | no stair-steps; soft, as any video player's upscale |
| `cubic` | continuous, Catmull-Rom bicubic in nine bilinear taps (the outer taps carry the negative lobes) | sharper than `smooth`, no stair-steps; a hint of ringing at a hard black-on-colour edge |

At the native size, and on the 4:3 picture drawn 1:1, nothing is filtered: the three are the same pixels (the picture is sampled at its own texel centres), so the setting never blurs the
original 640x448 picture. `smooth` and `cubic` read the texture with clamped addressing, so the picture's own border texel is what lies past its edge.

The movie raster's GL texture is exactly its 640x448 (or 640x368) picture, clamped to its edge, and not the GS's 1024x512 power-of-two texture with transparent padding. The game's quad runs its
texture coordinates to (width + 1) / 1024 and (height + 1) / 512, one texel past the picture, and that texel is padding: its transparent black was blended into the last column and row
(and, through a wrapping sampler, the first ones), a light line along the right and bottom edge of every movie (public issue 44, 16:9 1080p), and the picture was sampled 1/640 too wide. The movie draw seam (`p4gl_movie_draw`) now brings the quad's coordinates back to the picture's last texel on a copy of the vertices (the
guest's stay as they were). `tests/render_smoke.c` (`movie_edge_frames`) draws a gradient picture through the seam at four targets (640x448, 1920x1344, 853x448, 1707x896), both aperture heights,
every filter, with bars and with stretch, and requires the first and last column and row of the picture's rectangle to match the picture two pixels in; it pins that `pixel` keeps hard blocks
at a step while `smooth` and `cubic` blend across it, and that `fill` (below) draws the picture exactly as `bars` and fills the bars.

`video.movie_fit = fill`: the picture is drawn as in `bars`, and behind it the same quad drawn as `zoom` (covering the canvas), at 40 % brightness, blurred by 24 bilinear taps on a spiral of radius
36 picture texels. Nothing of the picture is cropped (an undubbed movie's subtitles sit at its very top or bottom, which `zoom` cuts in half at 16:9) and the side bars are not black. At a 4:3 target there is
no side bar and only the (cheap) foreground is drawn. The black cinematic bars the game itself draws over a letterboxed movie (the opening, 368 of the 448 rows) are the game's and stay black,
across the whole width as in `bars`.

<a id="movie-fit-crop"></a>

`video.movie_fit = crop` (Config **Movie fit** choice `crop`): many PS2 movies are coded 640x448 with their picture letterboxed inside it (rows of pure black at the top and bottom; most in-game cutscenes and the opening have about 41 rows each, a few shots have wider bars). The uploader (`src/movie/movie_content.h`, called from `p4pc_movie_upload`) inspects each decoded frame's Y/Cb/Cr planes: a row is black only when every sampled luma is at black (limited-range black, allowing a little encoder ringing) and its chroma is neutral; the bars are the run of black rows from the top and from the bottom, limited to at most two thirds of the picture (a black screen, a fade or a tiny logo is not a letterbox). A candidate bar position is applied only after five consecutive frames agree within two rows and the content is lit, so a dark scene does not flicker the framing, and a cut to a different letterboxing (one movie changes bars between shots) follows after those five frames. Because only pure-black rows are cut, a row holding a burned-in subtitle or logo is picture: it stops the bar there, so the subtitle's rows stay on screen (the top bar shrinks to the first text row). `crop` then draws the content uniformly scaled to fill the screen height (contained if the target is narrower than the content, so real content is never cut) centred, over the dimmed blurred content backdrop as in `fill`; the remaining sides (and any top/bottom margin on a narrower target) show the dimmed, blurred picture instead of black. On a full-frame movie whose content meets the target aspect it is the picture as in `bars`; on a wide target it matches `fill` (whole picture, blurred sides). `p4pc_movie_content_reset` forgets the bars when a movie starts. `tests/render_smoke.c` (`movie_crop_frames`) checks the strict black measurement, the five-frame hysteresis, a subtitle row kept inside the bar, a letterboxed and a full-frame picture at 16:9 and 21:9 (content fills the height, the full width is kept, the sides are blurred picture and not black).

### HUD filter

<!-- divergence: DIV-VIDEO-HUD-FILTER -->
The interface is an Im2D draw list in 640x448 game coordinates (853x448 at 16:9), and its art is the PS2's 1x bitmaps (the font is 32x32 glyph cells, in Golden mode too). Above the
native sample grid there are two ways to put it on the target, chosen by `video.hud_filter`:

| value | what is drawn | look |
|---|---|---|
| `pixel` | the exact-cell transport above: every GS 1x sample (the game's sampler already applied at 1x) fills its whole physical cell | an exact area upscale, bit-identical to the 1x picture reduced: hard blocks, stair-steps on diagonals, and at a fractional ratio (1080p is 2.25 x 2.41) blocks alternately 2 and 3 pixels wide. What the gates pin |
| `smooth` | continuous 2D at the output resolution: coverage and sampling at the physical pixel, with the game's own NEAREST/LINEAR sampler | no stair-steps and even spacing; a LINEAR-filtered glyph or icon is bilinearly enlarged (soft) |
| `sharp` (a player's default) | `smooth` plus sharp-bilinear sampling of the textures the game filters LINEAR: a texel's interior keeps its colour and the blend with its neighbour is one output pixel wide (`fwidth` of the texel coordinate, capped at 1 so a texel smaller than a pixel is plain bilinear); a texture enlarged past 20 canvas units per texel widens that blend, to plain bilinear at 40 | `smooth` without the softness of a magnified texel; NEAREST textures are drawn as in `smooth` |

A cell is the canvas region [i, i + 1) and a GS vertex at an integer coordinate is the centre of cell i, so the continuous path takes every vertex half a unit up and left (and the texture coordinates by the draw's own gradient over the same half unit): a rectangle with integer edges, the letterbox bars among them, covers exactly the pixels `pixel` covers at every target size (`render_smoke` pins it at four), and a continuous draw never leaves the first row and column of the picture uncovered (public issue 40). The texture coordinates of the shifted vertices are extrapolated half a cell beyond the quad's own, so the shader clamps them to the quad's coordinates (the bounds of each triangle travel in the vertex's unused normal words, `uUvClamp`): without it the first physical rows and columns of a quad's top and left edges sampled beyond its first texel, and a wrapping sampler read the opposite edge of the texture there (public issue 38: the bottom row of a conversation bust as a line above it, a rectangle around the glow of a hit); `render_smoke` pins the first and last covered row and column of a wrapped texture against the pixel mode's.

Sharp bilinear is for art: a texel the game shows at a few canvas units. A texture enlarged to tens of units per texel is a smooth gradient (the glow of a Velvet Room fusion's result is one 32x32 sprite
stretched over some 1700 units, drawn from the ordering-table layer `0x00796130`, above the field banner and so an interface layer to the scope rule below), and a one-pixel blend between texels
that large made it a grid of blocks, in sharp only (smooth was unaffected; public issue 38, the follow-up about fusions). The blend width therefore follows the texel's size in canvas units
(`uPixelDensity`, so the look does not depend on the output resolution): unchanged up to 20 units per texel, widening to the plain bilinear of `smooth` at 40, at which a glow is a gradient and
the interface art, drawn at one to a few canvas units per texel, keeps its interiors. The other effects drawn outside the scene queues were checked in all three modes on the PC
(Shuffle Time's cards and glows, the arcana card and sparkles of a new Social Link, the Velvet Room's fusion), and only the fusion's glow differed from `pixel` beyond the interface's own
edges. `tests/render_smoke.c` (`hud_filter_frame`) pins that a 60-unit texel is smooth's frame in sharp while a 10-unit texel keeps its interior, and `hud_filter_fusion_glow_64`
(`tests/hud_filter_fusion_gate.sh`, `tests/hud_filter_glow.py`) plays the fusion walk of the level-99 Apollo save with pixel and with sharp and requires the glow frames to agree (mean 0.1 levels, no
pixel over 8; the blocks were 3.6 and 14 percent).

Only draws of the 640x448 interface canvas take the continuous path. Frame and camera copies (the afterimage, haze and blur effects), movies, 3D, line draws and every offscreen
target keep their paths, so the filter cannot change what the game reads back or the scene behind the interface. The effects the game draws into the scene through Im2D are not interface
either: a draw inside one of the ordering-table queues below the field banner (retail layers 0 to 0x49, queues `0x00794000`..`0x00794c2f`: the fog and noise strips, the colour-filter
cells, the glows of a hit) keeps the exact cells in every mode (`p4gl_layout_queue_begin` tracks the scope at every aspect; public issue 38: the glow of a hit showed the rectangles
of its sprites' textures with smooth and sharp, because the continuous draw samples a soft sprite's edge texels at the output pixel). `tests/render_smoke.c` (`hud_filter_frame`) pins
that a scene queue's draw is the pixel mode's frame in all three modes and an interface queue's is not. Draw order, the alpha/depth/DATE tests and the guest's state are
the same in all three modes: it is presentation only. At the native size (`native:1`, `scale:1`, a target equal to the native grid) there is nothing to filter and all three are
the same picture bit for bit; the gates (scale:1 or `P4PC_CONFIG=none` runs) draw `pixel`, so no gate picture changes. Golden mode's interface (font, icons, portraits, battle
panels) is drawn by the same Im2D path from the adapter's textures and takes the setting the same way; an HD replacement texture is sharpened on its own texel grid.

The Config row **HUD filter** exists in player runs (and in a run that names the setting) and changes the picture at once; the first-run INI names the key in a comment. It costs
nothing measurable: the continuous path is the cheaper one (no per-fragment cell lookup), and sharp adds one `fwidth` and a few ALU operations per textured interface fragment.
Measured on the battle command screen: RTX 4080 Laptop at 1920x1080 (`native:3`), the GPU time of the interface pass (`P4PC_GPU_TRACE`, 12 sampled frames per mode): `pixel` 0.37 ms
(median), `smooth` 0.25, `sharp` 0.29. Galaxy S20+ (Adreno 650) at the phone default `native:2` (1280x896), flat out (virtual clock, every frame drawn, 3 runs each, the game thread
bounds it): `pixel` 181 to 192 flips/s, `sharp` 181 to 187, `smooth` 182 to 202, all inside the run-to-run spread. The 26 pinned `*_nvidia64` gates run by hand on the 4080 give the same MADs as the
build without the setting (they run `pixel`; 11 of them are over their pinned limit on this laptop GPU with or without it, the L4 and the land check judge them). `tests/render_smoke.c` (`hud_filter_frame`) pins the cell edges of `pixel`, the own-coverage edges of `smooth` and `sharp`, the sharp texel interiors,
that sharp leaves a NEAREST texture alone and that the native size is not affected.

## Present and window

`p4gl_context_present` fits the target into the output rectangle, clearing bars black.
Blits use nearest at 1:1 and linear otherwise. Native resolution reallocates storage at
frame boundaries after drawable-size changes; resizing alone never rebuilds the context.
Explicit/scale policies retain requested storage while fitting changes. Minimization keeps
the last valid target and skips presentation. Context recovery recreates physical storage.

`P4PC_TEST_RESIZE=frame:action,...` accepts `WxH`, `minimize`, `restore`, `fullscreen`
and `windowed`. `P4PC_CAPTURE_WINDOW=1` retains the presented drawable alongside each
capture as `<capture path>.win.png`. Offscreen resize fixtures do not qualify real-display
minimize/fullscreen/refresh-rate behavior.

The default GL API is the OpenGL ES 3.0 subset. `P4PC_GL_API=gl` selects desktop
OpenGL 3.3 core; API selection does not change the presentation contract.
For headless launch policy see [testing](testing.md#headless-execution).

## Widescreen: where the game decides what is visible

The wide picture is a horizontal-plus camera (`p4gl_aspect_camera_begin`/`_end`, `src/render/p4gl_camera.c`): inside a camera update the view
window of the main perspective camera is multiplied by the aspect before RenderWare rebuilds the frustum, and the end of the update restores
the retail window. Between updates (the game's own tasks run there) code that reads the view window gets the 4:3 window, while the frustum
planes and the camera matrix are the ones the last update built, the wide ones. What that means for each kind of visibility decision the game
makes (audited on the decomp; the first two rows were also checked in guest memory at 16:9, where the planes of a camera between updates match
the wide window and `viewWindow` is the retail one):

| What the game does | Where | Result at 16:9 and wider |
|---|---|---|
| Bounding-sphere tests of atomics and world sectors (`mdlDrawAtomicIfVisible`, the clump render callbacks, `RwCameraForAllSectorsInFrustum`) | inside the camera update, from the ordering table | the wide frustum |
| Field NPCs: effects hidden while no atomic of the NPC is in the frustum (`FldNpcControlUpdate`) | game task, between updates | the planes left by the last update: the wide frustum |
| Dungeon cells drawn by a connectivity flood fill from the player's tile (`FldStepUpdateBandRes`) | game task | not a view test (depth in cells), independent of the field of view; a 32:9 dungeon capture shows no gap |
| Enemy and patrol visibility (`FldAI_*`), talk targets | game task | distance and facing only |
| Rain (`FldRainUpdate`): number of columns and span, taken once from `viewWindow` | game task, between updates | sized for the 4:3 window, so the columns ended at the 4:3 edge; the port's override adds columns on both sides for the wide window (the retail columns keep their random draws, so the game's random stream is the 4:3 one; `tests/widescreen_rain_gate.sh`) |
| Quads laid out on the 640x448 canvas from the view window (screen sprites, panels) | game task | stay on the 4:3 canvas, as the 2D layers do (see the layout scopes) |

The rule for new fixes: code that sizes something from the view window outside an update gets the 4:3 window, so a size derived from it is a
4:3 size. `p4gl_camera_wide_scale(camera)` returns the factor the same camera is drawn with (1 for a camera texture or a parallel camera,
which are never widened).

### Void fill

<!-- divergence: DIV-RENDER-WIDE-VOID-FILL -->
The 4:3 game never showed what lies past the end of a level's geometry: at a wider aspect the camera sees it as a block of the camera's clear colour (the black wedge past a
building, the black half of Junes' west entrance at 32:9). After the world pass of a widened camera (`p4gl_aspect_camera_end`) the renderer copies the target's colour and depth
and fills, in the two margins that lie outside the centred 4:3 picture, every pixel no draw wrote (depth still cleared and colour still the clear colour recorded at the camera's
clear) with the colour of the nearest written pixel towards the middle of the same row, averaged over 17 rows. A row whose written pixels all lie in the 4:3 picture is left as
it is (the void is the game's own there too). Nothing else is written, so a 4:3 picture, the 4:3 picture's own area of a wide one and every pixel the world covers are untouched.
A screen-model cut-in (`P4GL_LAYOUT` model scopes) keeps its black margins. A camera update that drew no 3D primitive (no atomic, Im3D or PTank draw between its begin and end) has no geometry whose end there is to extend and does nothing: the pixels it found written in the margins were the interface of the frame, and the loading screen's camera update (it draws nothing) smeared the spinner, which hangs from the right edge of the wide picture, across the margin to the edge of the screen and left the black background without its right part (public issue 43; `tests/widescreen_effect_gate.sh loading` keeps the last columns of the loading frames black). `P4PC_VOID_FILL=0` turns the pass off.

### Wall patches

<!-- divergence: DIV-RENDER-WIDE-WALL-PATCH -->
Some 4:3 cameras stand almost against a wall, and the retail near plane (100 units) cuts the surfaces on it outside the 4:3 picture. Two surfaces a few units apart are cut at the same
depth but, seen from beside, at different columns: the sliver between the cuts shows one without the other. The Dojima living room (field 7 room 2) is the case found: its west wall
has the dark curtain (atomic `f007_002_cartain`, 131 vertices, the plane x = -385) and, 2.4 units in front of it, a translucent shade (172 vertices, 113 triangles, a projected texture
that multiplies the colour by 0.49, the plane x = -382.56). The camera is about 35 units from the wall: at 32:9 the curtain is cut at x = 632 and the shade at x = 676 (the shade's left
edge is the same vertical line on every row), and the 44 pixels between them (the leftmost 36 of the 16:9 picture) show the curtain without its shade, 42,45,42 against the shaded
36,36,24 beside it. Measured negative results: extending the curtain's end, taking the texture coordinates, colours and normals of the column behind for its end columns, and
lowering the camera's near plane for the whole room (which reveals walls the game hides and changes 43 percent of the frame) do not give this.

`kWidePatches` (`p4gl_atomic.c`) lists atomics by room (field, room), vertex and triangle counts and world position (RwFrame ltm row 3), each with a near-plane fraction. Only at a
wider aspect (the camera is widened, `p4gl_camera_wide_scale` above 1) an atomic in the table is cut at that fraction of the camera's near plane (`atomic_clip_near`, the software clip
of `clip_near_prepare`); the shade is cut at 0.9325, the depth at which its plane reaches the column where the curtain is cut. The widened camera of such a room is drawn with the smallest
fraction of its entries as its near plane (`p4gl_wide_near`, the projection of `p4gl_camera.c`), so that the graphics API does not cut the shade earlier; every other draw keeps the
retail cut by the software clip. A 4:3 picture, a room without an entry and a camera that is not widened are untouched. `P4PC_WIDE_WALL_PATCH=0` turns the table off.

### Ground skirts

<!-- divergence: DIV-RENDER-WIDE-GROUND-SKIRT -->
Persona 4 Golden builds its rooms wide; the PS2 rooms end where their 4:3 camera stops seeing. Where a room's ground genuinely ends inside a wide picture (not a void the fill can close: the
road is a slab with a vertical cut, the bank a cliff), the PS2 data is continued, with no Golden asset. `kWideSkirts` (`p4gl_atomic.c`) lists atomics by room (field, room), vertex and triangle
counts and world position (as `kWidePatches`), the materials whose triangles are extended, a direction and a length. Only at a wider aspect (a widened camera), after the atomic's own draw, it
is drawn once more from a view of extra triangles built once from its geometry: every boundary edge (an edge no other chosen triangle has) of the chosen materials' triangles whose midpoint
lies past `from` along the direction, whose third vertex lies on the inner side and that is not parallel to the direction, is extruded by `length` along the direction projected on its
triangle's plane (a bank keeps its slope), the new vertices take the texture coordinates from the triangle's own affine mapping (the road's texture keeps repeating), and the colours and
normals of the edge's vertices. The skirt uses the atomic's material list, so every render state and texture of the original apply. The entries so far: the Dojima residence's street (field 7
room 1, the ground atomic's road, bank and stone wall and the wet-road overlay, 1500 units towards +x: the road ended at x = 1600..1920, 12 % of a 21:9 picture's lower right was black and
the void fill smeared it into a block, public issue 44; `tests/widescreen_effect_gate.sh dojima-edge 21:9`). A 4:3 picture, rooms without an entry and `P4PC_WIDE_WALL_PATCH=0` are untouched.

### Event shots

<!-- divergence: DIV-RENDER-EVENT-SHOT-MATTE -->
An event (cutscene) is staged for the 4:3 frame and nothing beside it was built to be seen. Every way of making a wide camera safe for it by a rule about the picture (the parked-character hide, the
matched zoom, void fill) is a guess about what lies in the margin, and each new event found another one (public issue 44: Daisuke walking in place at the Okina mall). The wide picture of an event is
therefore **opt-in per shot**: a shot that nobody has looked at is the original picture, and a shot becomes wide when the certification sweep (`tools/widescreen_event_sweep.py`, nightly on a lane host) has
produced its 16:9 and 21:9 margin filmstrips with no flag and a person has listed it in `config/widescreen_event_certified.txt`.

*Identifying a shot, from the event's own state, not from geometry.* The scene manager updates the event's enabled camera resource once per game tick (`MT_Scene_UpdateCameraResource`,
`overrides/0026c310.c`). A shot is a run of that camera between two cuts, and a cut is a change of the camera's **track state**, never of where it points: another camera resource is enabled, a
command gave it new parameters (the checksum of its motion, rotation, orbit and field-of-view targets and durations and its anchor changes; the positions and elapsed counters, which change every tick
of a move, are left out), or the camera was placed (`overrides/00146e60.c`: a placement is an instant cut that changes no parameter). The shot is named `major:minor@F`: the event (the id words of its work
block) and `F`, the event's own frame counter when the shot began; the event's clock is reported by the camera track node (`overrides/00288af0.c`, `evtNodeCameraMove`, every tick the event has its camera
node: the last report is the frame whatever the order of the scene manager's and the event's tasks). The scene manager's update (`overrides/0026db60.c`, `p4gl_scene_camera_tick`) marks the start of every
tick, so a camera that the update does not reach is no event camera, and the picture of a cut is the new shot's on its first frame, with no blend. A scene camera whose event clock is not live (no event track
drives it) has no known shot and is treated as an uncertified one. A pan is certified separately from the cut before it only when a new command began it. `P4PC_EVENT_SHOT_LOG=1` prints one line per shot (id, camera
resource, game tick, flip, matte or wide) and `P4PC_EVENT_CERTIFIED=850:6@3,12:7` certifies shots for one run (the sweep and the gates use it). `P4PC_EVENT_CERTIFIED_MODE=only` (a test
switch) makes that environment list replace `config/widescreen_event_certified.txt` for the run instead of adding to it: the cut gate uses it so its uncertified fixture shot stays matted although the compiled list certifies it.

*Uncertified: the original picture, matted.* `p4gl_scene_camera` returns the scene's own field of view (no matched zoom). The camera is still the widened one, so the centre of the picture is exactly the 4:3
picture; every 3D draw of the camera (`p4gl_atomic_draw`, `p4gl_im3d_draw`, `p4gl_ptank_draw`) is scissored to the centred 4:3 rectangle (`p4gl_matte_begin`/`_end`), and before the first of them in a frame (and
again after a clear of the target) the two margins are painted opaque black (`p4gl_gl_matte`). The scissor is on during the 3D draw only: the 2D layers (message window, busts, HUD) are drawn at their wide
layout over the matte as always, and a full-screen fade or filter still covers the margins. Void fill does nothing for a matted shot, and no character is parked (nothing outside the 4:3 picture can be seen).
The 4:3 picture is untouched. Field, battle and menu cameras never come through here and stay Hor+ wide.

*Certified or `video.event_shots = wide`:* the camera is framed by `video.cutscene_fov` as before, and the parked-character hide (`wide_parked_hidden`) still applies. The hide is the only thing that
the certification of a shot depends on, so it can be retired once the sweep has certified (or left matted) every shot: a certified shot is certified because its filmstrips show no character waiting at the
edge; plan: remove the hide when the nightly sweep's `parked` flag is empty for the certified list, and keep it for `wide` mode only.

*The certification sweep* (`tools/widescreen_event_sweep.py`, container side `tools/widescreen_event_sweep_run.py`) plays every disc event (`plan`: the PM2 files; 864 events) on the lane hosts
(`nightly`: a worker per host over one queue of chunks, upc1/avant, and upc2 within the share Orpheus leaves; never the PC). Per event and per answer variant (`cross`: the first answer to every
question; `down-cross`: the second; `down2-cross`: the third; `up-cross`: the last; the pages and questions are pressed every 30 flips) it plays a probe pass without drawing (the shots, the
event's own clock, where the event ends: the harness's sequence leaves the event, or the camera clock stops for 2400 flips, which is "stalled": long dialogue and 0x33 event-script procedures
(`evtCmdLabelText`, e.g. a part-time job MAX_item/rank_max scene) hold the camera still for up to ~1230 flips while they run), then one pass per aspect that captures the window at a regular stride across the whole event and at every cut. A shot is not judged by its first
frames: they are a fade-in or a load. Each capture is reduced in the container to numbers (a 4:3 band and the two margin bands: mean, spread, share of black, distinct colours, edges, flat rows) and to
half-size thumbnails of the margins; the analysis never decodes a picture. A frame is *visible* when its 4:3 picture is not black, flat or sparse; a shot whose frames are never visible is
*not visible* and is never proposed. A shot is *proposed* only when it has at least two visible frames at 16:9 and at 21:9 (one for a shot shorter than two strides), no margin hole or edge streak in a
visible frame, no actor finding (birth in the margin, teleport, stationary animated root) and no flag in any variant that plays it; a body crossing the 4:3 edge alone is *soft* (look, then promote).
A *hole* and an *edge streak* are discontinuities at the 4:3 edge, compared row by row with the strip of the 4:3 picture right beside the margin: a hole is a margin far darker than that
edge strip with a sharp step across the 4:3 edge (or near-black beside a lit edge), not a dark scene or a fade to black; a streak is a margin whose rows are one flat colour (or the edge column
smeared across the margin) while the 4:3 edge strip beside them has texture, not fog or a flash; a near-uniform 4:3 picture (a fade or a flash) is not judged for hole or streak. A *reveal* (the reverse hole: a margin lit while the 4:3 picture beside it goes dark) judges the 3D layer alone on a second capture of the same frames made with `P4PC_NO_2D=1` (a sweep/test switch in `src/render/p4gl_im2d.c` that drops the Im2D draws: HUD, message box, busts, 2D fades), so a dialogue bust or box in the margin is no reveal and only a lit 3D margin beside a dark 3D picture is flagged. Judging the 3D layer alone does not hide a 2D overlay that stops short of a screen edge: a **2d-gap** is a dark 2D overlay whose straight vertical edge lies inside a margin (the margin runs dark from the 4:3 edge out to one column, then lit to the screen edge, with a >32 luma step across the line on >=50% of the band rows) while the 3D-only capture of the same frame shows content where it is dark (a visible 3D picture and a lit inner 35% of that margin), and the line is **static** over the run of frames: the same x within 6 px on consecutive sampled frames of the shot (at least 10 flips apart; the sweep's stride is >= 45 flips). A horizontal wipe moves its edge every flip (the fade/wipe's wipe, callback `001221a0`: 584/640 -> 876/960 in one frame) and does not match; a static gap is a hard flag even when reveal is cleared.
The review page lists flagged shots first, then soft and proposed shots as cells (the 4:3 reference and the 16:9 margins of the shot's first, middle and last visible frames) with check boxes that build
the lines to promote (`promote --ids`), then the shots that were not visible, the incomplete ones, and every event that was never played, unfinished or stalled: **unvisited is not a pass**.

`tests/render_smoke.c` (`event_shot_frame`) pins the margins, the rectangle, the unscissored 2D layer, the repaint after a clear, the switch on the cut and the `wide` setting;
`tests/widescreen_event_shot_gate.sh` plays the Okina mall event (850:6, Daisuke waits at the left edge) at 16:9 and 21:9: the margins stay black with zero motion (`matte`), the event certified is wide (`wide`); and the Velvet Room's
first event (450:2, with only its shot @41 certified) shows the picture change on the flip of a cut (`cut`: the update that decides it runs at flip F and its picture is presented as flip F + 1). `tests/event_certified_test.py` keeps `src/render/p4gl_event_certified.inc` (generated by `tools/gen_event_certified.py`) equal to the list.

## Pacing

The scheduler tick is 60 Hz, not the display refresh. Retail game updates/presents
normally run at 30 Hz on that tick, as on PS2; a ~33.3 ms flip interval is expected.
`p4pc_vsync_wait` waits for the next tick; deadlines advance by whole periods from the
first tick to avoid accumulated drift. A tick missed by a whole period resynchronizes
to now instead of replaying lost frames. When idle, the scheduler sleeps until 50 us
before the tick and spins the remainder with the CPU's pause hint (`P4PC_SPIN_US` sets the tail; it was 0.3 ms of an empty loop).

### Why a frame a little over one tick costs more than one tick

The game paces itself with two waits per update, not one. The flip (`p4pc_vsync_wait`) waits for the next 60 Hz tick after the
frame's work. The end-of-frame service task (`hMaestroUpdateServicesTask` -> `func_0050cd80` -> `func_004ccc98`) then calls
`ADXM_WaitVsync`, a `SleepThread` that only the CRI server's VBLANK pass wakes (`func_004ccbf0`). The pass runs behind the game's
field gate (`FldShadow_PollIntcBit13`), so on one VBLANK in two. An update therefore spans two ticks as long as its work and the
flip's wait end before the next pass tick; if the pass fires while the thread is still working, the handshake is not armed, the
pass wakes nobody, and the thread sleeps to the pass after it (`P4PC_KT_WHY=1` prints these waits per flip; the 3-4 tick flips are
this). On the host clock the work is counted in real time, so a frame whose CPU work (game thread, plus any wait for the render
thread or the swap) is over 16.7 ms drops from 30 to 15-20 fps while the average load is a third of a core. [INFERENCE: the
console runs the same chain, so a retail frame that runs long steps down the same way; no retail trace of a heavy scene was
taken.]

### `P4PC_PACING`

- `legacy` (`P4PC_PACING=legacy`): the scheduler clock is the host's, as above.
- `carry` (`P4PC_PACING=carry`): the scheduler clock is the virtual clock's: it advances only when every thread waits, by jumping
  to the next timer, so the game sees the tick sequence an infinitely fast CPU would see and every update spans two ticks. The
  host paces it instead: a timer is served at `anchor + (scheduler time - anchor) * 4 / rate` and not before. A frame that needs up
  to two ticks of host time still flips on time, and a slow frame is made up by the idle time of the frames after it. When a tick
  is more than three ticks late (a hitch, a load, the app in the background) the anchor moves to now instead of replaying the lost
  time. The guest's sequence of VBLANK handlers, thread switches and timer callbacks is the one of a `P4PC_VIRTUAL_CLOCK=1` run,
  which the scene gates and lockstep already pin; only the real time between them changes. The audio device and movie clock are
  the real ones in both modes. Practice speed (`p4.pace`) changes the anchor's rate.

A virtual-clock or turbo run ignores the switch. Unset, a player run uses `carry` (on macOS too since the render thread went on there; test and harness runs
(`p4cfg_player_run()` false) use `legacy`. `P4PC_PACE_LOG=1` adds a line with the carried time's sleeps, resyncs and lateness.

VSync only holds a finished frame for the display's next blank. `auto` disables that
wait below 59 Hz because a display period would otherwise slow the game. Tearing is
then possible. A 60 Hz display and the scheduler are not phase locked; an occasional
repeat/skip is possible. `P4PC_PACE_LOG=1` reports mean/longest period and the legacy
count over 20 ms every 600 flips; that count is not a 30 Hz hitch metric.
`P4PC_PACE_TRACE` provides individual intervals and host-thread CPU accounting;
classify hitches above approximately 40 ms. Virtual-clock/turbo runs disable swap
waiting; their deterministic scheduler and audio policy is described in
[performance](performance.md).
