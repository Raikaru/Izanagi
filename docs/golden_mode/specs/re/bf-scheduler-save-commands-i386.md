# Golden BF commands of the day-schedule scripts: 144..147, 151, 4147 and 16385..16387, from the original 32-bit build

Status: **OBSERVED static reading of the 2020 i386 executable** (same image, method and address conventions as `bf-field-commands-i386.md`; all addresses are virtual addresses of that image; SHA-256 `045df0f213fd65fd2477a7a394bbfb2e2e717b451adb5433995abf728019dfda`). Written for the first real Golden boot, which loads the month schedule script (`scheduler/scheduler_12.bf`, started by command 141 through the `sdlScheduler` task, see `bf-first-dungeon-commands-i386.md` section 8c) and stops at Golden-only commands (the first eight are 144..147, 4147 and 16385..16387). Prose and address citations only: no code, data or listing is reproduced. The executable reference model of the two save-stamp tasks is in `tests/golden_bf_first_dungeon_test.py`. Where the pinned 2023 Steam or Switch body is known and differs, that body wins.

## 1. The nine commands at a glance

All nine take **no BF argument except 146** (one) and push **no BF result value except 16386 and 151** (the handler's return value is the interpreter's continue/yield flag: 1 = continue with the next opcode, 0 = yield and re-enter next frame; 16386's result is the separate BF result slot of the facility document). "Yield" means the handler returned 0 and is entered again at the next interpreter step.

| ID | Args | Uses (installed census) | Handler | Returns / yields | Guest state touched |
| --- | ---: | ---: | --- | --- | --- |
| 144 (0x90) | 0 | 1 | `0x73A8D0` | Returns 1 at once. Starts the **`GameStamp`** task (section 2). | Stores the new task handle in the global at `0xAFA550` (overwriting a previous handle without stopping that task). |
| 145 (0x91) | 0 | 1 | `0x73A8F0` | **Wait for 144's task to finish**: returns 0 (yield) until the task named by the handle has ended, then returns 1. | Clears `0xAFA550` on the continue path. |
| 146 (0x92) | 1 | 16 | `0x73AB70` | Returns 1 at once. Starts the **`GameStamp2`** task (section 3) with the argument. | Stores the new task handle in the global at `0xAFA54C`. |
| 147 (0x93) | 0 | 97 | `0x73ABE0` | **Wait for 146's task to finish** (same rule as 145). | Clears `0xAFA54C` on the continue path. |
| 151 (0x97) | 0 | 1 | `0x71DEB0` | First entry creates the **`mode_init`** task (the difficulty menu, section 5a) and yields; later entries yield until the task has finished, then push **BF result = the task's dword `+4`** and continue (section 5a). | Game difficulty field and global flags (by the task, on confirm). |
| 4147 (0x1033) | 0 | 171 | `0x68C0C0` | Returns 1, never yields (section 4). | Writes bit 1 of dword `+0x318` in the model block of party-member entities. |
| 16385 (0x4001) | 0 | 742 | `0x765BE0` | Returns 1 at once; starts `cldAnotherWorld`. | Flag-block dword `+0x28C` bit 16 (set by the task), fade object, two timed channel requests. |
| 16386 (0x4002) | 0 | 669 | `0x765C50` | Returns 1; **BF result 1 when no task named `cldAnotherWorld` exists**, else 0. | none |
| 16387 (0x4003) | 0 | 588 | `0x765C70` | First entry creates `cldAnotherWorldEnd` and yields; later entries yield while it exists, then continue. | Clears bit 16 of flag-block dword `+0x28C` (by the task); fade object. |

Notes common to 144..147:

* The 144/145 pair and the 146/147 pair are the **same feature with two tasks** (two names, two handle globals, different window kinds). They never read each other's globals, but the memory-card task they both start looks for the `GameStamp2` task by name (section 3), so 146's argument is also visible to a 144 task that runs at the same time.
* **Pairing rule (OBSERVED, a port must reproduce it).** 145/147 test only "the task referenced by the handle exists **and** is in the finished state". When the global is 0 (no 144/146 before) or the task has already been destroyed, the lookup fails and the command **yields forever**. A script therefore always pairs start and wait.
* **What "finished" means.** The engine's task table has three run lists, selected by the low nibble of the task record's state dword at `+0x1C`: 1 = waiting for its start delay, 2 = running, 3 = **ended, waiting out its end delay**. A task whose body returns all-ones (the end-of-task value) is moved to list 3 (`0x82B440`, `0x82B4A0`) and destroyed when its end-delay counter (halfword/int at `+0x34`, **at least 2** because the creator `0x82BA10` raises any value below 2 to 2) and end-delay time (float at `+0x30`) reach 0; the counter drops once per scheduler pass (`0x82B8B0` and `0x82B510`). A started task therefore stays observable as "finished" for **one interpreter poll** after its last run. A port that models the stamp as a native object can implement 145/147 as "yield until the stamp has completed, then continue" and treat an already-completed (or never started) stamp as completed; the 2020 build's forever-yield is a hazard, not a feature (no census script is known to rely on it).
* Both start handlers return 1 even when the allocation fails (`0x73A880` returns 0, the handle stays 0 and the later wait would hang).

## 2. Command 144/145: the `GameStamp` task (entry `0x73A6E0`, destructor `0x73A860`, priority 15)

Created by `0x73A880` (name string at `0x981BC8`, 12-byte private block) and read from its state dword (block `+0`). The task is a **save prompt and save** flow built from three helpers:

* **window task `shdWNDProc`** (entry `0x76BAF0`, name at `0x982CD4`), created as a child with a **window kind** in its block (`+0xC`): this task uses kinds **3** (first prompt) and **5** (second prompt). The static per-kind record table at `0xA0CB60 + kind * 8` (and its three variants at `0xA0D958`, `0xA0BAE0`, `0xA0E5F8`, selected by the byte at `0xBFEF78`) holds **2** at `+4` for kinds 3, 5, 6 and 8, which makes all four **two-choice windows**. The poll `0x76C170` returns, for a window of that class, **0 until the player has answered (bit 2 of the window block's dword `+4`), then the answered choice index plus 1** (choice 0 gives 1, choice 1 gives 2; the answer index is the dword at `+0x14`). Classes 0 and 3 (never used here) return 1, class 1 returns 1 once answered, else 0. What the window text and choices are is **not** read (the text lives in the message data selected by the kind);
* **the memory-card task `mcProc`** (name at `0x987E60`), started by `0x797880` with **mode 3** and linked as a child; it runs the save worker (`0x73A340` creating the worker `0x739CE0`) and builds the save-slot header (`0x72B7E0`: date, playtime, party and level data); its result is read by `0x7978F0`: **0 while the `mcProc` task exists**, then **1** when the result global `0x4E1CE00` is 1 (saved), else **2** (failed; **3** when the global is `-3`);
* the end-of-task value (all ones) that finishes the task.

State machine (block `+0`, `0x73A6E0`), each state returns 0 (yield) unless it ends the task:

| State | Action | Next |
| --- | --- | --- |
| 0 | nothing | 1 |
| 1 | create the child window, kind **3**; keep its handle at block `+4` | 2 |
| 2 | poll the window: answer 1 -> state 5; answer 2 -> create the child window, kind **5** (handle at `+4`), state 4; else wait | 5 / 4 |
| 4 | poll the window (kind 5): answer 1 -> **end the task**; answer 2 -> state 1 (the first prompt again); else wait | end / 1 |
| 5 | start `mcProc` (mode 3), handle at block `+8`, then fall into state 6 in the same step | 6 |
| 6 | poll `0x7978F0`: 0 -> wait; **1 -> end the task**; 2 or 3 -> create the child window kind **5** and go to state 4 | end / 4 |

State 3 is never entered. Reading in words (INFERRED from the shape; the texts are not read): prompt 1 asks whether to save; answering with the first choice saves, and success ends the task; the second choice or a failure leads to prompt 2, whose first choice gives up and ends the task and whose second choice returns to prompt 1. For a native port without a save UI in the first stage, 144 may start a stamp that completes at once with "gave up" and 145 may then continue; the BF-visible contract (start returns 1, wait yields until completion) does not change.

## 3. Command 146/147: the `GameStamp2` task (entry `0x73A930`, destructor `0x73AAB0`, priority 15)

Created by `0x73AB70` (name at `0x981BD4`, 0x78-byte block `{state, window handle, mcProc handle, argument}`). **The argument i0** is read with the BF operand decoder `0x79B510(0)` (the operand type byte selects raw value, float-to-int conversion, or one of two variable arrays; unknown types give 0) and stored in the block's dword **`+0xC`**. The task body does **not** read it: it is consumed by the memory-card task, whose mode-3 prepare step (`0x7336D0`, sub-operation 1) looks up the task named `GameStamp2` (by the string at `0x981BD4`), reads its block `+0xC` and, **unless the task is absent or the value is -1**, passes it as the **location code** to the save-header builder `0x72B7E0` (flags argument 3, so the header's location pair is written as **major `0xFF`, minor = the value**; with the flag bit 1 clear the builder copies the current map's two location bytes instead). With no `GameStamp2` task or with -1 the code comes from a month rule on the current date (`0x4F0180`): **December gives 0, January gives 1, April gives 0, every other month -1**. So **146's argument is the location code written into the save header, not a slot number** (a save-slot choice, if any, is made elsewhere and is not read); `GameStamp` (144) always uses the month rule. In the installed schedule files the argument is always a small constant pushed just before the call: 2 in thirteen of the sixteen call sites, 0 once (April, the first call), 3 twice (September), 4 once (October); the `CALL 16` before it is the script's wait command.

The task is the **same state machine as section 2** with two differences: the two window kinds are **6** (first prompt) and **8** (second prompt), and `mcProc` is started with **mode 3** as well. Everything else (states 0, 1, 2, 4, 5, 6, the answers, the end condition) is identical.

## 4. Command 4147 (`0x68C0C0`, 171 uses, field group)

Corrects and completes the "READ-PARTIAL" row of `bf-field-commands-i386.md`. No arguments, **no result, never yields, returns 1**. Reads: the field map object (`[0xA08D9C]`, its entity list head at `+0x8 -> +0x28`, linked through `+0x13C`), each entity's model block pointer at `+0x148`, the flag bitmap at `[0x4E1CE40]` and the party structure (`[0xA08D9C]+0x28 -> +0x18 -> +0xDF8 -> +4`, 0x70-byte records). For **every entity in list order whose model block has bit 7 of byte `+0xDFC`** (a party-member actor): sets **bit 1 of the model dword `+0x318`**; then tests the 11 global flags `0xCC0..0xCCA`; for each **set** flag it compares `flag - 0xCBF` (1..11) with the byte at `+0x5C` of the **party record whose index equals the entity's position in the list** (all entities count, not only the party ones; byte 0 when the party structure is absent) and, on a match, **clears bit 1 again**. Net effect: the entity keeps bit 1 set unless a flag `0xCBF + id` is set for the id of the party record at its list position. The meaning of the bit is **READ**: it is the model block's **"do not draw" flag**. The model draw-submission function (`0x826C60`, after the update step `0x824110`) tests `byte [model+0x318] & 2` and, when set, skips the whole draw-record emission (mesh, shadow and outline records) and goes straight to the common tail `0x82714A`; the only other writers of that bit are the party-actor set-up at `0x680BAA`/`0x680C13` (the same loop as this command) and the model helpers `0x48BFB1`/`0x48BEF1`. The 11 flags `0xCC0..0xCCA` (one per party member id 1..11, matched against the record byte `+0x5C`) are INFERRED as "member is present" flags; so 4147 is a per-actor visibility refresh: a party actor is drawn only when the flag for the id at its list position is set. A port that owns the actor list can implement it as that loop; without a field map or with an empty list it does nothing and still returns 1.

## 5. Commands 16385..16387

Read in full in `bf-facility-another-world-i386.md` section 1; the interpreter-relevant contract is the table in section 1 above: 16385 starts and returns 1 (never blocks), 16386 is an **absent** query (1 when the task is gone), 16387 starts `cldAnotherWorldEnd` on its first entry and yields until it ends. The tasks set and clear bit 16 of the flag-block dword `+0x28C` and drive the screen-fade object; the command bodies also issue two timed channel requests before the task exists (channel 3 value `0x1E` when the global at `0x21E88E34` is zero, then channel 0 value 10).

## 5a. Command 151 (`0x71DEB0`): the `mode_init` task is the **difficulty menu**

Used once, in the April schedule file (the game's start), where the script calls it without using the result (the next instructions after the call are a variable push and another command). No BF argument.

* **Handler.** The interpreter context's stage float (context `+0x144`, the same "first entry" indicator as in commands 126/127) is zero on the first entry: the handler allocates a **0x260-byte** private block, creates the task named **`mode_init`** (name at `0xA59680`; entry `0x719920`, destructor `0x71A240`, priority 15), stores two callback fields in the block (`+0x1C` = `0x719730`, `+0x24` = the block itself) and **yields**. On later entries it looks the task up by name; when the **state dword at block `+0` is above `0x11`** (the finished state `0x12`) it writes the result type byte 0 and the **dword at block `+4`** into the BF result slot (the context's `+0x53` and `+0x110`, as for command 176) and returns 1; otherwise it yields. The task is never destroyed by the command.
* **Result value.** The dword at block `+4` is two halfwords: the **selected option index** (low halfword, default **2**) and the **option count** (high halfword, the word read from the loaded option data by `0x717B80`). The reading as `index | count << 16` is OBSERVED from the layout, but the only census script ignores it.
* **What the task is.** A menu over **five options named `VERY EASY`, `EASY`, `NORMAL`, `HARD`, `VERY HARD`** (the build's own debug strings, printed by the confirm step `0x719780`). Selecting an option and confirming applies it: for the chosen index the confirm step clears the global flags of a per-option clear list and sets a per-option flag from a data table (option data loaded through `0x79ED40`; the table layout is only outlined, not read) and stores **index + 1** (1..5) at `+0x1FC` of the block at `[0x4E1CE4C]` (the same field the save-slot header builder copies, so it is the saved difficulty). The task states, in outline: 0 loads the data and fades; 1 and 2 parse the tables and create the menu objects; 3 to 6 are the cursor loop (accept key mask `0x2000`, cancel handled in state 6); 7 applies the choice; 8 to 10 fade out; 11 and 18 (`0x12`) end. States 12 to 16 (`0xC` to `0x10`) run the confirm windows (window kinds `0x25`, `0x26`, and `0x21 + n` for pages n = 0..3, all created through the `shdWNDProc` window task of section 2) and a 15-frame wait that returns to state 3 or ends the menu; when the save flag bit 0 of the byte at flag block `+0x100` is clear the first window is skipped.
* **Port reading.** 151 is "show the difficulty menu, apply the chosen difficulty, continue". A native Golden port that already has its own difficulty setting can implement 151 as: apply the player's difficulty (index + 1 into the difficulty field) and continue at once; the BF result is not consumed by the known script. The retail option flags (which flags each difficulty sets) are data and must be read from the Golden option table, not hard-coded. The window texts and the 5-option data layout are **not** read.

## 5b. Census: which Golden-only commands each month's schedule file calls (owner install, counts only)

Counted from the installed `scheduler/scheduler_01.bf..12.bf` against the PS2 command tables (commands missing from the PS2 build; "calls" is the number of command calls in the file). Numbers only; no script content.

| File | Calls | Missing calls | Missing commands (count) |
| --- | ---: | ---: | --- |
| `scheduler_01` | 4,444 | 3 | 146, 147, 4147 |
| `scheduler_02` | 4,619 | 8 | 141, 146, 147, 188, 4147, 16385, 16386, 16387 |
| `scheduler_03` | 132 | 3 | 146, 147, 164 |
| `scheduler_04` | 4,613 | 22 | 146 (2), 147 (2), 150, 151, 4147, 16385 (5), 16386 (5), 16387 (5) |
| `scheduler_05` | 4,505 | 6 | 146, 147, 4147, 16385, 16386, 16387 |
| `scheduler_06` | 4,517 | 6 | 146, 147, 4147, 16385, 16386, 16387 |
| `scheduler_07` | 4,527 | 3 | 146, 147, 4147 |
| `scheduler_08` | 4,531 | 3 | 146, 147, 4147 |
| `scheduler_09` | 4,511 | 10 | 146 (3), 147 (3), 4147, 16385, 16386, 16387 |
| `scheduler_10` | 4,524 | 5 | 146 (2), 147 (2), 4147 |
| `scheduler_11` | 4,587 | 3 | 146, 147, 4147 |
| `scheduler_12` | 4,657 | 14 | 144, 145, 146, 147, 4147, 16385 (3), 16386 (3), 16387 (3) |

So the whole schedule layer needs only 144..147, 150, 151, 4147 and 16385..16387 apart from the two ending commands 164 (`CLD_TRUE_END_FADE` wait) and 188 (`CLD_BALENTAIN_TO_BYEBYE` wait), which sit in the ending months and are not on the first-dungeon path; 141 appears in `scheduler_02`. 150 is the trophy notifier (`bf-first-dungeon-commands-i386.md` section 1).

## 6. Not read here

* The text, layout and answer semantics of window kinds 3, 5, 6 and 8, the save file format and how the save slot is chosen.
* The scheduler-side flag meanings (what `scheduler_12.bf` does around these calls beyond the command contracts).
