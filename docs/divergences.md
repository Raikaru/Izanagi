# Divergences from the PS2 game

<!-- Generated from config/divergences.json by tools/divergences.py --write. Edit the JSON, not this page. -->

Where this port differs from the PS2 game **on purpose**, with the switch that selects each difference and the code that owns it. Differences that are bugs, missing features or measurement gaps are not listed here; the verification documents track those ([testing](platform/testing.md), [numeric determinism](platform/numeric_determinism.md), lockstep (private documentation)).

How to read an entry: **Game state** says whether the difference can change discrete game state (the things a PS2 save or a retail trace would show: RNG, battle numbers, story flags). Presentation-only entries (`no`) change what is drawn, heard or paced, never what the game decides. **Status** is `accepted`, `to-check` (part of the effect is not audited yet; the entry says what) or `diagnostic` (reachable only through a developer switch).

Defaults differ between a player run and a test or harness run: gates and tests run with no settings file (`scale:1`, `legacy` pacing, no mods, no packs), so every entry below is off or at the PS2 value in them unless the entry says otherwise ([settings](platform/settings.md#file-and-precedence)).

## Index

| Id | Difference | Switch | Game state | Status |
|---|---|---|---|---|
| [DIV-VIDEO-RESOLUTION](#div-video-resolution) | Render resolution above 640x448 | `video.resolution`, `P4PC_RESOLUTION` | no | accepted |
| [DIV-VIDEO-HUD-FILTER](#div-video-hud-filter) | Smoothed interface above 640x448 | `video.hud_filter`, `P4PC_HUD_FILTER` | no | accepted |
| [DIV-VIDEO-ASPECT](#div-video-aspect) | Widescreen camera (16:9 / auto / N:M) | `video.aspect`, `P4PC_ASPECT`, `video.cutscene_fov` ... | no | to-check |
| [DIV-VIDEO-MOVIE-FIT](#div-video-movie-fit) | Movie picture fit | `video.movie_fit`, `P4PC_MOVIE_FIT` | no | accepted |
| [DIV-VIDEO-MOVIE-FILTER](#div-video-movie-filter) | Smoothed movies above 640x448 | `video.movie_filter`, `P4PC_MOVIE_FILTER` | no | accepted |
| [DIV-VIDEO-WINDOW](#div-video-window) | Window, fullscreen, picture fit and presentation path | `video.fullscreen`, `video.width`, `video.height` ... | no | accepted |
| [DIV-VIDEO-VSYNC](#div-video-vsync) | Display vsync policy | `video.vsync`, `P4PC_VSYNC` | no | accepted |
| [DIV-VIDEO-DELTA-TIME](#div-video-delta-time) | Delta-time update above 30 Hz (field free roam) | `video.framerate`, `P4PC_FRAMERATE`, `P4PC_DT_LOG` ... | no | to-check |
| [DIV-RENDER-GLES-SEAM](#div-render-gles-seam) | RenderWare back end replaced by OpenGL ES / OpenGL | `P4PC_GL_API` | no | accepted |
| [DIV-RENDER-RAIN-HAZE](#div-render-rain-haze) | Rain haze: the GS's per-layer blend floor | `P4PC_GS_BLEND_PTANK`, `P4PC_PTANK_BIAS`, `P4PC_PTANK_EXACT` ... | no | accepted |
| [DIV-RENDER-ZF-ANDROID](#div-render-zf-android) | Android draws ADD/SUB (ALPHA_1 0x48 / 0x42 / 0x68 / 0x62) Im2D layers with the GL blend | `P4PC_GS_BLEND_IM2D_ZF` | no | to-check |
| [DIV-RENDER-TITLE-COVER-WIDE](#div-render-title-cover-wide) | Title cover at 16:9 / 21:9: the backdrop is stretched to the wide frame, the rest is the retail 4:3 draw list | `P4PC_GS_BLEND_IM2D_ZF` | no | accepted |
| [DIV-RENDER-THREAD](#div-render-thread) | Render thread, one frame in flight | `P4PC_RENDER_THREAD_DEPTH` | no | accepted |
| [DIV-RENDER-GPU-SKIN](#div-render-gpu-skin) | Skinned models blended in the vertex shader | `P4PC_GPU_SKIN`, `P4PC_GPU_SKIN_DIAG` | no | accepted |
| [DIV-PACING-CARRY](#div-pacing-carry) | Carry pacing on the scheduler clock | `P4PC_PACING`, `P4PC_PACE_LOG`, `P4PC_PACE_TRACE` | no | accepted |
| [DIV-PACING-PRACTICE](#div-pacing-practice) | Practice speed (p4.pace) | `p4.pace` | yes | accepted |
| [DIV-AUDIO-MIXER](#div-audio-mixer) | Native mixer instead of the SPU2 model | always | no | to-check |
| [DIV-AUDIO-LIMITER](#div-audio-limiter) | Output soft limiter | always | no | accepted |
| [DIV-AUDIO-VOLUME](#div-audio-volume) | Player volume and category gains | `audio.volume`, `P4PC_VOLUME` | no | accepted |
| [DIV-AUDIO-LATENCY](#div-audio-latency) | Audio output path (audio.latency) | `audio.latency`, `P4PC_AUDIO_LATENCY` | no | accepted |
| [DIV-INPUT-MAPPING](#div-input-mapping) | Keyboard and gamepad mapping, extra dead zone | `input.deadzone`, `input.axis_scale`, `input.kb.*` ... | no | accepted |
| [DIV-INPUT-TOUCH](#div-input-touch) | Touch controls on phones | `input.touch_scroll`, `input.touch_layout`, `input.touch_pad` | no | accepted |
| [DIV-UI-CONFIG-ROWS](#div-ui-config-rows) | PC rows in the game's Config screen | always | no | accepted |
| [DIV-MOVIE-DECODE](#div-movie-decode) | Movies decoded by the port, not Sofdec | always | no | accepted |
| [DIV-SAVE-FOLDER-CARD](#div-save-folder-card) | Memory cards are host folders | `P4PC_SAVE_DIR` | no | accepted |
| [DIV-DISC-IN-PLACE](#div-disc-in-place) | The disc image is read in place | `game.iso`, `P4PC_ISO` | no | accepted |
| [DIV-MODS-LUAU](#div-mods-luau) | Luau mod API (opt-in packages) | `mods.enabled`, `mods.load_order`, `mods.directory` ... | yes | accepted |
| [DIV-PACKS-CONTENT](#div-packs-content) | Content packs (texture replacement) | `packs.enabled`, `packs.directory`, `P4PC_PACKS` ... | no | accepted |
| [DIV-MOD-CHALLENGE](#div-mod-challenge) | Bundled mod: Challenge modes | `mod:p4pc.challenge` | yes | accepted |
| [DIV-MOD-FUSION-ARTS](#div-mod-fusion-arts) | Bundled mod: Fusion Arts | `mod:p4pc.fusion-arts` | yes | accepted |
| [DIV-MOD-HARDMODE](#div-mod-hardmode) | Bundled mod: Hard mode | `mod:p4pc.hardmode` | yes | accepted |
| [DIV-MOD-PHYSSPLIT](#div-mod-physsplit) | Bundled mod: Physical Split | `mod:p4pc.physsplit` | yes | accepted |
| [DIV-MOD-YU-ARSENAL](#div-mod-yu-arsenal) | Bundled mod: Wild Card Arsenal | `mod:p4pc.yu-arsenal` | yes | accepted |
| [DIV-MOD-AILMENTS](#div-mod-ailments) | Bundled mod: Freeze and Shock library | `mod:p4pc.ailments` | yes | accepted |
| [DIV-MOD-PRACTICE](#div-mod-practice) | Bundled mod: Practice tools | `mod:p4pc.practice` | yes | accepted |
| [DIV-MOD-QOL](#div-mod-qol) | Bundled mod: Quality of life | `mod:p4pc.qol` | no | accepted |
| [DIV-MOD-QOL-CAMERA-WALL-TURN](#div-mod-qol-camera-wall-turn) | QoL WALL TURN: the field camera at a wall pushes in without turning | `mod:p4pc.qol`, `camera_wall_turn` | no | accepted |
| [DIV-MOD-RANDOMIZER](#div-mod-randomizer) | Bundled mod: Seeded randomizer | `mod:p4pc.randomizer` | yes | accepted |
| [DIV-GOLDEN-MODE](#div-golden-mode) | Golden mode (game.mode = golden) | `game.mode`, `P4PC_MODE`, `golden.hca_key` | yes | accepted |
| [DIV-HOST-SFD-KEY-GUARD](#div-host-sfd-key-guard) | SFD condition key bounds guard | always | no | accepted |
| [DIV-DIAG-PERTURBING](#div-diag-perturbing) | Developer switches that change behaviour | `P4PC_EE_ROUNDING`, `P4PC_HEAP_CHECK`, `P4PC_TRAP_CONTINUE` ... | yes | diagnostic |
| [DIV-RENDER-WIDE-VOID-FILL](#div-render-wide-void-fill) | Widescreen margins: the void past a level's geometry is filled | `P4PC_VOID_FILL` | no | accepted |
| [DIV-RENDER-WIDE-WALL-PATCH](#div-render-wide-wall-patch) | Widescreen near-plane patches: a shade is cut where its wall is cut | `P4PC_WIDE_WALL_PATCH` | no | accepted |
| [DIV-RENDER-WIDE-GROUND-SKIRT](#div-render-wide-ground-skirt) | Widescreen ground skirts: the PS2 room's ground continues past its cut | `P4PC_WIDE_WALL_PATCH` | no | accepted |
| [DIV-RENDER-EVENT-SHOT-MATTE](#div-render-event-shot-matte) | Widescreen event shots: an unchecked shot is the 4:3 picture with black side mattes | `video.event_shots`, `P4PC_EVENT_SHOTS`, `P4PC_EVENT_CERTIFIED` ... | no | accepted |

## Video and presentation

### DIV-VIDEO-RESOLUTION

**Render resolution above 640x448**

- **PS2:** The GS draws a 640x448 frame.
- **Port:** The render target can be larger (native, native:N, WxH, scale:N). A player run with no setting draws at native:3 on a computer and native:2 on a phone (the first launch on a low-tier phone GPU, Adreno 620 and below or a small Mali, writes 960x672, 1.5x, into the settings file once; the Config row offers it, the player can change it, nothing changes it during play); test and harness runs draw at scale:1, which is what the gates measure. Guest coordinates stay 640x448; UI coverage follows GS pixel cells.
- **Switch:** `video.resolution`, `P4PC_RESOLUTION`
- **Default:** player run: native:3 (computer) / native:2 (phone; 960x672 written once on a low-tier GPU's first launch); gates: scale:1
- **Game state:** no, presentation only
- **How it shows:** Sharper 3D and UI edges; sampler rules are kept, so textures stay as the game filters them.
- **Status:** accepted
- **Code:** [`src/platform/config/p4cfg.c`](../src/platform/config/p4cfg.c), [`src/render/p4gl_context.c`](../src/render/p4gl_context.c), [`engine/src/render/p4gl_readback.h`](../engine/src/render/p4gl_readback.h)
- **Docs:** [`docs/platform/video_presentation.md`](platform/video_presentation.md)

### DIV-VIDEO-HUD-FILTER

**Smoothed interface above 640x448**

- **PS2:** The interface is drawn into a 640x448 frame; a larger screen shows each of its pixels as a block (the video output's own scaling).
- **Port:** Above the native sample grid the interface (menus, text, icons, portraits, gauges) is drawn in one of three ways. pixel: every GS sample fills its whole physical cell, an exact area upscale (unequal 2 and 3 pixel blocks at a fractional ratio, stair-steps on diagonals); the baseline the gates measure. smooth: continuous coverage at the output resolution with the game's own NEAREST/LINEAR sampler, so edges are not stair-stepped. sharp: smooth plus sharp-bilinear sampling of linear-filtered textures (texel interiors stay crisp, the blend between two texels is one output pixel wide). Frame and camera copies (afterimage, haze, blur), movies, 3D and every offscreen target are unchanged; at the native size (native:1, scale:1) the setting does nothing. Guest coordinates, draw order, alpha/depth/DATE rules and game state are untouched. Golden mode draws its interface through the same path.
- **Switch:** `video.hud_filter`, `P4PC_HUD_FILTER`
- **Default:** player run: sharp; gates and test runs: pixel
- **Game state:** no, presentation only
- **How it shows:** Less jagged, evenly spaced text and icon edges at 1080p, 1440p, 4K and on a phone; sprite and glyph art is still the 1x PS2 picture, only sharper-looking, not redrawn.
- **Status:** accepted
- **Code:** [`src/platform/config/p4cfg.c`](../src/platform/config/p4cfg.c), [`src/render/p4gl_im2d.c`](../src/render/p4gl_im2d.c), [`src/render/p4gl_context.c`](../src/render/p4gl_context.c)
- **Docs:** [`docs/platform/video_presentation.md`](platform/video_presentation.md)

### DIV-VIDEO-ASPECT

**Widescreen camera (16:9 / auto / N:M)**

- **PS2:** Every 3D camera has the fixed 4:3 view window.
- **Port:** With video.aspect 16:9, auto or any fixed N:M (21:9, 16:10), every perspective RenderWare camera (field, battle and event/cutscene cameras alike; camera-texture targets excepted) gets a horizontally wider view window while the vertical view is kept (Hor+). The view matrix, clip planes and bounding box are rebuilt from the wider window, so RenderWare's own culling widens with it. The interface stays 4:3 in the centre; the battle party portraits hang from the right edge at Persona 4 Golden's size and keep the command menu's size and place when the game draws the panel larger (Rush, the target select, the action cut-ins). video.cutscene_fov=wide additionally zooms event cameras the way PCSX2's widescreen patch does (docs/platform/video_presentation.md); the default (matched) keeps the Hor+ view described above.
- **Switch:** `video.aspect`, `P4PC_ASPECT`, `video.cutscene_fov`, `P4PC_CUTSCENE_FOV`
- **Default:** 4:3 (no change)
- **Game state:** no, presentation only
- **How it shows:** More of the world visible at the left and right edges; anything the game culls by its own 4:3 test (NPC, sector or effect visibility decided in game code, not in RenderWare) can pop at the screen edge. That game-side culling has not been audited (PS2PortAudit R9).
- **Status:** to-check (open: Audit game-side visibility decisions at 16:9, 21:9 and 32:9 (field sectors, NPCs, shadow/fog planes, dungeon walls).)
- **Code:** [`src/render/p4gl_camera.c`](../src/render/p4gl_camera.c), [`src/render/p4gl_context.c`](../src/render/p4gl_context.c)
- **Docs:** [`docs/platform/video_presentation.md`](platform/video_presentation.md), [`docs/renderer_port.md`](renderer_port.md)

### DIV-VIDEO-MOVIE-FIT

**Movie picture fit**

- **PS2:** Movies play at their authored picture with its letterboxing.
- **Port:** bars (default) keeps that picture; zoom fills the selected aspect uniformly with centred cropping; stretch fills non-uniformly; fill draws the whole picture as bars does over a dimmed, blurred copy of the picture itself that covers the bars (nothing is cropped, so burned-in subtitles stay whole); crop cuts only the movie's own pure-black letterbox rows inside the 640x448 picture (measured per frame from the decoded planes, five-frame hysteresis, subtitle rows stay picture), scales the content to the screen height without cropping it and fills the sides with the dimmed, blurred picture. The movie quad's texture coordinates stop at the picture's last texel (the game's run one texel into the GS texture's padding, which here was transparent black and showed as a light line along the right and bottom edge: public issue 44) and the movie texture is exactly the picture, clamped to its edge. Decoded pixels, guest vertices and movie clocks are untouched; only the draw seam changes.
- **Switch:** `video.movie_fit`, `P4PC_MOVIE_FIT`
- **Default:** bars (no change)
- **Game state:** no, presentation only
- **How it shows:** Cropped or stretched movies when not bars; blurred picture colours beside the movie with fill, or with crop for its own black bars at the screen height; the movie's last column and row are the picture's own, not a half-blended edge.
- **Status:** accepted
- **Code:** [`src/render/p4gl_context.c`](../src/render/p4gl_context.c), [`src/render/p4gl_im2d.c`](../src/render/p4gl_im2d.c), [`src/render/p4gl_raster.c`](../src/render/p4gl_raster.c), [`src/movie/movie_upload.c`](../src/movie/movie_upload.c)
- **Docs:** [`docs/platform/movies.md`](platform/movies.md), [`docs/platform/video_presentation.md`](platform/video_presentation.md)

### DIV-VIDEO-MOVIE-FILTER

**Smoothed movies above 640x448**

- **PS2:** The movie is a 640x448 picture drawn into the 640x448 frame; a larger screen shows each of its pixels as a block (the video output's own scaling).
- **Port:** Above the native sample grid a movie is drawn in one of three ways. pixel: every GS sample fills its whole physical cell (hard blocks, uneven 2 and 3 pixel widths at a fractional ratio); the baseline the gates measure. smooth: the picture is sampled at the output pixel with a bilinear filter. cubic: Catmull-Rom bicubic at the output pixel (sharper than smooth). Decoded pixels, the player and the movie clock are untouched; at the native size (native:1, scale:1, bars) the setting does nothing.
- **Switch:** `video.movie_filter`, `P4PC_MOVIE_FILTER`
- **Default:** player run: smooth; gates and test runs: pixel
- **Game state:** no, presentation only
- **How it shows:** A movie without stair-steps or blocks at 1080p and above; the picture is still the 640x448 original, not re-rendered.
- **Status:** accepted
- **Code:** [`src/platform/config/p4cfg.c`](../src/platform/config/p4cfg.c), [`src/render/p4gl_im2d.c`](../src/render/p4gl_im2d.c), [`src/render/p4gl_context.c`](../src/render/p4gl_context.c)
- **Docs:** [`docs/platform/movies.md`](platform/movies.md), [`docs/platform/video_presentation.md`](platform/video_presentation.md)

### DIV-VIDEO-WINDOW

**Window, fullscreen, picture fit and presentation path**

- **PS2:** A television signal; no window.
- **Port:** A resizable or fullscreen window (F11, Alt+Enter), a fit policy (stretch, 4:3 bars, integer multiple) and a present path (blit offscreen then fit, or draw directly) that the port chooses from the other video settings.
- **Switch:** `video.fullscreen`, `video.width`, `video.height`, `video.fit`, `video.present`, `P4PC_FULLSCREEN`, `P4PC_WINDOW_W`, `P4PC_WINDOW_H`, `P4PC_PRESENT_FIT`, `P4PC_PRESENT`
- **Default:** desktop player template: 1280x960 window, fit 4:3, present blit; no-file gates: 640x448, stretch, auto
- **Game state:** no, presentation only
- **How it shows:** Bars, scaling filters (nearest at 1:1, linear otherwise) and a window instead of a TV picture.
- **Status:** accepted
- **Code:** [`src/platform/config/p4cfg.c`](../src/platform/config/p4cfg.c), [`src/render/p4gl_context.c`](../src/render/p4gl_context.c)
- **Docs:** [`docs/platform/video_presentation.md#present-and-window`](platform/video_presentation.md#present-and-window)

### DIV-VIDEO-VSYNC

**Display vsync policy**

- **PS2:** The GS flips on the console's own vertical blank.
- **Port:** auto waits for the display's blank unless the display runs below 59 Hz; on always waits; off never waits. A 60 Hz display and the 60 Hz scheduler are not phase locked, so an occasional repeated or skipped display frame is possible; tearing is possible with vsync off.
- **Switch:** `video.vsync`, `P4PC_VSYNC`
- **Default:** auto
- **Game state:** no, presentation only
- **How it shows:** Occasional repeated frame or tearing.
- **Status:** accepted
- **Code:** [`src/platform/config/p4cfg.c`](../src/platform/config/p4cfg.c), [`src/render/p4gl_context.c`](../src/render/p4gl_context.c)
- **Docs:** [`docs/platform/video_presentation.md#pacing`](platform/video_presentation.md#pacing)

### DIV-VIDEO-DELTA-TIME

**Delta-time update above 30 Hz (field free roam)**

- **PS2:** One update every 33.3 ms (two VBLANKs); all game state advances in whole ticks.
- **Port:** With video.framerate above 30 (a player run's default is 60; tests, gates and the lockstep run at 30) the update runs at that rate while every task alive is one the delta-time roster knows (the field's free roam so far): continuous state (the player's step, heading turns, the camera's orbit and recovery, the animation clock, the filter blend) advances by the update's share of a tick, and everything discrete (counters, waits, animation switches, random draws, triggers, pad edges, the disc, sound and CRI services) stays on the 30 Hz tick. Held buttons and sticks are sampled every update. Any other game state (events, menus, battles, shops, loading, effects) runs the plain 30 Hz update, and at 30 the game's memory, draw calls, random draws and pad reads are those of a build without the mode.
- **Switch:** `video.framerate`, `P4PC_FRAMERATE`, `P4PC_DT_LOG`, `P4PC_DT_PROBE`
- **Default:** player run: 60; test/harness: 30
- **Game state:** no, presentation only
- **How it shows:** Smoother motion in the field at the chosen rate; NPCs and effects still step at 30 Hz in this slice; one whole-tick step of motion when the mode switches off; a mod's pad override and the lockstep tape act at the tick. Event, battle and random timing are designed to equal the PS2's at every rate and are only proven for the field walk so far.
- **Status:** to-check (open: Slice 1 covers the field free roam only: NPCs, followers, effects, events, battle and the menus still run at 30 Hz; the rate sweep proves the field walk (same distance in the same ticks at 30 and 60) and has not been run at 120 and 144 on the event, battle and RNG corpora; the audio path (no ADXM wait while the mode is on) has not been listened to on the owner's machine.)
- **Code:** [`src/platform/dt.c`](../src/platform/dt.c), [`src/platform/dt_core.c`](../src/platform/dt_core.c), [`include/p4pc/dt.h`](../include/p4pc/dt.h), [`src/platform/kernel_thread.c`](../src/platform/kernel_thread.c), [`config/mirror_fixes.txt`](../config/mirror_fixes.txt)
- **Docs:** [`docs/platform/delta_time.md`](platform/delta_time.md)

### DIV-RENDER-WIDE-VOID-FILL

**Widescreen margins: the void past a level's geometry is filled**

- **PS2:** The 4:3 camera never sees past the end of a level's geometry; a pixel no draw wrote keeps the camera's clear colour (black in most places).
- **Port:** At a wider aspect, after the world pass of a widened camera, the margins outside the centred 4:3 picture get their unwritten pixels (depth cleared, colour still the clear colour) from the nearest written pixel towards the middle of the same row (averaged over 17 rows), when that pixel lies inside the margin. Pixels the world covers, the 4:3 picture's own area and a 4:3 target are untouched; screen-model cut-ins keep their black margins.
- **Switch:** `P4PC_VOID_FILL`
- **Default:** on at a wider aspect than 4:3; no effect at 4:3
- **Game state:** no, presentation only
- **How it shows:** No black blocks at the edges of 16:9 and wider pictures where a level's geometry ends (the fill is a streak of the edge pixels, not new scenery).
- **Status:** accepted
- **Code:** [`src/render/p4gl_camera.c`](../src/render/p4gl_camera.c), [`src/render/p4gl_gl.c`](../src/render/p4gl_gl.c)
- **Docs:** [`docs/platform/video_presentation.md`](platform/video_presentation.md)

### DIV-RENDER-WIDE-WALL-PATCH

**Widescreen near-plane patches: a shade is cut where its wall is cut**

- **PS2:** The 4:3 camera of a room that stands almost against a wall never sees where the near plane (100 units) cuts the surfaces on that wall. Two surfaces a few units apart (the Dojima living room's dark curtain and the translucent shade 2.4 units in front of it) are cut at the same depth but at different places of a wider picture.
- **Port:** At a wider aspect (a widened camera only) a table (field, room, vertex and triangle counts, world position of one atomic) gives that atomic its own near-plane cut, a fraction of the camera's: the living room's shade (field 7 room 2) is cut at 0.9325 of the near plane, where the curtain behind it is cut, so the shade covers exactly what the curtain covers. The room's widened camera takes the smallest fraction as its own near plane (so the graphics API does not cut the shade earlier); every other draw is still cut at the retail near plane. 4:3 and rooms without an entry are untouched.
- **Switch:** `P4PC_WIDE_WALL_PATCH`
- **Default:** on at a wider aspect than 4:3 in the listed rooms; no effect at 4:3
- **Game state:** no, presentation only
- **How it shows:** No lighter bluish strip along the left edge of the Dojima living room at 16:9 and wider (public issue 29): the curtain is shaded all the way to the edge.
- **Status:** accepted
- **Code:** [`src/render/p4gl_atomic.c`](../src/render/p4gl_atomic.c), [`src/render/p4gl_camera.c`](../src/render/p4gl_camera.c)
- **Docs:** [`docs/platform/video_presentation.md`](platform/video_presentation.md)

### DIV-RENDER-WIDE-GROUND-SKIRT

**Widescreen ground skirts: the PS2 room's ground continues past its cut**

- **PS2:** A 4:3 room is authored to the edge of what its camera can see: the street of the Dojima residence (field 7 room 1) ends in a vertical cut of its road and bank a little right of the 4:3 picture, where a wider camera sees nothing.
- **Port:** At a wider aspect (a widened camera only) a table (field, room, vertex and triangle counts and world position of one atomic, a set of its materials, a direction and a length) draws the atomic a second time with extra triangles: every boundary edge of the chosen materials' triangles that lies past a distance along the direction is extruded along it in its own triangle's plane, with the texture coordinates continued by the triangle's own mapping and the colours and normals of the edge's vertices. The data is the PS2 room's own (no Persona 4 Golden asset). Rooms without an entry, 4:3 pictures and P4PC_WIDE_WALL_PATCH=0 are untouched.
- **Switch:** `P4PC_WIDE_WALL_PATCH`
- **Default:** on at a wider aspect than 4:3 in the listed rooms; no effect at 4:3
- **Game state:** no, presentation only
- **How it shows:** The road and the bank of the Dojima street continue to the right edge of a 16:9 or wider picture instead of ending in black or a smeared block (public issue 44).
- **Status:** accepted
- **Code:** [`src/render/p4gl_atomic.c`](../src/render/p4gl_atomic.c)
- **Docs:** [`docs/platform/video_presentation.md`](platform/video_presentation.md)

### DIV-RENDER-EVENT-SHOT-MATTE

**Widescreen event shots: an unchecked shot is the 4:3 picture with black side mattes**

- **PS2:** An event (cutscene) is staged for the 4:3 frame: the game parks characters and props just outside it, and nothing beside the picture was ever built or animated to be seen.
- **Port:** At a wider aspect, every shot of an event's camera (a run of the enabled scene camera between two cuts, named event major:minor@F with F the event's frame when it began; a cut is a change of the camera resource, of its command parameters or a placement) that is not in config/widescreen_event_certified.txt (or P4PC_EVENT_CERTIFIED) is drawn with the original field of view, its 3D draws scissored to the centred 4:3 rectangle and the two side margins opaque black. The 2D layers keep their wide layout. The picture changes on the frame of the cut, with no blend. A shot the sweep has certified is drawn wide (video.cutscene_fov decides matched or wide, and the parked-character hide stays for it). Field, battle and menu cameras are never matted.
- **Switch:** `video.event_shots`, `P4PC_EVENT_SHOTS`, `P4PC_EVENT_CERTIFIED`, `P4PC_EVENT_SHOT_LOG`
- **Default:** safe (matted until certified) at a wider aspect than 4:3; no effect at 4:3; `wide` draws every shot wide
- **Game state:** no, presentation only
- **How it shows:** A cutscene of a 16:9 or wider picture never shows what lies beside the 4:3 staging (characters walking in place at the edge, set ends); certified shots fill the whole picture.
- **Status:** accepted
- **Code:** [`src/render/p4gl_camera.c`](../src/render/p4gl_camera.c), [`src/render/p4gl_gl.c`](../src/render/p4gl_gl.c), [`overrides/00288af0.c`](../overrides/00288af0.c), [`overrides/00146e60.c`](../overrides/00146e60.c), [`overrides/0026db60.c`](../overrides/0026db60.c), [`overrides/0026c310.c`](../overrides/0026c310.c)
- **Docs:** [`docs/platform/video_presentation.md`](platform/video_presentation.md)

## Renderer

### DIV-RENDER-GLES-SEAM

**RenderWare back end replaced by OpenGL ES / OpenGL**

- **PS2:** RenderWare's PS2 pipeline drives the GS and VU1 microprograms.
- **Port:** The RenderWare device seam is replaced: atomics, world sectors, Im2D, Im3D and PTank draw through GLES 3.0 shaders (desktop OpenGL 3.3 core with P4PC_GL_API=gl); GS state that the game uses (alpha test with AFAIL pass, DATE, colour/depth masks, blend, frame/Z copies) is decoded into that state. No VU1 program runs.
- **Switch:** `P4PC_GL_API`
- **Default:** OpenGL ES 3.0 subset
- **Game state:** no, presentation only
- **How it shows:** Pixel differences against a PS2 capture on GPU rounding, filtering and driver behaviour; the scene gates bound them against retail captures.
- **Status:** accepted
- **Code:** [`src/render/p4gl_atomic.c`](../src/render/p4gl_atomic.c), [`src/render/p4gl_gl.c`](../src/render/p4gl_gl.c), [`src/render/p4gl_raster.c`](../src/render/p4gl_raster.c)
- **Docs:** [`docs/renderer_port.md`](renderer_port.md), [`docs/platform/video_presentation.md#present-and-window`](platform/video_presentation.md#present-and-window)

### DIV-RENDER-RAIN-HAZE

**Rain haze: the GS's per-layer blend floor**

- **PS2:** The GS computes a fragment's alpha as an integer ((texel alpha * vertex alpha) >> 7) and blends each layer into the 8-bit frame as Cd = Cd + ((Cs - Cd) * As >> 7), flooring every layer. The field rain's haze is about twenty screen-sized PTank sprites of fragment alpha 2 to 4 of 128, about seven of them over any pixel.
- **Port:** Im3D and PTank draws take the GS's fog stage and the integer fragment alpha (p4gl_im3d.c). The PTank draws (ALPHA_1 0x44) then blend as the GS does, layer by layer: on a desktop context the fragment shader reads the destination from a copy of the pixels the draw covers (the draw is split into layers of quads that overlap no earlier quad of their layer, one copy per layer), on an ES context with GL_EXT_shader_framebuffer_fetch from the frame buffer, and writes Cd + ((Cs - Cd) * As >> 7) exactly. On a phone-class context (ES with the fetch extension and a colour output that rounds to nearest, as its blend does) the same result comes from the GL blend itself: the GL blend rounds a layer where the GS floors it, and rounding the real sum less half a step is the floor, so the shader lowers the source colour by 64 / As steps (As the 0..128 fragment alpha, for As 1 to 16) and no destination is read. That form is exact while the lowered colour stays above zero (a haze colour darker than 64 / As steps rounds as the plain blend does). Against the exact form on an Adreno 650, 99.7 percent of the pixels of the shopping-district rain frame and 94 percent of the flood frame are identical and the rest one level off, and both score the same against the retail frame (shopping 2.128 / 2.128 percent, flood 1.933 / 1.941; the GL blend 2.778 / 2.509). Cost on a Galaxy S20+ in ms per flip (GL blend / exact with the fetch / bias form): the rain scene 5.27 / 5.87 / 5.25, the field-68 corridor 13.36 / 18.82 / 13.91. The bias form would be one level off per layer on a context whose blend does not round to nearest: the colour-output probe keeps such contexts (llvmpipe floors both) on the exact form, and a startup probe (probe_ptank_bias, p4gl_gl.c) measures the rest: it blends 32 layers of the haze's alphas 2 to 4 of 128 over every destination level with the bias statement and compares the result with the integer blend; a GPU that lands more than 2 levels off, or more than 1 level off on over 1 percent of the judged pixels, takes the exact form (an Adreno 650 measures one level at most, never two; P4PC_PTANK_PROBE=0 keeps the bias form, =fail forces the exact one). A public report from an Adreno 619 still showed the columns with the bias form on (public issue 34). Before this the blend rounded once per layer, so a stack of faint layers ended about 4 percent brighter than retail and, where one more layer overlapped, left columns in the rain (public issue 34).
- **Switch:** `P4PC_GS_BLEND_PTANK`, `P4PC_PTANK_BIAS`, `P4PC_PTANK_EXACT`, `P4PC_PTANK_PROBE`
- **Default:** always (rain and fog weather; the bias form on phone-class contexts, the exact form elsewhere)
- **Game state:** no, presentation only
- **How it shows:** The rain's haze is as bright as the PS2's, evenly over the 3D picture and without columns where one more layer overlaps; the rain tone gates (scenes weather-*-w1 of the retail corpus) hold the size; clear and cloudy days are unaffected.
- **Status:** accepted
- **Code:** [`src/render/p4gl_im3d.c`](../src/render/p4gl_im3d.c), [`src/render/p4gl_gl.c`](../src/render/p4gl_gl.c), [`src/render/p4gl_atomic.c`](../src/render/p4gl_atomic.c)
- **Docs:** [`docs/renderer_port.md`](renderer_port.md)

### DIV-RENDER-ZF-ANDROID

**Android draws ADD/SUB (ALPHA_1 0x48 / 0x42 / 0x68 / 0x62) Im2D layers with the GL blend**

- **PS2:** The GS adds or subtracts a layer as Cd + ((Cs * As) >> 7), floored in whole 8-bit steps.
- **Port:** On Windows, Linux and macOS the Im2D ADD/SUB draws compute that product in the fragment shader and add it with GL_ONE, GL_ONE (zero-fetch exact blend, bit-exact over all 8-bit inputs: ADD writes the product a quarter step high; SUB writes the colour that a start-up probe on the driver itself found exact (t + 1/4, t, or t - 1/4, over the issue-38 tile case), and the draws use the GL blend where none is). On Android the same draws use the GL blend (ADD with the source alpha) of v0.1.5.3, because v0.1.6 drew a faint grid of rectangular tiles in the Persona birth background and in some battle effects on an Adreno 619 (public issue 38) and no phone GPU but the Adreno 650 of the lab phone has been checked (it draws the exact blend as the GL blend to within 2 levels and no tiles). The likely cause of the tiles is the SUB colour of the old shader, (t + 1/4) / 255, which a blend that floors the sum, or a conversion biased down, turns into Cd - t - 1 (the faint grid was 8 x 7 tiles of SUB 0x42); the probe now picks the colour per driver, but no Adreno 619 has confirmed it, so the default stays off. P4PC_GS_BLEND_IM2D_ZF=1 turns the exact blend on again on a phone for a test.
- **Switch:** `P4PC_GS_BLEND_IM2D_ZF`
- **Default:** Android: off; other platforms: on
- **Game state:** no, presentation only
- **How it shows:** On a phone the additive and subtractive layers (title and Velvet Room glows, fades, Persona birth background, battle effects) differ from the PS2 by up to a level or two per layer, as in v0.1.5.3.
- **Status:** to-check (open: Find what the Adreno 619 (Snapdragon 695) does differently (output conversion of the shader's 8-bit step, framebuffer compression, precision) and re-enable the exact ADD/SUB per GPU where it is proven (likely cause: the ZF SUB colour, now measured per driver; re-enable pending evidence from an Adreno 619: the GPU check app's zf_tiles_sub line).)
- **Code:** [`src/render/p4gl_im2d.c`](../src/render/p4gl_im2d.c)
- **Docs:** [`docs/renderer_port.md`](renderer_port.md)

### DIV-RENDER-TITLE-COVER-WIDE

**Title cover at 16:9 / 21:9: the backdrop is stretched to the wide frame, the rest is the retail 4:3 draw list**

- **PS2:** The title screen's cover is a 4:3 composition of the logo, the backdrop layers and the screen's noise, blended with ADD/SUB (ALPHA_1 0x48 / 0x42) draws whose GS result is Cd + ((Cs * As) >> 7), floored.
- **Port:** At 16:9 and 21:9 the title draws the retail game's own 4:3 draw list, draw for draw (a retail GS dump of the settled title and the port's P4PC_DRAW_LOG of the 4:3, 16:9 and 21:9 layouts list the same draws with the same ALPHA, TEST, texture and frame mask; the ADD/SUB(As) draw 0x48 is the exact Im2D zero-fetch blend). The widescreen layout fills the backdrop quad to the whole frame (FILL: the 640 pixel picture is stretched about 1.33x at 16:9) and keeps the noise tiles, the logo, PRESS ANY BUTTON, ATLUS and the silhouettes centred at their 4:3 size, so the centre 640 columns of the wide cover are not the retail 4:3 picture: against the retail title they read about 6.4 percent (21:9 about 7.1) apart, nearly all of it the stretched backdrop (11.9 percent over the half of the picture that is not the same composition, 0.78 percent over the half that is). The exact blend moved that number by +0.07 percent (6.339 to 6.411) only because it removed a half-level brightness bias of the old rounding from a region whose error has random sign; where the wide and the 4:3 composition agree, the exact blend is closer to retail at both layouts.
- **Switch:** `P4PC_GS_BLEND_IM2D_ZF`
- **Default:** always (widescreen title only)
- **Game state:** no, presentation only
- **How it shows:** The wide title cover is not a pixel-for-pixel crop of the 4:3 title: the backdrop is stretched to the frame, the logo, silhouettes and text sit as the retail game draws them.
- **Status:** accepted
- **Code:** [`src/render/p4gl_im2d.c`](../src/render/p4gl_im2d.c)
- **Docs:** [`docs/renderer_port.md`](renderer_port.md)

### DIV-RENDER-THREAD

**Render thread, one frame in flight**

- **PS2:** The GS consumes the display list as the EE builds it.
- **Port:** The game thread records the frame's GL stream and a render thread replays it. The display is at most RENDER_THREAD_DEPTH (default 1) frames behind what the game has drawn.
- **Switch:** `P4PC_RENDER_THREAD_DEPTH`
- **Default:** depth 1
- **Game state:** no, presentation only
- **How it shows:** One extra frame of display latency at most.
- **Status:** accepted
- **Code:** [`src/render/p4gl_rt.c`](../src/render/p4gl_rt.c)
- **Docs:** [`docs/platform/render_thread.md`](platform/render_thread.md)

### DIV-RENDER-GPU-SKIN

**Skinned models blended in the vertex shader**

- **PS2:** The VU1 skinning microcode blends a vertex's bone-weighted positions in the EE/VU float format: products and sums truncated toward zero, no fused multiply-add.
- **Port:** By default the bone matrices are made on the CPU in that arithmetic (skin-to-bone times node) but the weighted sum of a vertex is computed by the GPU's vertex shader from a static bind-pose buffer and a bone palette (round to nearest, possibly fused), so a posed position can differ from the PS2's in its last bit or two. The destination-alpha rectangle of such a draw comes from per-bone bind-pose boxes carried by the bone matrices, which contain every posed vertex (P4PC_GPU_SKIN_DIAG=1 checks that against the CPU positions). P4PC_GPU_SKIN=0 keeps the CPU blend in the PS2's truncating arithmetic (it uploads the posed vertices every draw); a context without uniform buffer binding (OpenGL ES 2.0) or a skinning program that does not build takes that route by itself. The bone block is at most 256 bones x 64 bytes = 16 KiB, the smallest MAX_UNIFORM_BLOCK_SIZE any OpenGL ES 3.0 or OpenGL 3.1 context may have, so a conforming GPU always holds it.
- **Switch:** `P4PC_GPU_SKIN`, `P4PC_GPU_SKIN_DIAG`
- **Default:** on (GPU blend); gates and player runs alike; P4PC_GPU_SKIN=0 = CPU blend, the PS2's arithmetic
- **Game state:** no, presentation only
- **How it shows:** Nothing at the scale of a pixel except an edge pixel of a skinned model now and then, in either direction; the game thread spends about 0.4 ms less per frame in the bathhouse battle on a Galaxy S20+ (0.3 to 0.4 ms of 3.4).
- **Status:** accepted
- **Code:** [`src/render/p4gl_atomic.c`](../src/render/p4gl_atomic.c), [`src/render/p4gl_skin.h`](../src/render/p4gl_skin.h)
- **Docs:** [`docs/platform/performance.md`](platform/performance.md)

## Pacing and speed

### DIV-PACING-CARRY

**Carry pacing on the scheduler clock**

- **PS2:** The 60 Hz VBLANK and the game's two-wait update chain run on the console's hardware clock; a long frame costs whole ticks.
- **Port:** A player run uses P4PC_PACING=carry: the scheduler runs on a virtual clock that advances when every thread waits, and the host paces it, so a frame needing up to two ticks of host time still flips on time and a slow frame is made up by the idle time after it. The guest's sequence of VBLANK handlers, thread switches and timer callbacks equals a virtual-clock run's; only the real time between them changes. Test and harness runs use legacy. A hitch longer than three ticks moves the anchor to now instead of replaying lost time.
- **Switch:** `P4PC_PACING`, `P4PC_PACE_LOG`, `P4PC_PACE_TRACE`
- **Default:** player run: carry; test/harness: legacy
- **Game state:** no, presentation only
- **How it shows:** A frame that would drop a retail console to 15-20 fps on a slow host stays at 30 fps; audio and movie clocks stay real.
- **Status:** accepted
- **Code:** [`src/platform/kernel_thread.c`](../src/platform/kernel_thread.c), [`engine/include/p4pc/pace.h`](../engine/include/p4pc/pace.h)
- **Docs:** [`docs/platform/video_presentation.md#p4pc_pacing`](platform/video_presentation.md#p4pc_pacing)

### DIV-PACING-PRACTICE

**Practice speed (p4.pace)**

- **PS2:** The game runs at one speed.
- **Port:** The Luau pace service lets a mod change the scheduler's rate (quarters of normal speed); audio runs frame-driven and muted while paced.
- **Switch:** `p4.pace`
- **Default:** 4 (normal); only the practice mod requests another rate
- **Game state:** can change
- **How it shows:** The game runs faster or slower than normal.
- **Status:** accepted
- **Code:** [`engine/include/p4pc/pace.h`](../engine/include/p4pc/pace.h), [`src/platform/mods/lua_services.c`](../src/platform/mods/lua_services.c)
- **Docs:** [`docs/modding/lua.md`](modding/lua.md)

## Audio

### DIV-AUDIO-MIXER

**Native mixer instead of the SPU2 model**

- **PS2:** The SPU2 plays sample voices with its 4-point Gaussian interpolation and ADSR hardware; the IOP sound driver runs on the IOP.
- **Port:** The IOP sound driver is replaced at the packet level and a 64-voice SDL3 mixer (48 kHz stereo float) plays sample and stream voices. The SPU reverb network and the retail integer pitch tables are modelled; sample voices are resampled linearly, not with the SPU's Gaussian; the echo and delay effect modes' delay and feedback are not implemented (the game only sets the hall mode).
- **Switch:** none (always)
- **Default:** always
- **Game state:** no, presentation only
- **How it shows:** Slightly different high-frequency content on pitched samples.
- **Status:** to-check (open: Linear sample resampling against the SPU's 4-point Gaussian (PS2PortAudit R2): small and low risk, not yet decided.)
- **Code:** [`src/platform/sound/p4snd_mixer.c`](../src/platform/sound/p4snd_mixer.c), [`engine/src/platform/sound/p4snd_reverb.c`](../engine/src/platform/sound/p4snd_reverb.c)
- **Docs:** [`docs/audio.md`](audio.md)

### DIV-AUDIO-LIMITER

**Output soft limiter**

- **PS2:** The SPU2 clips a mix past full scale.
- **Port:** The output stage passes samples unchanged up to 0.9 of full scale and bends the excess smoothly into the last 10% through tanh, so the output never exceeds +-1 and no flat clipping buzz is produced. It has no state and no look-ahead.
- **Switch:** none (always)
- **Default:** always on; identity below the knee, bit for bit
- **Game state:** no, presentation only
- **How it shows:** Loud mixes sound slightly softer at peaks than a hard clip.
- **Status:** accepted
- **Code:** [`src/platform/sound/p4snd_mixer.c`](../src/platform/sound/p4snd_mixer.c), [`src/platform/sound/p4snd.h`](../src/platform/sound/p4snd.h)
- **Docs:** [`docs/audio.md`](audio.md)

### DIV-AUDIO-VOLUME

**Player volume and category gains**

- **PS2:** The game's own volume settings only.
- **Port:** audio.volume (0..100) scales the device stream after the mix; mods can set per-category gains (music, effects, voice, movie). At the defaults the product is exact. Offline test renders do not observe device volume.
- **Switch:** `audio.volume`, `P4PC_VOLUME`
- **Default:** 100
- **Game state:** no, presentation only
- **How it shows:** Quieter output at the player's choice.
- **Status:** accepted
- **Code:** [`src/platform/sound/p4snd_mixer.c`](../src/platform/sound/p4snd_mixer.c), [`src/platform/config/p4settings.c`](../src/platform/config/p4settings.c)
- **Docs:** [`docs/platform/settings.md`](platform/settings.md), [`docs/audio.md`](audio.md)

### DIV-AUDIO-LATENCY

**Audio output path (audio.latency)**

- **PS2:** The SPU2 streams to the speaker with a fixed hardware delay.
- **Port:** audio.latency picks how the device stream is delivered: normal (default; the system's own buffer, on Android AAudio without its low-latency mode), low (the fastest path the phone offers; some phones crackle) or safe (OpenSL ES with 40 ms queued ahead). The mixed samples are identical on every path; only the delay between the mix and the speaker differs, and the block size the mixer renders in does not change its output.
- **Switch:** `audio.latency`, `P4PC_AUDIO_LATENCY`
- **Default:** normal
- **Game state:** no, presentation only
- **How it shows:** A different delay between the picture and the sound at the player's choice; a phone may crackle on low.
- **Status:** accepted
- **Code:** [`src/platform/sound/p4snd_mixer.c`](../src/platform/sound/p4snd_mixer.c), [`src/platform/config/p4cfg.c`](../src/platform/config/p4cfg.c)
- **Docs:** [`docs/platform/settings.md`](platform/settings.md), [`docs/audio.md`](audio.md)

## Input

### DIV-INPUT-MAPPING

**Keyboard and gamepad mapping, extra dead zone**

- **PS2:** A DualShock 2 through libpad.
- **Port:** Keyboard keys and SDL gamepad buttons map to the PS2 buttons through input.kb.* and input.pad.*; L2/R2 can be analog triggers; an optional extra stick dead zone is applied on top of the game's own.
- **Switch:** `input.deadzone`, `input.axis_scale`, `input.kb.*`, `input.pad.*`, `P4PC_STICK_DEADZONE`, `P4PC_AXIS_SCALE`
- **Default:** default key/button table in the player template; dead zone 0
- **Game state:** no, presentation only
- **How it shows:** Input feels different with a dead zone; the game sees the same libpad packets.
- **Status:** accepted
- **Code:** [`src/platform/pad/pad_sdl.c`](../src/platform/pad/pad_sdl.c), [`src/platform/config/p4settings.c`](../src/platform/config/p4settings.c)
- **Docs:** [`docs/platform/input.md`](platform/input.md), [`docs/platform/settings.md`](platform/settings.md)

### DIV-INPUT-TOUCH

**Touch controls on phones**

- **PS2:** No touch input.
- **Port:** Android draws an on-screen touch pad (a stick as a second source for the left stick, buttons, and a CONFIG pill; shown unless a real game controller is in use, input.touch_pad) and, on mobile, swipes scroll the native menus (input.touch_scroll).
- **Switch:** `input.touch_scroll`, `input.touch_layout`, `input.touch_pad`
- **Default:** touch scroll on
- **Game state:** no, presentation only
- **How it shows:** On-screen controls and menu swiping on a phone.
- **Status:** accepted
- **Code:** [`src/platform/pad/pad_sdl.c`](../src/platform/pad/pad_sdl.c), [`src/platform/android/android_main.c`](../src/platform/android/android_main.c)
- **Docs:** [`docs/platform/input.md`](platform/input.md), [`docs/platform/settings.md`](platform/settings.md)

## Interface

### DIV-UI-CONFIG-ROWS

**PC rows in the game's Config screen**

- **PS2:** System > Config lists six options.
- **Port:** The six retail options are unchanged; display, volume and dead-zone rows, a Controls sub-list, rows registered by mods and the stock confirmation row follow them. The title screen's Config opens the same list.
- **Switch:** none (always)
- **Default:** always present in a player run
- **Game state:** no, presentation only
- **How it shows:** A longer Config screen with native row bars.
- **Status:** accepted
- **Code:** [`src/platform/config/p4settings.c`](../src/platform/config/p4settings.c), [`src/platform/config/p4settings_native.c`](../src/platform/config/p4settings_native.c), [`src/platform/config/native_rows_native.c`](../src/platform/config/native_rows_native.c)
- **Docs:** [`docs/platform/settings.md`](platform/settings.md)

## Movies

### DIV-MOVIE-DECODE

**Movies decoded by the port, not Sofdec**

- **PS2:** Sofdec decodes SFD movies through the IPU and its server stack.
- **Port:** The MWPLY API is replaced: the PC VFS, an SFD demuxer, an MPEG decoder and the ADX decoder produce frames and PCM. The movie audio voice drives the video clock. The normal path does not run Sofdec's ring/MPS/MPV/server stack.
- **Switch:** none (always)
- **Default:** always
- **Game state:** no, presentation only
- **How it shows:** Decoder-specific pixel and timing differences; the game sees the same MWPLY results.
- **Status:** accepted
- **Code:** [`src/movie/mwply.c`](../src/movie/mwply.c), [`engine/src/movie/mpeg2_dec.c`](../engine/src/movie/mpeg2_dec.c), [`engine/src/movie/sfd_demux.c`](../engine/src/movie/sfd_demux.c)
- **Docs:** [`docs/platform/movies.md`](platform/movies.md), [`docs/audio.md`](audio.md)

## Saves and disc

### DIV-SAVE-FOLDER-CARD

**Memory cards are host folders**

- **PS2:** A PS2 memory card on a memory card bus.
- **Port:** libmc2 is a host folder per port (mc0, mc1). Host file work completes at submission; the supported entry points are listed in the doc; Delete, Rename, GetDir and the others trap. PS2 card saves import through the importer.
- **Switch:** `P4PC_SAVE_DIR`
- **Default:** save/ beside p4pc.ini
- **Game state:** no, presentation only
- **How it shows:** Saves are ordinary folders; the game sees libmc2 results in the console's encoding.
- **Status:** accepted
- **Code:** [`src/platform/memcard/ps2_memcard.c`](../src/platform/memcard/ps2_memcard.c), [`src/platform/memcard/import_card.c`](../src/platform/memcard/import_card.c)
- **Docs:** [`docs/platform/saves_memcard.md`](platform/saves_memcard.md)

### DIV-DISC-IN-PLACE

**The disc image is read in place**

- **PS2:** The DVD drive and its seek and transfer timing.
- **Port:** The player's own disc image is read through a VFS (CVM containers, ISO9660 index, overrides and mod layers); read completions are published at the next scheduler frame. There is no install step.
- **Switch:** `game.iso`, `P4PC_ISO`
- **Default:** path from the first-run prompt
- **Game state:** no, presentation only
- **How it shows:** No disc seek delays; load timing follows the scheduler.
- **Status:** accepted
- **Code:** [`src/platform/files/vfs.c`](../src/platform/files/vfs.c), [`src/platform/files/sce_cdvd.c`](../src/platform/files/sce_cdvd.c), [`src/platform/config/p4iso.c`](../src/platform/config/p4iso.c)
- **Docs:** [`docs/platform/disc_cri.md`](platform/disc_cri.md), [`docs/platform/playing.md`](platform/playing.md)

## Mods and packs

### DIV-MODS-LUAU

**Luau mod API (opt-in packages)**

- **PS2:** No mod layer.
- **Port:** Packages selected in mods.enabled can replace files, edit tables and run Luau against capability-checked services. An empty selection keeps retail behaviour; P4PC_MODS=0 disables the selector.
- **Switch:** `mods.enabled`, `mods.load_order`, `mods.directory`, `P4PC_MODS`
- **Default:** none enabled (retail behaviour)
- **Game state:** can change
- **How it shows:** Whatever the enabled package changes.
- **Status:** accepted
- **Code:** [`src/platform/mods/lua_services.c`](../src/platform/mods/lua_services.c)
- **Docs:** [`docs/modding/README.md`](modding/README.md), [`docs/modding/files.md`](modding/files.md)

### DIV-PACKS-CONTENT

**Content packs (texture replacement)**

- **PS2:** Original textures only.
- **Port:** Packs selected in packs.enabled replace textures by a stable per-texture key; the original-only dump worker can export them. Opt-in.
- **Switch:** `packs.enabled`, `packs.directory`, `P4PC_PACKS`, `P4PC_PACK_DIR`
- **Default:** none enabled
- **Game state:** no, presentation only
- **How it shows:** Replacement artwork.
- **Status:** accepted
- **Code:** [`engine/src/platform/p4content.c`](../engine/src/platform/p4content.c)
- **Docs:** [`docs/platform/content_packs.md`](platform/content_packs.md)

### DIV-MOD-CHALLENGE

**Bundled mod: Challenge modes**

- **PS2:** No challenge rules.
- **Port:** Optional rules fixed at New Game (for example Ironman: a terminal battle loss locks, never deletes, the run's saves). Every rule off by default.
- **Switch:** `mod:p4pc.challenge`
- **Default:** off
- **Game state:** can change
- **How it shows:** Locked saves and changed rules when enabled.
- **Status:** accepted
- **Code:** [`mods/p4pc.challenge/main.luau`](../mods/p4pc.challenge/main.luau)
- **Docs:** [`docs/modding/README.md`](modding/README.md)

### DIV-MOD-FUSION-ARTS

**Bundled mod: Fusion Arts**

- **PS2:** No weapon fusion.
- **Port:** Adds weapon fusion to the Velvet Room once the castle is cleared (a Persona and an unequipped weapon are consumed). Off by default.
- **Switch:** `mod:p4pc.fusion-arts`
- **Default:** off
- **Game state:** can change
- **How it shows:** A new Velvet Room command and forged weapons.
- **Status:** accepted
- **Code:** [`mods/p4pc.fusion-arts/main.luau`](../mods/p4pc.fusion-arts/main.luau)
- **Docs:** [`docs/modding/README.md`](modding/README.md)

### DIV-MOD-HARDMODE

**Bundled mod: Hard mode**

- **PS2:** The original difficulty.
- **Port:** One HARD tier and three feature packages (enemy rules, boss play, party kit), armed at the next New Game and saved with the run; a loaded save keeps the rules it started with. Tuning lives in files/DATA/HARDMODE/TUNING.TXT. Off by default.
- **Switch:** `mod:p4pc.hardmode`
- **Default:** off
- **Game state:** can change
- **How it shows:** Harder battles, changed rewards and boss behaviour.
- **Status:** accepted
- **Code:** [`mods/p4pc.hardmode/main.luau`](../mods/p4pc.hardmode/main.luau)
- **Docs:** [`docs/modding/README.md`](modding/README.md)

### DIV-MOD-PHYSSPLIT

**Bundled mod: Physical Split**

- **PS2:** One Physical damage type.
- **Port:** Slash, Strike and Pierce replace Physical for weapons, skills and enemy attacks, with per-type affinities. Off by default.
- **Switch:** `mod:p4pc.physsplit`
- **Default:** off
- **Game state:** can change
- **How it shows:** Three physical damage types and new icons.
- **Status:** accepted
- **Code:** [`mods/p4pc.physsplit/mod.ini`](../mods/p4pc.physsplit/mod.ini)
- **Docs:** [`docs/modding/README.md`](modding/README.md)

### DIV-MOD-YU-ARSENAL

**Bundled mod: Wild Card Arsenal**

- **PS2:** Each party member has one weapon class and one animation set; Yu uses swords only.
- **Port:** Yu also equips the party's fans, shields, revolvers and, with a Golden install, claws, moving and hitting like their owners while he holds one (the weapons are the retail rows). Beside Physical Split each class hits with its own type. Off by default; Persona 3 FES's wild card.
- **Switch:** `mod:p4pc.yu-arsenal`
- **Default:** off
- **Game state:** can change
- **How it shows:** Yu with a fan, shield, revolver or claws, and their owners' animations.
- **Status:** accepted
- **Code:** [`mods/p4pc.yu-arsenal/mod.ini`](../mods/p4pc.yu-arsenal/mod.ini)
- **Docs:** [`docs/modding/animations.md`](modding/animations.md)

### DIV-MOD-AILMENTS

**Bundled mod: Freeze and Shock library**

- **PS2:** No Freeze or Shock.
- **Port:** A shared library of two side ailments, Freeze and Shock, that hard mode and the weapon mods use. It changes nothing by itself.
- **Switch:** `mod:p4pc.ailments`
- **Default:** off
- **Game state:** can change
- **How it shows:** Nothing until a mod that uses the ailments is enabled.
- **Status:** accepted
- **Code:** [`mods/p4pc.ailments/mod.ini`](../mods/p4pc.ailments/mod.ini)
- **Docs:** [`docs/modding/tables.md`](modding/tables.md)

### DIV-MOD-PRACTICE

**Bundled mod: Practice tools**

- **PS2:** No practice tools.
- **Port:** Warp to any field, stage a calendar day, change pace and grant passives, for practice runs. Off by default.
- **Switch:** `mod:p4pc.practice`
- **Default:** off
- **Game state:** can change
- **How it shows:** Warps, a changed date and speed when enabled.
- **Status:** accepted
- **Code:** [`mods/p4pc.practice/main.luau`](../mods/p4pc.practice/main.luau)
- **Docs:** [`docs/modding/README.md`](modding/README.md)

### DIV-MOD-QOL

**Bundled mod: Quality of life**

- **PS2:** The original menus and help text.
- **Port:** Optional UI features, such as help text that shows the game's actual numbers (power, hits, accuracy, costs). Every feature off until switched on.
- **Switch:** `mod:p4pc.qol`
- **Default:** off
- **Game state:** no, presentation only
- **How it shows:** Longer descriptions and extra menu options.
- **Status:** accepted
- **Code:** [`mods/p4pc.qol/main.luau`](../mods/p4pc.qol/main.luau)
- **Docs:** [`docs/modding/README.md`](modding/README.md)

### DIV-MOD-QOL-CAMERA-WALL-TURN

**QoL WALL TURN: the field camera at a wall pushes in without turning**

- **PS2:** When the free field camera is pressed against a wall while the player walks (usually after an L1/R1 45-degree turn) the game pushes it in closer and also turns it toward the wall's direction, about 3 degrees of yaw per 30 Hz update, a little less as it nears parallel, and holds its distance recovery while it turns.
- **Port:** With the bundled QoL mod's WALL TURN set to Push in only (switch camera_wall_turn, default Retail), the camera's wall turn is cancelled: the turn setter FldCameraSetDistance is called with a zero angle and the yaw the game still owes is cleared. The push-in distance, the wall collision (the camera stays out of the walls) and the player's own turns (L1/R1, right stick) are the game's.
- **Switch:** `mod:p4pc.qol`, `camera_wall_turn`
- **Default:** Retail (the PS2 behaviour)
- **Game state:** no, presentation only
- **How it shows:** At a wall the camera moves closer and stays at the angle the player gave it; it no longer swings round to run parallel to the wall. A held direction is relative to the camera, so the path it walks differs from the PS2's while this is on.
- **Status:** accepted
- **Code:** [`mods/p4pc.qol/main.luau`](../mods/p4pc.qol/main.luau), [`mods/p4pc.qol/mod.ini`](../mods/p4pc.qol/mod.ini)
- **Docs:** [`docs/platform/delta_time.md`](platform/delta_time.md)

### DIV-MOD-RANDOMIZER

**Bundled mod: Seeded randomizer**

- **PS2:** Fixed skills, items and enemies.
- **Port:** With RANDOMIZE NEW GAMES on, the next New Game generates a run from a 32-hex-digit seed; the run is saved with the game and spoiler logs are written beside the settings file. Off by default.
- **Switch:** `mod:p4pc.randomizer`
- **Default:** off
- **Game state:** can change
- **How it shows:** A randomized run.
- **Status:** accepted
- **Code:** [`mods/p4pc.randomizer/main.luau`](../mods/p4pc.randomizer/main.luau)
- **Docs:** [`docs/modding/README.md`](modding/README.md)

## Golden mode

### DIV-GOLDEN-MODE

**Golden mode (game.mode = golden)**

- **PS2:** The PS2 game.
- **Port:** A separate mode built from the player's own Persona 4 Golden (Steam) install. Where Golden's own behaviour is undefined it follows the Switch-defined result, not the Steam fault: integer divide by zero gives 0 and INT32_MIN / -1 gives INT32_MIN with an anomaly counter; an invalid f32-to-s64 conversion saturates (NaN gives 0); stack corruption and unbacked indices are rejected as malformed input. The remaining Golden deviations are recorded in the Golden documentation (a dedicated golden-deviations spec is in progress and is not linked here until it lands).
- **Switch:** `game.mode`, `P4PC_MODE`, `golden.hca_key`
- **Default:** ps2
- **Game state:** can change
- **How it shows:** Golden mechanics instead of the PS2 game's.
- **Status:** accepted
- **Code:** [`src/platform/config/game_mode.c`](../src/platform/config/game_mode.c)
- **Docs:** [`docs/golden_mode/README.md`](golden_mode/README.md)

## Host safety guards

### DIV-HOST-SFD-KEY-GUARD

**SFD condition key bounds guard**

- **PS2:** An out-of-range SFD condition key reads or writes past the 100-entry table (undefined).
- **Port:** The native getter and setter accept only unsigned keys below 100. An invalid key makes the getter write zero and return zero, and the setter return zero without stores. Valid keys behave bit for bit as before.
- **Switch:** none (always)
- **Default:** always
- **Game state:** no, presentation only
- **How it shows:** Only for undefined inputs the retail game never produces; the first refusal is logged.
- **Status:** accepted
- **Code:** [`engine/src/platform/sfd_condition_guard.c`](../engine/src/platform/sfd_condition_guard.c)
- **Docs:** [`docs/porting.md`](porting.md)

## Developer switches

### DIV-DIAG-PERTURBING

**Developer switches that change behaviour**

- **PS2:** n/a
- **Port:** Switches for tests and diagnosis that a player run never sets: P4PC_EE_ROUNDING=near (host rounding instead of the EE's round toward zero), P4PC_HEAP_CHECK=1 (debug headers perturb heap layout), P4PC_TRAP_CONTINUE=1 (continue after a named trap), P4PC_VIRTUAL_CLOCK and P4PC_TURBO (virtual time, no real-time pacing). Results from a run that sets one are not comparable with retail.
- **Switch:** `P4PC_EE_ROUNDING`, `P4PC_HEAP_CHECK`, `P4PC_TRAP_CONTINUE`, `P4PC_VIRTUAL_CLOCK`, `P4PC_TURBO`
- **Default:** unset
- **Game state:** can change
- **How it shows:** Different arithmetic, layout or timing from a normal run.
- **Status:** diagnostic
- **Code:** [`engine/include/p4pc/hostmath.h`](../engine/include/p4pc/hostmath.h), [`src/platform/config/p4cfg.c`](../src/platform/config/p4cfg.c)
- **Docs:** [`docs/platform/numeric_determinism.md`](platform/numeric_determinism.md), [`docs/platform/threads_kernel.md`](platform/threads_kernel.md)

## Adding an entry

Add the entry to `config/divergences.json` in the change that adds the switch, mod or behaviour, run `python tools/divergences.py --write`, and mark the paragraph that documents it with `<!-- divergence: DIV-... -->`. `tests/divergences_test.py` fails for a player setting, bundled mod or documented divergence the register does not have.
