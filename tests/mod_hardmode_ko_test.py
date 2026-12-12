#!/usr/bin/env python3
"""The KO RATES stage of the bundled hard mode (main.luau, PARTY KIT; skill-rebalance family 4's Hama/Mudo table) in the pinned VM over
the synthetic p4 provider: the stage is registered only with PARTY KIT and runs while a hard-mode run is armed; for the eight
instant-KO skills (Hama, Hamaon, Mahama, Mahamaon and the Mudo line) it returns the factor that turns the native chance (the disc's
success byte times the target's affinity percent) into the design's rate for the target's kind, vulnerable 40/60/30/45 and normal
10/20/8/15 percent, a KO-resistant target 0; it leaves every other skill, an ailment, an item action and a zero chance alone. Golden mode
reads Golden's success bytes (Hama/Mudo 25, Mahamaon/Mamudoon 60).

    mod_hardmode_ko_test.py -- [emulator] luau_script_runner
"""
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / "mods" / "p4pc.hardmode"
TUNING = MOD / "files" / "DATA" / "HARDMODE" / "TUNING.TXT"
FIXTURE = ROOT / "tests" / "mod_hardmode_fixture.luau"
SCRIPT = ROOT / "tests" / "mod_hardmode_ko_test.luau"


def run(runner, *extra):
    return subprocess.run([*runner, str(FIXTURE), str(MOD / "main.luau"), str(SCRIPT), "--", str(MOD / "main.luau"),
                           str(TUNING), "retail", *extra], capture_output=True, text=True, timeout=120)


def facts(result):
    assert result.returncode == 0, result.stderr + result.stdout[-2000:]
    return dict(line.partition(" ")[::2] for line in result.stdout.splitlines() if line.partition(" ")[0].isupper())


def factor(wanted, success, percent):
    return f"{wanted * 100 / (success * percent):.4f}"


def main(argv):
    runner = argv[argv.index("--") + 1:] if "--" in argv else argv
    if not runner:
        print(__doc__, file=sys.stderr)
        return 2
    f = factor
    for mode, extra, mahamaon_byte, hama_byte in (("retail", (), 40, 40), ("golden", ("", "golden-mode"), 60, 25)):
        got = facts(run(runner, *extra))
        assert got["REGISTERED"] == "true" and got["BOOT"] == "false" and got["RUN"] == "true" and got["RESET"] == "false", got
        expected = {
            "HAMAON": " ".join((f(60, 60, 125), f(20, 60, 100), "0.0000")),
            "MAHAMAON": " ".join((f(45, mahamaon_byte, 125), f(15, mahamaon_byte, 100))),
            "HAMA": " ".join((f(40, hama_byte, 125), f(10, hama_byte, 100))),
            "MAHAMA": " ".join((f(30, 30, 125), f(8, 30, 100))),
            "MUDO": " ".join((f(40, hama_byte, 150), f(10, hama_byte, 100), "0.0000")),
            "MUDOON": " ".join((f(60, 60, 150), f(20, 60, 100))),
            "MAMUDO": " ".join((f(30, 30, 150), f(8, 30, 100))),
            "MAMUDOON": " ".join((f(45, mahamaon_byte, 150), f(15, mahamaon_byte, 100))),
            "PARTY": " ".join((f(60, 60, 125), f(60, 60, 125), f(20, 60, 100), f(20, 60, 100))),
            "OTHERS": "nil nil nil nil",
            "PRODUCT": "60.0 20.0",
        }
        for key, value in expected.items():
            assert got.get(key) == value, (mode, key, got.get(key), value)
    print("mod_hardmode_ko: the Hama/Mudo lines land the design's vulnerable and normal rates on both baselines, resistant targets never die, "
          "other skills, ailments and items are untouched")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
