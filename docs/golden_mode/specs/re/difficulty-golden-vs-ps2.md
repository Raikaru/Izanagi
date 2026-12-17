# Difficulty: Golden against the PS2

Status: **read in the 2020 Steam build (`P4G.exe`, 32-bit, static disassembly and RomWright decompilation) and in the PS2 decompilation; the preset state, the damage / EXP / money factors and the battle retry are implemented in Golden mode** (`include/p4pc/golden_difficulty.h`, `src/platform/golden/golden_difficulty.c` and `golden_difficulty_native.c`, overrides `00235520` `00243950` `002439c0` `00193260` `001b4630` `001b3f00`, `tests/golden_difficulty_test.c`, `tests/golden_difficulty_native_test.c`) and the new-game screen ([section 7.1](#71-new-game-bf-151-0x71deb0---the-mode_init-task-0x719920)); the in-game System page is not wired ([section 7.2](#72-the-in-game-change-mode_custom-task-0x71cee0)). PS2 mode is untouched: every entry returns the neutral answer.

Addresses are the exe's. `modeTable.bin` is read from the owner's install and is not part of the repository.

## 1. What a difficulty is

Golden has five presets and six custom columns. A preset is **ten flags** (4100..4109, `0x1004..0x100D`, bits 4..13 of the flag dword `+0x200`, inside the PS2 flag array) plus the **difficulty word**: play data `+0x14EC + 0x1FC`, i.e. **script value 127** (`0x0079B688` in the port's layout, just below the money word `0x0079B68C`). The word is 0 for a custom setting and 1..5 for Very Easy / Easy / Normal / Hard / Very Hard (the exe's own debug strings, printed by the applier `0x719780`; the table calls them SAFETY, EASY, NORMAL, HARD, RISKY). Both the flags and the word are inside the retail save image (flag section `0x11`, script-value section `0x19`), the Continue checkpoint (BF 4149) and the battle-retry snapshot, so no new save section is needed.

## 2. `modeTable.bin`

`title/mode_init.arc` and `title/mode_custom.arc` carry the same bytes (the English `init_free.bin` of `data_e.cpk` has them; the other languages have their own copies). Layout: a u32 record count (8), then per record a 32-byte name, a u32 payload size and the payload.

| record | payload |
|---|---|
| `modeInitTitleName.dat`, `modeCustomTitleName.dat` | a 64-byte record: `{u32 0x20, u32 0x20, 8 zero bytes}` then the title string (the heading of the new-game list / the custom page) |
| `modeListTable.dat` | `{u32 360, u32 6, 8 bytes}` then six columns of 60 bytes: `name[32]`, `u16 option count`, `u16 column index`, then per option `{u32 label, u32 flag}` (flag 0 = none) |
| `modePresetTable_{SAFETY,EASY,NORMAL,HARD,RISKY}.dat` | `{u32 0x18, u32 6, u32 0, u32 0}` then the six flags the preset sets (0 = none) |

| column | options (label, flag) | the preset flags |
|---|---|---|
| Damage taken | (5, 4100) (0, none) (6, 4101) | Very Easy 4101, Easy 4101, Hard 4100, Very Hard 4100 |
| Damage given | (5, 4102) (0, none) (6, 4103) | Very Easy 4102, Easy 4102, Hard 4103, Very Hard 4103 |
| EXP won | (7, 4104) (0, none) (8, 4105) | Very Easy 4104, Very Hard 4105 |
| Money won | (7, 4106) (0, none) (8, 4107) | Very Easy 4106, Very Hard 4107 |
| Retries in dungeons | (1, none) (2, 4108) | Very Hard 4108 (labels 1 / 2 = Use / Don't use: the flag turns the retry **off**) |
| Retries in battles | (1, 4109) (2, none) | Very Easy 4109 (the flag turns the retry **on**) |

Normal sets nothing: the new-game play data starts with all ten flags clear, so Normal is the empty state (plus the word 3).

## 3. The appliers

* **Preset** (`0x719780`): for each column clear every flag the column's options can set, then set the preset's flag of that column; store `preset + 1` in the word. `p4_golden_mode_apply_preset`.
* **Custom page** (`0x71CCC0`): per column clear the column's flags and set the chosen option's; then the word is `k - 2` for the first preset table `k` (3..7) whose six flags equal the chosen options (the match runs on option indexes: the first option of a column that carries the preset's flag), else 0 (custom). `p4_golden_mode_apply_option`, `p4_golden_mode_word_for`. An older port save has word 0 and every flag clear, which this rule reads as Normal: `p4_golden_difficulty_word` derives it and keeps it.

## 4. What the flags do

Four tiny readers sit at `0x490E70`, `0x490EB0`, `0x490EF0`, `0x490F30`, `0x490F70`; the optimizer inlined each into its users (damage: `0x493A8E`, EXP: `0x465A16`, money: `0x496F0C`). The floats are read from the image (`0x99A898`, `0x99A6E8`, `0x99A764`, `0x99A974`, `0x99A6C0`, `0x99AA60`, `0x99AB58`, `0x99A7BC`).

| flags | factor | where |
|---|---|---|
| 4100 / 4101 | enemy damage x1.6 / x0.5 (4100 wins) | skill amount `0x493180`, enemy source |
| 4103 / 4102 | party damage x0.8 / x2.0 (4103 wins) | skill amount `0x493180`, party source |
| 4105 / 4104 | EXP x0.4 / x3.0 (4105 wins) | defeat reward `0x4659C0` |
| 4107 / 4106 | money x0.4 / x5.0 (4107 wins) | defeat reward and the kind-6 money roll (`0x496EC0`) |
| 4108 | retry in a dungeon **disabled** | `field.bf` procedure 0 (`dng_decease`), words 22..37: the stack holds `(or, 1, 4108)`, `BIT_CHK` takes the flag, `NEQ` compares `1` with it: the Continue / Title choice is offered while flag 4108 is **clear** (the default); Very Hard sets it, and a wipe then goes straight to the title (`IF 15` jumps to `CALL_TITLE`) |
| 4109 | retry in a battle | the battle's defeat state `0x478C73`, the revival state `0x4797DA`, the revival prompt `0x478DB8` |

EXP and money are `(int)((float)base * factor)` per defeated enemy (`mulss`, then the truncating `_ftol` at `0x934E90`); the totals are summed in the battle state (`+0xD30`, `+0xD34`) as in the PS2.

**Damage.** Golden's skill amount function opens its attack chain with `local_8 = factor`, then `local_8 = local_8 * (attack buff)` and the rest of the PS2 chain (critical x1.2, the enemy's `0x20` flag x0.75, x2 against a downed target, the armor and element properties x0.9 / x0.8 / x0.7); the tail is `(int)(base * local_8 * guard * status * passive)`. The port's body keeps the same chain (`attack` is `local_8`, `defense` the guard factor, `status`, `passive`), so the override puts `factor * attack` where the PS2 body multiplies its own hard / easy flags `0x1010` / `0x1011` (x1.5 / x0.7 for an enemy source): in Golden mode those two are not read.

**PS2 differences found while reading and left as they are**: Golden's critical-class factor is a single x1.2 where the PS2 body has two constants (party / enemy); the money word of the PS2 reward path reads the flags `0x1403` / `0x1420` / `0x1421` exactly as Golden's `0x4BDF70` does (they are the same flags: 5123, 5152, 5153).

## 5. The battle retry

Golden's battle state table has REVIVAL_MES, REVIVAL and REVIVALRISE (the PS2 build has the first two); the defeat state's update (`0x478800`, the ACTION state) returns 9 (REVIVAL_MES) when the party is wiped, the battle flags allow it and **flag 4109 is set or the leader holds item `0x31E`**, else 14 (LOSE). The PS2's `btlIsLeaderStandardUnit` is the item test alone. The revival state (`0x4797A0`) consumes one `0x31E` only **while flag 4109 is clear**. The prompt (`0x478D90`, message bank `BTL_REVIVAL_SEL`, nine localised banks in the exe with three records) shows record 1 (the item) or, with flag 4109, record 2 ("retry"). The overrides `00193260` and `001b4630` carry the first two, `001b3f00` the prompt ([section 6](#6-open)).

## 6. Open

* (done) The retry prompt: Golden mode reads the exe's three-record revival bank (`golden_battle_text.c`: the whole Steam exe is hashed against the supported build, the bank is the 361 bytes at `.xpdata` + 64192 and must hash to the pinned value; nothing is shipped) and the override `001b3f00` opens record 1 (the item) or, with flag 4109, record 2 (the retry text). Without the exe the PS2 bank and record 1 stay (reported once).
* The windows 0x21..0x26 of the new-game task (checked, **they do not apply**): the task's states 0xF/0x10 and 0xC/0xD show message windows by id through the exe's window table (`0xA0D958` in the English build, 8-byte entries `{text, kind}`; kind 1 = OK, 2 = Yes/No). 0x21 "You can connect to the internet to access new functions in Persona 4 Golden..." (Yes/No), 0x22 the "Vox Populi" explanation, 0x23 the "Rescue Request" explanation, 0x24 "These features are not available at the very beginning of the game..." are shown one after the other (Yes goes on, No skips the rest) when the flag dword `+0x100` bit 0 (the clear flag 2048) is **clear**, i.e. on a first playthrough: they describe the network features (Vox Populi, Rescue Request), which the port does not have. 0x25 "As a reward for having beaten the game, you carry over certain attributes..." (Yes/No) and 0x26 "Do you wish to begin the game without using the bonuses from the clear data?" (Yes/No, then `0x72EA90`) are shown when that clear flag is **set** (a New Game+); they are the `INHERIT_CHECK` / `INHERIT_RE_CHECK` texts of `mode_init.bmd` (bank entries 6 and 8) and belong to the clear-data carry-over, which the port does not have (no clear-data save, flag 2048 is never set). Neither group is shown; if the port ever gains New Game+, the second pair is the place to add them.
* Golden's critical-class factor and the other PS2 constants of the tail of the skill amount function: compared in [section 8](#8-the-tail-of-the-skill-amount-function).

## 7. The screens

### 7.1 New game (BF 151, `0x71DEB0` -> the `mode_init` task `0x719920`)

The task loads `title/mode_init.arc` (English: the `init_free.bin` of `data_e.cpk`; the other languages have their own arc) and shows, over the **1920x1080 disclaimer picture** `f48_01a01.tmx`, in this order:

1. the intro messages `MODE_START` (two pages, each waits for the button),
2. the list: `modeInitTitleName.dat` as the heading, five rows (the names are the stylised codes of the selection dialog `MODE_SEL`: 0x8000 + ASCII + 0x60), the **cursor on Normal** (row 2), the **bike** (`bike.spr`, eight 128x108 frames, 16-step loop) riding to the selected row, a help text per row at the bottom (`mode_init_help.bmd`: `SAFETY_HELP` .. `RISKY_HELP`),
3. Cross on a row opens the confirmation: page 0 of `MODE_OK` ("you cannot change the difficulty during the game ...", or `MODE_OK_ROUND` ("... from the System Menu") when the clear flag 2048 is set), page 1 "Start at <name> difficulty?" with `YESNO_SEL` (Yes first): **Yes** applies the preset (`0x719780`) and the task fades out (15 ticks), **No** returns to the list with the cursor kept.

The exe draws in a **960x540** reference space (half-size quads of 1920x1080); the port maps it to its 640x448 canvas (x 2/3, y 2/3 plus 44, centred). The list follows a retail frame (Steam, 2560x1440) and the draw code (`0x7180B0`, `0x717F50`, `0x719130`, `0x7194E0`): a **yellow plate** (`#FEF51E`) from the top down to the selected row (its lower edge is `125 + 50 * row`, `0x95F9A4`, settling with a small bounce) over the dark ground (`#252525`); the rows above it and the selected one in dark type, the rows below in yellow type; rows 50 units apart from the centre y 104.5, text from x 125, the selected row 31 units to the left; the title "Select a difficulty." in an orange pill (`#FBB51D`, x 0..374, y 19..58.5); the cursor is a small right-pointing arrow at x 65..84 in the **row's colour** (`+0x18 + 4 * row` of the UI theme struct: blue, orange, green, purple, red); the bike is a **dark** silhouette standing on the plate's edge at x about 746, scaled `0.7 + (edge - 125) / 500`; the help text in a **full-width grey band** (`#454545`, 960 x 122 at y 384) in white type from x 82, 34 units between lines. The font is the engine's (the Golden-derived 32 x 32 face); the exact glyph size is the port's best fit. The intro pages and the confirmation still use the port's panels over the disclaimer picture (no retail frame of them was found; the exe shows them as ordinary message windows).

Code: `src/platform/golden/golden_difficulty_flow.c` (the pure flow, tested), `golden_difficulty_text.c` (a page as plain lines, tested), `golden_difficulty_screen.c` (assets through the Golden VFS, resources, the queued draw).

### 7.2 The in-game change (`mode_custom`, task `0x71CEE0`)

`title/mode_custom.arc` (`difficulty01.spr`, `mode_custom.bmd`, `mode_custom_help.bmd`, `modeTable.bin`); the Camp's System page lists it (page table `0xA506B8`, entry 2, create function `0x50FD50`, the same task also started by BF command 152, `0x71DF60`) only while the flag dword `+0x100 & 3` is non-zero (flags 2048 / 2049): the clear flag 2048 is set by the clear-data save, so the page exists after a clear (the first playthrough's `MODE_OK` text says so: the difficulty cannot be changed during the game). Golden's System root (`0x53F5B0`) holds Config, Difficulty (gated), Load, Delete, Title and Quit; the port's Camp shows the PS2's System page, whose Config list takes its rows from the settings registry (`p4_settings_register`).

The port therefore presents the page as **seven Config rows** in Golden mode, offered under the same condition (`include/p4pc/golden_difficulty_rows.h`, `golden_difficulty_settings.c`; the registry got an optional `available` callback so a row can be asked for each time the list is laid out): one row per column of `modeListTable.dat` (its name from the table; the option words below, in the table's option order) and a Difficulty row that shows the current setting (the five names, or Custom) and steps through the presets (`0x719780`). Left / Right changes a row and applies it at once; the word is recomputed as the custom page does (`0x71CCC0`). The option words are Golden's: the label ids of `modeListTable.dat` index the exe's runtime string table (`[0xDC66A0]`, 32-byte entries from +8, read from a running retail P4G.exe): 0 Normal, 1 / 3 Use, 2 / 4 Don't use, **5 Great, 6 Small**, **7 More, 8 Less**, 9..13 the five difficulty names; so the two damage columns read Great / Normal / Small, EXP and money More / Normal / Less, the retry columns Use / Don't use (`p4_golden_mode_option_word`). Labelled deviations: Golden's page itself is not drawn. From retail Steam frames of the page: a dark tab bar with the six tabs Current / Very Easy / Easy / Normal / Hard / Very Hard (the name art of `difficulty01.spr`; Switch moves between them), a yellow-to-orange background with coloured stripes at the left, the title "Select a setting." (`modeCustomTitleName.dat`), six light pill rows (label in dark type, value in an orange box with white type; the selected row a dark pill with the value box lime `#DFFF00`), a drop-down list of the column's options when a value is chosen, an OK button, and the Switch / Help / OK / Back prompts; OK asks "Change to this setting?" (`CUSTOM_OK`), leaving without OK asks `CUSTOM_CANCEL`; the help band shows `mode_custom_help.bmd`. The page is offered only with the clear flags (a New Game+), which the port cannot reach, so the rows above stand in for it.
`P4PC_GOLDEN_DIFFICULTY_UNLOCK=1` offers the rows without the clear flags (a witness diagnostic).

## 8. The tail of the skill amount function

Golden `FUN_00493180` against the port's `overrides/00235520.c`, line by line (floats read from the image):

| step | PS2 body | Golden | port in Golden mode |
|---|---|---|---|
| difficulty factor | flags `0x1010` / `0x1011` (x0.6 / x1.5 for an enemy source) | flags 4100..4103 (section 4) | factor * attack |
| hit kind 2 | x1.6 party, x1.3 enemy | x1.2 both (`0x99A808`) | x1.2 |
| target has 0x100000 (down) | status x1.25 | x1.2 | x1.2 |
| source bad 0x20, physical | status x0.5 | x0.7 (`0x99A748`) | x0.7 |
| target has 0x40 | status x1.5 | x1.2 | x1.2 |
| source bad 2 / target bad 2 | x2 / x2 | x2 / x2 | same |
| guard | defense x0.4 | x0.4 | same |
| enemy source with table flag 0x20 | attack x0.75 | x0.75 | same |
| clamp | 31000 | 99999 | 99999 |
| variance | `(RNG % 11 + 95) * amount / 100` | the same | same |

The float multiplication order is the same: `((((base * attack) * guard) * status) * passive)`.

## 9. Measured fights (the port, `P4PC_GOLDEN_DIFFICULTY_TRACE=1`)

The same fight sequence (the Stage-A walk from one fixed save, same RNG seed) was played hidden once per preset with the witness switch `P4PC_GOLDEN_DIFFICULTY_FORCE=1..5` (it writes the preset's flags and word into the play data; a custom set is `P4PC_GOLDEN_DIFFICULTY_FORCE_BITS=<hex>`, bit i = flag 4100 + i). Each hit, EXP award and money award prints its factor, base and result. "Plain" is a hit whose attack factor is exactly the preset's factor (the other hits carry the 1.2 / 1.4 hit-kind and buff terms on top).

| Preset | Enemy-source factor (plain hits) | Party-source factor (plain hits) | EXP base -> paid | Money base -> paid | Wipe |
|---|---|---|---|---|---|
| Very Easy | 0.5 (40 of 44) | 2.0 (458 of 459) | 32 -> 96, 48 -> 144, 82 -> 246 (x3) | 200 -> 1000, 140 -> 700 (x5) | none in this walk |
| Easy | 0.5 (28 of 33) | 2.0 (441 of 444) | x1 | x1 | none |
| Normal | 1.0 (30 of 34) | 1.0 (205 of 212) | x1 | x1 | Continue (BF 4149 restore) |
| Hard | 1.6 (23 of 33) | 0.8 (206 of 211) | x1 | x1 | Continue (BF 4149 restore), twice |
| Very Hard | 1.6 (8 of 12) | 0.8 (83 of 85) | 32 -> 12 (x0.4) | 140 -> 56 (x0.4) | **no Continue**: the walk ends at the title screen |

Every award equals `(int)((float)base * factor)`. With 4109 (retry in battles) added to Hard (`FORCE_BITS=209`) the same wipe that Hard ended with a Continue shows the exe's `BTL_REVIVAL_SEL` record 2 ("You can retry this battle. Retry?" with Yes/No), the revival animation, and the fight goes on with the revived party; no checkpoint is restored.
