# Renderer

Izanagi replaces the PS2 sky2 device and pipeline seams with a native renderer.
The game and RenderWare still own scene traversal, materials and draw ordering;
port code translates their requests into graphics operations. The implementation
is in `src/render/`, with RenderWare-facing overrides in `src/platform/` and
`overrides/`.

## RenderWare and GS behavior

The device supplies RenderWare's system requests, render-state operations and
standard functions. Pipeline nodes handle the platform-specific work that would
otherwise produce PS2 DMA, GIF and VIF packets. Port changes should preserve the
game's guest data layouts and the ordering of its draws, not translate hardware
packets instruction by instruction.

Materials animate through RpMatFX: the game's UV animation interpolators rewrite a
material's UV transform matrix every frame (eye and mouth sheets, scrolling TV and
portal surfaces, battle arena backdrops). The atomic and world-sector draws read
that matrix from the material's matfx record and apply it to the vertex UVs before
sampling, as the GS pipeline did. `render_smoke` checks the frame sequences of a
stepped (blink) and a scrolling (portal, arena) transform on both draw paths.

The dual-texture effect of RpMatFX (effect kinds 4 and 6) draws a material's triangles a second time with another texture over the first, with the
material's own RwBlendFunction pair, no alpha test and no depth write. The second pass reads the geometry's (or world sector's) second UV set
(`texCoords[1]`); the atomic vertex carries both sets. The Dojima living room's walls use it for the shared 128x128 wall-shadow texture: without
the pass every wall is a few levels too bright, and drawing it with the first UV set instead of the second over-darkens them.

A world whose flags have rpWORLDLIGHT and rpWORLDNORMALS (read from the world the camera update is drawing: `RwEngineInstance.curWorld`, 0x008872E0 + 4) is lit by RenderWare, as a lit
geometry is: the lights flagged rpLIGHTLIGHTWORLD (bit 1; a light flagged for atomics only, like the game's third light, does not touch the world) add to the sectors' prelit colours. A world
sector's normals are `RpVertexNormal`, three signed bytes (scale 1/128) and a pad byte, not three floats. Shadow Mitsuo's Void Quest colosseum (field 243 room 2) is such a world with mostly black prelit
colours; it drew as a black void with only the scaffolding until the sectors were lit. The retail-refs scene `boss-mitsuo-arena` holds its brick walls and floor to the retail frame.

Effects that rewrite a geometry's vertices every frame (RpGeometryLock, new vertices, RpGeometryUnlock: the strike's star and rays, 62 atomics) are drawn from the atomic cache, whose key includes the geometry's `lockedSinceLastInst` word. RenderWare clears that word when it instances a geometry; the port's cache entry is the instance, so the word is cleared when the entry takes the vertices and the next lock changes the key. Left set, the first frame's vertices were drawn for ever and the star was never seen. `render_smoke` locks, moves and relocks a geometry and checks the pixels and the cleared word.

The environment-map effect (kind 2) draws the triangles a second time with the environment texture looked up by the camera-space normal, added to the frame
(ALPHA 0x68, FIX 0x80), tinted by the effect's coefficient, fogged to black, with no alpha test and the game's depth write. Its colour is faint (the umbrellas'
coefficient is 0.1); what matters is the depth: a material whose first pass fails its alpha test under AFAIL FB_ONLY or RGB_ONLY writes no depth there, and the
environment pass, which has no alpha test, writes it over every pixel of the triangles. The vinyl umbrella canopies of the rainy mornings (alpha 0x39 under GEQUAL 0x5f,
RGB_ONLY) are drawn that way, and without the pass the walls drawn after them painted over the canopies. `render_smoke` draws such an atomic and a farther quad after it.

A draw with a vertex closer than the camera's near plane is drawn from a copy of its triangles clipped at that plane (`draw_crosses_camera_plane`, `clip_near_prepare` in
`src/render/p4gl_atomic.c`), as the retail pipe clips them before the GS sees them: the new vertices take the colour, UVs and fog of the 3D points. The GS interpolates the Gouraud colour and the
fog byte affinely in screen space, which the atomic shader emulates by scaling both with the clip w and dividing by the interpolated w; that is exact while every vertex is in front of the
camera, but a vertex behind it has a negative w and the scaled values blow up. The rain mist of the 05/07 morning (a slab from 3900 units in front of the camera to 3300 behind it, vertex
alpha 0xcb to 0, fog 0.22 to 1) drew a bright band with a hard lower edge across the stone wall before (public issue 19, "the line"; the wall below the edge carried a darker shifted copy of its
pattern). The draw's bounds (the cache entry's, found at the build) clear most draws without touching their vertices; skinned meshes are left alone; `P4PC_NEARPLANE=0` turns the clipping off for
comparisons. Im3D and PTank draws (vertices transformed to clip space on the CPU, `p4gl_im3d.c` `near_cut`) are cut the same way: triangle lists, strips and fans with a vertex outside the near plane become cut triangle lists (a sweep of the retail corpus found game Im3D triangles and PTank sprites with one to three vertices behind the camera in the idle, camp-menu and castle scenes). Only the near plane is clipped: the screen sides are not (the GS rasterises the unclipped triangle and the shader's interpolation is exact there). `render_smoke` draws a floor and a
ceiling quad from 8 units ahead of the eye to 8 behind it and checks the colour of the 3D point at three depths.

GS behavior that matters to output includes alpha and destination-alpha tests,
colour and depth write masks, blending, indexed texture and palette handling,
and the pixel-centre convention. Texture sampling and raster coverage must remain
consistent when rendering at enhanced resolution. See
[video and presentation](platform/video_presentation.md) for the player-facing
resolution, aspect and presentation settings.

Cameras have a projection type. Most are perspective; the field's shadow camera is parallel (`RwCameraSetProjectionType(camera, 2)`):
its x and y are camera-space coordinates over the view window with no divide by depth, and depth is linear between its near and far planes.
`p4gl_camera_object_matrix` builds the matrix for both, so a draw into the 128x128 shadow texture stays the size the game placed it.
A perspective matrix there shrinks the player to one texel and the ground shadow disappears.

The GS blends in whole 8-bit steps, Cd + ((Cs - Cd) * A >> 7), and the shift floors a negative difference too; the GL blend rounds. The TV world's mask-weighted feedback (ALPHA_1 0x54: the
haze, about eighty halo reads of the previous frame, the noise strips and tiles, each weighted by the destination alpha a colour-masked draw wrote just before it) feeds the frame back into
itself at weights up to 0.94, so the half level each layer's floor leaves out grows by the loop's gain (up to 1 / (1 - 0.94)) into 7 to 13 levels of brightening over the fog (the dream
corridor, scene_near_fog: retail difference 4.1040 / 3.3839 percent, full frame / upper region). Those Im2D draws are therefore blended in the fragment shader (`p4gl_gsblend.h`,
`p4gl_im2d.c` `im2d_gs_blend`): the shader reads the destination pixel from the frame buffer where the context has `GL_EXT_shader_framebuffer_fetch` (the colour output is an inout; Mesa's
llvmpipe and Adreno), else from a copy of the rectangle the draw covers (`p4gl_dest_alpha_snapshot_rect`; the draws are quads and rings of disjoint triangles, so the copy shows what a later
triangle needs); the result is 3.3174 / 2.6614. `P4PC_GS_BLEND=0` keeps the GL blend (A/B captures). The blend runs in 16-bit integers on the fetch path (`mediump int`: the products fit, and
all 8,454,144 colour, destination and weight triples agree with the 32-bit formula on an Adreno 650; mediump float and a mediump colour output are not exact and are not used).

Each of a corridor frame's 88 halos is two draws on the same 180x180 pixels, an alpha-only draw of a mask and the frame blended in under it; drawn one by one with the exact blend each reads
the frame buffer straight after the mask wrote it, which on an Adreno 650 costs an interlock per halo (19.7 ms a frame at 2x on a Galaxy S20+, against 15.0 ms for the GL blend). `im2d_submit`
therefore recognises the pair and defers it: the halos of a run go into levels so that a halo comes after every earlier halo it overlaps and the halos of one level are disjoint, and a level
is one instanced draw of a shader that samples the frame raster and the mask and blends exactly (`kHaloFragFetchSource`, or `kHaloFragCopySource` with one copy of the level's rectangle where
there is no framebuffer fetch); the disjoint noise strips and tiles that follow are merged into one draw each. 24 levels and 207 draws instead of 381, the same pixels (retail 3.3155 / 2.6649,
`P4PC_HALO_FUSE=0` and `P4PC_QUAD_MERGE=0` draw them one by one), and 13.2 ms a frame: faster than the GL blend. Everything else waits in the batch only until the next draw of any other kind
(`p4gl_im2d_flush` runs before atomic, Im3D and PTank draws, camera clears, target changes, readbacks and the present).

A frame that is moved after the camera's update began is only half current until something asks for its LTM: `RwFrameTransform` sets the modelling matrix and marks the frame dirty, and the
dirty frames are synced at the next `RwCameraBeginUpdate` or by `RwFrameGetLTM`. The retail pipeline reads an atomic's LTM through `RwFrameGetLTM`, so `p4gl_atomic_draw` does the same before it
reads the frame (`func_003e9700`); reading the field raw drew such an atomic with the pose of the tick before. The critical hit's streaks are the case (public issue 51): the line nova
(`effLineNova.c`) is built in camera space, each line from a point inside the picture to a point on the rim of the near plane (`x = viewWindow.x * near`, depth `near`), and its frame is set to
the camera's pose by `RwFrameTransform` every tick from inside the update. With the stale LTM the rim sat as far behind the near plane as the camera moved along its axis in a tick (about 4 units
in Margaret's critical-hit camera against 35 of near plane), 38 to 39 instead of 35: about half of the lines ended inside the picture, and the floor lines stopped 6 percent above the bottom edge. On the PS2 the rim is at the near plane, and the GS dump of the frame has every outer end on the border of the 640x448 picture (`z` clamped to the nearest value). The line nova reads the camera's view window inside the camera update, where the 16:9 and 21:9 widening is applied, so its rim is the wide picture's edge once the frame is current. `tools/crit_streak_gate.py` plays a forced critical hit (Heaven, Margaret's save) at 4:3, 16:9 and 21:9 and requires streak-coloured pixels in a band along each of the four borders on at least five frames of the effect.

## 10. OpenGL ES 3.0 path (one renderer source for Windows, Linux, macOS, Android and iOS)

The default renderer uses the OpenGL ES 3.0 subset. Set `P4PC_GL_API=gl` to
request desktop OpenGL 3.3 core where available; `P4PC_GL_API=gles` selects the
ES path. macOS uses ANGLE for its ES path, with desktop OpenGL as a fallback
when an ES display is unavailable. See [macOS](platform/macos.md) for package
and platform limitations.

## Resolution and widescreen

The game's main virtual coordinates remain 640×448. Resolution controls change
physical render-target size, not guest coordinates. Widescreen changes the
camera's horizontal view while retaining the interface layout; presentation
then fits the render target to the drawable. Native-size captures compare
directly, and scaled captures require an appropriate reduction before comparing
against a native-size reference. See [video and presentation](platform/video_presentation.md).

## Testing and diagnostics

The renderer smoke tests exercise real renderer paths and require a graphics
context. Tests that load game files require a disc image and executable supplied
by the user; image-comparison tests also need their reference captures. Those
files and resulting captures do not belong in the repository. See
[testing](platform/testing.md) and [BUILDING.md](../BUILDING.md) for the public
build and test workflow. A successful build or synthetic fixture alone does not
establish visual or gameplay equivalence on every GPU.
