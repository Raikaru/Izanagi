# Shuffle Time: Golden's assets against the PS2 loader's

Static comparison of the PS2 disc (BTL.CVM `BATTLE/RESULT/*`, DATA.CVM `CARD/*`) with the Golden install (`data_e.cpk` / `data.cpk`), plus the PS2 loader code
(`btlShuffleDrawLoadSprites` / `btlShuffleDrawLoadBlob`, `pscRes*`). Golden HAS Shuffle Time and Arcana Chance; the earlier "no Golden counterpart" reading was a
by-name search that missed the archive members.

## 1. What the PS2 loads

| PS2 request | Size | Loader |
| --- | --- | --- |
| `BATTLE/RESULT/SHUFFLE_W.BIN` / `SHUFFLE_S.BIN` (season by `calGetDayWindowFlags & 1`) | 759,232 | `btlShuffleDrawLoadSprites` acquires it as a kind-1 archive ({name[0xFC], u32 size}, payload padded to 0x40); `btlShuffleDrawLoadBlob` reads members BY POSITION |
| `BATTLE/RESULT/SF_TIME00.SPR` | 33,360 | sdkSpr request at the battle result (the "Shuffle Time" title: 1 texture 256x256 4-bit, 3 sprites (1,1,253,57) (1,58,184,111) (1,112,158,236)); the result screen asks for it in EVERY battle, the shuffle draw uses it |
| `CARD/PSC_BASIC.BIN` | 242,456 | `pscResBuildMiscCardW00`: asserts member count == 10; decodes members 0..6 (texture set), 7, 8..9 (second set) with `pscResDecodeImage` |
| `CARD/ARCANA/SHA_CARDnn.TMX` (nn = 00..16 hex; = Golden c_cardNN except 0x15 = c_card17, 23 files, 128x256 8-bit, 33,856), `CARD/MISC/W_C00.TMX`, `W_C01.TMX`, `URA_C00.TMX`, `CARD/PERSONA/I_PRCnnn.TMX` (001..0FF, 255 files, 256x256 8-bit, 66,624) | | `pscResAcquireArcanaCard` / `PersonaCard` / `MiscCardW00|W01`, per card on first use |

SHUFFLE_W.BIN members (identical layout in SHUFFLE_S.BIN): 0..8 `SHU_01..09.EPL` (copied, 21,136 / 1,888 / 39,264 / 12,704 / 2,368 / 20,736 / 640 / 54,288 / 1,600), 9..11
`sf_time01.spr` (144,432: 8 textures, 66 sprites), `sf_time02.spr` (133,600: 2 tex, 2 spr), `sf_time03.spr` (65,856: 1 tex, 1 spr; the 239x448 portrait), 12..14
`btlShuffleMsg.bmd` (11,232), `btlShuffleHelp.bmd` (1,706), `btlShuffleHelp0.bmd` (590), 15 `psc_basic.bin` (the same 242,456 bytes as the standalone file). Entry names carry a
`../../../xrd630data/...` build path that the loader never reads. Sprite records: 0x80 bytes, texture index at +0x14, mode word at +0x18, rectangle at +0x54..+0x60, 16 bytes of 0x80 at
+0x64; sprites 21/23 (w16 = 362), 25 (w14 = 335), 55/59/60 (w11 = 1), 60 (w29), 61..63 (w14 = 167/223/279) carry extra words.

## 2. What Golden has

`battle/result/shuffle.arc` (data_e.cpk 732,064 packed / 6,130,060 bytes; data.cpk 697,356 / 4,557,100 for the other language; PAK v2) holds:

| Golden member | Bytes | PS2 counterpart |
| --- | --- | --- |
| `SHUFF_01..06.EPL`, `SHUFF_09.EPL` (8,864 / 9,760 / 14,688 / 9,568 / 10,144 / 15,104 / 1,600) | | `SHU_01..06`, `SHU_09` (SHUFF_09 is byte-size identical to SHU_09; the parts of 01/03/04/06 start with the same (version 210, kind, adjunct) triples). `SHUFFLE01.EPL` (6,368, version 200) has no named PS2 twin; PS2 `SHU_07`, `SHU_08` have none by name |
| `sf_time01x2.spr` | 4,738,176 | PS2 `sf_time01.spr` UI atlas: 4 textures (two 1024x512 RGBA32 colour sheets 'sf_time02_0' / 'shuffle_new0', one 1024x512 8-bit, one 64x64 dummy), 118 sprites, rectangles in half-resolution units |
| `sf_time02x2.spr`, `sf_time03x2.spr`, `sf_time04x2.spr` | 526,816 / 262,464 / 262,464 | `sf_time02.spr` (2 sprites of 512x512 8-bit) and `sf_time03.spr` (portrait 512x1024 4-bit); `sf_time04x2` is a second portrait (no PS2 twin) |
| `btlShuffleMsg.bmd`, `btlShuffleHelp.bmd`, `btlShuffleHelp0.bmd`, `btlShuffleCardHelp.bmd` | 14,560 / 4,352 / 640 / 3,296 | the three PS2 banks (same MSG1 record; `btlShuffleCardHelp.bmd` is new) |
| `psc_basic.bin` | 235,008 | `CARD/PSC_BASIC.BIN`: header `100, 7 members` against `100, 10`; members 256x256 8-bit x2, 32x64, 64x128, 64x64, 256x256, 128x128 against PS2 256x256 x2, 64x128 x2, 64x64, 64x64 24-bit, 64x64, 128x256 x2, 128x128 |
| `btlSflTable.bin` | 5,536 | Golden's shuffle difficulty/weight table (no PS2 file; the PS2 roll tables are guest data at 0x0064E610..0x0064E700) |

Standalone, in `data.cpk`: `card/psc_basic.bin` (235,008, the same bytes), `card/arcana/c_card00..1b.tmx` (28) + `c_card_ura.tmx` (arcana card faces, 512x? RGBA, ~1 MB each), `card/misc/w_c00.tmx`,
`w_c01.tmx`, `card/persona/i_prc001..0ff.tmx` (255, 1,048,640 = 512x512 RGBA32), `card/sarcana/{coin,cup,sord}_c01..c10,c0k,c0n,c0p,c0q.tmx` (56 suit cards, Golden-only), `commu/card/*` (community cards).
The Golden Shuffle Time UI is re-authored (coloured effect labels "Money UP", "Persona Lu UP", "Sweep Bonus", "1 more" ... instead of the PS2's white glyph atlas), which is why the sprite sets
differ (118 against 66); the Golden P4G.exe pending seams for it are `golden-native-driver:battle-shuffle-panel-sprite / -presentation / shuffle-cue-banner / shuffle-expanded-reveal-bands / shuffle-scalar-operands`
(`l1-cohort-3A2-shuffle-presentation.md`, `l1-c6-3-shuffle-panel-sprite-proof.json`, `l1-shuffle-*-proof.json`).

## 3. The conversion (stage A, implemented in `golden_ps2_packs.c`)

* `BATTLE/RESULT/SHUFFLE_W.BIN` and `_S.BIN` <- `battle/result/shuffle.arc` (`p4_golden_shuffle_to_ps2`): the PS2 sixteen-member archive. Effects: `SHU_0n` <- `SHUFF_0n` (n = 1..6, 9) when the PS2 builder accepts it
  (`epl_verdict` = 0: all eight do), the empty effect for `SHU_07`/`SHU_08` (no Golden counterpart identified). Message banks: Golden's three BMDs. Card table: `p4_golden_psc_basic_to_ps2`. Sprite packs:
  rebuilt with the PS2 tables (texture sizes, rectangles, mode words, extra words; structure facts of the PS2 file shape) on TRANSPARENT textures.
* `CARD/PSC_BASIC.BIN` <- `card/psc_basic.bin` (`p4_golden_psc_basic_to_ps2`): ten PS2-shaped members; a member is Golden's own when a Golden member has exactly that image shape (slots 0, 1, 2/3, 4/6, 9),
  otherwise transparent (the 24-bit 64x64 slot has no alpha: black).
* `BATTLE/RESULT/SF_TIME00.SPR`: generated transparent pack of the PS2 shape (`p4_golden_sf_time00_to_ps2`; the VFS gate exempts it because it is not a Golden SPR).
* The b18 stopgap (`btlShuffleCreate` dropping the shuffle bit, `p4_golden_shuffle_time_skipped`, its mirror_fixes row and deviation row) is removed: Shuffle Time always runs on Golden's assets.
* Card faces (`p4_golden_card_to_ps2` in `golden_bustup.c`, routes in `golden_cpk_vfs.c`): `CARD/PERSONA/I_PRCnnn.TMX` <- `card/persona/i_prcnnn.tmx` (same framing: 512 x 512 RGBA32 box-filtered to 256 x 256, quantised to 255 colours +
  transparent); `CARD/ARCANA/SHA_CARDnn.TMX` <- `card/arcana/c_cardNN.tmx` (ids 00..14 and 16 are the same card, the PS2's 0x15 = XXI is Golden's 0x17; Golden's card sits in (6,6)-(356,502) of 512 x 512, the PS2's in (0,2)-(127,165)
  of 128 x 256: measured on the alpha silhouettes), `CARD/MISC/URA_C00.TMX` <- `c_card_ura.tmx` (same transform), `CARD/MISC/W_C00.TMX` <- `card/misc/w_c00.tmx` (glass, (2,2)-(510,510)), `W_C01.TMX` <- `w_c01.tmx` (red X, (2,2)-(510,670)).
  A card Golden does not have stays the transparent shell.
* Hidden-boot evidence (harness `P4PC_START_BATTLE=46 P4PC_SHUFFLE=<pattern>:<variant>` with the battle driver): patterns 0..4 run to the end ("sequence ended and the task destroyed ... PASS"), `P4PC_SHUFFLE_ARCANA=5` spins
  its Arcana Chance card; the frames show Golden's effect ribbons, the Persona card face and the glass cards.

Labelled deviations of this stage: the shuffle UI sprites (labels, numbers, timer, title) draw nothing (the card faces draw); `SHU_07/08` are empty; the Golden-only suit cards and `btlSflTable.bin` are unused.

## 4. Next steps (art, in order of value)

1. (done) Persona and Arcana card faces, card back, glass and X cards (section 3). Not yet: the Golden-only suit cards (`card/sarcana/*`), which no PS2 request names.
2. (open) `commu/card/*` (community cards) are a different request.
3. UI atlas (the visible gap: labels, numbers, timer and the "Shuffle Time" title are transparent): map the 66 PS2 sprites of `sf_time01.spr` onto Golden's 118 (alpha correlation after a 2x downscale finds the number sprites 1..9 / 0 (0.84..0.94), the arrows (0.89..0.96), the 55x55 and 60x60
   badges (0.96..0.98) and the "tries left" strip; the rest are re-authored labels: map by meaning with screenshots). Resample each matched Golden rectangle into the PS2 rectangle exactly as the result
   art does (`gold_resample`, white-with-alpha ramp for 4-bit, Golden RGBA kept for 8-bit slots).
4. `sf_time02`/`sf_time03`: Golden `sf_time03x2.spr` / `sf_time04x2.spr` portraits (512x1024 4-bit) -> `sf_time03.spr` (256x512, the PS2 file has the single portrait; W/S = the two Golden portraits).
5. `SHU_07/08`: identify by playing each pattern (effects named by the sequence code `btlShuffleSeq*`).

Test: `tests/shuffle_gate.sh`-style harness (`P4PC_START_BATTLE=<Golden encounter>`, `P4PC_SHUFFLE=<pattern>:<variant>`, `P4PC_SHUFFLE_ARCANA=<n>`), battle driver `P4PC_BATTLE_DRIVER=cross,cross,cross`.
