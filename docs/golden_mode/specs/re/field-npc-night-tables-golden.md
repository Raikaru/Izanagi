# Golden's night NPC tables and scripts (`n###_###_yoru.bin` / `.bf`)

Status: **specified and implemented** (`include/p4pc/golden_night_npc.h`, `src/platform/golden/golden_night_npc.c`, four `config/mirror_fixes.txt` rows on `k_fldNpcTable.c`, `tests/golden_night_npc_test.c`).
Sources: P4G.exe (the original 32-bit executable) `FUN_00675750` (table, pack and disc), `FUN_00675AF0` (script), `FUN_0067D090` (the field loader's state machine, which requests both files); the PS2 side is `src/Kosaka/Field/k_fldNpcTable.c`
(`NpcTable_RequestSceneTable 0015C750`, `InstallSceneTable 0015C800`, `RequestSecondaryTable 0015CCC0`, `InstallSecondaryTable 0015CD70`) and `k_fldFBN.c` (the NPC placement).

## 1. The rule

Every Golden site that names a field's NPC table or NPC script tests the phase byte `*(char *)(DAT_00D85418 + 2) == 5` (the PS2's `datGetTimeSlot()`, byte `D_00797B86`; slot 5 is the night) and then formats the name from
`n%03d_%03d_yoru.bin` / `field/table/n%03d_%03d_yoru.bin` / `field/script/n%03d_%03d_yoru.bf` / `n%03d_%03d_yoru.bf` instead of the plain `n%03d_%03d.bin` / `.bf`. There is no fallback: the file that was asked for is the only one tried
(the pack branch of `FUN_00675750` retries the same yoru name once after re-opening the pack). So **the yoru table and script replace the plain ones at night, and a room that has no yoru file has no NPC table and no NPC script at night**
(its NPCs of the plain table are not placed; the community NPCs of the 0x84-byte `comutbl.bin`, e.g. Dojima and Nanako in the living room, come from another table and are unaffected).

The PS2 engine only ever asks for the plain names, so in Golden mode the day table and the day script were served at night: at 4/17 night the Shopping District South street (field 8 room 2) listed the plain table's keys 1, 2, 3 and 7
(spots 0x0C01, 0C02, 0C03, 0C07 of `f008_002_000.FBN`, exactly the positions of the stage-A run) and started the DAY script's `NPC_07` (message 167) instead of placing Morooka.

## 2. Which rooms

Over `data.cpk`/`data_e.cpk` (`field/table`, `field/script`, and the members of every `field/pack/fdNNN_MMM.arc`, which carry the same bytes) exactly six rooms have yoru files:

| room | plain pair | yoru pair |
|---|---|---|
| 7_001 (Dojima house exterior), 8_001, 8_002, 8_009, 10_002 | yes | yes |
| 8_011 | **no** | yes (night only) |

All other n-rooms (124 tables, 38 scripts) are plain only. P4G.exe has no other phase-specific file name format: the only other `%03d` formats are the PS2-shaped `f%03d_%03d.CMR/.ENV/.HBN`, `f%03d_%03d_%03d.FBN`, `h%03d_%03d.bin`, `field/map`, `E%03d_%03d%c.bf`
(the ENV state choice is the resolver of `golden_env`, the FBN variant choice is the PS2 engine's).

## 3. Layout (both the plain and the yoru table)

`n###_###[_yoru].bin`: a 0x20-byte header whose first dword is the row count N, then N date rows of 0x20 bytes, then marker-separated NPC sections:

* date row (`FldNpcSceneEntry`): month u16, day u16, time slot u16, u16, required flag s32 @8 (-1 none), **entry key s32 @0xC**. `NpcTable_FindActiveEntry` takes the newest row whose date is not after today (and whose slot is not after the current one).
* sections follow the date rows; a record whose first u16 is 0xFFFF is a marker. `NpcTable_GetMarkedEntry(k)` returns the first record after the k-th marker (k = 0: the first record after the date rows).
* NPC record (0x20 bytes, `k_fldFBN.c` `AnimEntry`): key u16 @0 (the spot is the FBN part with id `0xC00 | key`), model type u16 @2 (5 = NPC), model id u16 @4, **script procedure s32 @0xC**, skip flag s32 @0x10 (-1 none; the NPC is not placed while that flag is set),
  kind s32 @0x18 (1: only when `calGetDayEntryByPhase(date, slot) % 2 == 0`, 2: only when odd).
* The spot position is the translation (floats 12..14) of the matrix at part +0x20 of the type 4, flags 0xFFFF part in `f###_###_000.FBN`.

## 4. The 4/17 night street (witness data for the stage-A walk)

`n008_002_yoru.bin`, date row (4,17,slot 5) entry key 2 = two records: key 39 (spot 0x0C27, model 7701, procedure 3 `NPC_39_0417`, MSG 12) at (-424.7, 5.0, -292.3) and key 40 (spot 0x0C28, model 3951, procedure 2 `NPC_MORKIN_0417`)
at (-396.1, 5.0, -419.0) facing +z. `NPC_MORKIN_0417` (flag 3399 clear): `BIT_ON(3399)`, `FUNCTION_0053(1, 1849..1852, 1854..1856)` (counts of seven Golden-only items), MSG 7, MSG 8, `MSG_SYSTEM` 11, MSG 9; set: MSG 10.

## 5. Implementation

`p4_golden_night_npc_name(path, capacity, slot)` rewrites the formatted name in place (`nNNN_MMM.bin|.bf` -> `nNNN_MMM_yoru.bin|.bf`, directory kept) in Golden mode at slot 5, and nothing otherwise; it is called after each of the four
`sprintf` calls of `k_fldNpcTable.c`. The converted field pack already carries the yoru members (`p4_golden_field_pack_to_ps2` keeps every member by name); a yoru name that does not exist is answered like any other missing NPC table
(`NpcTable_RequestSceneTable` returns 0 / the pack lookup finds nothing, no table is installed, no NPC is placed), as Golden does. PS2 mode and every other slot are byte-identical.
