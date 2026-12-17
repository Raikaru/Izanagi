# The dungeon return (Goho-M, a Persona's Traesto, the Sacred Branch): the camp steps, the camp trigger and `dng_escape` in Golden against the PS2

Status: **read in the 2020 Steam build (`P4G.exe` 32-bit, static disassembly and RomWright's decompiler, the same virtual addresses as the current Steam executable's readable parts), in the PS2 decompilation and in Golden's own scripts; implemented in Golden mode** (`src/platform/golden/golden_return.c`, `include/p4pc/golden_return.h`, seven `config/mirror_fixes.txt` rows, `tests/golden_return_test.c`, `tests/golden_return_doc_test.py`) **and witnessed hidden on the owner PC** (section 7). Replaces the refusal `R7a-dep:M11-return-field-flow` (an abort of the whole game: "An unidentified mod or native service failed", exit status 1) that Golden mode raised when a return item was used from the camp menu. Sources: `P4G.exe` item step `0x51AD40`, skill step `0x536D00`, camp trigger task `0x65B570`, band query `0x6548A0`, field root destroy `0x643FDF`, flag accessors `0x79B760..0x79B860`; the PS2 executable (`radarApplyItemStep` `0x13C700`, `cmpSkillUse` `0x13F720`, `FldCampTriggerRun` `0x170BC0`, `FldStepNotAtBoundary`); Golden's `field/script/dungeon.bf` and `f020..f028.bf`; Golden's `init/itemtbl.bin`.

## 1. Result

* **The PS2 flow is Golden's flow.** The camp item step accepts a return item (item row effect `246`) when the field step is not at a band boundary, takes the item and raises **flag 5121** (`0x1401`); the camp trigger task sees the flag when the camp closes, clears it and starts **`DUNGEON.BF` procedure 5 `dng_escape`** with `scrStartProcedureChecked`. All of that is PS2 code the port already runs. The only thing standing in the way was a mirror fix (`M7d`) that aborted the game at the item step because "the later field/message continuation had no approved PS2 binding": the binding is the one above, read in Golden's executable.
* **Golden adds three things around the same flow**, all small and all implemented natively in `golden_return.c`: a **refund** while the floor forbids the escape (flag 3164), the **Sacred Branch** (item `0x375`, effect 246) that forces the escape (flag 3165), and **one more band-boundary step** (`0xA0`).
* Goho-M (`0x316`, price 950) and the Sacred Branch (`0x375`, price 500) are both effect-246 items of `itemtbl.bin`; Medicine is `0x302` in Golden (the PS2 had it at `0x301`, which is the Peach Seed here).

## 2. The camp item step, `P4G.exe` `0x51AD40` against the PS2 `radarApplyItemStep`

| step | PS2 | Golden |
|---|---|---|
| item effect | `datEntryAt(item)->effect` (row `+0x24`) | `[0xD854E4] + id * 0x44 + 0x24`, same row |
| return item | `effect == 246`: `FldStepNotAtBoundaryQuery() != 0` -> state 3, else state 0 (buzzer) | `cmp cx, 0xF6`; `call 0x6548A0` (the query); nonzero -> state 3, zero -> state 0 (`0x51B095`, cue `(4, 0x2718)`) |
| take the item | `datItemSetCount(item, count - 1)` | `0x540CC0(item, count - 1)` |
| state 3 | `datSetFlag(5121, 1)` | `item == 0x375`: set flag **3165**, then flag 5121 (`or [flags + 0x280], 2`); else, flag **3164** set: item count `+ 1` and the item-used cue `(4, 0x4EFE)` (the refund), then flag 5121 |
| sound | states 1, 2: `sdkSndStartStream(1, 3, 2, 22)`; state 3: none | states 1, 2: cue `(4, 0x4EFE)`; state 3 none (except the refund above) |

(The flag array is the guest array at `[0x4E1CE40]`: flag `n` is bit `n & 31` of word `n >> 5`; 5121 is word 160 bit 1 = `[flags + 0x280]` mask 2, 3164 and 3165 are word 98 bits 28 and 29 = `[flags + 0x188]` masks `0x10000000` and `0x20000000`.)

**`0x6548A0` (`FldStepNotAtBoundary`)**: the step index of the step task (`[task + 0x40] + 4`) is a band boundary, so the return item cannot be used, for `0..5, 0x14, 0x28, 0x3C, 0x50, 0x64, 0x78, 0x8C` **and `0xA0`**; the PS2 function lists the same values without `0xA0`. (The tile floor 1F is step 6, the hand-built 7F is step 10: both allowed.)

## 3. The camp skill step, `0x536D00` against the PS2 `cmpSkillUse` (`0x13F720`)

The same structure for a Persona's Traesto (skill `0xF6`): the HP and SP cost are paid first; for the result 3 the PS2 sets flag 5121; Golden, while flag 3164 is set, **gives the HP and SP back** (`add [unit + hp], cost`), plays the cue `(4, 0x4EFE)` and then sets flag 5121. (Which Personas know Traesto is not part of this document; the skill path is covered by the unit test and by this reading, not by a witness.)

## 4. The camp trigger task, `0x65B570` against `FldCampTriggerRun` (`0x170BC0`)

State 0 opens the camp (`cmpMainTaskCreate`), state 1 waits for it to close; then **`test byte [flags + 0x280], 2`**: flag set -> clear it (`and [flags + 0x280], ~2`), `FldStepGetScriptData` / `FldStepGetScriptSize` of the step's `dungeon.bf`, **`scrStartProcedureChecked(0xF, data, size, 5)`** (`0x798FD0`) -> state 3. The PS2 does the same (`datGetFlag(0x1401)`, `scrStartProcedureChecked(0xF, ..., 5)`, state 3). Golden's states 3, 4 and 5 add a wait on flags 3164 / 3165 that the PS2 does not have (state 5 closes the camp panels when the escape was refused); the port's PS2 trigger task stays in state 3 (the script's own effects end the floor), which for an allowed escape is the same and for a refused one only leaves the task idle until the field is left.

## 5. `dng_escape` (`dungeon.bf` procedure 5, 315 words in Golden)

1. If **flag 3165 is clear and flag 3164 is set** (`BIT_CHK` of the two flags, expressed as `id - 3072 + 2048 + 1024`): the refusal: `MSG` 10, `EVT_SE_PLAY 241`, `WAIT`, return. That is the answer to a refunded Goho-M.
2. Otherwise the destination by floor id: `COMM 33` / `COMM 34` look up a message and a target per dungeon band (5, 20, 40, 60, 80, 100, 120, 140, 160, 180); `4151` and `4150` (floor object queries, answered 0 by the stage-A tables) only add 1 to the target when both hold; then **`FLD_EFFECT_TRAESTO_START` (4136)** (the transition, served as the empty effect of `TRAEST.EPL`, a labelled stage-A deviation) and **`CALL_DNG_FLOOR` (63) `(1, band)`**, which loads the dungeon's entrance, the TV-world Entrance (field 20, room 1, step 1).

**Flag 3164 is set by the TV entrance script**: `enter_dungeon` of `f020..f028.bf` sets it (`COMM 11`) when the floor band is **120 or 160** and `out_dungeon` clears it (`COMM 12`); no script sets 3165. The first dungeon (Yukiko's Castle, bands 5..) never forbids the escape.

**Flag 3165** is cleared when the field root task is destroyed (`P4G.exe` `0x643FDF`, `and [flags + 0x188], 0xDFFFFFFF` in the destroy function of the root task `0x642D50`; the same function releases the slot tables and the frame tasks, as the PS2 `FldRootDestroy` does).

## 6. Implementation

`golden_return.c` (all PS2 mode paths unchanged; nothing is read from or written to guest memory except the flag array, the item count and the unit HP / SP through the game's own accessors):

* `p4_golden_item_native_return_commit(item)`, called by the mirrored `radarApplyItemStep` for state 3 in Golden mode (replacing `datSetFlag(5121, 1)`): Sacred Branch -> flag 3165; else flag 3164 -> refund (count + 1 as a byte, the item-used cue `sdkSndStartStream(1, 3, 2, 22)`); then flag 5121.
* `p4_golden_skill_native_return_commit(caster, hp, sp)`, the same for the mirrored `cmpSkillUse` (replacing `datSetFlag(0x1401, 1)`): flag 3164 -> HP and SP back and the cue; then flag 5121.
* `p4_golden_return_field_left()`, called from the mirrored `FldRootDestroy` (flag 3165 cleared).
* `p4_golden_step_is_return_boundary(step)` for the mirrored `FldStepNotAtBoundary` (`0xA0`).

The refusal `p4_golden_item_native_return_pending` and the capability `R7a-dep:M11-return-field-flow` (boot lists, tests, README) are gone. Item routing already admitted return items to the camp list (`P4_GOLDEN_ITEM_RETURN`).

## 7. Witnesses (hidden, owner PC, G18D1 save: 4/19, Yu Lv 5, Yosuke 6, Chie 6; the walker's `LOG` / `ITEMS` lines)

All three runs use one executable of the change (branch tip + the witness-only walker commits of GoldenStageA-19) and the camp's Item list: Triangle, Item, the second row (Goho-M; the other rows are Peach Seed, Soul Drop, Revival Bead), Cross, Cross.

| run | floor before | Goho-M stock | after the use | control |
|---|---|---|---|---|
| `G27g1` | 1F, field 40 room 0, step 6 | `316:3` -> `316:2` | `field 20 room 1 step 1` (the Entrance banner, the party on the TV-world stage, `G27g1_6300.png`) | the walker moves the player (0, 102) -> (98, 424), Triangle opens the camp, exit status 0 |
| `G27g7b` | 3F, field 40 room 0, step 8 | `316:3` -> `316:2` | `field 23 room 1 step 5` (event: the castle gate scene) -> `field 20 room 1 step 1` | the same |
| `G27g7c` | **7F, field 60 room 1, step 10 (the hand-built field)** | `316:3` -> `316:2` (frame 100755) | `field 23 room 1 step 5` (event) -> `field 20 room 1 step 1` (frame 101601) | the same, exit status 0 |

Before the change the same walk ended with `R7a-dep:M11-return-field-flow` and status 1 (`G19g4.log` of GoldenStageA-19). The escape consumes exactly one Goho-M, runs `dng_escape` (the transition is the empty `TRAEST.EPL`, so the screen fades white), shows the castle gate scene and returns to the Entrance with the party intact (hp / sp unchanged, `PARTY` line identical before and after). The stairs back down from 1F were already working (GoldenStageA-19, run `G19n1`).

## 8. Not verified

* The skill path in a running game (Traesto needs a Persona that has it).
* A floor of band 120 or 160 (the refund and the refusal message): no witness exists below the first dungeon yet; the script side (`dng_escape` branch 1, `enter_dungeon`) is read above.
* The Sacred Branch in a running game (no stock in the witness save).
* Golden's states 4 and 5 of the camp trigger (the refused-escape clean-up) are not run by the port's PS2 task.
