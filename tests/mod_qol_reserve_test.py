#!/usr/bin/env python3
"""RESERVE EXP pays after every won battle, whichever way the game gives the party its EXP (public issue 55).

Issue 55 (QoL RESERVE EXP "doesn't apply after every battle", Android, v0.1.8.2): the log showed 45 won battles, 15 with QOL_RESERVE lines and 30 without,
and the 30 were exactly the battles in which a party member levelled up (each of them showed the persona level-up window). The game's result task has two routes
(btlShuffleUpdateTask, 0021d4a0). Normally it calls btlXpAddPartyExp (0021ec40); when btlXpPrepareAwards flags a party member's level-up (0x10) it
instead creates the summary task (btlResultFriendPsUpdate, 002239a0), which adds the members' EXP itself and plays the level-up windows, and ends it with
btlResultSummaryStart (00224040). The mod hooked btlXpAddPartyExp only.

This test loads the real mods/p4pc.qol/main.luau whole in the Luau VM against the synthetic p4 of tests/mod_qol_budget_setup.luau, with RESERVE EXP on and
every other setting at its default, and plays both routes of one battle's result through the hooks the mod registered (tests/mod_qol_reserve_cases.luau).

    mod_qol_reserve_test.py -- [emulator] luau_script_runner
"""
from pathlib import Path
import sys
import tempfile
import subprocess

TESTS = Path(__file__).resolve().parent
sys.path.insert(0, str(TESTS))
import mod_qol_budget_test as budget  # noqa: E402  (its settings() reads mods/p4pc.qol/mod.ini)


def main(argv):
    runner = argv[argv.index("--") + 1:] if "--" in argv else argv
    if not runner:
        print(__doc__, file=sys.stderr)
        return 2
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        chunk = work / "reserve.luau"
        # every setting at its default, then RESERVE EXP on (the all-on scenario would also scale EXP, turn on BATTLE EXP, ...)
        chunk.write_text(budget.settings(False).replace('scenario = "defaults"', 'scenario = "reserve"')
                         + "settingValues.reserve_exp = true\n", encoding="utf-8", newline="\n")
        mark = work / "mark.luau"
        mark.write_text(budget.MARK, encoding="utf-8", newline="\n")
        command = [*runner, str(TESTS / "mod_qol_budget_setup.luau"), str(chunk), str(budget.MOD / "main.luau"), str(mark),
                   str(TESTS / "mod_qol_reserve_cases.luau")]
        result = subprocess.run(command, capture_output=True, text=True, timeout=300)
    assert result.returncode == 0, f"runner failed ({result.returncode}): {result.stderr}{result.stdout[-2500:]}"
    lines = result.stdout.splitlines()
    failed = [line for line in lines if line.startswith("FAILED")]
    assert not failed, "\n".join(failed[:20])
    assert "QOL_RESERVE_TEST ok" in lines, f"the cases did not finish: {result.stdout[-1500:]}"
    print("mod_qol_reserve: RESERVE EXP pays on the plain result route (btlXpAddPartyExp) and on the party-level-up route "
          "(btlResultSummaryStart), once per battle, and not at all when it is off")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
