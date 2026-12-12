#!/usr/bin/env python3
"""The REAL p4pc.qol main.luau, loaded whole in the Luau VM and driven through its callbacks (public issue 52).

Issue 52: on a realme C85 Pro, 2.6 hours into a v0.1.8 play session, QoL's FUSION RESULTS recomputed for a tenth
Persona and the mod stopped itself ("Interpreter safepoint budget exhausted"; the package is then disabled and the
game must restart). Ranking the results with a Lua comparator took more than one callback's whole safepoint budget
(4096) from a roster of 10 on; the game thread's exit after the dialog then aborted in a native mutex. It was
never a device problem: the budget counts interpreter safepoints, not time.

This test loads mods/p4pc.qol/main.luau unmodified (not a slice) against a synthetic p4 (tests/mod_qol_budget_setup.luau:
a sparse made-up memory, recorded events/hooks/pages, deterministic stand-ins for the fusion calculators) and settings
generated from mod.ini, in two scenarios: every setting at its default, and every toggle on. Then
(tests/mod_qol_budget_cases.luau, all-on) it
  * requires the top level to reach QOL_READY inside the startup budget;
  * fills the protagonist's roster to every size from 1 to 12 and lets FUSION RESULTS recompute (every
    combination fuses: 726 results at 12), checking each callback against the game's per-callback and
    per-presentation-frame safepoint budgets, the log line, and the promised order of every result row;
  * registers all 200 made-up Personas and runs FUSION PLANNER for four targets, with the same checks.
The VM counts interrupts as the game's interpreter budget does (src/platform/mods/lua_runtime.c); the stand-ins for the
game's native p4 functions are not charged to the mod. A callback may use three quarters of its budget at most.

    mod_qol_budget_test.py -- [emulator] luau_script_runner
"""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / "mods" / "p4pc.qol"
TESTS = ROOT / "tests"
MARK = "setupEndToMain = safepoints() - setupEnd\n"


def settings(all_on):
    """settingValues = {...} from mod.ini: a toggle is true (all_on) or its default; a choice is its default."""
    text = (MOD / "mod.ini").read_text(encoding="utf-8")
    values = []
    for found in re.finditer(r"^\[setting (\w+)\]\n(.*?)(?=^\[|\Z)", text, re.M | re.S):
        key, body = found.groups()
        kind = re.search(r"^kind = (\w+)", body, re.M).group(1)
        default = re.search(r"^default = (.*)$", body, re.M).group(1).strip()
        if kind == "toggle":
            values.append(f"{key} = {'true' if all_on or default == 'on' else 'false'}")
        else:
            assert kind == "choice", (key, kind)
            values.append(f'{key} = "{default}"')
    assert len(values) > 20, "mod.ini settings were not found"
    return "settingValues = {" + ", ".join(values) + "}\n" + f'scenario = "{"all-on" if all_on else "defaults"}"\n'


def run(runner, work, all_on):
    chunk = work / ("all-on.luau" if all_on else "defaults.luau")
    chunk.write_text(settings(all_on), encoding="utf-8", newline="\n")
    mark = work / "mark.luau"
    mark.write_text(MARK, encoding="utf-8", newline="\n")
    command = [*runner, str(TESTS / "mod_qol_budget_setup.luau"), str(chunk), str(MOD / "main.luau"), str(mark),
               str(TESTS / "mod_qol_budget_cases.luau")]
    result = subprocess.run(command, capture_output=True, text=True, timeout=600)
    return result


def main(argv):
    runner = argv[argv.index("--") + 1:] if "--" in argv else argv
    if not runner:
        print(__doc__, file=sys.stderr)
        return 2
    with tempfile.TemporaryDirectory() as tmp:
        for all_on in (False, True):
            name = "all-on" if all_on else "defaults"
            result = run(runner, Path(tmp), all_on)
            assert result.returncode == 0, f"{name}: runner failed ({result.returncode}): {result.stderr}{result.stdout[-2500:]}"
            lines = result.stdout.splitlines()
            failed = [line for line in lines if line.startswith(("FAILED", "row "))]
            assert not failed, f"{name}: " + "\n".join(failed[:20])
            assert "QOL_BUDGET ok" in lines, f"{name}: the cases did not finish: {result.stdout[-1500:]}"
            if all_on:
                for needle in ("FUSION frames for rosters 2..12:", "PLANNER ", "WORST "):
                    assert any(line.startswith(needle) for line in lines), (needle, result.stdout[-1500:])
                print("mod_qol_budget:", *[line for line in lines if line.startswith("WORST ")])
    print("mod_qol_budget: p4pc.qol loads whole in the real Luau VM (defaults and every toggle on); FUSION RESULTS at "
          "rosters 1-12 and FUSION PLANNER stay inside the callback and frame safepoint budgets, rows in the promised order")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
