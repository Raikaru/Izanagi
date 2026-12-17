# The town map list: Golden's area ids against the PS2 slots

Status: **read from the 2020 i386 executable (`P4G.exe`, the Steam build; the same code in `p4g32.exe`), implemented as pure tables, witnessed on the hidden PC port**. Code: `src/platform/golden/golden_lmap.c` (the tables), `golden_model_game.c` (`p4_golden_lmap_proc`, `p4_golden_lmap_start_slot`, the Triangle page), `config/mirror_fixes.txt` (the two `k_fldLmap.c` rows), `tests/golden_lmap_test.c`. Addresses are virtual addresses of the 32-bit image.

## 1. What the 2020 build does

The town map is the task named `L map` (string `0x979CF0`). Its constructor (`0x669570`, update `0x667AC0`) takes the area id `A` that `CALL_LMAP` (BF common command 59) passes and a mode flag, and builds a **list of area ids** in the task block (`+0x24` count, `+0x28` the ids):

| Step | Code | Result |
|---|---|---|
| base list | `0x6695FF..0x66961B`: loop `dl = 0..5`, skip `dl == 4` | ids **0, 1, 2, 3, 5** |
| mode flag set (the "flagged" create) | `0x66961D..0x669647` | appends 8, 6, 7 |
| otherwise, by play-data flags `[[0x4E1CE40] + 0x194]` | `0x669649..0x6696BE` | 8 when bit `0x100000` and not `0x200000`; 6 when `0x4000` and not `0x10000`; 7 when `0x8000` and not `0x20000` and the date index is at most `0x14A` |
| start entry | `0x6696C4..0x6696E7` | the cursor (`+0x14`) is the list index of the id `A`; when the list has no such id it stays 0 |

The id indexes the table at `0x95D6E4` of the map backgrounds (`l_map_s_yaso`, `_inaba`, `_jyu`, `_same`, `_tugakuro`, `_dou`, `_okina`, `_yama`, `_sichiri` of `field/lmap_spr/l_map_NN.arc`, which the loader `0x667370` reads for each list entry): **0 Yasogami High School, 1 Central Shopping District, 2 Junes, 3 Samegawa Flood Plain, 4 School Road, 5 Dojima Residence, 6 Okina City, 7 Mt. Yasogami, 8 Shichiri Beach** (the ten name images of `l_mapx2.spr`, sprites 11..20, hold these nine and "Mountain Cabin"). The list shows five entries per page (`0x668B7A`, `0x668C90`: `cmp [ebx+0x24], 5`).

On Cross the update starts the map script's procedure **`list[cursor] + 1`** (`0x6693E1`: `mov eax,[ebx+eax*4+0x28]; inc eax; push eax; ... call 0x798FD0`), i.e. `sel_000` for the school, `sel_005` for the Dojima Residence. Areas 6 and 8 also write a flag word (`0x669408..0x669461`) that is not modelled here.

The scripts pass the area: `f006` (school, classroom door, the front gate scene) 0, `f008` 1, `f009` 2, `f010` 3, `f007` (the Dojima exterior) **5**, `f011` 6, `f018` 7, `f017_004` 8; `fc0..fc2` (food court) 2.

## 2. What the port ran

The port runs the PS2 `FldLmapUpdate` (five slots, five name rows from `FIELD/FLD_LMAP.BIN`, `velvet-room-golden-vs-ps2.md`) and started the procedure `slot + 1` with the cursor on slot `A`:

* the fifth entry, drawn **Dojima Residence** (area 5, the right name), started `sel_004` = School Road (field 17 room 1, the farmland road), because slot 4 + 1 = 5; Golden starts `sel_005` (the Dojima exterior, `COMM 48 (7, 1, 0, 0)`);
* the Dojima exterior's `CALL_LMAP (5)` put the cursor on **slot 5** of a five-slot UI (out of range; the first update wrapped it to the school), so a player coming from home saw the cursor on the school, not on the Dojima Residence;
* the stage-A second page (Triangle) started `sel_005..sel_008` from its four slots, believing the first page ended at area 4.

## 3. The port now

`golden_lmap.c` holds the tables: the first page is the areas `{0, 1, 2, 3, 5}` and the procedure is `area + 1` (`p4_golden_lmap_slot_proc`); the cursor starts on the slot of the script's area (`p4_golden_lmap_area_slot`; an area not on the page, Okina 6, Mt. Yasogami 7, Shichiri Beach 8, or School Road 4, starts on slot 0 as Golden does for an area that is not in its list). The entries past the fifth are a second page: `p4_golden_lmap_list` builds Golden's list from the flag dword (flags 3232..3263 of the port's flag array at `0x0079B1CC`, word 101) and the date index, in Golden's order 0, 1, 2, 3, 5, then 8, 6, 7 (the constructor appends Shichiri Beach first), and the Camp's preview (the constructor's mode flag `[esi + 0x10]`, FldLmapCreate's `enableToggle`) lists all eight (`0x66961D`). Triangle toggles page two only when the list has a sixth entry; page two is drawn as a name panel (overlay items, `P4_UI_CONTEXT_SCREEN`) over the PS2 list, whose five slots keep the page-one art and 3D camera, and the cursor is held to the entries that exist (a Cross on page two starts procedure `area + 1`: 9 Shichiri Beach, 7 Okina City, 8 Mt. Yasogami). A CALL_LMAP area that sits on page two (Okina 6 from f011, Mt. Yasogami 7 from f018, Shichiri 8 from f017_004) opens on page two with the cursor on its entry. All hooks are mirror-fix rows of `k_fldLmap.c` (`FldLmapCreate` stores `p4_golden_lmap_start_slot (area, enableToggle)`, the update calls `p4_golden_lmap_page_poll (&selectedSlot, datGetDateIndex ())`, the procedure start passes `p4_golden_lmap_proc (slot + 1)`, `FldLmapDestroy` releases the panel), active in Golden mode only. Witness diagnostic: `P4PC_GOLDEN_LMAP_FORCE_FLAGS=<hex>` ORs bits into the flag dword.

## 4. Witness

Hidden PC runs on the Dojima Residence exterior, Sunday morning (date index 23, slot 3, field 7 room 1), from a Friday evening save through the room's futon, `Go outside` and `Go out until evening?`:

* **The weekend map waits for input.** East exit (hit area 3401, script 17) with three Crosses ('Go to town?' text, the page, Yes): the map screen appears (`procedure start <init_lmap>`) and shows the five-entry list idle for 6,000+ flips with no pad word set. The earlier "the map selects Yasogami High School by itself" was the witness walker's `skipfield:9:4` (it presses Cross every 24 frames until field 9 room 4): its first Cross picked the cursor's school, `sel_000` led to the front-gate scene (`f006_015_init`: 'The gate is closed...', which calls `CALL_LMAP (0)` again) and every following Cross repeated that.
* **A weekend player can pick the places** (before the fix, same save): Down x2 + Cross = procedure `sel_002`, field 9 room 4 (Junes); Down x1 + Cross = `sel_001`, field 8 room 2 (Shopping District, South).
* After the fix, the same save and walk: the map's first update logs `CALL_LMAP area 5 starts on list slot 4` (the cursor starts on the Dojima Residence, the camera disc shows the Dojima street; before, on the school), Cross on it logs `slot 4 page 0 -> lmap.bf procedure 6 (area 5)` and `procedure start <sel_005>`, which enters the Dojima exterior again (`f007_001_init`; before, the same Cross started `sel_004`, School Road). The west exit (hit area 3402, the same script) opens the same map; the cursor moves down from slot 4 (Down x4 = slot 3) and Cross starts `sel_003` and field 10 room 1, the Flood Plain; Down x3 lands on slot 2, `sel_002` (Junes).
* **The branch of the exit script** (`f007.bf call_lmap`): `COMM 54` is `GET_TIME_SLOT` (PS2 table entry `0x53D2A0` = `0x25C420`, no argument: the script pushes 5 and compares), so in the **evening** (slot 5) the exits offer the street / shrine / beach choice (message 27, `call_go2street`, `call_go2shrine`, `call_go2beach`) and at every other time of day the 'Go to town?' prompt and the map. All the runs above are slot 3 (weekend morning); the evening branch was not walked (the house door of the living room in the evening answers with its own message and leaves no way out in the witness save).

## 5. Open

* Golden scrolls one list of up to eight entries with the area art of `l_map_NN.arc`; the port keeps the PS2 map's five slots and draws page two as a name panel. A native Golden map screen would replace both.
* The flag word `[[0x4E1CE40] + 0x194]` is flags 3232..3263: the bits the list reads (`0x100000`/`0x200000` area 8, `0x4000`/`0x10000` area 6, `0x8000`/`0x20000` area 7) are flags 3252/3253, 3246/3248, 3247/3249. Not modelled: the bits `0x800`, `0x1000`, `0x800000` of the same word and `[... + 0x1A8]` bit `0x80000000`, which the selection of areas 6 and 8 writes (`0x669408..0x669461`).
