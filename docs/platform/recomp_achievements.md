# Recomp Achievements (RecompLauncher)

[Platform index](../platform.md) · [RetroAchievements](retroachievements.md) · [Packaging: RecompLauncher](packaging.md#recomplauncher) · [64-bit guest memory](../port64.md)

[Recomp Achievements](https://github.com/elripalda/RecompAchievements) is [RecompLauncher](https://recomplauncher.com/)'s own achievement system: unlock popups in the launcher, Beaten and Mastered games, Ranked points and
leaderboards, a "Now playing" line on the player's profile. The game reports to it with a small C library (`rl-achievements`, vendored in `third_party/rl_achievements`); the launcher does
everything the player sees. The port uses it in its **memory rules** form: a list of conditions on the PS2's RAM, checked every frame, the same addresses RetroAchievements and the emulators use.

It has **no setting and no account in the game**. It runs only when RecompLauncher started the game (the launcher hands the game a private channel in `RL_SESSION`); started any other way
the library connects to nothing, reads nothing, sends nothing and the game runs as before.

## Licence

The library is under the **Recomp Achievements License 1.0** ([third_party/rl_achievements/LICENSE](../../third_party/rl_achievements/LICENSE), also [third_party/licenses/RecompAchievements-License-1.0.txt](../../third_party/licenses/RecompAchievements-License-1.0.txt)):
free for any game (the game's licence stays MIT), on condition that the licence and the third-party notices stay with the library's source and that the game does not use the library's names beyond saying it supports Recomp Achievements.
The permission does not cover launchers: the port is a game, not a launcher, and uses the library only to report to RecompLauncher. rcheevos and cJSON, which the library includes, are MIT.
The list of rules for this game is **not** the RetroAchievements set: Recomp Achievements' lists are written for it, never copied from another service.

## How it talks to the launcher

- RecompLauncher starts the game with `RL_SESSION` naming a pipe or socket on this machine: a named pipe (`\\.\pipe\RecompLauncher-<session>`) on Windows, a Unix socket on Linux and macOS, `tcp:<port>:<key>` on
  Android (the launcher's app passes it as an intent extra; the library reads it through SDL's activity). One JSON object per line goes each way; nothing leaves the machine.
- The game says `hello` (console `ps2`, that it has memory, the game id `izanagi` as listed on recomplauncher.com, and the release without its leading `v`); the launcher answers with the list of rules for that game and
  release (hosted by RecompLauncher, so a fixed rule reaches players without a new release: on a release the list was not checked against, the launcher sends none and the game just runs).
- The library checks each rule on RAM and reports `unlock`, `progress`, leaderboard starts and results and the rich presence text; the launcher shows the popup, saves, syncs and decides what counts as Ranked
  (an unlock during a live session, on the player's own save; unlocks right after a save load, or from a copied save, count as Casual).
- Connection lost: the library looks for the launcher again every two seconds; unlocks wait in a queue and go out, in order, when it is back. Writes never wait, so the game never stalls on the launcher.

## What the port adds

`src/platform/ra/p4rl.c` is the whole integration (about 130 lines); the rest is shared with [RetroAchievements](retroachievements.md):

| | |
|---|---|
| **One memory reader** | `p4ra_mem_read` (`src/platform/ra/p4ra_mem.c`): System RAM `0x00100000..0x01FFFFFF`, a bounds check and a `memcpy` of the guest block. RetroAchievements' client and Recomp Achievements' rules both read through it. The kernel area, the scratchpad and anything past the top return 0 bytes and are counted (`P4RlStats.unmapped_reads`, the first 16 addresses logged as `p4rl: unmapped read ...`). |
| **One call per update** | `p4_ra_after_update` (`src/platform/ra/p4ra.c`, called from `p4dt_end_update`) drives both systems: `P4RA_TICK_EVALUATIONS` (2) evaluations per PS2 tick, the cadence of an emulator's per-vsync call; a sub-tick update of the 60 to 144 fps mode evaluates nothing. `p4_ra_active` is 1 while either system runs. |
| **One gate** | The same rules as RetroAchievements (`p4ra_gate_reason`): a player run only (no test, capture, lockstep or harness switch), plain PS2 mode (not Golden), no Hard mode, no gameplay-changing mod or engine pack (a package whose capability claims say cosmetic only is allowed), no scripted or mod-witness run. Anything else: the library is **never started**, so the launcher never hears from the process and nothing is read; with a launcher present the log says `p4rl: Recomp Achievements is not started (it follows the same rules as RetroAchievements): <reason>`. RetroAchievements' own switch (`[retroachievements] enabled`), sign-in and disc are not part of it. |
| **Saves** | When the game reads a whole save from the memory card (`func_00431f28`, a full slot image of the exact size), the memory card layer calls `p4pc_save_loaded_hook` and the port tells the launcher `save_loaded`. |
| **Shutdown** | `atexit` ends the session (the last messages get up to 250 ms to go out). |

Not used: native and event achievements (the game has none of its own to report), `rl_ach_casual` (the things that would call for it, cheats, debug menus and save states, make the run a test or mod run, which the gate already
refuses), and the library's own RetroAchievements half (`rl_ra.c` is compiled in its no-op form: RetroAchievements is the port's own client in `src/platform/ra`, one RA client only).

The two systems stay separate, as the library requires: RetroAchievements unlocks go straight to retroachievements.org and never reach RecompLauncher; Recomp Achievements unlocks go only to the launcher.

## Writing and testing a list

A list is a JSON file of rcheevos condition strings (format: [docs/SPEC.md](https://github.com/elripalda/RecompAchievements/blob/main/docs/SPEC.md) in the library's repository), for example:

```json
{ "format": 1, "game": "izanagi", "source": "memory", "console": "ps2", "versions": ">=0.1.5",
  "achievements": [ { "id": 1, "title": "Example", "description": "An illustration: the byte at 0x00200000 is 3", "points": 5, "trigger": "0xH00200000=3" } ] }
```

Addresses are PS2 EE addresses in the RetroAchievements map: System RAM `0x00100000..0x01FFFFFF`; the retail globals of the decompilation (`D_xxxxxxxx`) are the same numbers. A rule on the kernel area or the
scratchpad can never read anything here: the library switches it off and reports it `broken` (see the patch below).

**Without a launcher**: `RL_ACH_TEST=<list.json>` (and optionally `RL_ACH_TEST_LOG=<file>`) in the environment of a normal player run turns on the library's Test Mode: every unlock, event, leaderboard entry and save
load is written to the console and to `rl_achievements_test.log` with the achievement's title, and a rule that does not parse or reads memory the port does not have is marked `PROBLEM`. Test Mode runs only when
the game was not started by RecompLauncher and does nothing unless the variable is set. The gate above still applies, so Test Mode also needs a plain run without mods.

The list itself is published by the game's developer in the RecompLauncher developer hub; this repository carries none, and the port needs no change when a list is fixed.

## The vendored library

`third_party/rl_achievements/` holds the library's core from [elripalda/RecompAchievements](https://github.com/elripalda/RecompAchievements) (commit `89f4c47bbf52bdb0e786273b970b51e8d3a5c075`, 2026-12-07,
library version 1.2, SDK format 1): `include/rl_achievements.h`, `include/rl_retroachievements.h`, `src/rl_achievements.c`, `src/rl_internal.h`, `src/rl_ra.c`, `cjson/` (cJSON 1.7.19, MIT) and the licence. It is built against the port's own
rcheevos 12.5.0 (`third_party/rcheevos`, the runtime part; no second copy of rcheevos is linked) with `RL_ACH_WITH_RA` undefined, so `rl_ra.c` is the library's no-op stub. Nothing else of the library (its CMake files, tests, samples, bridges,
HTTP code) is vendored.

**Two local changes**, in `src/rl_achievements.c` (marked `Izanagi patch`; the first is the validation below, the second maps the library's SDL2 Android names, which SDL3 does not have and the port's generator refuses as unplaced, to SDL3's `SDL_GetAndroidJNIEnv` / `SDL_GetAndroidActivity`): after a list is loaded, `rc_runtime_validate_addresses` asks the read function about every address the rules use, and a rule or leaderboard that
reads an address the console does not have is switched off and reported `broken`. The library documents the contract ("the read function returns 0 for an address the console does not have") and already handles the
resulting `ACHIEVEMENT_DISABLED` / `LBOARD_DISABLED` events, but nothing asked rcheevos to check the addresses, and `rc_runtime` ignores a short read (the value is 0), so a rule like `0xH00000100=0` on the kernel area would have fired from nothing.
`rl_ach_test` proves it (rules 2 and 7 of its list).

## Tests

`rl_ach_test` (`tests/rl_ach_test.c`, `ctest -R '^rl_ach$'`): the real library, the real rcheevos runtime, the real guest block and a fake launcher in the test (a named pipe on Windows; the Android-style `tcp:<port>:<key>` channel and a Unix
socket elsewhere), no network and no window. It checks: no launcher, no hello, no reads, no unlock; every refusal of the gate leaves the listening launcher unvisited; the hello (console, memory, game id, version without `v`); the list
(a byte rule fires once and only after it was false, an already unlocked rule stays quiet, a 30-hit rule fires on the 15th tick, a rule that does not parse and the two kernel-area rules are reported `broken` and never fire, a leaderboard
starts and submits 42, the rich presence says `Level 3`); a sub-tick update evaluates nothing; `save_loaded`; the memory viewer's `peek`; shutdown ends the session; and the shared reader's bounds (`p4ra_mem_read`).
