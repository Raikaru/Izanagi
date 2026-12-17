# Native battle simulator

The battle simulator runs the game's native battle code for testing; it is not a
mod or a replacement for playing the game. Its results are not, by themselves,
proof of PlayStation 2 behavior or of compatibility across every encounter.

## Test a mod

Use [`p4mod test --scenario battle`](../modding/p4mod.md#battle) to run a mod
against a chosen formation and a copy of your own save. The guide explains the
save and disc requirements, party policies, battle plans, and result files. The
source save is not opened for writing. Do not publish saves or game data with a
bug report.

## Coordinator and worker

`tools/battle_sim.py` coordinates scenario batches and invokes a native player
worker. It compiles the scenario and save into a bounded binary entry rather than
accepting arbitrary guest-memory writes. The worker writes a JSON result and a
JSONL trace to separate output files. Outcomes distinguish a victory, defeat,
escape, scripted conclusion, limits, and errors; reaching a limit is not a win.
Run `python3 tools/battle_sim.py --help` for the coordinator's options.

The native simulator and party policies are implemented in Zig and retain the
game's C ABI. Zig safety failures print a diagnostic and abort; they are not
recorded as successful outcomes. The Python coordinator schedules workers and
records evidence; it does not resolve combat. The separate Linux fork-search
tool `tools/battle_tas.py` remains Python.

## Expert candidate policy

Policy 9 (`{"kind":"expert","version":1}`) is a study candidate, not a human
benchmark. It scores only a copied observation of the party, visible enemy status
and buffs, the native legal menus and targets, owned Personas and remembered hit
outcomes; it keeps no enemy HP, nonpublic status bits, hidden affinities or RNG.
Its priorities are emergency recovery, Guard on a fresh visible charge, removal of
a visible party debuff, an observed weakness, then the strategic (policy 8)
scoring. A scenario's optional `is_boss` flag pins encounter context a player knows
from presentation. `options.trace_decisions` records the observation and selected
candidate for policies 8 and 9, and a scripted `opening` hands the named policy
control after fixed `battleturn:` commands, so a witness can assert a decision
state. The tests under `tests/battle_expert_*` check the scorer, its Zig/C-reference
parity, the observation boundary and such witnesses.

## Veteran candidate policy

Policy 10 (`{"kind":"veteran","version":1}`) is a study candidate that plays a turn the way an experienced player would, still from the
copied observation only. It is not a human benchmark and a simulator win rate does not establish human expertise. Its inputs are the party's
HP, SP, ailments and buff ranks; the enemies' KO, Down and Technical icons, buff ranks and visible Charge; the Persona menu (stats, skills and
the affinity panel of each stocked Persona); and outcomes it has watched (WEAK, absorbed or nulled hits, which enemy healed, what each heal
restored, the elements of the moves enemies used, how hard hits and charged bursts landed on each member). In a boss encounter (`is_boss`) it
also reads a small guide table (the elements a boss and its adds use, an add that heals, an add's weakness) written from published walkthroughs;
what the policy has seen overrides it. It reads no enemy HP, hidden affinity, script or random state. Its turn: revive a fallen ally, heal by a
threshold learned from the hits it has seen, Guard only when a visible Charge would hurt that member, open a long fight with the defense debuff,
attack a weakness only on an enemy that is not already down (and the one that completes an All-Out), kill an enemy seen healing first, keep
SP for heals and drink an SP restorer when it is low, and change Persona (a free action) when the Persona menu shows a stocked Persona that
resists the elements the enemies use. `options.trace_decisions` records, for every decision, the visible state, the candidates, the winner, the
runner-up's score and a reason. `tests/battle_veteran_test.c` holds scripted scenarios from expert advice.

Against a boss the guide calls armoured (the Avenger Knight: physical skills barely scratch him) a skill of the resisted element is rated as a poor
attack while any other attack exists, and what one skill of an element was watched to do is expected of the next skill of that element (a physical hit
that did 3 is not retried with another physical skill). Before this the policy spent about four actions a fight probing physical skills on the Knight.

`options.first_attempt: true` (entry flag 128, veteran only) removes the guide table and the party guide: the policy then plays as a first-time player who
has read no walkthrough. It still sees the Status-menu affinities, the Charge icons and every hit it has watched, and learns who heals, what each element
did and how hard each hit landed as the fight goes; which add to kill first, which element a boss answers to and which member is Fire-weak are known only
once they have been seen. It brackets a first attempt from below the way the default veteran (guide in play) is the player who already knows the boss.

Every party policy (5-10) now moves the target cursor to the target it chose. Before this, only the selection's remembered key was set, which the
menu honours only when the target list is rebuilt afterwards; in traces about a third of single-target ally commands (heals, buffs) and, in fights
with more than one enemy, about half of the enemy-targeted ones landed on another unit. `options.legacy_target: true` (entry flag 64) keeps the old
behaviour byte for byte, to regenerate cells measured before the fix.

CMake remains the authoritative release build; `zig build` is experimental.
Compare paired batches of the same existing scenarios and source baseline with
`python tools/battle_sim_compare.py /private/c-batch /private/zig-batch`.
ENTRY, result and trace bytes must match for every seed; errors, limits, retries,
missing cases and JSON whitespace differences fail. Executable identities are
retained, not substituted for outcome evidence. Historical receipts do not by
themselves qualify the Zig port.

The worker uses the native party, enemy, AI, damage and random-number code.
Renderless mode removes the graphics device but still runs CPU-side game draw,
effect, motion and script work. Its supported virtual presentation is 4:3 at
640×448; it does not produce an image or support pixel readback. A rendered
comparison and a real-game comparison exercise different behavior and must not
be inferred from a renderless result.

The worker's entry, result and trace formats are implementation interfaces;
normal mod testing should use `p4mod` instead of constructing binary entries by
hand. The coordinator's inputs and output identities are retained with its
reports. Tests that need a game disc, save or external reference require the
user to supply those files; they are not distributed with Izanagi.
