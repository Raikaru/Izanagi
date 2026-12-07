# Golden's flag bank and script-value table beyond the PS2 arrays

Status: **specified and implemented** (`include/p4pc/golden_flags.h`, `src/platform/golden/golden_flags.c`, `overrides/00106330.c` `00106390.c` `00106480.c` `001064f0.c` `00106550.c` `001065c0.c`, four `config/mirror_fixes.txt` rows
on `src/g_data/g_data.c`, `tests/golden_flags_test.c`). Answers the open question of [fld-data-task-golden-vs-ps2.md](fld-data-task-golden-vs-ps2.md) section 7 ("whether the guest flag array covers [the ids beyond the PS2 range]"): it did not.

## 1. Sizes

| | PS2 (retail) | Golden |
|---|---|---|
| persistent flags | 0x1600 bits = 176 words at `0x0079B1CC` | **0x1A00 bits** = 208 words (play data +0x11AC, `[0x4E1CE44]`) |
| script values (BF `FUNCTION_0021` get / `FUNCTION_0022` set) | 0x80 words at `0x0079B48C` | **0x100 words** (play data +0x14EC, `[0x4E1CE48]`) |

Both Golden sizes are the constants the play-data initialiser `0x72B6C0` stores next to the two pointers (`DAT_04E1CE40/44`, `DAT_04E1CE4C/48`); the next play-data structure starts 0x400 bytes after the table, so the table is exactly 256 words.
Golden's own BF handlers (`0x797C10`, `0x797C60`, `0x797C90` flag get/set/clear; `0x7980D0`, `0x798100` value get/set) do not check the id. The highest ids the 1,235 installed Golden BF scripts name are **flag 6562**
(`field/pack/fd006_001.arc` `f006.bf` `NPC_KASHIWAGI`) and **value index 255** (`field/script/costume.bf` `COStalk_KUMA`); `comutbl.bin` conditions reach flag 5690.

## 2. What the retail accessors did with them

`datGetFlag 00106330` / `datSetFlag 00106390` / `datGetScriptValue 001064F0` / `datSetScriptValue 00106550` only call `kAssertFail` (an empty function in retail) for an id past the array, then index it: flag `n` >= 0x1600 landed in
script-value word `(n >> 5) - 176` (flag 5696 is script value 2, bit 0; the castle's `eve_marie_*` flags 5664..5666 are bits 0..2 of value 1, which the dungeon scripts use as an NPC-member slot) and a value index `i` >= 0x80 landed in the memory behind the table
(index 128 is the money word `0x0079B68C`, 129/130 the `0x0079B690` pair, 132..134 the field mode, sub mode and step index words, 169..255 the day-flag bytes `D_0079B6D8[]` that `calGetDayEntryByPhase` reads).
Across Golden's scripts 195 scripts name 132 distinct flag ids >= 0x1600 and 90 scripts name value indices >= 128 (78 write them).

## 3. The extension

In Golden mode (`p4_game_mode() == P4_GAME_MODE_GOLDEN`) the six overrides route ids and indices inside the retail range to the retail arrays, byte for byte as before, and the rest to an extension owned by `golden_flags.c`
(flag ids 0x1600..0x19FF: 32 words, value indices 0x80..0xFF: 128 words). An id or index outside Golden's own bounds reads 0, writes nothing and is reported once per kind on stderr. In PS2 mode every override takes the retail body unchanged.
`datClearFlags` / `datClearScriptValues` clear the matching part of the extension. `P4PC_GOLDEN_FLAG_TRACE=1` prints the first 80 accesses beyond the retail range.

## 4. Saves

`datSaveBuildImage` (Golden mode only) writes the extension as one more tagged section before the checksum section: tag `0x2100`, length 12 + 4 * 160 = 652, payload = magic `GFX1` (0x31584647), flag-word count (32), value-word count (128), then the flag words and the value words.
The checksum covers it. `datSaveRestoreImage` clears the extension first, so a Golden save without the section (an older Golden-mode save) loads with zeros; `datSaveRestoreSection` takes a `0x2100` section of any word counts (the prefix this build knows is kept, a
smaller section fills what it has) and ignores one with an unknown magic or a length that does not match its counts. Retail restore code ignores unknown tags and `p4save_image_validate` sums them, so the image stays a valid retail record stream; PS2-mode images are byte-identical.

## 5. The battle retry, and what is not covered

* The battle-defeat retry (`mods/battle_defeat.c`, `p4.battle.defeat`) snapshots the retail flag and value arrays at the battle start and copies them back on a retry; in Golden mode it also snapshots the extension (one payload in the save section's layout) and restores it,
  so a retried fight starts with exactly the flags and values it had (in Golden the flags and values are part of the 0xA344-byte play-data block, which BF 4149 / `0x68C1D0` restores as a whole). PS2 mode: no extension, nothing changes.
* The dungeon checkpoint that BF 4149 restores (`golden_checkpoint.c`, [dungeon-checkpoint-continue-golden-vs-ps2.md](dungeon-checkpoint-continue-golden-vs-ps2.md)) covers the extension too: it is one more payload in the save section's layout, taken when a dungeon field is ready and written back on Continue.
* The few inlined readers of the flag array (the community point multipliers `001080C0`, `00108290` and the function around `0010634C`) read ids from PS2-shaped rows and stay inside the retail range.
