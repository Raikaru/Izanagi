#!/usr/bin/env python3
"""Every script the game loads from a bundled mod compiles and loads in the real Luau VM (public issue 52).

v0.1.8's p4pc.qol sat exactly at Luau's 200-local-register limit at its top level: one more local and the
compiler refuses the whole script ("Out of local registers when trying to allocate ..."), the game refuses the
package, and no test noticed because every QoL test cuts a slice out of main.luau instead of loading it. This test
loads each bundled mod's main.luau (and the data.luau files the data runner loads) through the bridge call the
game's loader uses, p4_luau_load_source, in the same pinned VM, on every target. Nothing is run: what the scripts do
at startup is mod_qol_budget_test.py's (p4pc.qol) and each mod's own tests'.

A negative control proves the check can fail: a chunk with 201 live locals must be refused with that very message.

    mod_bundled_load_test.py -- [emulator] luau_script_runner
"""
from pathlib import Path
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
MODS = ROOT / "mods"
# The game reads main.luau from every scripted package and refuses one over one MiB (lua_runtime.c).
MAIN_LIMIT = 1024 * 1024


def scripts():
    found = sorted(path for path in MODS.glob("*/*.luau") if path.name in ("main.luau", "data.luau"))
    assert found, "no mods/*/main.luau found: the bundled-mod directory moved"
    return found


def load(runner, path):
    return subprocess.run([*runner, "--load-only", str(path)], capture_output=True, text=True, timeout=120)


def main(argv):
    runner = argv[argv.index("--") + 1:] if "--" in argv else argv
    if not runner:
        print(__doc__, file=sys.stderr)
        return 2
    with tempfile.TemporaryDirectory() as tmp:
        control = Path(tmp) / "registers.luau"
        for count, expect in ((199, 0), (200, 0), (201, 1)):
            # f() results are live locals: a constant would be folded away and take no register.
            lines = ["local f = ..."] + [f"local a{i} = f()" for i in range(1, count)] + ["return a1"]
            control.write_text("\n".join(lines) + "\n", encoding="utf-8", newline="\n")
            result = load(runner, control)
            assert result.returncode == expect, (count, "locals", result.returncode, result.stderr)
            if expect:
                assert "Out of local registers" in result.stderr, result.stderr
        failures = []
        files = scripts()
        for path in files:
            assert path.stat().st_size <= MAIN_LIMIT, (path, "is over one MiB")
            result = load(runner, path)
            if result.returncode != 0:
                failures.append(f"{path.relative_to(ROOT).as_posix()}: {(result.stderr or result.stdout).strip()[-600:]}")
    assert not failures, "bundled mod scripts the VM refuses:\n" + "\n".join(failures)
    print(f"mod_bundled_load: {len(files)} bundled mod scripts load in the real Luau VM; "
          "a 201-local chunk is refused (Out of local registers)")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
