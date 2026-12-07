# The dungeon checkpoint and the party-wipe "Continue" (BF 4149), Golden against the PS2

Status: **trigger, guard, restore and the PS2 comparison READ in the 2020 Steam build (`P4G.exe` 32-bit, static disassembly) and in the PS2 decompilation; implemented in Golden mode** (`src/platform/golden/golden_checkpoint.c`, `include/p4pc/golden_checkpoint.h`, the mirror fix of `FldRootUpdate`, BF 4149 in `golden_bf_field.c`, `tests/golden_checkpoint_test.c`). It closes the open item of `bf-field-golden-only-commands-table.md` section 3 ("which event takes the play-data snapshot") and corrects the INFERENCE of `bf-scheduler-golden-only-commands-table.md` section 8 (the checkpoint is not tied to the difficulty options and is not taken "when a scene task enters mode 30/31": it is taken by the **field root task** when a dungeon field is ready). Addresses are the 2020 build's (image base 0x400000) unless marked PS2.

## 1. Result

* **Who takes the snapshot**: the field root task update (`0x642D50`, a 21-state machine with the jump table at `0x643CFC`; the counterpart of the PS2 `FldRootUpdate`, PS2 `0x155360`). At the end of its state 14 it copies the whole play-data block (`0x4DDC3B0`, 0xA344 bytes) to the snapshot block (`0x4DE66F8`) at **`0x643C24..0x643C33`**. This is the only caller: the five immediates of the snapshot address in the whole image are this site, the restore handler of BF 4149, the unused BF 4148 (`0x68C1A0`, the same copy live -> snapshot; no installed script calls it) and the dead helper pair `0x72D9E0` / `0x72DA10` (never called, never referenced: leftovers; the earlier searches for a pointer to them found none because there is none).
* **When**: **once per field load, when the field is ready** (the field script of the room has finished, the encounter task is spawned, the root is about to go idle), **for exactly these fields** (guard `0x643BC1..0x643C22`, in terms of the current field id `major` and room `minor`):

  | field | rooms | what the field is |
  |---|---|---|
  | 40..59 (`0x28..0x3B`) | 0 | PS2 "band A": the generated tile dungeon floors (`0x74DA60`, PS2 `FldMap_IsInBandA` `0x14A230`) |
  | 23 (`0x17`) | 1, 2, 3 | dungeon lobby / boss-room fields `f023..f031` of the field packs (the fixed fields of each dungeon) |
  | 24..28 (`0x18..0x1C`) | 1, 2 | the same, next dungeons |
  | 29 (`0x1D`) | 2 only | |
  | 30, 31 (`0x1E`, `0x1F`) | 1, 2 | |

  Every other field (the town, the Velvet Room, the home, the fixed band B rooms 60..79, the dream) never takes it, and an event-driven field load (`eventReader != 0`) never reaches the code (the root goes from state 5 to state 16). Each floor change is a new root task, so **the snapshot is renewed on every floor entry**, on a load of a save in a dungeon, and on a boss-room entry.
* **The restore**: BF 4149 (`0x68C1D0`) is a bare `memcpy(0x4DDC3B0, 0x4DE66F8, 0xA344)` with return 1 and no result (the handler also takes a stack-protector thunk call, `0x935525`, with no effect). It is called once in all of Golden's scripts: `field.bf` word 50, **procedure 0, `dng_decease`**, the party-wipe procedure (section 3).
* **So "Continue" = the party is put back to the exact play data it had when it entered the floor** (HP, SP, ailments, items, money, EXP and levels, Persona stock, flags, script values, social stats, knowledge, the calendar), then the floor is reset (`RESET_FLOOR`) and called again. What the party did on the floor since the entry (kills, chests, items used, EXP gained) is lost, as is the damage; the fight that wiped them is not resumed.

## 2. How it was read

* The root task: state table entries 0..20 = `642DC5 642EA6 642EC9 642FDB 643039 64323C 64344B 6434E0 6434FF 643513 643774 6438B8 6438EF 64395D 6439F9 643C5B 643C7E 643229 643229 643CB5 643CDE`. State 13 (`0x64395D`) starts the room's script (`0x798FD0`, the counterpart of `scrStartProcedureChecked(15, ...)`: for band A the step script with index 0, else the field script with index `room - 1`; `0x74DAE0` is the band A test) and state 14 (`0x6439F9`) waits for that task (`kwlnTaskIsLinked` = `0x82BCE0`), creates the 0x170-byte encounter-side task, **then takes the snapshot**, then `state++`; with no event reader the root stays in state 15 (idle), with one it ends (`state = 0x14`). In the PS2 root (`k_field.c`, decompiled): case 11 starts the same script, case 12 waits for it and creates the supporter and trigger tasks, case 13 is the idle state: **the Golden snapshot point is the PS2 case 12 -> 13 transition**, which the port hooks (section 5).
* The guard: `0x643BC1 call 0x74DA60; cmp eax,1; je 0x643C24` (band A), then `mov ecx,[[0xA08D9C]]` (the field scene state: `+0` field id, `+4` room) and the compares of the table above: `0x17`: room 1, 2 or 3; `0x18..0x1C`: room 1 or 2; `0x1D`: room 2; `0x1E`, `0x1F`: room 1 or 2.
* The copy is followed by `[0xDDBE48] = ([[0x21EB4A28]+0x40]+8 == 0x3FF)` (the cache BF 4155 reads: the state of the task at `[0x21EB4A28]`); that is not part of the play data and is unchanged here (4155 stays an "absent" answer).
* No other writer of the snapshot block exists (scan of the image for the immediates `0x4DE66F8`, `0x4DDC3B0`, `0xA344`).

## 3. `dng_decease` (field.bf procedure 0), Golden against the PS2

Golden (`field.bf` words 0..205; decoded with the repository's BF reader):

```
 0 PROC 0                      dng_decease
 1 COMM 4098  -> L17           GET_FLOOR_ID
 4 PUSHIS 34, COMM 33 -> L18   (the id of the lost encounter; compared with 513..535 below)
 8 PUSHIS 0, COMM 102          DATE_DISP(0)
 ...   COMM 10 / IF            (a condition on the flags of the game-over options)
38 COMM 1 .. COMM 3 -> L16     message + selection (22 "continue", 23 "title")
45 COMM 2, L16 == 0, IF        the answer: Continue
50 COMM 4149                   *** restore the play data from the checkpoint ***
51 COMM 4099                   RESET_FLOOR
52.. COMM 34, PUSHIS 10/1, COMM 22, COMM 23   (stream start, FADEOUT)
59..176 L17/L18 mapping        a boss encounter id 513..535 maps to the first floor step of its dungeon (7, 13, 31, 51, 70, 89, 110, 129, 149, 170) -> L17
177..180 CALL_DNG_FLOOR (63) L17     (the boss case: the lobby of the dungeon)
181..200 COMM 4155, CALL_DNG_FLOOR (63, 1023 / 0) or COMM 62 (L17)   (any other floor: the floor again)
202..204 "title" branch: CALL_TITLE (79)
```

L17 (the floor id) and L18 are script locals read **before** the restore, so the floor the script returns to is the floor the party was on when it was wiped, and the restore does not change where it goes. PS2 `dng_decease` (`DATE_DISP(0)`, `CALL_EVENT(0, 2, 450)` = the game-over event E450_002, `DATE_DISP(1)`, `CALL_TITLE`): **no Continue**; a defeat plays the game-over event and returns to the title screen (the player loads a save). The PS2 retail program has no snapshot of its play data (it has no BF command that copies the save block, and no code that restores one), so there is nothing to compare for the restore itself: the Golden retry is a Golden-only feature.

## 4. What the 0xA344 block covers, in the port's layout

The block is the whole play data (`bf-field-golden-only-commands-table.md` section 3: `0x72B6C0` publishes the pointer of each sub-structure). The PS2 guest keeps the same data in the save-image sections (`datSaveBuildImage` `0x10D7C0`, listed in `include/p4pc/lockstep_save_sections.inc`), so the port's checkpoint is **those sections, copied byte for byte**:

| Golden block (offset) | port (guest address, section tag) |
|---|---|
| money-like structure (0x10) | money `0x79B68C` (0x12), `0x79B690` (0x13) |
| item counts (0x40, 0xA00 bytes) | item counts `0x79757A` (0x06, 1,536 bytes) and the expanded item table (native sidecar, `p4_game_tables_items_battle_capture`: quantities, availability, equipment references) |
| party records (0xC84, 10 x 0x84) | the protagonist `0x7973C4` (0x02) and the ten party slots `0x796E50 + 0x88 * n` (tags 0x100..0xA0B) |
| flag block (0x11AC, **0x1A00 flags**) | flags `0x79B1CC` (0x11, 704 bytes = 0x1600 flags) **and the Golden flag extension** (flags 0x1600..0x19FF, `golden_flags.h`, saved as the 0x2100 section) |
| value table (0x14EC, 0x100 values) | script values `0x79B48C` (0x19, 0x80 values) **and the extension** (values 0x80..0xFF) |
| calendar structure (0x18EC) | the date and period bytes `0x797B7A..0x797B87` (0x08..0x0D) |
| Persona stock (0x2520, 0x3000 bytes) | `0x797F88`, `0x797F8C`, `0x7981CC` (0x0E, 0x0F, 0x10, 12,288 bytes) |
| names, community, equipment, quests, the rest of the tables | `0x7973A0`, `0x79740C`, `0x797564`, `0x797574`, `0x79B6D8`, `0x79B6A4`, `0x79BE2C`, `0x79BEF4` (0x01, 0x03, 0x04, 0x05, 0x1A, 0x1B, 0x28, 0x23) |
| enemy knowledge | `0x79BCD8` (0x18, 340 bytes) and the knowledge sidecar (`p4_game_knowledge_battle_capture`) |

**Left out** (documented deviations of the mapping, each checked against what the block can hold): the three sections the image derives from the live field state when it is built (0x15..0x17: field mode, submode, step index; not play data); the period byte again (0x22); the non-compact blocks (0x25..0x27, 86,016 bytes) and the **step table** (0x29, 63,740 bytes): Golden's whole block is 41,796 bytes, so it cannot hold either; the floor is reset by `RESET_FLOOR` after the restore anyway. The mapping of sections to block offsets is by size and role (INFERRED for the rarely used tables; the money, items, flags, values, party and Persona stock are certain). The play-time counter (`iGpffffb19c`) is not play data in the PS2 image and is not restored.

## 5. The port

* `FldRootUpdate` (PS2 `0x155360`, `src/Kosaka/Field/k_field.c`) calls `p4_golden_checkpoint_floor_ready(field, room)` at the end of case 12 in Golden mode only (mirror fix, `config/mirror_fixes.txt`). `p4_golden_checkpoint_wanted()` is the exact guard of section 1 (16-bit compares for band A like the exe's `movzx`, dword compares for the lobby fields).
* `p4_golden_checkpoint_take()` copies the sections of section 4, the flag extension payload (`p4_golden_flags_save_payload`) and the two sidecar captures into one static checkpoint (a failing sidecar capture drops the previous checkpoint: a half-built one is never kept).
* BF 4149 calls `p4_golden_checkpoint_restore()`: with no checkpoint it touches nothing (the real build would copy its zeroed static snapshot block over the live play data, which cannot happen in a normal game: `dng_decease` runs only in a dungeon, and every dungeon field takes the snapshot; the destructive case is not reproduced), with a sidecar that is no longer the captured one it refuses without touching anything, else it restores both sidecars, every section and the extension, and returns 1.
* Not saved: like Golden's static snapshot block, the checkpoint lives in the process only; a save loaded in a dungeon takes a new one when the field is ready.

## 6. Witness

Hidden run `GB25W2` of a win64 build of this change (plus two witness-only commits that add the party and item lines to the walk script's `log` command; they are not part of the change), on the Golden install, from a classroom save of 4/19 (Yu level 5, Yosuke 6, Chie 6), driving the repository's walk script that climbs 1F to 6F with player-like tactics (element weaknesses, healing at low HP, no pokes), with the Continue answered by the script's own `skipevent`. Log lines (frames are the run's flip counts):

```
frame 136766  Yu lv 6 exp 1536 hp 69 sp 68 | Yosuke lv 8 exp 1394 hp 47 sp 1 | Chie lv 8 exp 1211 hp 26 sp 14      (on 6F, before the checkpoint)
Golden checkpoint: taken at field 40 room 0, play data 7993a83cde1fd50e                                               (6F entry: band A, floor ready)
frame 139144  Yu hp 0 | Yosuke hp 0 | Chie hp 0                                                                        (the party is wiped)
Golden BF 4149: play data restored from the checkpoint, live digest e47490bd967e0463 -> 7993a83cde1fd50e              (Continue)
Golden checkpoint: taken at field 40 room 0, play data 7993a83cde1fd50e                                               (the floor again: same data)
frame 139528  Yu lv 6 exp 1536 hp 69 sp 68 | Yosuke lv 8 exp 1394 hp 47 sp 1 | Chie lv 8 exp 1211 hp 26 sp 14      (restored to the entry state, EXP and levels included)
frame 153874  Yu lv 7 exp 1831 hp 6 | Yosuke hp 1 | Chie lv 9 exp 1469 hp 2                                         (play continued: a fight was won, levels gained)
Golden BF 4149: play data restored from the checkpoint, live digest 33d241daf1a01c2b -> 7993a83cde1fd50e              (the next wipe: back to the 6F entry state)
frame 157420  Yu lv 6 exp 1536 hp 69 sp 68 | Yosuke lv 8 exp 1394 hp 47 sp 1 | Chie lv 8 exp 1211 hp 26 sp 14
```

The six Continues of the run each end at the same play-data digest (`7993a83cde1fd50e`), whatever the live digest was before (`e47490bd..`, `5ce285e9..`, `33d241da..`: HP 0, or EXP and HP of a later fight). Without this change (the earlier run of the same walk with the 4149 no-op) the party came back at the floor start with HP 0 and every later fight was an instant Game Over. The checkpoints of the run are at the fixed field 23 (rooms 1 and 3: the dungeon's own fields) and at band A floors (field 40 room 0, at every floor change). Logs: `GB25W2.log` (4.4 MB; the lines above are the `Golden checkpoint`, `Golden BF 4149` and `PARTY` lines of it).

`tests/golden_checkpoint_test.c` covers the guard for every field id and room, the section copy and restore (including the bytes that must stay untouched), the extension, both sidecars (restore refused without touching anything when one is no longer the captured one; a failed capture drops the previous checkpoint) and the scene-state hook; `tests/golden_checkpoint_doc_test.py` checks the guard table above against the C guard.

## 7. Not verified

* The mapping of the rarely used tables of the 0xA344 block to save-image sections (section 4) is by size and role; the step table is left out because Golden's block cannot hold it (what Golden's own floor state does on Continue is `RESET_FLOOR`'s).
* The PS2 `dng_decease` was read from the decompiled field script (`CALL_EVENT 450` and `CALL_TITLE`), not witnessed in the PS2 game; E450_002's own content was not read.
* The boss fights (encounters 513..535): the Continue path of `dng_decease` for them (floor steps 7, 13, 31, ...) was not witnessed; the checkpoint they restore is the one of the boss-room field (23..31), which the guard covers (field 23 rooms 1 and 3 took a checkpoint in the run).
