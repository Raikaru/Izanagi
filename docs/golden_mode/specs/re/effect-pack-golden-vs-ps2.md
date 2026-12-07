# The effect pack (`effect/effpack.bin`) and `Z0.TMX`: what the PS2 effect init expects and how Golden's data maps onto it

Read from the PS2 executable (decomp `TnInitModule`, `0x481A20`, `src/Graphics/Effect/tnEffect.c`; `H_Cdvd_AcquireDirectory` `0x454A60`, `H_Cdvd_UpdateRequests` `0x454640`, `H_Cdvd_ParseArchive` `0x455B70`) and from the owner's PS2 image (`DATA.CVM`, directory `EFFECT`) and Golden install (`init_free.bin`, PAK v1 container of the CPK with 47 members). Facts below come with an executable model and a data table: `tests/golden_effpack_test.py` and `golden-effpack-ps2-map.json` (sizes and SHA-256 only; no retail bytes are stored).

## 1. What the PS2 init does

`TnInitModule(priority 0xC7)` (called from `kwlnInitSubsystems`):

1. `H_Cdvd_AcquireDirectory("effect/effpack.bin", 1)`: builds the request path `VOL:\EFFECT\EFFPACK.BIN` (upper-cased, `/` -> `\`), file name `EFFPACK.BIN`, directory `\EFFECT\`, and kind **1** (= archive; kind 0 would register the file as one blob). `H_Cdvd_ReadSync` waits for it. The engine's volume open is therefore `VOL:EFFPACK.BIN` with the current directory `\EFFECT\` (the message in the Golden boot log: `ADXF open: VOL:EFFPACK.BIN not found (dir \EFFECT\)`; the VFS key `DATA/EFFECT/EFFPACK.BIN`).
2. For `index = 0..21` (**22 members**): `sprintf(buf, "effect/be_%04d.tmx", index + 1)` (string at `0x7132A0`), then the texture-by-name lookup `0x3EF740(buf, 0)`; the result becomes slot `index` of the table at `D_00922D10`, and the texture's flag word at `+0x50` gets its low byte set to 2 and bits 8..15 set to `0x11`. The names are `be_0001.tmx` .. `be_0022.tmx` (**1-based, four digits, lower case**).
3. `H_Cdvd_Destroy(handle)`, `effMiscRandInit(0, 0x12345678)`, tint colours, a rotation matrix from a quaternion, `CrossfadeCreateTask`, and the task `effect_epl`.

Nothing else is read from the pack: no table, no count, no member offset. Members are found **by name** in the cdvd request cache.

## 2. The PS2 archive container (`H_Cdvd_ParseArchive`, kind 1)

The file is a sequence of entries, **read until an entry whose name starts with a NUL byte**:

| offset | size | content |
|---|---|---|
| 0x000 | 252 (0xFC) | entry name, NUL padded (PS2: `be_0001.tmx`) |
| 0x0FC | 4 | payload size, little endian |
| 0x100 | size | payload |
| next entry | | at `0x100 + roundup(size, 0x40)` after this entry's start |

Each entry is registered in the cdvd cache under `<directory of the archive path><NAME upper-cased, / -> \>`, i.e. `VOL:\EFFECT\BE_0001.TMX`; the later name lookup applies the same upper-casing, so the match is **case-insensitive**. The terminating empty name can come from the zero fill of the last sector: the engine's sector read (`p4pc_adxf_read`) zero-fills past the file end, and the allocation is `sectors * 2048 + 0x40` bytes, so a pack that does not fill its last sector ends correctly; a pack whose entries end exactly on a sector boundary would need an explicit 0x100-byte zero entry. The PS2 file is 213,376 bytes = 22 x 0x100 + 207,744 payload bytes, 104.19 sectors, so it relies on the zero fill.

## 3. Golden's container

`system/effect/effpack.bin` (208,540 bytes, SHA-256 `5d044b2b1060dd2caefdd1210fc093af274bd974d097f15732c865fcbd7c7b3b`, the same in every locale CPK) is **PAK v2**: `u32 count` (22), then `count` x `{char name[32]; u32 size; payload}`, **no padding, no terminator**; the members are `GENERAL_00.tmx` .. `GENERAL_21.tmx` (**0-based, two digits, upper case**), in the same order as the PS2 `be_0001`..`be_0022`. 4 + 22 x 36 + 207,744 = 208,540.

## 4. Differences, member by member (`golden-effpack-ps2-map.json`)

* **Order and count:** identical (22 members, sizes identical for every member: 5184 x4, 2112 x7, 640 x9, 66624 x2, 33856 x1 ...; the sizes sum to 207,744 on both sides).
* **Name:** `be_%04d.tmx` (index + 1) on the PS2 side, `GENERAL_%02d.tmx` (index) on the Golden side. A mapping is required: PS2 `be_(i+1)` = Golden `GENERAL_(i)`.
* **Container framing:** 0x100-byte headers with 0x40 payload alignment (PS2) versus 36-byte headers, no alignment (Golden). The payload sizes are all multiples of 0x40, so the alignment does not change any offset in this pack.
* **Payload format:** every member starts `{u32 2, u32 size}` then `TMX0` (the TMX0 texture file, size field equal to the whole member), with the same 0x40-byte header (`01 00 40 00 | 40 00 13 00 | 00 00 00 ff ...` for the 64-wide members). **21 of 22 payloads are byte-identical** between the PS2 image and Golden (members 0..20, SHA-256 in the JSON).
* **The one different payload: member 21** (`GENERAL_21.tmx` / `be_0022.tmx`, 5,184 bytes): the 0x40-byte TMX0 header is identical, the 5,120 payload bytes differ (5,102 of 5,184 member bytes differ). The Golden texture is re-authored; the PS2 data looks like an 8-bit index image, the Golden data does not. The PS2 consumers of slot 21 were not traced here; a native port that feeds the Golden member to the PS2 TMX0 path inherits that content difference (the format is the same, so nothing can fail to parse).
* **`Z0.TMX`:** the PS2 `EFFECT\Z0.TMX` (8,320 bytes, SHA-256 `436c8f7ca1d4fa5205446a4d29cd6b317cff4be257851958eec1f5a23d65de35`) is **byte-identical** to Golden's `battle/effect/z0.tmx` of `init_free.bin`. It needs no transformation: route `VOL:\EFFECT\Z0.TMX` to that member as is (it is not the 262,208-byte `tex2/battle/effect/z0.tmx`).

## 5. What a route has to deliver (the minimal Stage-A contract)

For the key `DATA/EFFECT/EFFPACK.BIN` (VOL `\EFFECT\EFFPACK.BIN`) the engine needs a file in the **PS2 archive format of section 2** whose entries are `be_0001.tmx` .. `be_0022.tmx`. Build it from the Golden member without any retail-specific constants: for `i` in `0..count-1`, write a 0x100-byte header (name `be_%04d.tmx` with `i + 1`, size at 0xFC), then the payload, then zero padding up to a multiple of 0x40; end with a 0x100-byte all-zero header (an explicit terminator, which makes the result independent of the sector fill). `tests/golden_effpack_test.py::golden_to_ps2_pack` is the reference model. Reading the result back with the model of `H_Cdvd_ParseArchive` returns the 22 names and payloads, and on the owner's files the rebuilt pack equals the PS2 file byte for byte except the 5,102 differing bytes of member 21 (first difference at file offset 208,256, the TMX0 pixel area of the last member) and the 256 extra terminator bytes (213,632 versus 213,376 bytes). The member-name rule alone is enough for the lookup; the PS2 names must not be taken from the data (they are not present in Golden's).

* Alternative (not preferred): keep Golden's PAK v2 file and make the engine's lookup of `effect/be_NNNN.tmx` read `GENERAL_(NNNN-1).tmx` from it. That needs a hook in the cdvd request registration; the synthesized pack needs none and leaves `H_Cdvd_ParseArchive` untouched.
* Cache lifetime: the engine destroys the pack handle at the end of `TnInitModule`; the texture objects own their copies. The synthesized buffer must live until `ReadSync` returns, nothing longer.
## 6. Member 21 (`GENERAL_21.tmx` / `be_0022.tmx`): what the slot is and whether Golden's pixels are right

* **Slot and consumer.** Slot 21 of the table at `D_00922D10` is read through `TnSlotObject(0x15)` (`0x481300`). Of the fourteen call sites of that accessor, the two with argument 21 (`0x4B0874`, `0x4B0D54`) both lie in the **distort-particle effect** (`effDistortParticle.c`: the screen-space sprite draw `DistortParticleDrawSky` and its caller `DistortParticleProjectRecords`, `0x4B0CE0`, run from `TnDispatchPairedDraw` for the paired sky / no-sky record sets). The texture is bound with render-state 1 and drawn as a **full-texture quad**: the four-entry UV table at `0x714570` holds the four flip/rotation variants of the unit square (`(0,0)-(1,1)` and its mirrors), picked per particle by `rand & 3`; the quad size comes from the texture's own width and height words (`+0xC`, `+0x10`). There is no sub-rectangle, atlas or index dependence.
* **Format.** TMX0 with one 256-entry RGBA32 palette (PS2 alpha 0..0x80) and 64 x 64 8-bit indices (pixel format `0x13`); the same header bytes on both sides, so the port's PS2-convention decoder (`p4tmx_decode`, palette swizzle and `a*255>>7` alpha) reads both.
* **Content.** Both are a soft round puff (grey, alpha peaking in the middle, transparent corners). PS2: 122 distinct indices, max alpha 119 of 255, no pixel at alpha >= 128, mean grey 216 (a faint, light puff). Golden: 256 distinct indices, max alpha 203, 477 pixels at alpha >= 128, mean grey 155 (a denser, darker puff). Numbers are in `golden-effpack-ps2-map.json` (`member21`).
* **Verdict.** Shipping Golden's member 21 is correct: it is Golden's own texture for the same effect, in the same container, size, format and UV usage; the only observable difference is the intended Golden look of that particle (denser and darker). Nothing in the PS2 code depends on its pixel values. If a PS2-look reference comparison of this effect is ever needed it would differ from the PS2 image by exactly this texture.

* Not read: the consumers of the other 21 slots (slots 18..20 are read at the call sites `0x49D1C8`..`0x4A4868`; slots 0..17 were not traced).
