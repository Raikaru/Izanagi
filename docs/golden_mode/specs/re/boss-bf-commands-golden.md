# Golden boss battle scripts: the Golden-only battle commands they call (BTL_BOSS_*)

Status: swept over the eighteen `battle/boss/eNNN.bin` packs of Golden's `data.cpk` (script member `script/eNNN.bf`, every `COMM` word of every procedure; the owner's install, read
locally). The i386 handlers are those of `bf-handler-catalogue-i386.md` (RomWright decompiles of P4G.exe: 0x43bdb0, 0x43bd40, 0x43bdd0, 0x43b930, 0x43beb0, 0x43bf40, helpers 0x42eca0 and 0x40f710).

## 1. Which Golden-only commands (ids 8468..8485, the 18 entries Golden appends to the PS2's 276 AI-group commands) each boss script calls

| pack | procedures | command |
|---|---|---|
| e200 (Shadow Yosuke), e201 (Shadow Chie) | none | no Golden-only command (every command is below 8468: the PS2 table covers it) |
| **e202 (Shadow Yukiko)** | `BTL_BOSS_202_ACTSTART` (word 300) | **8477** |
| e203, e204, e205, e207, e208, e209, e20a, e20c, e20d, e214, e215 | none | none |
| e206 | `BTL_BOSS_206_ENCOUNT`, `riseInfo` | 8482, 8483 |
| e20b | `BTL_BOSS_20B_TRANSAFTER`, `BTL_BOSS_20B_ACTEND` | 8482, 8483 |
| e216 | `BTL_BOSS_216_BTLSTART`, `BTL_BOSS_216_ACTSTART` | 8480, 8475 |
| e217 | `BTL_BOSS_20D_BTLSTART`, `BTL_BOSS_20D_ENCOUNT`, `BTL_BOSS_217_BTLEND` | 8478 |

So the three castle bosses of stage (a) need exactly one command that was missing, **8477**. (8476 has no handler in the table; the others, 8475, 8478, 8480, 8482, 8483, belong to later dungeons.)

## 2. BF 8477 (0x211D, 0 arguments, i386 0x43bdb0)

`return *(*DAT_00ddc024 + 8) == 0` and no BF result is written. `DAT_00ddc024` is the camera player's work (its first dword points to the head record of the camera list; the
battle camera update 0x471b20 / 0x4826f0 / 0x483000 clear the battle block's "camera sequence running" bit (+0xA9A bit 0) exactly when that record's second dword is 0, and set it
when a clip starts). The handler returns 1 (the script continues) when no clip plays and 0 (the BF native convention for "yield": the command is run again on the next step) while one does.
In `BTL_BOSS_202_ACTSTART` it follows the AI queries 8263 and 8228 (word 300) and waits for the boss's act-start camera cut to end before the following presentation commands run.

Port: a boss script (`BTL_BOSS_*`) runs in the PS2 script interpreter (`overrides/0029ad40.c`), which consults its original command table and then the Golden-only table of `golden_bf_field.c`: 8477 (group 2, index 285, past the PS2's 276) is a row there (`cmd_boss_camera_wait`: no arguments, continue, no BF result; witnessed: without the row the Shadow Yukiko fight stopped at frame 198800 of the stage (a) walk with "Golden BF command 8477 ... is not implemented: script BTL_BOSS_202_ACTSTART at word 300"). The AI VM path also knows the command (`p4_golden_ai_execute` 8477 in golden_ai.c reads `P4GoldenAiBattle.camera_clip` and sets `P4GoldenAiResult.wait`; the wide VM turns `wait` into a yield; the native owner golden_vm_native.c runs it without a roster refresh), for an AI script that calls it. The port plays no Golden camera clip, so `camera_clip` is always 0 and the command always continues: registered deviation (`golden-stage-a-deviations.md`). Test: `golden_bf_field_test` (registered, no arguments, continues), `golden_ai_test` (arity 0, continue / yield / result untouched through a real COMM), `golden_bf_tables_test` (the command is in the table).
yield; the native owner (golden_vm_native.c `golden`, `p4_golden_ai_native_camera_view`) runs it without a roster refresh or an acting action (a boss script's work block has no AI
actor) and does not touch the BF result fields. The port plays no Golden camera clip, so `camera_clip` is always 0 and the command always continues: registered deviation
(`golden-stage-a-deviations.md`). Test: `golden_ai_test` (arity 0, continue / yield / result untouched through a real COMM), `golden_bf_tables_test` (the command is in the table).

## 3. Still unimplemented (not reached by the stage (a) bosses)

8475 (e216), 8478 (e217), 8480 (e216), 8482 / 8483 (e206, e20b): structure in `bf-handler-catalogue-i386.md`; they call Golden's unit presentation functions (0x489590, 0x48d500, 0x48d6a0,
0x489830) that have no counterpart in the port yet.
