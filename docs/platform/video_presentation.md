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
  Aspect and physical resolution are independent policies.
- `video.dynamic` / `P4PC_DYNRES`: default `off`. With `on` and `resolution = scale:2..8` the render scale moves between 1 and N
  (steps of 1/8) so that the GPU's time per frame stays under a budget of 22 ms (`P4PC_DYNRES_MS` changes it; the game ticks every 33 ms); see
  [Dynamic resolution](#dynamic-resolution). Ignored at `scale:1`, `native` and `WxH`.
- `video.movie_fit` / `P4PC_MOVIE_FIT`: default `bars`, retaining the original movie
  picture and bars. `zoom` fills the selected aspect uniformly with centred cropping
  (top/bottom for a wider target); `stretch` fills non-uniformly. The native Config
  **Movie fit** row applies immediately, independently of the camera/aspect setting.
- `video.fit` / `P4PC_PRESENT_FIT`: desktop default `stretch`, mobile `4:3`.
  `4:3` adds bars; `integer` fits the largest whole multiple of 640x480 with bars.
- `video.present` / `P4PC_PRESENT`: default `auto`. `blit` renders offscreen and fits to
  the drawable; `direct` draws into the window; `auto` selects the required path.
- `video.vsync` / `P4PC_VSYNC`: `on`, `off`, or default `auto` (on unless the display is
  known to run below 59 Hz). See pacing below.

A test or harness run with no file/environment override leaves the 640x448 window and
target drawn directly at `scale:1`, the baseline the gates measure. Native/exact resolution,
scale above one, nondefault aspect, a larger window or fullscreen selects offscreen/blit
presentation (a player's default `native:N` therefore draws offscreen and fits).
An incompatible `present=direct` is overridden with a diagnostic. The game retains
640x448 main virtual coordinates. Widescreen presentation preserves camera aspect,
rather than stretching its interface.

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
effect and cycles `scale:1`..`scale:8`, `native:2`, `native`, then fixed sizes.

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

## Dynamic resolution

Optional and off by default (the gates and every default run keep the fixed size). At `scale:N` the picture costs the GPU about N times N times the 640x448 one, which a phone
or an iGPU may not afford in every scene. With `video.dynamic = on` the render thread brackets each frame with two GPU timestamps (`P4GL_CAP_TIMER_QUERY`: desktop GL 3.3,
ES with `EXT_disjoint_timer_query`; results are read back later without waiting, and a disjoint timer drops the sample). Every 24 frames the controller
(`src/render/p4gl_dynres.h`, tested by `dynamic_resolution`) compares the mean GPU time with the budget: over it, the scale falls at once to what a cost proportional to the
pixels says gives 90% of the budget (at least one step of 1/8); under 65% of it for three windows in a row, the scale rises towards 85%, by at most a quarter. In between the
size does not change, so a scene near the limit does not flip between two sizes. The target is resized at a frame boundary as the window of `native` is, the picture
carried over by a blit; the log prints `p4gl: dynamic resolution WxH (scale s, was t): GPU x ms` for each change. The setting needs the render thread (it is the one that
times the GPU: not with `P4PC_GPU_TRACE` or the other game-thread diagnostics, not on macOS and iOS by default) and a context with timer queries; without them
it logs why and the scale stays at N. The timestamps measure from the start of the frame's first chunk to the swap, so a frame whose commands arrive slowly reads as at
least that long; below the budget this only means the scale stays higher than strictly necessary. Flat out (`P4PC_VIRTUAL_CLOCK=1`) only a few frames in a hundred are
timed because the GPU's results arrive after the CPU has gone on; at the game's own pace almost every frame is. `P4PC_DYNRES_LOG=1` prints each window's mean GPU time and the
timer's counters. Measured on the Radeon Vega iGPU of the a second PC (Mesa radeonsi, ES 3.2), North Shopping District at `scale:4` with a 14 ms budget: 27.9 ms at 4.0,
then 2.625, 2.125 and back up to 3.0 where it held at 10.4 ms.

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
