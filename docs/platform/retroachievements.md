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

The easiest way is the game's own Config: **Config > RETROACHIEVEMENTS** ([below](#in-the-games-config)); it works with a controller alone, and no terminal is needed. The command line way:

1. Make sure no gameplay-changing mod or pack is enabled (Hard mode, Challenge, Randomizer, QoL ... are mods; a purely cosmetic one is fine, see [mods and packs](#mods-and-packs)) and the game mode is the plain PS2 one.
2. Run `p4pc --ra-login` (Windows: `p4pc64w.exe --ra-login | more` from a terminal, which makes the shell wait for the windowed program; started with a double click it
   opens a console of its own and waits for Enter at the end). It asks for your RA user name and password, logs in
   once, and stores `[retroachievements] user`, `token` and `enabled = 1` in `p4pc.ini`. **The password is sent once to retroachievements.org and is never
   stored or printed.** The token is RA's long-lived connect token: it acts as your login, so do not share `p4pc.ini` (the generic settings getters and
   the logs show it as `[redacted]`, like the Golden audio key).
3. Start the game as usual. The log (`p4pc.log`) says `p4ra: on, Casual mode, user ...`, a plate on the screen names the game and your progress, and an
   unlock shows a plate with RETROACHIEVEMENT UNLOCKED, its points and its title for five seconds, over menus, battles and events ([on screen](#on-screen)).

Turn it off with `[retroachievements] enabled = 0` or `P4PC_RA=0`.

| Setting | Meaning |
|---|---|
| `retroachievements.enabled` / `P4PC_RA` | `0` (default) or `1` |
| `retroachievements.user` | your RA user name (written by `--ra-login`) |
| `retroachievements.token` | the connect token (written by `--ra-login`; redacted by `p4cfg_get`, read only by `p4cfg_ra_token`) |

## In the game's Config

**Config > RETROACHIEVEMENTS** (a player run; the row is there even while RetroAchievements is off, so you can see why) is a page of the game's own Config, drawn and navigated like the other pages, with the controller alone:

| Row | What it does |
|---|---|
| Status | Off / Off in Hard mode (or Golden mode, or "while mods are on", or in test runs: the help line has the full reason) / Signed out / Sign-in failed (the help line says why) / Signing in / Signed in / Loading the set / Active ("N of M achievements unlocked, P of Q points (casual)" in the help line) / No set for this copy |
| Mode | "Casual only": achievements are Casual, Hardcore is never used |
| RetroAchievements | the on/off switch (`[retroachievements] enabled`); takes effect at once, no restart |
| User name, Password | open a small typing page; see below. The user name is kept in the settings file with the token; the password is never kept |
| Sign In | signs in with the typed user name and password, turns RetroAchievements on and loads the game's set. Disabled until both are typed |
| Signed in as <user>, Sign Out | when signed in: the account, and a Sign Out that forgets the stored token and user name on this device |
| Achievements | the list of every achievement of the set by group: **Almost There**, **Locked**, **Unlocked** (and **Unsupported**: an achievement that reads memory the port does not represent, for example the kernel area, is switched off by rcheevos), each with title, points, progress (for a measured one) and description, paged like any long text |
| Powered by RetroAchievements / retroachievements.org | the credit; the help line is "Powered by RetroAchievements (retroachievements.org)" |

**Typing with a controller.** The typing page has the text so far (the password as stars), **Characters** (Left/Right: a-z, A-Z, 0-9, symbols), **Pick** (Left/Right: the character), **Add character**,
**Delete last character**, **Clear** and **Done**. It is slow on purpose (no keyboard needed); a real password is typed once, because the stored token signs you in from then on. The password lives in memory
for the one sign-in request: it is wiped right after Sign In is pressed (whatever the answer) and when the page closes, shown only as stars, never written to the settings file or the log.
Keyboard typing is not wired into the page.

The token that Sign In stores is the same private token `--ra-login` stores (`[retroachievements] token`), redacted in the generic getters and the logs.

## When it refuses

`src/platform/ra/p4ra_gate.c` decides once at startup (a host test covers every row). RA stays off, with one log line, when:

| Condition | Why |
|---|---|
| `enabled` is 0 | the default: nothing runs, nothing is created, nothing connects |
| not a player run (a test, gate, capture, lockstep or harness switch in the environment, a run started with an executable path, the battle simulator) | those runs must stay bit-identical and offline |
| `[game] mode` is not `ps2` (Golden mode) | RA's set is for the original PS2 game |
| the bundled Hard mode (`p4pc.hardmode`) is staged | it changes the game; the log and the status line say "Hard mode" |
| any other mod or engine pack staged that is not cosmetic only ([below](#mods-and-packs)) | mods, including the bundled Challenge and Randomizer, change the game |
| scripted input, a mod-witness run | not a person playing |
| the platform has no transport yet (iOS) | |
| no disc path | the player's disc image is `P4PC_ISO` / `[game] iso` |
| no user or token stored | not a refusal: RetroAchievements starts signed out and waits for Sign In in Config (or `--ra-login`) |

## Mods and packs

A staged mod or engine pack blocks RetroAchievements unless the port's own capability data says it can only change how the game looks. Every package carries the capability
claims its handlers reported while it was admitted (`p4_package_provider_claims`, `include/p4pc/packages.h`: raw files, Luau script, semantic, tables, native, and cosmetic).
**A package is cosmetic only when it has a cosmetic claim and none of the others**; `src/platform/ra/p4ra_gate.c` (`p4ra_gate_claims_cosmetic_only`, covered by `ra_test`) is
the one place that decides. So:

- a mod that only adds models, textures or effects through the cosmetic handlers does not block, and the log says `p4ra: N cosmetic-only packages do not block RetroAchievements`;
- anything with a script, a raw file replacement, a table or semantic edit, or a native gameplay claim blocks, and so does a package with no claim at all (nothing proves it harmless);
- Hard mode is a mod like the others and is named in the reason (log line);
- settings are not mods: the display options (video size, fit, framerate, renderer choices, audio, controls) never block, they do not change what the game's rules read.

## How the set reads the game

RA sets are conditions on the PS2's EE RAM, addressed as the PS2 does (rcheevos' PS2 map: System RAM `0x00100000..0x01FFFFFF`, Kernel RAM
`0x00000000..0x000FFFFF`, scratchpad `0x02000000..0x02003FFF`). The port needs **no translation table** for System RAM: the 64-bit guest block *is* that
RAM ([port64.md](../port64.md)). Retail-addressed globals (`D_xxxxxxxx`, `iGpxxxxxxxx`, RenderWare's `ourGlobals`) are accessed as `*(T *)p4_g2h(addr)`
in the rewritten game, game records keep their 32-bit layouts (pointers are guest `u32`), and `src/platform/state_dump.c` already dumps the same
`0x00100000..0x02000000` range for the RAM comparisons. The read callback is a bounds check and a `memcpy` of `P4_G2H(address)` (`p4ra_mem_read`, `src/platform/ra/p4ra_mem.c`); it never writes, allocates
or touches anything else. [Recomp Achievements](recomp_achievements.md), RecompLauncher's own achievement system, reads the same RAM through the same function.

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
mode runs `rc_client_idle` instead. The same call (`p4_ra_after_update`) also drives Recomp Achievements' rules, with the same two evaluations per tick, when RecompLauncher started the game; `p4_ra_active` is 1 while either system runs, and RetroAchievements' own switch only governs RetroAchievements.

**Reset.** When the title screen task (`titleDrawProc`) appears again, the game went back to the title, which is the closest thing the port has to the console's reset button:
`rc_client_reset` runs, so half-done hit counts and "for N frames" conditions start again (looked at twice a second of game time; the first sighting at boot resets nothing).

**While the game does not update.** The input pump calls `p4_ra_idle_pump` on every pad read; when the game has not updated for a second (paused, stalled, a phone app in the background where the
thread still pumps events) it runs `rc_client_idle` once a second, so the sign-in, the queued unlocks and the session ping carry on. A running game never takes that path.

**Offline unlocks.** rcheevos keeps an unlock the server could not take (no connection, 502/503/504) and retries it itself: at once, then after 1, 2, 4 ... up to 120 seconds, on every
update or idle pass, with the seconds since the unlock. The popup is not delayed; a notice says "Offline: unlocks are sent later", and "Back online: unlocks sent" when the queue is empty.
`ra_test` proves it against a fake server that goes down and comes back (one award, `h=0`, sent once). The queue lives in memory: an unlock still waiting when the game exits while the
connection is down is lost (rcheevos has no persistent queue; the exit path gives requests in flight four seconds). When the game quits, requests still in flight (an unlock earned in the last second) get up to four seconds to be answered. With RA off, `p4_ra_active` is 0 and the loop does nothing extra.

## On screen

Every kind of rc_client event is drawn by the port's own overlay (the SCREEN context: the game's font calls over the status plate, over menus, battles and events) and labelled
RetroAchievements, so it cannot be taken for a game message. At most three of the overlay's four text lines per context are used. Colours: gold for unlocks, cyan for information, red for
errors, orange for offline and challenges.

| Event | What the player sees |
|---|---|
| signed in | "RETROACHIEVEMENTS / Signed in as <user>" for five seconds |
| sign-in failed | "RETROACHIEVEMENTS SIGN-IN FAILED" and why (wrong password, no connection) |
| sign in again | the stored token was refused (expired or revoked): "Sign in again: Config > RETROACHIEVEMENTS" |
| game ready | "N of M achievements unlocked (casual)" at the start of play ("No achievements yet" for an empty set) |
| game not found | "No achievement set for this copy", once per run, dim, three seconds; the rest stays silent |
| unlock | "RETROACHIEVEMENT UNLOCKED (points)" and the title, five seconds |
| set completed (game or subset) | "RETROACHIEVEMENTS: SET COMPLETED" and the title, bigger, eight seconds |
| progress ("12/30") | one small line, bottom right, "Title 12/30", until rcheevos' hide event (or five seconds) |
| challenge show / hide | one small line, bottom left, "CHALLENGE: title" (or "CHALLENGES: 2") while any challenge is under way |
| server error | "RETROACHIEVEMENTS ERROR" and what the server refused |
| offline / back online | "RETROACHIEVEMENTS OFFLINE: unlocks are sent later" / "ONLINE: unlocks sent" |

Toasts queue (twelve at most; a burst drops the newest, the log has every unlock). Badge and game icons are **not drawn**: the overlay has no network image, and downloading and decoding PNGs from
a server into a sprite is not cheap or small enough to carry here; rcheevos' badge URL travels with the notice (`P4RaNotice.image_url`) for a later step. The unlock sound is not played.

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

The same C code runs on Android (arm64), with the same Config page: **Config > RETROACHIEVEMENTS** is drawn by the game's own Config, so it is navigated with the touch pad's arrows and
buttons (or a gamepad) like the rest of Config; the user name and password are typed a character at a time the same way. There is no separate launcher dialog.

- *Transport.* The request goes out through the app: the game's network thread attaches to the VM (`SDL_GetAndroidJNIEnv`) and calls `org.p4pc.game.P4Activity.raRequest` (found through the activity object, because a
  native thread's `FindClass` cannot see app classes), which runs `RaHttp.request` (`android/app/src/main/java/org/p4pc/game/RaHttp.java`: `HttpURLConnection`, https only, the system's certificate store, no
  redirects, ten seconds to connect and thirty to answer, the game's User-Agent). The answer is the HTTP status as four big-endian bytes followed by the body (error bodies too), or nothing. Nothing in it
  logs a URL, a body or the agent. `INTERNET` is the one permission the app already has; RetroAchievements is the second thing that connects, only when the player turned it on.
- *The disc.* Android hands the disc over as an open descriptor (`P4PC_ISO=fd:N`, `p4_os_fopen_rb`). rcheevos' default reader would `fopen` that text, so for an `fd:` path the core installs a reader that opens
  it with `p4_os_fopen_rb` (the rest of rcheevos' reader is unchanged); `ra_test` proves the same hash and set come out of `fd:N`.
- *Tests.* `tests/RaHttpTest.java` (run by `tests/android_pad_layout_test.py` with a host JDK: a local server, the POST, the User-Agent, the status and body, 404/503/302, the size and scheme refusals) and `ra_test`'s fd case.
  The phone proof (the real transport to retroachievements.org from the S20+) is described in the entry's acceptance text.

## Privacy

RetroAchievements is the second thing that can connect (after the [update check](diagnostics.md#update-check)) and only when you turn it on and log in: it sends RA what
RA's protocol carries (your user name and token, the game's hash, which achievements you earned, a periodic "playing" ping) and the User-Agent above. Nothing else.

## Tests

`ra_test` (`tests/ra_test.c`, `ctest -R '^ra$'`): the real rcheevos, the real guest block, a fake server and a synthetic ISO9660 disc. It checks the User-Agent on
every request, `h=0` on `startsession` and `awardachievement`, Casual mode after create, login, load and a forced `rc_client_set_hardcore_enabled(1)`, the disc hash
against a value computed outside the program, byte, word and 120-hit conditions on System RAM addresses (a 120-hit condition triggers on the 60th tick), the refusal of
kernel, scratchpad and past-the-top reads, no evaluation on a sub-tick update, a wrong password and a right one (neither is logged), every row of the gate, and
the toast text and its five seconds, every event kind of the table above reaching the sink (sign-in failed, sign in again, game ready, game not found once, unlock, completed, progress
show/hide through rcheevos' own timer on a fake clock, challenge show/hide, server error, offline, online), the offline queue (one `awardachievement` with `h=0`, sent once after the server is back), `rc_client_reset`
making a 60-tick hit count start again, the achievement list grouped as Locked / Unlocked / Unsupported (an achievement that reads the kernel area is switched off by rcheevos itself), the status values, and the
cosmetic-only classification of package claims.

`ra_page_test` (`tests/ra_page_test.c`, `ctest -R '^ra_page$'`): the Config page through the provider callbacks the native Config calls, against a stand-in for the controls: signed out (the boxes,
Sign In disabled until both are typed, the Casual line, the credit), typing with Left/Right and Add exactly as a controller types, the password shown only as stars, handed to the sign-in call once and wiped right after
it and when the page closes, every state's status text (off, refused with a reason, signed out, sign-in failed, signing in, loading, signed in, active, no set), the switch, Sign Out, and the achievements page
by group in the order Almost There, Locked, Unlocked folded to the game's glyphs. Every string the page gives the native layer is printable ASCII within the layer's bounds.
