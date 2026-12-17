# Damage equations and AICALC constants: Golden against the PS2

Status: read from the 32-bit Windows exe of Persona 4 Golden (RomWright decompile and a disassembly of `FUN_004998e0`, `FUN_00499f70`, the AI row decision `0x432a70`, the condition callbacks `0xa44c80`) against the port's PS2 equations (`overrides/00244110.c` physical, `00244540.c` magic, `00245030.c` terms). Addresses are the exe's; the exe is the owner's install and is not part of the repository.

## 1. The two equations

The command-calc globals map one to one: `D_00881460` (source unit) = `DAT_00d8539c`, `D_00881464` (target) = `DAT_00d853a0`, `D_00881468` (result) = `DAT_00d853a4`, `D_0088146C` (skill) = `DAT_00d853a8`, `D_00881470` (channel) = `DAT_00d853ac`, `D_00881474` (flags) = `DAT_00d853b0`. The branch of both equations is chosen by the **source** unit's first byte, bit 4: set = an enemy (`datScriptTargetIsNotEnemy()` is true when it is clear, a party member). The skill flag byte bit 2 (`datScriptCmdFlag2Set`: Attack, id 0, and the All-Out finishers 260..266 in both games, plus Golden's 278..283 Cavalry Attack rows) halves the power for a party source.

Shared constants (identical in both games): 30, 5, 10, 0.8, the 1.8 of the physical equation, the x2 of the magic equation, the -30 offset, the tier-bonus table (AICALC block 3 / 4 identical). The PS2 floats `fGpffff811c` 0.8, `fGpffff824c` 1.8 (retail ELF 0x76133c) are Golden's literals.

| source | PS2 body (port, PS2 mode) | Golden |
|---|---|---|
| party, physical or magic | `10 * sqrt(...) * affinity * level factor` (+ the magic tier bonus) | `affinity * (10 * sqrt(...))`: **no level factor, no tier bonus**, no armor term |
| enemy, physical, flag-2 skill (Attack) | `10 * sqrt(...) * affinity * level * fGpffff82c0` with `fGpffff82c0` = **0.9** (retail ELF 0x7613b0) | `level * ((affinity * sqrt) * 10)`: **no 0.9** |
| enemy, physical, other skill | `((10 * sqrt * level) - 30, min 1) * 1.8 * affinity` | the same |
| enemy, magic | `((tier + 10 * sqrt * level) - 30, min 1) * 2 * affinity` | the same |

The float operation order of Golden's tails is `(affinity * sqrt) * 10` then the level factor (physical flag-2) and `((level * sqrt) * 10 - 30)` (the others); Golden mode computes it in that order (`p4_formula_physical_golden`, `p4_formula_magic_golden`). The enemy branches' defense term is `(def + def) + armor * 0.125` (flag-2) / `armor * 0.25` (physical) / `armor * 0.25` (magic), times `0.8 * 5`, with `armor` the target's armor property (an enemy-source branch only).

The **level-difference factor** (`TERM 23/33`, source level minus target level clamped to +-31) reads AICALC block 0, two 63-float tables selected by whether either unit carries the enemy table flag (index `diff + 31`, else `diff + 94`). PS2: a sigmoid 0.5..1.5. Golden: 1.0 up to +5, then +0.1 per level to 3.0 at +29, both tables equal (no penalty for an enemy below the party, up to x3 for an enemy above it). The port builds AICALC from Golden's own blocks in Golden mode (`golden_mode_outputs.c`), so the table is Golden's; what differed was where the PS2 body applied it (a party source) and the 0.9.

Not mirrored (not reached in stage (a)): Golden's skill type 0x11 (All-Out Boost, row 284) takes its power from the weapon like type 0x10; the PS2 body only knows 0x10.

## 2. AICALC blocks 2 and 6

PS2 pointers: block 0 `0x7644e4` (level table), 1 `0x7644e8` (13 floats, the step term), 2 `0x7644ec`, 3 `0x7644f0` (10 s16 tier bonus), 4 `0x7644f4` (20 s16), 5 `0x7644f8`, 6 `0x7644fc`, 7 `0x764500`. The retail program reads block 2 **nowhere** (no `lw` from its pointer, gp-relative or absolute: the table is dead). Golden likewise has no reader for its pointer slots of block 2. Block 6 (21 floats) is read at `0x21dfdc`: the experience/reward amount scaled by the level difference (clamped to +-10, index `diff + 10`, the amount clamped to 1..65535 and divided by the party share). PS2 0.6 .. 2.0, Golden 1.0 .. 1.3 at the top: Golden rewards for a level difference are much flatter. Both are read by the compiled PS2 code from the pointers the AICALC input fills, so Golden mode uses Golden's values.

## 3. The AICALC enemy row and Bronze Dice (enemy 195, em0C3)

A row is 164 bytes. Two 20-byte condition blocks at `+4` and `+24`: three u32 conditions each (`callback << 24 | argument`; callback 0 = false) followed by eight group bytes. `0x432a70` evaluates the three conditions of block 0 (then block 1) and takes the first group byte, in the priority all three, 1&2, 1&3, 2&3, 1, 2, 3, default, that is not 8 (8 = none). The group (0..2) names a 5-entry weighted list at `+0x2c + group * 40` (8 bytes per entry: weight u16, command u16, target u32). The callbacks 0..77 are identical in both games (same names, same code: MYHP = own HP percent at or below the argument, TURN_O = the actor's turn counter at or above the argument); Golden appends 78..82 (FRALLSP, ENALLHAVESKIL, MYBADOFF, MYNOBADOFF, AI) that no stage (a) row uses. The port runs the PS2 decision code over Golden's rows, so the evaluation is Golden's.

Bronze Dice, Golden row: conditions 0..2 are TURN_O(3) (`0x2c000003`), MYHP(30) (`0x0100001e`), MYHP(50) (`0x01000032`); block 0 group bytes `[8,8,8,8,2,2,1,8]`: turn >= 3 or HP <= 30% = group 2 (Last Resort 70%, 0x8002 30%), else HP <= 50% = group 1 (Last Resort 50%, 0x8002 50%); block 1 (any enemy-side ailment, ENBAD) group 2. Group 0 (0x8002 50%, Poisma 50%) is unreachable from the group bytes. PS2 row: MYHP(30) only, group 1 (Last Resort 90%) under it, nothing otherwise. So in Golden the boss-hub 7F Bronze Dice casts Last Resort 70% of its actions from its third turn on: a party that has no healing and is under-levelled is wiped by it (witness G17w9), as in the game.
