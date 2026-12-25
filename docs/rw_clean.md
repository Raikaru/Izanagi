# RenderWare clean layer

The game calls RenderWare Graphics 3.7 (Rw*/Rp*/Rt*). Today the port compiles Criterion's SDK source as the decomp
carries it (`decomp/src/renderware`, headers in `decomp/include/rw`), the decompiled RenderWare in `decomp/src/rw` and
the RenderWare span of `decomp/src/promoted` (retail 0x0038F990..0x00417510), plus port translations of retail RenderWare
functions (`overrides/` in that span, `src/platform/rw_*.c`). `src/rwclean` replaces all of it, subsystem by subsystem,
with original code (MIT) that keeps the API, the retail data layout and the retail arithmetic.

## Switch

CMake `P4_RW_CLEAN` lists the subsystems to compile from `src/rwclean` (comma-separated ids of `config/rw_clean.json`).
Empty (the cache default) means the policy's `default` list (today `math` and the plcore subsystems except `math-stream`, which holds only a function Persona 4's program does not link); `none` selects nothing. A lane check
selects with `P4PC_CHECK_ENV="P4PC_RW_CLEAN=<ids>"` (or `=none`); the environment variable wins over the cache at every
configure.

For each selected subsystem `tools/gen_port.py`:

- drops its `units` from the compiled unit list (the mirror still holds them, so the reviewed mirror passes and
  `config/mirror_contracts.json` see the default tree);
- copies `src/rwclean` into the mirror after those passes and compiles the subsystem's `sources` as mirror units,
  with the same flags as the code they replace: the EE float rewrite, the 64-bit guest-pointer rewrite, the census;
- strips, from every other compiled unit, the definition after each `// FUN_xxxxxxxx` marker a clean source carries,
  so the clean function is the only one bound to that retail address (fn-pointer words, engine slots, mod hooks and
  ovdiff all reach it);
- leaves its `port_sources` out of `p4port`/`p4portee` (`cmake/sources/150-renderware.cmake`, `290-cri-ee.cmake`).

`gen/rw_clean_units.txt` tells the census check (`tools/port64/unit64.py --rw-clean-units`) which units the switch
governs: an inactive one is not compared, an active one is compared once its baseline row exists. The census baselines
are the default selection's, so the clean units of a selected default subsystem are not listed there: each is compared
like any other unit, and a missing row fails the census. The mirror lists the units that a selected subsystem outside
the default changed by stripping (`src/rwclean/stripped_units.txt` in the mirror, `--rw-clean-stripped`): their counts
are not compared then. Deselecting a default subsystem (`none`) changes the units it strips back to their old counts,
which no baseline holds: such an experiment needs `-DP4_CENSUS_CHECK=OFF` until those units leave the tree.

The land that adds a subsystem to `default` refreshes all six baselines from builds of that default (`--census-refresh`
with `--active-units`, so the replaced units' rows leave and the clean units' rows join): Linux x64 (clang 23, then the
clang 19 patch from a separate clang 19 build, since a full refresh drops the patch), Windows x64, Linux AArch64,
Android AArch64, and macOS arm64 and x86_64 (the `census-refresh.txt` of the land check's GitHub census). A
`tools/census_set.py check` that passes shows only that the six changed together, not that each was measured.


## Clean-room rules

Allowed inputs: function names and signatures, struct sizes and offsets, constants and data addresses (interface facts,
recorded as numbers); the game's and the port's call sites; the retail program run as a black box in the R5900
interpreter (`tools/mipsdiff/r5900.c`, `ovdiff`) and behaviour recorded from the SDK build; public format and API
documentation. Not used while writing clean code: the text of `decomp/src/renderware`, `decomp/include/rw` beyond the
interface facts, `decomp/src/rw`, RenderWare-span bodies in `decomp/src/promoted` and `overrides/`, the
`src/platform/rw_*.c` transcriptions and `tools/rw_draft.sh` output for RenderWare addresses. librw (MIT,
https://github.com/aap/librw) is a public format and plugin reference (chunk ids, plugin ids, on-disk layouts); its code
is reused only with attribution (SPDX line and a NOTICE row naming it) and only where it matches the retail layout and
behaviour exactly, which its host-pointer layouts and float order usually do not.

## Cold-start rule

Every plcore subsystem is also proven from a cold engine, not only from the started one the scenarios begin in: `S:coldboot[-<scenario>]` (tools/mipsdiff/engine.c) starts
from the executable as loaded (nothing started, the allocator slots unset, the module records zero), with the words the retail start-up writes left as loaded or
partly overwritten with random words or pool pointers (a retail run that follows a wild word is dropped as no scenario), runs the program's own `RwEngineInit`,
`RwEngineOpen` and `RwEngineStart` (with `RwResourcesSetArenaSize` before the open, between open and start, after the start or not at all) and then the named scenario's
calls. The retail side interprets everything; the native side interprets the program with every clean function (the `// FUN_` markers of `src/rwclean`) as a native, so the
clean code runs inside the real start-up in the order and state a game meets, and memory, results and allocator calls must still be identical. A new subsystem's
`tests/rwclean_ovdiff_<id>.txt` lists its cold scenario next to the warm ones; a function a started engine hides the need of (an open that must empty a link before it creates, a
call made before its module is open, a slot an open must fill) is found here, not by the next game that binds the layer (Orpheus' three cold-boot findings of 2026-12-06:
the list of lists, the allocator slots, the arena size before the open). The program links no RwEngineStop, RwEngineClose or RwEngineTerminate (nothing in either game ends the engine), so the modules' close functions are exercised only by the warm scenarios' close and reopen steps.

## Seam rule (found by the first game boot with the plcore default on, 2026-12-07)

ovdiff proves a clean function against the retail code with the arguments the harness builds, so it cannot see how the port's own callers pass them. In the 64-bit build the rewriter adapts every
direct call of a retail address to the signature row of `tools/mipsdiff/sigs.txt`, and `tools/mipsdiff/sigs.py` writes that row from the override at `overrides/<addr>.c` first, from the
clean definition only when there is none. A clean function at an address that has an override is not compiled with it, but if the two disagree on pointer versus integer for a
parameter (`RwStreamReadChunkHeader`: the override took the stream as an integer, the clean code as `void *`), the callers pass a guest address where the clean code reads a host
pointer: the read fails quietly (the stream is read through an unmapped address; P4PC_TRAP_CONTINUE turns the fault into a zero) and the first model load of every scene hands a NULL
texture dictionary to `RwTexDictionaryForAllTextures`. The unit tests, the census and the ovdiff scenarios were green; every scenes64/logic64-init test died with SIGSEGV. The
override and the sigs row now say pointer, and `tools/port64/seam_abi.py --check` (the `seam_abi` test) compares every clean function that has an override with that override
(`clean_override_check`). A clean function that replaces a port native instead (`RwFreeListForAllUsed`, whose retail address is the guest-ABI thunk in `engine/src/platform/rw_freelist_thunks.c`)
keeps the thunk's row on purpose. A subsystem that turns on by default needs a game boot in its receipts (the title load, `scenes64`), not the CPU scopes alone.

## Gates per subsystem (switch on)

1. ovdiff exact on every clean function with a retail address; recorded-behaviour tests for internals without one.
2. Walk digest, scenes/scenes64, dungeon digests, battle-sim traces, lockstep (collision 900, the Teddie route).
3. Linux x64, Windows x64, Windows i386, Android arm64 and macOS builds.

## Plan

Retail RenderWare 3.7.0.2 (chunk build 55, MWCC b119 `-O4,p`) is the same in Persona 4 and Persona 3 FES (a shared unit
is 87-96% byte-identical after address masking), so one layer serves both games (below). The order follows what a game's
boot and field need first and what ovdiff can check. Address ranges are the retail layout of the library units.

| # | id | replaces (retail range) | notes |
|---|----|------------------------|-------|
| 1 | `math` | vector, matrix, bbox, colour, RtQuat (0x3dc4xx, 0x3df4xx..0x3e4360, 0x3e5110) | done, default on |
| 2a | `plcore-leaf` | lists, error, strings, group/mem leaves (0x3d5300.., 0x3df480..0x3df550, 0x3e46e0..0x3e4f60) | ovdiff-able leaves first |
| 2b | `plcore-mem` | free lists and engine allocator slots (0x3e1030..0x3e1c30) | every other subsystem allocates through it |
| 2c | `plcore-stream`, `plcore-bastream` | chunk headers, versions (0x3ded20..0x3df3c0); stream core: file/memory/custom streams (0x3e2570..0x3e2f60) | needs the engine harness (allocation) |
| 2d | `plcore-registry` | plugin registry and toolkit registry/binary (0x3e3020..0x3e3c90, 0x3e8790..0x3e8b10) | RwEngineInit/Open/Start |
| 2e | `plcore-res` | resource arena (0x3e1cb0..0x3e23e0, 0x3e4420..0x3e45f0) | |
| 3a | `core-frame` | frame, frame sync, frame-list stream, object-has-frame (0x3e5510.., 0x3e8dc0.., 0x3e8ed0..0x3e9df0, 0x3ed450..0x3ed960, 0x3efd20) | 41 functions |
| 3b | `core-texture`, `core-raster` | texture, texture dictionary, their streams (0x3e6210..0x3e6a90, 0x3eda60..0x3efac0); raster (0x3e9eb0, 0x3ec2a0..0x3ec840) | raster calls go through the device record into the driver |
| 3c | `core-image` | image, image/raster conversion, resample (0x3e9ee0..0x3ed450) | |
| 3d | `core-camera` | camera, camera stream (0x3e5250..0x3e5290, 0x3e6db0..0x3e84a0) | needs frame and raster |
| 3e | `core-engine` | RwEngine*, device system request, core plugin attach (0x3e85a0..0x3e8e60) | completes a clean start-up |
| 4 | `world` | clump, atomic, geometry, material, matlist, mesh/meshop, sector, world, light, worobj, binary world (0x3bd4f0..0x3cbe80) | collision queries used by the field |
| 5 | `anim` | rtanim, HAnim (0x3d5830..0x3d6790, 0x397460, the compressed key frames after the pipeline block) | |
| 6 | `plugins` | skin, user data, UV anim, MatFX, PTank, rprandom (0x3b7a80.., 0x3bcfa0.., 0x3d68b0..0x3d7b30) | |
| 7 | `pipe` | Im3D shims, pipeline definitions (rxPipeline core), palette quantiser (0x3efde0..0x3f2760, 0x410420..0x4125d0) | the data model; drawing is p4gl's |
| 8 | `rt2d` | Rt2d (Persona 3 only: sprites, Rt2dMaestro animations) | contributed by the Orpheus side, clean-room |
| - | `sky2-driver`, `ps2sdk` | OUT OF SCOPE (owner ruling 2026-12-07): the sky2 driver glue (DMA, sky render state, blits, image conversion, instancing, texture cache, VU0 providers: 0x3f2760..0x410420, 149 functions) is replaced by p4gl; the Sony SDK range after the RenderWare block (libgs, libdma, libmpeg/ipu, kernel stubs, deci2, sif, printf: 0x417510..0x424d30, 216 functions) is not RenderWare | not counted in the coverage below |

Counts (`src/rwclean/facts/rw_inventory.tsv`, regenerated by `tools/rw_clean_inventory.py` from the twin map and the
Persona 3 census; functions / bytes / byte-identical Persona 3 twins): math 49/11.7K/48, plcore-leaf 35/5.0K/34,
plcore-mem 15/3.2K/11, plcore-stream 58/11.2K/49, plcore-registry 19/3.3K/15, plcore-res 16/3.2K/16, core 165/43K/147
(frame 41, texture 43, raster 14, image 27, camera 26, engine 14), world 314/96K/241, anim 21/4.1K/21, plugins 395/188K/296, pipe 98/39K/87 (44 of them,
0x4125e0..0x417470, are HAnim compressed key frames that belong to `anim`), unassigned 32/18K/31; out of scope: sky2-driver 149/119K/95 and ps2sdk 216/37K/216. Persona 3 has 452 RenderWare functions (218 KB) with no Persona 4 twin: 108 are Rt2d (26 KB), the
rest `rpworld`, `rwcore`, `rtanim` and extension variants the Persona 4 program does not link.

A subsystem ships default-off, is verified (ovdiff on every retail-addressed function, recorded-behaviour tests for the
rest, the gates above), then flips to the default with its six census rows in one land.

Performance that does not change a result: the EE float rewrite keeps every operation's rounding, so a clean routine may
use SIMD or the host's FMA-free fast paths only where the lanes are independent and each lane's operation is the same IEEE
(or VU0-truncating) operation as the scalar code; `EeFloatFast`'s approach is the model. Reductions (dot products, lengths,
determinants) keep the scalar association order. A faster free list, a reciprocal-length cache or reordered matrix
products are not exact and are not taken.

## Binding a game

The layer is game-agnostic C over the retail 32-bit guest layouts (identical in Persona 4 and Persona 3). A game binds it
in two places only. Data: `src/rwclean/bind/<game>.h` gives the neutral `RWC_*` names (engine block, allocator slots,
module records) their addresses; `rwc.h` includes `bind/p4.h` unless compiled with `-DRWC_BIND_HEADER='"bind/<game>.h"'`.
Functions: every `// FUN_xxxxxxxx` marker carries the Persona 4 address as the function's neutral id; a game maps ids to
its own addresses in `bind/<game>_fns.tsv`. `python tools/rw_clean_bind.py report|emit --map <addrmap.tsv>` derives both
from an address map (for Persona 3, the twin map of the Orpheus tree), listing which ids are bound (byte-identical twin),
which need review and which have no counterpart. A function only one game has takes an id of its own: `// FUN_P3_<addr8>` (the Persona 3 address) marks a Persona 3-only function; the bind tool binds it to that same address (method `p3only`), and the mirror and the inventory ignore it, so a Persona 4 build never strips or binds anything for it. (Not `0x80000000|addr`: that is a real guest address.)

Return-value facts the clean code must keep explicit (Orpheus ABI audit): `RwFeof` (0x003de100) returns the result of the file-system hook it
tail-calls, and the retail function's own return path never sets the value; the clean file-system and stream code returns the
hook's result explicitly and ovdiff checks it (signature `s32 RwFeof(void *file)`: the hook is the word at offset 0x44 of the table the file object's word at 0x50 points to; the decomp's `void RwFeof` is wrong, Orpheus fixes the mirror on branch ou-f1: rebase onto it, never carry a void RwFeof). The same applies to every retail tail call that forwards a callee's return.

## Subsystems

### math (phase 1)

Replaces `bavector.c`, `bamatrix.c`, `babinmtx.c`, `bacolor.c`, `babbox.c`, the RtQuat functions the port compiled
from `overrides/` (0x003dc490, 0x003dc510, 0x003dc590, 0x003dc610, 0x003dc740, 0x003dcb40) and retires
`rw_normalize2.c`, `rw_normalize3.c`, `rw_skytran.c`. Sources: `rwc_vector.c`, `rwc_matrix.c`, `rwc_vu0.c`,
`rwc_bbox.c`, `rwc_color.c`, `rwc_quat.c`.

Recorded behaviour:

- Module globals: vector module (offset at 0x00764890) = two zero words, then the point, points, vector and vectors
  providers; matrix module (offset at 0x00764858) = the free list (descriptor at 0x008871C0: 64-byte entries, 256 per
  block, 16-aligned, one block preallocated, hint 0x4000d), a word set to 0x20000, the multiply provider, and the
  normal, orthogonal and identity tolerances (0.01). The colour module only counts instances (0x0076484C).
- The driver's VU0 providers (0x00402390..0x00402570): each lane accumulates right * x, up * y, at * z (+ pos for a
  point) in VU0 arithmetic. VU0 operands: a zero exponent reads as a signed zero, an all-ones exponent as the signed
  largest float (no infinities or NaNs).
- The providers' arithmetic has two routes with one result. The exact one computes every VU0 multiply and accumulate in doubles (`rwcVuMul`, `rwcVuMadd`) with the
  operand rules and clamps above. When the thread is in the EE float mode (round toward zero, flush to zero, denormals are zero) and no operand has an
  all-ones exponent (the matrix's twelve entries and the three input lanes, checked per call), the product and the sum are the host's own vector multiply and add:
  a float product in that mode is the exact product truncated (a double holds it exactly), a float sum is the exact sum truncated (truncating to double and then to
  float is truncating once), and the host's flush of a result below the smallest normal float is the double-to-float conversion's own flush, so the clamps of
  `p4_vu0_fixup` never fire. Vector instructions on purpose: the mirror's EE float rewrite turns every scalar float add into the EE FPU's guard-bit adder, which is
  not the VU0's. `tests/rwc_vu0_fast_test.c` compares the routes bit for bit on 12 million operand sets (zeros of both signs, denormals, infinities, NaNs, the
  extreme exponents, clustered exponents, operands built to cancel); a fused multiply-add build or a missing exponent test fails it. This routine was 23 to 24 percent
  of the Galaxy S20+'s game thread (`simpleperf` samples, the bathhouse battle and the north field). A matrix product costs 18 ns instead of 270 ns on the development PC
  (an i7-13700HX). On the S20+, flat out over the whole bathhouse-battle walk (`simpleperf stat`, two runs each way), the game thread's cycles fall from 19.3-19.5e9 to 15.1-15.6e9
  (-21 percent) and its instructions from 43.2e9 to 28.7-29.3e9 (-33 percent); the render thread is unchanged.
- RwMatrixMultiply (VU0 arithmetic, flags = a & b). The default provider MatrixMultiply uses the EE FPU.
- VU0 registers are game state: code that runs later stores lanes it never set, so the clean routines leave the port's
  register file (`p4pc_vu0`) as retail's do. A product (the provider and RwMatrixMultiply, so also the pre/post forms of
  the rotations and RwMatrixTransform) loads the left rows into vf1-vf4 and the right rows into vf5-vf8 (all four
  words), leaves the result rows in vf9-vf12 (x, y, z) and the position row's sum before the right position in ACC
  (x, y, z), and stores whole rows: the destination's padding words get the w words vf10-vf12 held before. The provider
  also loads the destination's first row into vf13 and keeps its flags word (vf9.w). A transform loads the rows into
  vf1-vf4 (vf1-vf3 for vectors) and computes a single input in vf5 (vf4) loaded with w = 0, ACC holding the sum before
  the last term; the array forms leave the last result in vf6 (x, y, z) and the input after the last one in vf5 (they
  load ahead, so they read one vector past the array). The switch-off port did this; ignoring it changed the w words
  of frame LTMs and the player matrix's padding in a collision 900 replay.
- Lengths use sqrt.s on y*y + x*x (+ z*z); a normalise scales by the reciprocal length, writes zeros for a zero vector,
  and RwV3dNormalize/RwV2dNormalize report core error 0x19 for it; 0x003e4030 returns the reciprocal and reports nothing.
- RwMatrixOptimize: an error equal to its tolerance passes; the identity is tested only for an orthonormal matrix. The
  orthogonal error adds its last two squares first.
- RwMatrixOrthoNormalize keeps the first axis of the most nearly perpendicular cyclic pair of unit axes (ties: the
  first pair, then at-right; a zero axis makes the axis after it the kept one) and rebuilds the other two by unit cross
  products.
- MatrixInvertGeneric: adjugate (negated minors at odd positions) times the reciprocal of the determinant expanded down
  the first column; only a determinant of +0 leaves it unscaled (retail tests the word: -0 scales by 1/-0 = -FLT_MAX);
  flags cleared. RwMatrixInvert copies an identity whole and transposes an orthonormal matrix (flags 3). dst must not
  be src (retail computes in place in an unspecified order).
- Rotations: diagonal 1 - (1 - cos)(1 - a_k^2), off-diagonal (1 - cos)(a_i a_j) +- sin a_k; RwMatrixRotate normalises the
  axis and converts degrees with one multiply by 0.0174532924. Retail's replaced matrix leaves its last padding word as
  stack garbage; the clean one clears it.
- RwMatrixCreate stores the whole identity (ones on the diagonal, zero off it and in the position row) and assigns the flags 0x20003; the three padding words are not written. A recycled free-list entry keeps its old padding.
- A combine value other than replace, preconcatenate and postconcatenate (RwMatrixRotateOneMinusCosineSine, Scale, Translate, Transform): the
  core reports error 0x80000003 (plugin 1) and the function returns NULL with the matrix untouched; RwMatrixRotate ignores that NULL and
  returns the matrix. Found with the started-engine harness (docs/override_diff.md): an unstarted engine made the retail error path
  unreachable. Retail's Scale and Translate then write through the NULL they hold (the interpreter faults there), so only the report is compared.
- RtQuatConvertFromMatrix: trace (right.x + up.y) + at.z > 0 gives real = s/2 with s = sqrt(trace + 1) and each
  imaginary part a difference of opposite elements times 0.5/s; otherwise the largest diagonal element (a later axis
  wins a tie) selects one of three retail helpers, each sqrt((m_ii - (m_jj + m_kk)) + 1). It returns TRUE, or FALSE
  with nothing written for a NULL quaternion or matrix.
- RtQuatTransformVectors: (w^2 - u.u) v + (2 (u.v) u + 2w (u x v)), so a quaternion that is not unit also scales.
- RtQuatRotate: half angle = angle * pi/360 (one multiply), sin and cos of it, the normalised axis times the sine;
  preconcatenation is q * r, postconcatenation r * q. A NULL quaternion or axis reports error 0x80000016, then
  another combine value error 0x80000003 (plugin 0x195 for both); each returns NULL before any work.
- The lanes of a combined quaternion's imaginary part, of a quaternion-transformed vector and of the default vector
  providers' results are never -0 (a zero is +0); every other function keeps the IEEE sign of a zero.

Every behaviour above was also checked with a quarter of the input words +-0 (the study's zero-sign stress).

Known interpreter limits (not differences of the clean code): retail sinf/cosf in the interpreter differ from the
port's PCSX2-exact libm, so RwMatrixRotate and RtQuatRotate are checked through their parts (the native gets the
interpreter's sine and cosine and must pass them the same argument). The interpreter's VU0 sums are exact since this
subsystem's check found them rounding operands far apart in exponent (docs/override_diff.md, "VU0 sums").

### plcore-mem (phase 2b, default on)

Replaces `bamemory.c`. Sources: `rwc_mem.c`. Proven exact on seeded call sequences from the started engine (`S:freelist`, docs/override_diff.md:
creations in place and not, with entry sizes that round to 0 and to values near 2^31, alignments 0/3/22, 0 and 17..24 entries per block, blocks the
allocator refuses; allocations, frees of live, freed and foreign addresses, destroys, purges, `_RwFreeListFree`, and the module's close and
reopen; every result, every allocator call and all of memory must match, 2000 seeds). Recorded behaviour beyond the free-list description in the
source header:

- Creation (0x003e1030; `RwFreeListCreate` 0x003e1210 is it with one block and no descriptor, `CreateAndPreallocateSpace` 0x003e1220 passes its
  arguments through): the entry size rounds up with a mask (`(size + a - 1) & ~(a - 1)`, so an alignment that is not a power of two rounds the way a
  mask does), an alignment of 0 means 16, the bitmap has `(entries + 7) >> 3` bytes, the flags are 2 (3 for a descriptor the caller supplied), the
  blocks are allocated at once (each at the head), and the list joins the head of the engine's list of lists last. A descriptor not supplied is an
  entry of the descriptors' free list, allocated with only the module byte (bits 16..23) of the caller's hint. A block the allocator refuses makes the
  creation free everything it built (`_RwFreeListFree`) and return NULL; nothing is reported in that or in the allocation path (an allocation that
  cannot get a block returns NULL silently).
- A free finds an address in a block when it lies from the end of the bitmap (not the aligned first entry) up to and including that point plus
  `entries * entry size`; the entry index is the distance from the same point divided by the entry size. Retail divides by the entry size (a trap for 0).
- `_RwFreeListFree` (0x003e1230) frees every block and a descriptor that is not in place; it does not leave the engine's list. Purge (0x003e1740) takes
  each block out of the list in turn and frees it if no entry is in use, else links it in again at the head: the surviving blocks end up reversed.
  `RwFreeListPurgeAllFreeLists` (0x003e1a70) purges every list of the engine's list from its head.
- `_rwMemoryOpen` (0x003e1b10): the descriptors' list (entries of 0x24 rounded to 16, 16 per block) is created in place at 0x008871F0 and the list of
  lists (the link at 0x00764868) is made empty (so the descriptors' own list is not in it), 0x00764860 = 1, 0x00764864 = the descriptors' list; returns TRUE.
  The open's first argument is the RwMemoryFunctions the application gave RwEngineInit: its four words (malloc, free, realloc, calloc) are copied as they are into the first
  four allocator slots (0x008873E8..F4; a NULL word stays NULL), or, with a NULL pointer, the defaults are stored: 0x003E1AE0 (malloc of the size), the C library's free
  itself (0x0043ED08), 0x003E1AF0 (realloc of the block and size) and 0x003E1B00 (calloc(size, hint): both arguments go to the library's calloc as they come); the hint is
  ignored by the others. The slots are not touched by anything else in the open.
  The list of lists is made empty BEFORE the creation as well: creating a list links it in at the head, and a first open meets zeros (or what the area held)
  that retail never follows (probed on the cold image: the words of a garbage head are not touched, the descriptors' list's link is left holding the head's
  address twice, and the head ends pointing at itself). Doing it only afterwards made a cold open fault (Persona 3, Orpheus); `S:memopen` (zeros, random words and
  pool pointers over the module's words, the list of lists and the descriptors' list, then free-list calls, 2000 seeds) proves it. `_rwMemoryClose`
  (0x003e1c30) takes every list out of the list of lists and frees it, frees the descriptors' list and clears both words.
- A list's block is given back to the allocator at the free that leaves it without an entry in use (the list's last block too): `S:freeblock` (112-byte entries,
  86 to a block and 16-aligned: the 9666-byte request of Persona 3's frame list; frees in any order, the program's own stores into a released entry,
  second frees, purges and destroys; 2000 seeds) compares it, the stores included. Orpheus's write-after-free report on that block (class 22b) is the game's
  order of calls, not this code: Persona 3's after-effect task destroys an atomic's frame (`RwFrameDestroy`) and then the atomic, whose release of its frame
  (`_rwObjectHasFrameReleaseFrame`) unlinks it from the freed frame; the frame's block went back at the free, as in retail (gdb watch of the node: the writer
  is the release, not the free list).

### math-stream (Persona 3's matrix reader, default off)

`rwc_matrix_stream.c`: `RwMatrixStreamRead` (Persona 3 0x004C19F0; Persona 4's program does not link it, so the marker is `// FUN_P3_004C19F0`).
Recorded from the Persona 3 program: a struct chunk with the version in [0x35000, 0x37003) (else error 0x80000004), the 0x34-byte stored matrix
(right, up, at, position, type) zeroed and read with the chunk's length (a short read: error 0x8000001A), a matrix created when none was given,
flags = type & 3 written after the rows, `RwMatrixOrthoNormalize(m, m)` for type 3, NULL on failure. The clean one also refuses a chunk longer than 0x34
bytes (retail would overrun its stack buffer). `RwMatrixStreamWrite` and `RwMatrixStreamGetSize` are in neither program: nothing to record. Checked by
`tests/rwc_matrix_stream_test.c` against fake stream entry points; the Persona 3 ovdiff proof needs the P3 engine-started harness.

### plcore-error corrections and plcore-stream (default on)

The stream scenarios found that the first plcore-error was wrong in state-dependent cases (a single call from the cleared state cannot tell, so the
random-argument tests passed): `RwErrorSet` keeps the first error: it records only while the module holds "no error" (plugin 0, code 0x80000000), and
`RwErrorGet` returns the held error and clears it back to that state. `S:error` (seeded sequences of reports and reads) now proves them, 1000 seeds.

plcore-stream replaces `babinary.c` (`rwc_stream.c`), proven exact on `S:stream` (memory streams opened by the program over random chunk-structured
data and write streams; header reads, searches, value reads and writes, skips, closes; every result, every allocator and copy call and all of memory,
2000 seeds). The stream core (`bastream.c`) is `plcore-bastream`, below. Recorded behaviour:

- A chunk header is three words: type, length, library stamp. The version of a stamp with a non-zero top half is
  `((stamp >> 14) & 0x3ff00) + ((stamp >> 16) & 0x3f) + 0x30000` with build `stamp & 0xffff`; a stamp with a zero top half is `stamp << 8`, build 0
  (written by `_rwStreamWriteVersionedChunkHeader` as `(((version - 0x30000) & 0x3ff00) << 14) | ((version & 0x3f) << 16) | (build & 0xffff)`).
- `ChunkIsComplex` is true for the types 5..11, 14, 15, 16, 18, 20 and 26 (every other value up to 0x10005 and the large values tried is false).
- A header read that does not get all of its 12 bytes reports core error 0x8000001A (a memory stream at its end has reported 0x05 itself first, and the
  first error stays, so the memory scenarios cannot tell this from "only when some bytes came"; a custom stream whose read callback fails can). `RwStreamFindChunk` reads headers and skips each non-matching chunk's length; a match with a version outside [0x35000, 0x37003)
  reports 0x80000004 and fails; running out of data fails. The value readers (`ReadInt16/Int32/Real`) report 0x8000001A and return NULL when the stream
  gives no bytes (a size of 0 included), else return the stream; the writers return the stream, NULL when the write fails; `RwStreamWriteReal` with
  size 0 writes nothing and a size up to 256 goes through a local copy.

### plcore-bastream: the stream core (default on)

`rwc_bastream.c` replaces `bastream.c`: the stream module's open and close (0x003E2570, 0x003E25F0), `StreamFileNameInitialize`, `StreamMemoryInitialize`,
`_rwStreamInitialize` and `RwStreamOpen`, `Read`, `Write`, `Skip` and `Close`. Exact on `S:bastream` on the started engine (3000 seeds, every result, every
logged call and all of memory): streams of every kind opened by the program, then reads, writes, skips and closes, past the end, on write-only and
read-only streams, with the module closed and opened again between. The file functions (0x003DDF80 read, 0x003DDFD0 write, 0x003DE020 seek, RwFeof) and the
custom callbacks are the harness's logging host functions (`ov_cb` returns 1, `ov_cb0` returns 0, the first argument is logged), reached through a fake
file object (the table pointer at word 0x50 of a file object) and a callback record. Not covered: opening a file by name succeeds only on a file system the
harness does not have, so the success path of `StreamFileNameInitialize` and the close of a file-name stream (`RwFclose` traps on a file the program did not
open) are written from the documented API and the open path's observed failures, not verified.

Recorded behaviour. A stream is a 0x24-byte record from the module's free list (entry 0x24, 16 per block, alignment 4, one block preallocated at open; the
list's descriptor is in place at 0x00887220, the module record at 0x00764878): type, access, an unused word, five words of kind state and an "allocated" flag at
0x20. Kinds: 1 a file the caller opened (state: the file), 2 a file opened by name (modes `rb`, `wb`, `ab` for access 1, 2, 3; any other access reports 0x0D),
3 memory (position, size, block), 4 custom (close, read, write and skip callbacks, then the data word; the five words are copied from the caller's record).
`RwStreamOpen` takes an entry (hint 0x30404), `_rwStreamInitialize` records the type and the access and the allocated flag first and then initialises
by kind (an unknown kind reports 0x0E); a refused initialisation gives the entry back and returns NULL. A memory stream accepts access 1, 2 and 3 (else
0x0D): access 1 and 3 take the caller's block and length, access 2 starts empty, access 3 starts at the end. Memory reads and skips past the end report
plugin error 5, a read gives what is left, a skip stops at the end and returns NULL (the position arithmetic is 32-bit). Memory writes make room first: the
first write to a stream without a block allocates 0x200 bytes (hint 0x30404), and a write that does not fit reallocates to the size plus the larger of the
length and 0x200 (hint 0x1030404); the access is not checked (a read-only stream is written in place). A file read returns the file function's count, and a
short count reports 0x05 when the end of the file is set, else 0x8000001A; a file write that does not write all reports 0x8000001C and returns NULL; a
file skip asks the file to seek relative. A custom read returns the callback's result (not the length); write and skip return NULL when the callback
refuses. A skip of 0 does nothing on any kind. Close of a write memory stream with a record reports the block and the position; a custom close calls
the callback; every kind gives the entry back and returns 1.

### plcore-registry: the plugin registry (default on)

`rwc_registry.c` replaces `batkreg.c` and `batkbin.c`: the module's open and close, the registration, lookup and attach functions, the object construct/destruct/copy walks, the size, rights and
extension-chunk read/skip/write functions, the entry teardown and the three default callbacks (19 retail addresses, 0x003E3020..0x003E3C90 and 0x003E3800..0x003E3820). Exact on `S:registry`
(three registries in compared memory, plugins added with host callbacks of every arity and result, stream callbacks, offsets, object walks, sizes, rights, extension chunks read, skipped
and written on memory streams, the module closed and opened again, 3000 seeds, every result, every logged callback call and all of memory) and on `S:coldboot-registry` (the program's own
start-up registers every engine plugin through the clean registry; plugins are added between its init and its open, then the scenario; 600 seeds). Recorded behaviour:

- A registry is six words (size now, size before any plugin, maximum, a static flag, first and last entry); an entry is 0x3c bytes from the module's free list (`0x00764888` holds the list, descriptor
  `0x00887250`, 60-byte entries, 4-aligned, hint 0x40000): offset, size, plugin id, read, write, get-size, always and rights callbacks, construct, destruct and copy callbacks, a spare word (zero),
  next, previous, registry (+0x38). Every word of an entry is written at the add (a recycled entry's old contents do not show).
- The module's open creates the entries' list in place with the entries per block and blocks to preallocate held in two data words (`0x00763C68`: 0x40 and 1 in the program's data; another game binds its
  own words: `RWC_PLUGIN_LIST_PARAMS`); the close
  walks every entry in use (`RwFreeListForAllUsed`) giving each back (`rwDestroyEntry`: its registry forgets all its plugins: size back to the original, no entries), destroys the list and clears the word.
- `_rwPluginRegistryAddPlugin`: refused with core error 0x80000017 and -1 once the engine's open word (`0x007648A8`, set by `RwEngineOpen`) is not 0; a plugin id that is already registered reports the same
  error and returns the existing entry's offset (nothing added); the registry grows by the size rounded up to a word (`(size + 3) & ~3`) and the entry's offset is the size before; a maximum other than 0 refuses
  (-1, nothing reported) a growth past it, compared signed; the entry is appended (the first entry, not the last word, decides whether there is a last to link: an empty registry's stale last word is never
  followed); a NULL construct, destruct or copy callback is replaced by the program's defaults (0x003E3800, 0x003E3810, 0x003E3820: each returns its first argument). The static flag is not read.
- `AddPluginStream`, `AddPlgnStrmAlwaysCB` and `AddPlgnStrmRightsCB` set the first entry with the id and return its offset, -1 when there is none (nothing reported); `GetPluginOffset` is the same lookup.
- `InitObject` calls the constructors in registry order and, when one returns NULL, calls the destructors of the entries before it (last first) and returns NULL; `DeInitObject` calls every destructor from the last
  entry back; `CopyObject` calls every copy callback in order (their results are not read); both return the registry. `GetSize` adds the size callback's result plus a 12-byte chunk header for each entry with a size
  callback whose result is positive (no extension header).
- `InvokeRights` calls the rights callback of the entry with the id (object, offset, size, extra data) and returns the registry only when there is such a callback and it returned non-zero, else NULL.
- Data chunks: `WriteDataChunks` writes the extension chunk header (type 3, the total of `GetSize`, library version 0x37002, build 0x37) and, for each entry with both a size and a write callback whose size is positive,
  a chunk header (plugin id, size) and the write callback (stream, size, object, offset, size); a failing write or callback returns NULL. `ReadDataChunks` finds the extension chunk, then reads chunk headers while the
  extension's remaining length (unsigned: chunks that claim more than it holds make it wrap and the walk goes on until the stream ends) is not 0, calls the read callback of the entry with the chunk's type (stream,
  chunk length, object, offset, size; NULL result returns NULL) or skips the chunk, then calls every always callback in order (a callback returning 0 ends the walk and returns NULL) and returns the registry.
  `SkipDataChunks` is the same walk skipping every chunk.
- Persona 3 (recorded by running its program, `ovdiff --probe` with `P4_ENGINE_P3=1`; every twin of the 15 inventory rows is byte-identical after address masking, entry layout and
  behaviour checked by calls): entries' list word `D_00764888` is 0x007CE908 and its descriptor `D_00887250` 0x0095FFE0 (Persona 4 + 0x6A080 and + 0xD8D90, as the other engine statics); the engine's open word
  `D_007648A8` (what 0x004CA500 returns) is 0x007CE928; the list parameters `RWC_PLUGIN_LIST_PARAMS` are 0x007CDD50 (entries per block) and 0x007CDD54 (blocks to preallocate), and the retail file holds
  0x40 and 1 there as loaded, like Persona 4's data (read gp-relative by the same open code). CORRECTION (Orpheus, 12-07): an earlier version of this paragraph said Persona 3 held these words ZERO, that no
  instruction stored them and that its device record (0x0077F0F0) was zero too. That was the harness, not the program: `p4pc_kernel_pre_init` (src/crt.c) clears Persona 4's bss range
  (0x00764280 up to the image's end, `BSS_LO`/`IMAGE_HI`) and in Persona 3's image that range is initialised data (.sdata/.data: these two words, the device record with its function pointers, ...); the
  Persona 3 file has no bss beyond its file bytes (memory size = file size = 0x8ACC80), so a Persona 3 loader must not clear anything after the load. The ovdiff P3 mode now reads the segments
  back from the file after the pre-init (`p3_reload_image`, tools/mipsdiff/ovdiff.c) and the harness no longer stores 0x40 and 1 itself. The three default callbacks are 0x004C6140, 0x004C6150,
  0x004C6160 (no inventory row) and `RwFreeListForAllUsed` 0x004C4200; the module close is 0x004C6000 (368 bytes against 320: norm-prefix, not bound), which neither program calls. With the data
  as loaded the Persona 3 program runs `RwEngineInit` (5031 steps; Persona 4: 4960), `RwEngineOpen` (816 steps, the same as Persona 4's) and `RwEngineStart` (74645; 72414) in the harness.
  Persona 3 scenario runs (`P4_ENGINE_P3=1`, twins of every step's address and of the program's functions used as data; `P4_SCEN_DUMP=<file>` records the steps with results, the allocator's calls and,
  with `P4_SCEN_DUMPMEM=1`, every word the scenario changed; a Persona 3 run has no native side) are compared with a Persona 4 run of the same seeds by `tools/mipsdiff/p3_ab.py`: the records and the changed
  words must agree, except program addresses (statics, callbacks), which must map one to one over the run (the pair table is printed). Where the inventory has no twin (norm-exact-ambiguous), a function
  right after a function with a twin takes the twin right after it when the next row agrees (stream 0x003DF240 -> 0x004C17F0, 0x003DF270 -> 0x004C1820).
- Not in either program, written from the documented API and not verified: `_rwPluginRegistrySetStaticPluginsSize` (the decomp's `_rwFrameSetStaticPluginsSize` references it) and
  `RwPluginRegistrySetFreeListCreateParams` (the two words above).
- plcore-mem gained `RwFreeListForAllUsed` (0x003E18C0, its fifteenth retail address), which the registry's close needs: a block at a time from the head, the block's bitmap copied first (allocator, hint
  0x10000; freed after the block), the callback called for every entry in use in ascending order (entry, data), the list returned; exact in `S:freelist`.

### plcore-res: the resource arena (default on)

`rwc_resmem.c` replaces `resmem.c`, exact on `S:resheap` (heaps at every 4-byte alignment, allocations around the boundaries, frees that merge, 3000 seeds).
Recorded behaviour: a heap is two words (the first block and the lowest free block) and blocks of a 0x20-byte header (heap, next, previous, data size, in-use
flag) and data. `_rwResHeapInit(heap, size)` puts the first block at the next 0x20 boundary at or after `heap + 8`; its data runs to the last 0x20 boundary
inside `heap + size` (`end & ~0x1f`, minus the block's header). An allocation rounds up to a multiple of 0x20 and takes the first free block that fits,
searching from the lowest free block; the block is cut only when more than 0x40 bytes would be left over (the rest becomes a free block, header 0x20). When the
lowest free block is taken the heap's hint moves to what was cut off or to the next free block, else it is unchanged. A free joins the block with a free block
before it (the earlier block grows), then with a free block after it, leaves the absorbed blocks' headers as they were, and lowers the hint to the (merged)
block when it is below it.

The entries (`rwc_res.c`, replacing `baresour.c`; exact on `S:res` on the started engine, 3000 seeds). A resource is a 0x18-byte header (link, size,
owner, the owner's reference, destroy notification) before its data, taken from the heap above. The module's globals are 0x28 bytes: arena size, bytes in
use, bytes given back from the current list since the last purge, the heap, two list heads and two pointers (old, current). New entries go to the head of the
current list; `_rwResourcesPurge` joins the old list's entries onto the current list and swaps the pointers (everything is now old) and clears the given-back
count. When the heap has no room an allocation gives back the old list's entries oldest (tail) first, then the current list's (adding their sizes to the
given-back count), each through `RwResourcesFreeResEntry` (unlink, destroy notification with the entry, the owner's reference cleared, bytes in use reduced,
heap free), retrying after each; if none are left it reports core error 0x0C, clears the owner's reference and returns NULL. `GetArenaUsage` is the sizes on
the current list plus the given-back count. `EmptyArena` joins the first list (the one at 0x008877F8) to the second when it has entries and frees from the front
to the second list's head, then clears both lists and the count; `_rwResourcesClose` is that plus freeing the arena and `_rwResourcesOpen` allocates the arena
(a refused allocation reports 0x80000013, writes nothing and returns NULL; an arena size of 0 asks the allocator for nothing and leaves the module with no heap, lists made).
`RwResourcesSetArenaSize` (reached through the port's override of 0x003E22C0) does only one thing while the module is not open (its open count, the word at 0x00764874, is 0:
Persona 3 sets the size between the engine's init and its start): it stores the size in the engine's arena size word (0x00887408, the one the open reads) and returns TRUE;
every other open count (-1 too) takes the open path: it empties, frees the arena, allocates one of the new size (hint 0x3040B) and sets up a heap in it. An allocation
the allocator refuses reports 0x80000013 and leaves the arena size and the heap 0; a heap that cannot be made (a size under 0x61) reports 0x0C, returns FALSE and
leaves the size in place and the heap pointer dangling (the block is freed): the size is set before the heap is made.
`RwResourcesUseResEntry` and `RwResourcesGetArenaSize` have no counterpart in the Persona 4 program: written from the documented API, not verified.

### core-frame: frames, synchronisation, the frame list (phase 3a, default off)

Replaces `baframe.c`, `basync.c`, `batypehf.c` and `babinfrm.c`. Sources: `rwc_frame.c`, `rwc_framelist.c`, the layouts in `rwc_frame.h`. Proven exact on `S:frame`
(frames made by the program's own `RwFrameCreate`, joined, taken apart, changed, synchronised, cloned, counted, walked and destroyed, with fake objects put on and off frames;
1500 seeds of 40 steps) and `S:framelist` (hierarchies, frame lists made from a root, written to a memory stream and read back, and struct chunks the generator wrote itself with
matrices around the orthonormality thresholds), warm and from a cold engine with plugins added to the frame plugin registry (`S:coldboot-frame`, `S:coldboot-framelist`): every result, every
logged call and all of memory. The harness (`tools/mipsdiff/engine.c`) also has `S:script`: a hand-written step list (`P4_SCEN_SCRIPT`) whose retail side is printed (`P4_SCEN_PRINT`),
which is how the behaviours below were recorded. Recorded behaviour:

- A frame is 0xb0 bytes: the object header (type, sub-type, flags, private flags, parent) at 0, the dirty-list link at 8, the modelling matrix at 0x10, the LTM at 0x50, the object list at 0x90,
  the first child at 0x98, the next sibling at 0x9c and the root at 0xa0. The frames come from a free list of the frame module (the module record is at 0x007648B0: the offset 0x164 of its one
  word of globals in the engine block, the pointer to the free list, and the open count); the list is created in place at 0x0088B2E0 by the module's open (0x003E8DC0) with the frame plugin
  registry's size (the first word of the registry at 0x0070B7A0, read at the open) as the entry size, 50 entries to a block, 16-aligned, one block preallocated, hint 0x0004000E; a frame is
  allocated with the hint 0x0003000E. The open also empties the engine's list of dirty frames (a link at 0x0088739C) and counts the open; the close destroys the list.
- `rwFrameInit` (0x003E9250, what `RwFrameCreate` calls): the first word and the parent are zeroed, both matrices are the identity with the flags 0x20003 (their padding words, and the dirty
  link, are left as they were: a recycled entry shows its old words), the object list is empty, the child and the sibling are 0, the root is the frame; it ends by calling the plugin registry's
  `InitObject`. `RwFrameDirty` (0x003E9240) is the root's private flags masked with 3.
- Private flags: 1 and 2 on a root say its hierarchy's LTMs and objects need bringing up to date, 4 and 8 on a frame say the same of its subtree. Changing a frame (a matrix operation, a new
  child, an object put on it, `RwFrameUpdateObjects`) sets 0xc on it and 3 on its root; a root that was not marked (private flags & 3 = 0) joins the head of the dirty list. The matrix operations
  (translate, transform, identity (the flags only gain the identity bit), rotate) call the clean matrix functions on the modelling matrix.
- `RwFrameRemoveChild` takes the frame out of its parent's list, makes it the root of its subtree (every frame below gets it as root) and marks it. `RwFrameAddChildNoUpdate` removes a child that has a
  parent first (with that mark), puts it at the head of the parent's children and gives its subtree the parent's root. `RwFrameAddChild` then takes a child that is on the dirty list off it, clears its
  hierarchy flags (a frame that was a root with flags 0xf is left with 0xc) and marks it. `RwFrameDestroy` removes the frame from its parent, sets the parent of its children to 0 (they keep the
  freed frame as their root) and takes it off the dirty list when its hierarchy flags are set. `RwFrameDestroyHierarchy` (0x003E95C0, with the recursion at 0x003E9460) destroys the children first,
  each told to the plugin registry's `DeInitObject`, takes every destroyed frame that is on the dirty list off it and touches no parent: the parent's child list keeps pointing at the freed frames.
- Clone (`_rwFrameCloneAndLinkClones` 0x003E90F0 with `rwFrameCloneRecurse` 0x003E8F80): every frame is copied depth first in child order (the first word, flags included, and the modelling
  matrix whole; the LTM and the dirty link are not), each copy is joined to its parent's copy without a mark, the plugin registry's `CopyObject` runs, and each original's root word is borrowed to
  point at its copy; the clone's root gets all four flags and always joins the dirty list. `_rwFramePurgeClone` (0x003E9140) gives the originals their root back (the hierarchy's root).
- Synchronisation. The program's `_rwFrameSyncDirty` (0x003ED7E0) walks the dirty list from its head (newest first), syncs each root (0x003ED650) and finally makes the list empty: the links are not
  touched, and a frame that was a root but has since become a child stays on the list until then. A root whose hierarchy flag 1 is set takes the LTM walk: its LTM becomes a copy of its modelling
  matrix (all sixteen words) when its flag 4 is set, and each child is walked with the flags it and its ancestors carry (0x003ED450): a frame whose own or inherited flag has 4 gets
  `RwMatrixMultiply(LTM, modelling, parent LTM)`, then the bits 4 and 8 of the frame are cleared. A root without flag 1 takes the objects-only walk (0x003ED540), which clears only the bit 8.
  Both walks, and the root itself, tell every object of every frame they visit (the objects' sync callbacks, called with the object, on the object list from its head), changed frame or not:
  a child that moved makes the root's objects hear it. The root's flags end as 0. `RwFrameGetLTM` (0x003E9700) runs the LTM-only walk (0x003ED960, with 0x003ED850 for the children) when the root's
  flag 1 is set, which clears the LTM bits (1 and 4 of the root, 4 of the frames) and leaves the object bits, and returns the frame's LTM.
- `_rwObjectHasFrameSetFrame` (0x003EFD20) takes the object off its old frame's list when it has a frame, stores the new frame as the owner and, when it is not NULL, puts the object's link at the head
  of the frame's object list and marks the frame. `_rwObjectHasFrameReleaseFrame` (0x003EFDA0) takes the link out of the list when the object has an owner and leaves the owner word alone.
- Counting and walking: `RwFrameCount` counts the frame and everything below it, `RwFrameForAllChildren` calls back for each child in list order until a callback returns 0 (and returns the frame),
  `RwFrameGetRoot` is the root word. `RwFrameRegisterPluginStream` (0x003E5520) is the registry's `AddPluginStream` on the frame registry; 0x003E5510 stores its argument in the word at 0x00763C78.
- Frame list (`babinfrm.c`): two words, an array of frame pointers and its length. `_rwFrameListInitialize` (0x003E5830) allocates the array (frames counted by `RwFrameCount`, hint 0x0004000E), puts the root
  first, then lists a frame's children in list order right after the frames already listed and walks into the last child first (so a parent always comes before its children). The stream form is a frame-list
  chunk (type 0x0e, written by `_rwFrameListStreamWrite` 0x003E5AE0; its size is `_rwFrameListStreamGetSize` 0x003E5A30: 16 + 56 per frame, plus 12 and the registry's size per frame) that holds a
  struct chunk (type 1: the number of frames, then per frame its modelling matrix's twelve reals, the index of its parent in the list or -1 (also for a parent that is not in the list) and the matrix flags)
  and one extension chunk per frame (the registry's data chunks). The reader (`_rwFrameListStreamRead` 0x003E5DF0, positioned at the struct chunk: the caller has read the frame-list header) finds the struct
  chunk, reads the count (the struct chunk's own length is not used), allocates the array (hint 0x0003000E), reads 56 bytes per frame, makes the frame, takes the twelve reals and recomputes the matrix flags
  (3 when the normal error is below 0.01, the orthogonal error below 0.01 and the determinant at least 0.99, else 0; the stored flags are ignored and the engine's matrix tolerances are not used) and adds the
  frame to the frame its entry names; then it reads the extension chunk of every frame in order and calls `RwFrameUpdateObjects` for each frame that is its own root. A stream that ends inside the entries gives
  the array back and returns NULL, the frames made so far stay; an extension chunk that cannot be read destroys the hierarchy of the first frame, gives the array back and returns NULL (another tree of the list
  stays). `_rwFrameListFindFrame` (0x003E5990) returns 0 for a NULL frame and a frame that is not in the list; the retail code stops (a fault) when the frame is in the list, so its result for a listed frame is
  not a recorded behaviour. `_rwFrameListDeinitialize` (0x003E59E0) gives the array back unless the list has no frames.
- Not verified against retail: the paths that need the allocator to refuse (`RwFrameCreate`, the list's array), `rwcFrameRotate` through scenarios (a step cannot pass the float; the random-argument list covers it),
  and the frame-list functions called with a parent index that is not smaller than the entry's own (retail walks without end).

### plcore-string and plcore-group (phase 2f, default off)

`plcore-string` (`rwc_string.c`, retail 0x003E47C0..0x003E4F60, replaces no whole unit: the markers strip `rwstring.c`'s definitions) is the engine's string helpers: `StrICmp` folds A-Z and a-z and
nothing else (a difference of the folded bytes), `StrUpr`/`StrLwr` map letters in place and return the string, `StrChr`/`StrRChr` find a character (the terminator is found too), `_rwStringOpen` (0x003E49A0) fills the
engine's table of seventeen string functions at 0x008873A4 (sprintf, vsprintf, strcpy, strncpy, strcat, strncat, StrRChr, StrChr, strstr, strcmp, strncmp, StrICmp, strlen, StrUpr, StrLwr, strtok, sscanf), and the
string chunk functions: `_rwStringStreamGetSize` is the length plus one rounded up to 4, `_rwStringStreamWrite` writes a type 2 chunk with the string and the bytes up to the padding (from past the terminator),
`_rwStringStreamFindAndRead` finds the next chunk (a library version outside 0x35000..0x37002 is error 0x80000004 and NULL), reads a type 2 (narrow: blocks of 0x40 bytes) or a type 0x13 chunk (wide:
blocks of 0x80 bytes, each character's low byte kept), skips other chunks, and returns NULL when a block cannot be read (what was read stays in the string). The port has no implementation of the program's strcpy and
strcat (0x00442830, 0x00442428: crt_guard), so the table the port fills holds its own adapters at those two words; the cold-start harness keeps `_rwStringOpen` retail (`g_hyb_retail`).
Exact on `S:string` (strings with high bytes and what follows their terminators, written and read back through memory streams, and chunk sequences with every kind of chunk and version) and
`S:coldboot-string`; P3 A/B identical.

`plcore-group` (`rwc_group.c`) is the chunk group module's open and close (0x003E46E0, 0x003E4760): a free list of 0x24-byte entries (16 to a block, 4-aligned, one block, hint 0x00040412, created in place at
0x00887280), one word of globals (module record 0x00764898, offset 0x488). Exact on `S:group` and `S:coldboot-group`.

### core-texture: textures and texture dictionaries (phase 3b, part 1, default off)

`rwc_texture.c` (no whole unit replaced yet: `batextur.c` stays until its image-reading functions are done). A texture is 0x58 bytes: the raster, the dictionary, the link in the dictionary's list (8), the name
at 0x10 and the mask name at 0x30 (32 bytes each), the filter and addressing word (0x1101 at creation) at 0x50 and the reference count at 0x54. A dictionary is 0x18 bytes: the object header (type 6), the
list of its textures at 8 and the link in the module's list of dictionaries at 0x10. The module (record 0x007648D0: offset 0x3F4 and open count; the default dictionary is kept in the word 0x007648C8)
owns the free lists (a texture's: 0x58, 0x80 to a block, 4-aligned, hint 0x00040006, in place at 0x0088B3D0, an entry allocated with 0x00030006; a dictionary's: 0x18, 5, 4, hint 0x00040408, at 0x0088B3A0,
entry 0x00030016) and its globals: the list of dictionaries, the two free lists, the current dictionary, the read and find callbacks (`TextureDefaultRead` 0x003EEA90 and `TextureDefaultFind` 0x003EEF60 as opened),
the mipmapping and auto-mipmapping flags (stored as given; the setters return 1), two reserved words, the mipmap builder (0x003EEAE0) and the mipmap name callback (0x003EDA60). The open makes the default
dictionary the current one; the close destroys it (its textures through `RwTextureDestroy`).

- `RwTextureCreate` sets the raster, no dictionary, empty names, filter 0x1101, count 1 (the link is left as it was) and runs the registry's `InitObject`. `RwTextureDestroy` lowers the count and at 0 or less
  runs `DeInitObject`, destroys the raster when there is one, takes the link out of its dictionary's list (the dictionary word is not cleared) and frees the entry; it returns 1.
- Names: `strncpy` of 32 bytes; a name of 32 characters or more is error 0x8000001E and the last byte is zeroed. `RwTextureSetRaster` stores the raster and, when it is not NULL, calls the engine's device entry
  at 0x00887348 (the driver) with the texture, the raster and 0.
- `RwTexDictionaryAddTexture` removes the texture from its dictionary first; the texture goes to the head of the list. `RwTexDictionaryRemoveTexture` does nothing for a texture without a dictionary (its
  dictionary word is the test), otherwise unlinks it and clears the word. `RwTexDictionaryDestroy` destroys the textures (each once, the next taken before the call), runs `DeInitObject`, takes the
  dictionary off the module's list, clears the current-dictionary word when it was that one and frees the entry. `RwTexDictionaryForAllTextures` stops at the first callback result of 0.
- Lookups: `StringCompare` is equality with A-Z and a-z folded and nothing else. `RwTexDictionaryFindNamedTexture` walks the list from its head (the newest texture) and returns the first match.
  `TextureDefaultFind` searches the current dictionary, or, with none, every dictionary of the module in turn from the head of the list. `RwTextureRead` calls the find callback and raises the count of
  what it finds; otherwise it calls the read callback and puts what that returns in the current dictionary (when there is one). `TextureDefaultRead` calls the mipmap read when the mipmapping flag is set and
  the normal read otherwise.
- The default mipmap name (0x003EDA60) appends "m" and the level as one lower-case hexadecimal digit to the name, and to the mask name when it is not empty, for levels 1 to 15 (nothing for 0 or above 15); the format
  argument does not matter; it returns 1.
- Not in this part: the functions that read images from files (the normal and mipmap reads, the image reader and sizer, the palettizers, the mipmap builder) and the texture and dictionary stream functions
  (`babintex.c`). The harness cannot test the file reads: they reach the program's table of string functions through its retail words (strcpy, 0x00442830), which the native side cannot call.
  Rasters cannot be made in the harness either (the driver's raster creation stops at the DMA traps), so the raster-owning paths of `RwTextureDestroy` and `RwTextureSetRaster` are covered by the game boot only.
  Proven exact on `S:texture` (1500 seeds of 40 steps, no rasters) and `S:coldboot-texture`; P3 A/B identical.

### Harness: what the started-engine scenarios can now run (2026-12-07)

- The string table: the engine's table of string functions holds the program's own strcpy and strcat addresses (0x00442830, 0x00442428), for which the port has no function (crt_guard). The native side of
  a scenario could not call through those words (the first file read crashed it). `tools/mipsdiff/engine.c` now registers harness stand-ins for the two addresses (copy and append, the destination returned) in
  the function table before every scenario, so a call through the table behaves alike on both sides. `RwTextureRead` of a name that is not found now runs the whole file-read path on both sides
  (no image file type is registered in the engine the scenarios boot: the reads fail), and the failure's error report (code 0x16 with the name and the mask name) is the clean code's.
- Rasters: the device's create reaches the SDK's DMA sync wrapper (0x004220D8, which executes COP0). Both sides now treat that address as the logged stub (`interp_hook`: the retail side, the trap stub of the table:
  the native side), so a raster is created, locked, unlocked and destroyed by the program's own device functions on both sides. Anything that reaches the GS itself (the show function, 0x003F79B0 and below) is not run.

### core-raster: rasters (phase 3b, part 2, default off)

`rwc_raster.c` (no whole unit replaced: `baraster.c`'s image conversion functions at 0x003EC840.. stay). A raster is 0x34 bytes: the parent (itself unless it is a subraster), the pixels, the palette, width,
height, depth, stride, the offsets (two shorts), the type, flags, private flags and format (four bytes), and the original pixels, width, height and stride; the registry (0x0070B7E0, entries of 0x90: the device's extension at
0x34) follows. The module (record 0x007648C0: offset 0x390, open count) keeps the raster free list at G+0x60 (0x90 bytes, 0x80 to a block, 4-aligned, hint 0x00040407, in place at 0x0088B370, an entry allocated with
0x00030407); the open clears the 0x34 bytes at G+0x2c, sets the word at G+0x4c to 0x8000 and points the first word of the globals at the cleared area. The device's standard functions (engine block, called with an output, an input and a number): create 0x00887338, destroy 0x0088733C, lock 0x00887364,
unlock 0x00887368, lock palette 0x00887384, unlock palette 0x00887388, show 0x00887378.

- `RwRasterCreate(width, height, depth, flags)`: the entry, the fields it owns (the parent is the raster, no pixels, no palette, the width, height and depth as given, no offsets, no flags and private flags; the type, the stride, the format and the originals are the device's and are left as the entry was: found by creating in an entry full of 0xff words with a device that refuses), the device's create (NULL, raster, flags; a refusal frees the entry and returns NULL), the registry's `InitObject`.
  `RwRasterDestroy`: `DeInitObject`, the device's destroy (NULL, raster, 0), the entry back; it returns 1 and does not tell a subraster apart.
- `RwRasterSubRaster(sub, raster, rect)` returns NULL unless the subraster's flags have the do-not-allocate bit (0x80, set by creating it with that flag); there is no bounds test on the rectangle. Otherwise the subraster's parent is the raster's
  parent, its pixels the root's pixels moved by (the raster's offset + y) rows of the root's stride and (its offset + x) * the root's depth / 8 bytes (the offsets of a subraster of a subraster add up: the subraster's own offsets are the sums), its width and height the rectangle's, its depth and stride the raster's, its
  offsets the raster's plus the corner, its type and format the raster's (its flags and private flags are not written) and its original pixels, width, height and stride its own.
- `RwRasterLock(raster, level, mode)` calls the device's lock with an output word, the raster and (level << 8 | mode) and returns the word (NULL when the device refuses); the device keeps the locked flags in the private flags (the raster module does not touch them). `RwRasterUnlock` calls the device's unlock (NULL, raster, 0) and returns the raster. The palette locks call the device with (output, raster, mode) and (NULL, raster, 0). `RwRasterGetNumLevels` returns 1
  for every raster the scenarios could make. `RwRasterShowRaster(raster, device, flags)` purges the resource arena and calls the device's show with the same three arguments: not run by the harness (the GS), so its result handling is not proven.
  `RwRasterRegisterPlugin` (0x003EC3A0) is the registry's `AddPlugin` on the raster registry.

### What is implemented but not proven by ovdiff (default-off until it is; 2026-12-07)

The rule (owner, via Main): a path ovdiff cannot compare is kept implemented but default-OFF and listed here; it is never flipped default-on without ovdiff proof (the game boot alone is not proof).

- `RwRasterShowRaster` (0x003EC480): runs, but only against the harness's stand-in for the device's show function; the arguments it passes (the raster, the device word, the flags) and the NULL-or-raster result are recorded, the real
  show (the GS) is not run.
- The device functions themselves (the sky driver's raster create/destroy/lock/unlock and the port's p4gl replacements) are out of RWClean's scope: the raster and texture modules are compared against a recording stand-in with the same
  contract on both sides, not against the real device.
- `RwTextureSetRaster` with a raster and `RwTextureDestroy` of a texture that owns one: the raster paths call the device entry 0x00887348 and `RwRasterDestroy`; the scenarios have no rasters in textures (the texture scenario creates them without),
  so these two paths are proven only by reading the clean code against the recorded trace.
- Not yet implemented (still the decomp's code): the texture file reads (`TextureDefaultNormalRead`, `TextureDefaultMipmapRead`, `TextureImageReadAndSize`, `TextureRasterDefaultBuildMipmaps`, the palettizers), the texture and
  dictionary stream functions of `babintex.c`, the image group (0x003E9EE0..0x003ED450) and the raster's image conversion (0x003EC840): the harness can now run their failure paths (no image file type is registered), but not a successful read.
