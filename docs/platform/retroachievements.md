# RetroAchievements (Casual mode)

[Platform index](../platform.md) · [Settings](settings.md) · [Diagnostics and privacy](diagnostics.md#privacy) · [64-bit guest memory](../port64.md)

The port can report achievements to [RetroAchievements](https://retroachievements.org) (RA) while you play the PS2 game. It uses RA's own set for the PS2
game as it is, **Shin Megami Tensei: Persona 4** (RA game 3030, with its subsets, for example "[Subset - Izanagi Only]"), through RA's open-source client library
[rcheevos](https://github.com/RetroAchievements/rcheevos) (`rc_client`, MIT, vendored in `third_party/rcheevos`).

It is **off by default**, **Casual mode only**, and refuses to run when anything could have changed the game (below).

## RetroAchievements' policy

On 2026-12-06 RetroAchievements opened Casual mode to recompilation and decompilation ports without an approval process
([forum announcement](https://retroachievements.org/forums/topic/38675?comment=453458)). The rules, as that announcement states them
(quoted from the coverage of [checkpointretro.org](https://checkpointretro.org/en/news/retroachievements-recomp-casual-mode) and
[pantspantsrevolution.com](https://pantspantsrevolution.com/retroachievements-now-lets-recomp-and-decomp-pc-ports-unlock/), because the forum itself sits behind
a bot check):

> "Casual mode only. Please do not submit hardcore unlocks. Use our existing set for the original game as-is. Send a clear, unique, and identifiable
> User-Agent header in your network requests"

RA's Hardcore policy for native ports is "currently evolving". This port therefore:

- never enables Hardcore: `rc_client_set_hardcore_enabled(0)` is the first call after the client is created and is repeated after every login and every game
  load (`P4RaStats.hardcore` is asserted 0 by `tests/ra_test.c`; the `startsession` and `awardachievement` requests carry `h=0`);
- uses only the set RA publishes for the PS2 game: no PC-specific achievements, no edited conditions;
- identifies itself in every request with `User-Agent: Izanagi/<release> (<Windows|Linux|macOS>) rcheevos/<version>`, for example
  `Izanagi/0.1.5 (Windows) rcheevos/12.5`.

## Turning it on

1. Make sure no mod or pack is enabled (Hard mode, Challenge, Randomizer, QoL ... are mods) and the game mode is the plain PS2 one.
2. Run `p4pc --ra-login` (Windows: `p4pc64w.exe --ra-login | more` from a terminal, which makes the shell wait for the windowed program; started with a double click it
   opens a console of its own and waits for Enter at the end). It asks for your RA user name and password, logs in
   once, and stores `[retroachievements] user`, `token` and `enabled = 1` in `p4pc.ini`. **The password is sent once to retroachievements.org and is never
   stored or printed.** The token is RA's long-lived connect token: it acts as your login, so do not share `p4pc.ini` (the generic settings getters and
   the logs show it as `[redacted]`, like the Golden audio key).
3. Start the game as usual. The log (`p4pc.log`) says `p4ra: on, Casual mode, user ...`, a plate on the screen names the game and your progress, and an
   unlock shows a plate with ACHIEVEMENT UNLOCKED, its points and its title for five seconds, over menus, battles and events.

Turn it off with `[retroachievements] enabled = 0` or `P4PC_RA=0`.

| Setting | Meaning |
|---|---|
| `retroachievements.enabled` / `P4PC_RA` | `0` (default) or `1` |
| `retroachievements.user` | your RA user name (written by `--ra-login`) |
| `retroachievements.token` | the connect token (written by `--ra-login`; redacted by `p4cfg_get`, read only by `p4cfg_ra_token`) |

## When it refuses

`src/platform/ra/p4ra_gate.c` decides once at startup (a host test covers every row). RA stays off, with one log line, when:

| Condition | Why |
|---|---|
| `enabled` is 0 | the default: nothing runs, nothing is created, nothing connects |
| not a player run (a test, gate, capture, lockstep or harness switch in the environment, a run started with an executable path, the battle simulator) | those runs must stay bit-identical and offline |
| `[game] mode` is not `ps2` (Golden mode) | RA's set is for the original PS2 game |
| any mod staged (`p4_mods_count() != 0`) | mods, including the bundled Hard mode, Challenge and Randomizer, change the game; the rule is strict because no mod can be proven harmless |
| any engine pack staged (`p4_packs_count() != 0`) | the same |
| scripted input, a mod-witness run | not a person playing |
| the platform has no transport yet (Android, iOS: see below) | |
| no user or token stored, or no disc path | run `--ra-login` |

## How the set reads the game

RA sets are conditions on the PS2's EE RAM, addressed as the PS2 does (rcheevos' PS2 map: System RAM `0x00100000..0x01FFFFFF`, Kernel RAM
`0x00000000..0x000FFFFF`, scratchpad `0x02000000..0x02003FFF`). The port needs **no translation table** for System RAM: the 64-bit guest block *is* that
RAM ([port64.md](../port64.md)). Retail-addressed globals (`D_xxxxxxxx`, `iGpxxxxxxxx`, RenderWare's `ourGlobals`) are accessed as `*(T *)p4_g2h(addr)`
in the rewritten game, game records keep their 32-bit layouts (pointers are guest `u32`), and `src/platform/state_dump.c` already dumps the same
`0x00100000..0x02000000` range for the RAM comparisons. The read callback is a bounds check and a `memcpy` of `P4_G2H(address)`; it never writes, allocates
or touches anything else, and exists only while RA runs.

What the view does **not** represent is refused, not guessed: a read in the kernel area, the scratchpad or past the top of RAM returns 0 bytes (rcheevos then
treats that value as invalid, so no achievement can fire from invented data), is counted in `P4RaStats.unmapped_reads` and its first 16 distinct addresses are
logged once (`p4ra: unmapped read 0x... size N`).

Where the view can differ from retail RAM, and what covers it:

- *Port-owned state* (sound, disc, pad and memory-card host state, the 32 MB above `0x02000000`) is outside the RA map.
- *Delta time* (`video.framerate` above 30, [delta_time.md](delta_time.md)) moves continuous float state between ticks. RA is evaluated on **tick updates only**, where
  the guest is the PS2's at 30 Hz; sets read flags, counters and battle state, not mid-tick positions.
- *Pointer chains* (RA's indirect reads) are right only if heap addresses equal retail's; `tools/ra_memrefs.py` lists every indirect read of a set and
  `tools/ra_compare.py` compares pointer and pointee against a retail RAM dump.
- The retail-comparison tools (lockstep page witnesses, `tools/ram_diff.py`, the mipsdiff/ovdiff replays) are what keep the RAM identical to the PS2's.

### Checking a set against the port

The set's logic is RA's data (it needs an RA account to download: `dorequest.php?r=achievementsets`). With a saved copy of that JSON:

- `python tools/ra_memrefs.py set.json` lists every memory read (address, size, indirect) of every achievement and leaderboard, classifies each as
  System RAM / kernel / scratchpad / out of range / indirect, and exits 1 if any is not plain System RAM.
- `python tools/ra_compare.py addresses.txt port-ram.bin retail-ram.bin` reads each of those addresses from a port RAM dump (`P4PC_DUMP_RAM`) and a retail
  dump (PCSX2 hook) taken at the same game state, prints equal/different with the decomp symbol names, and exits 1 on any difference.

## When it evaluates

PCSX2 calls `rc_client_do_frame` once per vsync (60 a second) while the game updates every second vsync. Hit counts and "for N frames" conditions are written
against that cadence, so the port evaluates the set **twice per PS2 tick**, after the update has finished, from `p4dt_end_update` (`src/platform/dt.c`, which `kwlnMainLoop` calls after every
update; port code, so the decomp mirror and its contracts are untouched; `p4_dt_ticks` says whether the update crossed a tick). A sub-tick update of the 60 to 144 fps
mode runs `rc_client_idle` instead. When the game quits, requests still in flight (an unlock earned in the last second) get up to four seconds to be answered. With RA off, `p4_ra_active` is 0 and the loop does nothing extra.

## Game identification

`rc_client_begin_identify_and_load_game(RC_CONSOLE_PLAYSTATION_2, <your disc image>)`: rcheevos' PS2 hash is the MD5 of the boot file's name from `SYSTEM.CNF`
(`SLUS_217.82`) followed by that file's bytes, read from your `.iso` by rcheevos' own disc reader. The hash is the same one an emulator computes, so RA's
server identifies the game and sends its set. A disc RA does not know simply loads no set (a notice says so).

## Network, threads and failures

All RA traffic is `POST https://retroachievements.org/dorequest.php` (rcheevos builds the requests). `src/platform/ra/p4ra_net.c` carries them on **one worker
thread**: WinHTTP on Windows (loaded from the system folder when the first request is made; no library is linked), the system `curl` on Linux and macOS
(started without a shell, a clean environment, the request body on its standard input so a password or token never appears in a process list). Answers are
handed back on the game thread, so rcheevos runs on one thread only (it is built with `RC_NO_THREADS`) and a slow network never stalls a frame.
When there is no connection, RA stays idle for that run; an unlock earned while the connection drops is retried by rcheevos and a notice says so.

## Android

Not yet. The C code is portable, but Android has no transport (`p4ra_net.c` fails every request there, and the gate says so); the launcher needs a login dialog and
a request bridge through `HttpURLConnection`, and the proof needs the phone. Until then the toggle does nothing on Android.

## Privacy

RetroAchievements is the second thing that can connect (after the [update check](diagnostics.md#update-check)) and only when you turn it on and log in: it sends RA what
RA's protocol carries (your user name and token, the game's hash, which achievements you earned, a periodic "playing" ping) and the User-Agent above. Nothing else.

## Tests

`ra_test` (`tests/ra_test.c`, `ctest -R '^ra$'`): the real rcheevos, the real guest block, a fake server and a synthetic ISO9660 disc. It checks the User-Agent on
every request, `h=0` on `startsession` and `awardachievement`, Casual mode after create, login, load and a forced `rc_client_set_hardcore_enabled(1)`, the disc hash
against a value computed outside the program, byte, word and 120-hit conditions on System RAM addresses (a 120-hit condition triggers on the 60th tick), the refusal of
kernel, scratchpad and past-the-top reads, no evaluation on a sub-tick update, a wrong password and a right one (neither is logged), every row of the gate, and
the toast text and its five seconds.
