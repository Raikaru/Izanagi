#!/usr/bin/env python3
"""The severe-spell damage dial of the bundled hard mode ([severe] damage in TUNING.TXT; main.luau's SEVERE stage) in the pinned
VM over the synthetic p4 provider: at the shipped 1.00 the stage is not registered; at another value it multiplies the party's
formula damage from exactly the severe skills (retail 0x07 0x08 0x14 0x15 0x20 0x21 0x2D 0x2E and 706 707 714 715 718 719) while a
run is armed, and nothing else (not an enemy cast, an item, a reflected hit or a neighbouring skill). Also: the dial's
limits (0.5..1.5) stop the mod with the file's own message.

    mod_hardmode_severe_test.py -- [emulator] luau_script_runner
"""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / "mods" / "p4pc.hardmode"
TUNING = MOD / "files" / "DATA" / "HARDMODE" / "TUNING.TXT"
FIXTURE = ROOT / "tests" / "mod_hardmode_fixture.luau"
SCRIPT = ROOT / "tests" / "mod_hardmode_severe_test.luau"


def run(runner, tuning):
    return subprocess.run([*runner, str(FIXTURE), str(MOD / "main.luau"), str(SCRIPT), "--", str(MOD / "main.luau"),
                           str(tuning), "retail"], capture_output=True, text=True, timeout=120)


def main(argv):
    runner = argv[argv.index("--") + 1:] if "--" in argv else argv
    if not runner:
        print(__doc__, file=sys.stderr)
        return 2
    result = run(runner, TUNING)
    assert result.returncode == 0, result.stderr + result.stdout[-2000:]
    assert result.stdout.split() == ["REGISTERED", "false"], result.stdout
    text = TUNING.read_text(encoding="ascii")
    assert "[severe]\ndamage = 1.00" in text.replace("\r\n", "\n")
    with tempfile.TemporaryDirectory(prefix="p4-severe-dial-") as temporary:
        staged = Path(temporary) / "TUNING.TXT"
        staged.write_text(text.replace("[severe]\r\ndamage = 1.00", "[severe]\ndamage = 1.00").replace("[severe]\ndamage = 1.00",
                                                                                                    "[severe]\ndamage = 1.25"),
                          encoding="ascii", newline="\n")
        result = run(runner, staged)
        assert result.returncode == 0, result.stderr + result.stdout[-2000:]
        facts = dict(line.partition(" ")[::2] for line in result.stdout.splitlines())
        assert facts == {
            "REGISTERED": "true", "BOOT": "false", "RUN": "true",
            "SEVERE": " ".join(["1.25"] * 14),
            "OTHERS": "nil nil nil nil nil",
            "SIDES": "nil nil nil",
            "RESET": "false",
        }, facts
        for bad in ("0.40", "1.60"):
            staged.write_text(text.replace("\r\n", "\n").replace("[severe]\ndamage = 1.00", f"[severe]\ndamage = {bad}"),
                              encoding="ascii", newline="\n")
            result = run(runner, staged)
            assert result.returncode != 0 and "[severe] damage" in result.stderr + result.stdout, (bad, result.stderr[-500:])
    print("mod_hardmode_severe: the severe damage dial is inert at 1.00, scales exactly the severe skills at 1.25, and its limits hold")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
