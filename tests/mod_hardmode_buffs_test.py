#!/usr/bin/env python3
"""BUFFS AND CHARGE of the bundled hard mode (mods/p4pc.hardmode), skill rebalance family 6: TUNING.TXT [buffs] and
main.luau's buff-stage modifier in the pinned VM over the synthetic p4 provider.

  * the shipped factors: a buff rank x1.2 attack/magic or x0.8 damage taken, the debuff the reverse, Charge x1.8,
    and boss_charge_comp x1.389 on a charged attack of the non-v1 charging bosses only;
  * luau_script_runner: every factor lands once on top of the stock multiplier (the product is exactly the wanted
    number), on both sides, with and without Charge, the Lead boost kept, Sukukaja/Sukunda untouched, a missing
    rank table left at retail, and the stage dark outside an armed run or with PARTY KIT off.

    mod_hardmode_buffs_test.py -- [emulator] luau_script_runner
"""
from pathlib import Path
import re
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / "mods" / "p4pc.hardmode"
TUNING = MOD / "files" / "DATA" / "HARDMODE" / "TUNING.TXT"
FIXTURE = ROOT / "tests" / "mod_hardmode_fixture.luau"
SCRIPT = ROOT / "tests" / "mod_hardmode_buffs_test.luau"

EXPECTED = {
    "REGISTERED": "true",
    "CONTRACT": "v1 1.20 0.80 0.80 1.20 1.80",
    "BOOT": "false",
    "RUN": "true",
    "ATTACK_UP": "1.2000",
    "ATTACK_DOWN": "0.8000",
    "MAGIC_UP": "1.2000",
    "DEFENSE_UP": "0.8000",
    "DEFENSE_DOWN": "1.2000",
    "RANK_ZERO": "nil nil",
    "ENEMY": "1.2000 0.8000 0.8000 1.2000",
    "CHARGE": "1.8000 1.8000 1.8000 1.8000",
    "CHARGE_RANK": "2.1600 1.4400",
    "LEAD": "1.5000 2.2500",
    "BOSS_CHARGE": "2.5002 2.5002 2.5002 2.5002 2.5002 2.5002 1.8000 1.8000 1.8000 1.8000",
    "BOSS_PLAIN": "nil nil nil nil nil nil nil nil nil nil",
    "BOSS_PARTY": "1.8000 nil",
    "HIT_EVADE": "nil nil",
    "NO_TABLE": "nil 1.8000",
    "RELOADED": "1.2000",
    "RESET": "false",
}
EXPECTED_NOKIT = {"REGISTERED": "true", "CONTRACT": "none", "BOOT": "false", "RUN": "false", "NOKIT": "false", "NOKIT_RESET": "false"}


def tuning_buffs():
    text = TUNING.read_text(encoding="utf-8")
    section = re.search(r"^\[buffs\]\n((?:[a-z._]+ = [0-9.]+\n)+)", text, re.M)
    assert section, "TUNING.TXT has no [buffs] section"
    return {key: float(value) for key, value in re.findall(r"([a-z._]+) = ([0-9.]+)", section.group(1))}


def run(runner, mode):
    result = subprocess.run([*runner, str(FIXTURE), str(MOD / "main.luau"), str(SCRIPT), "--", str(MOD / "main.luau"),
                             str(TUNING), "retail", mode], capture_output=True, text=True, timeout=120)
    if result.returncode != 0:
        raise AssertionError(f"runner failed ({result.returncode}): {result.stderr}{result.stdout[-2000:]}")
    facts = {}
    for line in result.stdout.splitlines():
        key, _, rest = line.partition(" ")
        facts[key] = rest
    return facts


def manifest_lines():
    """The package loader refuses a manifest line over 511 bytes (the whole mod, before any code runs). Hard mode's
    first `requires` line is already at the limit, so p4.buff (buff@1) is named on a second `requires` line (the key may
    repeat since ManifestRequires)."""
    ini = (MOD / "mod.ini").read_text(encoding="utf-8")
    assert re.search(r"^requires = buff@1$", ini, re.M), "mod.ini must name buff@1 on its own requires line"
    for manifest in (MOD / "mod.ini", ROOT / "mods" / "p4pc.qol" / "mod.ini"):
        for number, line in enumerate(manifest.read_bytes().decode("utf-8").splitlines(), 1):
            assert len(line.encode("utf-8")) <= 511, f"{manifest}:{number} is {len(line.encode('utf-8'))} bytes (limit 511)"


def main(argv):
    runner = argv[argv.index("--") + 1:] if "--" in argv else argv
    if not runner:
        print(__doc__, file=sys.stderr)
        return 2
    manifest_lines()
    assert tuning_buffs() == {"attack.up": 1.2, "attack.down": 0.8, "defense.up": 0.8, "defense.down": 1.2,
                              "charge": 1.8, "boss_charge_comp": 1.389}, tuning_buffs()
    for mode, expected in (("kit", EXPECTED), ("nokit", EXPECTED_NOKIT)):
        facts = run(runner, mode)
        assert facts == expected, {k: (facts.get(k), v) for k, v in expected.items() if facts.get(k) != v} or facts
    print("mod_hardmode_buffs: rank x1.2/x0.8 and Charge x1.8 on both sides, Lead boost kept, gated by the run and PARTY KIT")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
