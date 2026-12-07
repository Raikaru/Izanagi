# Golden BF facility bank 16384..16389 and common 138, 140 and the shop commands, from the original 32-bit build

Status: **OBSERVED static reading of the 2020 i386 executable** (same image, method and address conventions as `bf-field-commands-i386.md`; all addresses are virtual addresses of that image). Written for the M11 facility and common slices. Prose and address citations only: no code, data or listing is reproduced. Not a Steam/Switch behavior proof and not an implementation: where the pinned 2023 Steam or Switch body is known and differs, that body wins.

Machine-readable index of every handler: `bf-i386-registry.json` (checked against the tables in this directory by `tests/golden_bf_registry_test.py`).

## 1. The facility bank is the "another world" transition

The facility group (group 4) has seven records in the 2020 registry. Five of them are census IDs the PS2 tables lack (16384, 16385, 16386, 16387, 16389); the other two (16388 and 16390) exist on the PS2. The bank is almost entirely one feature, and the build names its tasks itself.

| ID | Args | Uses (all installed) | Handler | Reads as |
| --- | ---: | ---: | --- | --- |
| 16384 | 0 | 351 | `0x797C00` | Empty command: returns 1 and touches nothing. |
| 16385 | 0 | 742 | `0x765BE0` | **Start** the task named `cldAnotherWorld` (task entry `0x4F7530`, destructor `0x4F7650`). Returns 1 at once; it does not wait. |
| 16386 | 0 | 669 | `0x765C50` | **Absent query**: result 1 when no task named `cldAnotherWorld` exists, else 0. |
| 16387 | 0 | 588 | `0x765C70` | **Start-and-wait** for `cldAnotherWorldEnd` (entry `0x4F7700`): the first entry creates the task and yields; every later entry yields while the task exists and continues when it is gone. |
| 16388 | 0 | not in the census | `0x765CE0` | Start the task named `cldAnotherWorld2` (entry `0x4F7830`, destructor `0x4F7950`). Same shape as 16385. |
| 16389 | 0 | 326 | `0x765D50` | Absent query for `cldAnotherWorld2` (same shape as 16386). |

"Absent query" is the inverse of the "is it running" reading one might assume from the name: the handler computes `task_lookup(name) == 0`. A port that implements the query as "is running" inverts every script test that uses it (the 669 and 326 uses are wait-until-gone loops).

### 1.1 Start handlers (16385, 16388)

Both handlers do the same things in order: allocate an 8-byte private block for the task (zeroed by the allocator wrapper `0x8325C0`); when the global at `0x21E88E34` is zero, issue one request through the channel setter `0x82DBE0` (channel 3, value `0x1E`); then issue a second request through the same setter (channel 0, value 10); finally create the task through the task constructor `0x82BA10` with the block, the entry and the destructor, at priority 15. The channel setter works on a small per-channel record at `0x21E88CE4 + channel * 0x70`: it clears one field, and when the channel's run flag is clear and its state is not 6 it sets state 6, zeroes a counter and stores the value as a float; when the run flag is set it calls `0x82CF50` instead. What a channel is (the pair of requests looks like a timed level change) is not read here. The requests run in the command, before the task exists.

The two task bodies (`0x4F7530`, `0x4F7830`) are the same four-state machine with one different helper:

| State | What it does | Leaves the state when |
| --- | --- | --- |
| 0 | Sets bit 16 (`0x10000`) of the dword at offset `0x28C` of the global flag block (`0x4E1CE40`, the same block the field document describes). If the screen-fade object (`0x4E0C190`) exists, the fade-done query says it is done and its state word is 0: clears its low bit, writes fade parameters (word 2 = 1, word 3 = `0x1E`, word 4 = 0, state 1) and clears the three bytes at `0xDC6977`, `0xDC6976`, `0xDC54F3`. | at once (state becomes 1) |
| 1 | Waits for the fade-done query `0x77F330` to be nonzero, then builds the child (`0x4F71A0` for `cldAnotherWorld`, `0x4F7350` for `cldAnotherWorld2`) and keeps its handle in the private block. If the fade object is in state 3 it starts the reverse fade (word 2 = 1, word 3 = 1, word 4 = `0x3F800000`, state 4). | when the fade is done |
| 2 | When the fade is done calls the fade helper `0x4F7440` (the same write as state 0 with duration 1), and asks `0x82BCE0` whether the child is still alive. | the child is gone (state becomes 3, handle cleared) |
| 3 | Returns the end-of-task value (all ones) once the fade is done. | task ends |

The child built by `0x4F71A0` creates one more task (`0x4F70E0`) that links a 0x30-byte record into a list at `0x21E98070` and ends itself when the child's state word reaches 3. What that record presents is not read here.

The fade-done query `0x77F330` returns 0 while the fade object exists in state 1, 2, 4 or 5, **2** when it is in state 3, and 1 otherwise (including when there is no fade object). Callers test it only for nonzero, so state 3 counts as done.

What the flag bit means: bit 16 of the flag block dword at `+0x28C` is set at the start of the transition (state 0) and cleared by the `cldAnotherWorldEnd` task (below). The 154/155 snapshot pair in `bf-handler-catalogue-i386.md` touches bit 4 of the same dword. The meaning of the bit to other systems (input lock, minimap, calendar) is **not** read here.

### 1.2 End task (16387)

`cldAnotherWorldEnd` (`0x4F7700`) is the same machine with the child step removed: state 0 sets state 1 and does the same fade write as above when the fade object is idle; state 1 waits for the fade-done query; the next two steps set state 3, **clear bit 16** of the flag dword and end the task. So the order a script sees is: 16385 (flag set, fade out, child), poll 16386 until the task is gone, run its own content, 16387 (fade, flag cleared, wait).

### 1.3 Facts that matter for a port

1. The two starters never block: only 16387 yields. Scripts that need to wait use 16386 / 16389 in a loop.
2. The tasks use an eight-byte block `{state, child handle}`; a native port has no need to reproduce the block, only the state order, the fade interaction and the flag bit.
3. The 2020 build has no argument for any of these commands (argc 0 for all, matching the pinned registries).
4. 16384 is a true no-op, not a hidden feature; it can be implemented as returning 1.

## 2. Common 138

| ID | Args | Uses | Handler | Reads as |
| --- | ---: | ---: | --- | --- |
| 138 | 0 | 533 | `0x5FFC60` | Takes the current record of a table of 0x30-byte records (table base `0xD854B4 + 0xA34`, current index in the halfword at `0xD854B4 + 0xA30`), runs the record handler `0x5FFB00` on it and returns 1. |

The record handler does, in order:

1. reads the record's halfword at `+2` as an index into a halfword table found by a name-table lookup (`0x839900`, key string at `0x976994`), giving an id;
2. fills **message slot 0** of the current message window with a text from the language-dependent name table `0x497400` (record width 19 bytes for three of the four language settings, 21 for the other), indexed by the record's halfword, through the string setter `0x791820` (its assert string names the item-window text manager `itfmesmanager.c`);
3. fills **message slot 1** of the same window with the id as a four-byte value (`0x78FE00`);
4. publishes the BF **result**: **3** when the id is `0x600`; otherwise the id is looked up in a 0x44-byte per-id table at `0xD854E4` (field at `+0x24`) and compared with each of the record's eight halfwords at `+0x0C..+0x1A`; the first match gives bit 8 of the record's first halfword (0 or 1); no match gives **2**.

The current message window is the entry of the window table at `0x4E1C5A0` (0x20-byte entries, a pointer to the window in the first dword) selected by the dword at `+0x134` of the BF context, the same selection command 140 uses. A slot is a pointer at window `+0xA8 + 4 * slot` with its byte length at `+0x128 + 4 * slot`.

What this is, in plain terms: **a message-variable setter plus a status query for one entry of a list** (the name table's record width and the item-window source file point at items; the record meaning, eight accepted ids and a per-entry flag bit, is **INFERRED**). It should be confirmed from the data tables or a script witness before a port implements it. The shop commands 137, 184 and 185 use the same string setter and the `fcl_shop_base` task name; 138 has no task name of its own. A port can reproduce 138 only together with the same list, which is the shop slice's (M11e..M11g) decision.

## 3. Common 140 (message window, show and wait)

| ID | Args | Uses | Handler | Reads as |
| --- | ---: | ---: | --- | --- |
| 140 | 2 | 468 | `0x78E870` | Opens the current message window with message set `i0`, passes `i1` to the window's mode callback, and yields until the window reports closed. |

The window is the entry of the window table at `0x4E1C5A0` (0x20-byte entries, a pointer to the window in the first dword) selected by the dword at `+0x134` of the BF context (the selection command 138 also uses). A negative selection means no window: the command returns 1 and does nothing. The window's state byte is at `+0x24`:

* **0 (closed)**: reads `i0`; sets the window to mode **1** (`0x78FFF0`: the mode is stored at `+0x10`, the mode callback pointer is taken from the callback table at `0x4E1CD9C` indexed by the mode and stored at `+0x1A8`, and seven dwords from `+0x1A8` are cleared first, all only while the window's flags `0x3300` are clear); sets flag `0x200000`; opens the message set `i0` with `0x78F360` (see below); stores 0 at `+0x1AC` and `i1` at `+0x1B0`; tells the callback code 2 (`0x793AA0`). Returns 0 (yield) when the open succeeded and 1 (continue) when it did not.
* **positive** (open): yields (returns 0). The window's own update moves the state out of this range when it is done.
* **negative** (closing): `0xFF` closes the window (`0x78EEC0`), sets the state to `0xFE`, zeroes a global counter (`0x4E1C4F4`) and yields; `0xFE` counts frames in that counter and returns 1 after more than 10 of them, with the state back to 0; any other negative value waits until the window flags `0x300` are clear, then closes (`0x78EEC0`, `0x78FFF0`, a flag clear by `0x78FB50`), sets the state to 0 and returns 1.

The open step `0x78F360` (window index, message-set index): when the message set's table entry (table at window `+0x04`, entries of 8 bytes, the entry's first dword equal to 1) marks a special entry it calls `0x78F6D0` and returns 1. Otherwise it picks layout fields by mode, calls the mode callback with code 0, fills the window's data from the set header, sets the state byte to 1, sets flag `0x1000000` and returns 1; it returns 0 when the set header has no content (the dword at header `+0x18` is zero). The close step `0x78EEC0` calls the callback of the first window in the active list with code 7, widens the busy flags `0x300`/`0x3000`, releases the window's sprite object and clears the state fields.

So the BF-visible contract is: **yield while the window is open, continue once it has closed (with a ten-frame guard after the forced-close state), and continue at once when the window cannot be opened**. The meaning of the message-set index, of `i1` for the mode-1 callback and of the table at `0x4E1CD9C` is not read here. The Steam and Switch builds have a different message system (see `native-message-presentation.md`): this reading is a behavior contract for the BF side only, not a layout to copy.

## 4. Common shop commands 128, 129, 137, 184, 185

All five work on the shop feature's tasks. A shop is two tasks: a **front task** (`fcl_book_store` for 128, `fcl_market` for 129) and a **shop-base task** (`fcl_shop_base`, created by `0x607390` with a pointer to a shop template table as its argument; its entry is `0x606340` and its destructor `0x607120`). The shop-base block is large (it holds the item lists the shop shows) and its first dword is a flag word.

| ID | Args | Uses | Handler | Reads as |
| --- | ---: | ---: | --- | --- |
| 128 | 1 | 496 | `0x5FF9B0` | **Start-and-wait, book store.** First entry (stage 0): reads `i0` as a 16-bit value, creates the front task (entry `0x5A2290`, destructor `0x5A22F0`), stores `i0` in the front block at `+0x3A`, creates the shop-base task from the template at `0xA51780` and stores its handle in the front block, then stores `i0 & 0xFF` as the byte at `+0x0A` of the shop-base block (the **shop number**). Returns 0 (yield). Later entries: yield while a task named `fcl_book_store` exists, return 1 when it is gone. |
| 129 | 0 | 461 | `0x5FF910` | **Start-and-wait, market.** Same shape: creates the front task `fcl_market` (entry `0x5FB950`, destructor `0x5FB9B0`), records the task handle and a callback pointer in its block, creates the shop-base task from the template at `0xA51E38`; yields until `fcl_market` is gone. No argument: the market has no shop number in the command. |
| 137 | 0 | 97 | `0x5FFCE0` | Result = **bit 20 of the first dword** of the `fcl_shop_base` block. Also calls the string setter `0x791820` (the one command 138 uses) with an entry of the name table `0x839900` selected by the shop-number byte (`+0x0A`); which message slot and text that fills is not read. Always returns 1. The task must exist: the handler reads through the lookup result without a null check. |
| 184 | 0 | 15 | `0x5FFD80` | Result = **bit 22 of the first dword** of the `fcl_shop_base` block. Returns 1. Same missing null check. |
| 185 | 1 | 18 | `0x5FFDC0` | Calls a method (slot at offset `+0x14`) of the object referenced from `+0x840` of the `fcl_shop_base` block, passing a two-word argument block `{value at +0x10 of the base block, i0}`. No BF result. |

Notes for a port: the three commands that read the `fcl_shop_base` block (137, 184, 185) need that task to exist when the script calls them; retail has no guard, so a native port that has no shop-base task should abort naming the command rather than return a default. The meanings of bits 20 and 22 of the flag word are **not read** here (the shop-base task's own entry `0x606340` writes them; that body is not read). The book-store shop number is the only argument any shop command takes from the script.

## 5. Status

* **READ**: the facility bank (all six handlers, the three task bodies, the fade-done query); the shape and results of 138 and its record handler; the state machine of 140 (not the message-set contents); the start and query shape of the five shop commands (not the task bodies).
* **NOT READ**: what the child objects of `cldAnotherWorld` and `cldAnotherWorld2` present (the `0x4F70E0`/`0x4F5A60` records, and the sibling for `cldAnotherWorld2`); the fade object's fields beyond the five this reading uses; the channel setter's channels; every consumer of flag bit 16; the contents of the table behind 138.
* Next in the reading order of `bf-handler-catalogue-i386.md`: 132, 154/155, the shop-base task body behind 137/184/185, then the event bank.
