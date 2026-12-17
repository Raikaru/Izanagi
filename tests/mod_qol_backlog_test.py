#!/usr/bin/env python3
"""Game-free check of p4pc.qol's dialogue backlog capture (public issue 37).

Fusing Omoikane in the Velvet Room stopped the QoL mod with "p4pc.qol/main.luau:599: guest range is
outside the mod memory allowlist". The fusion scene's speaker is not an index into the bank's name
table: a speaker of 0x8000 | n names string slot n of the window object (itfMesWindowSetSelectionText,
00279e90, reads the pointer at object + 0x94 + n * 4), and the Velvet Room speaks through slot 1
(0x8001). The old capture read the name table at index 0x8001, so what it followed was whatever the heap
held 128 KB past the table: usually zero, sometimes a pointer outside retail RAM, and read_bytes on
that raised and took the whole mod down.

The real capture is cut out of mods/p4pc.qol/main.luau and run in the Luau VM (luau_script_runner)
over synthetic message windows, with a p4 whose memory refuses what the real allowlist refuses
(outside 0x00100000..0x01FFFFFF): no game and no retail byte. Checked:

  * a name-table speaker is named from the table, a slot speaker (0x8001) from its slot's string, even
    where the bytes 0x20004 past the table would be a pointer outside the allowlist (the issue);
  * an unset or unreadable slot, a slot past the window's 32, an index past the name count and no
    speaker (0xFFFF) keep the message with no speaker;
  * a name in the last bytes of retail RAM is read with the shorter copy;
  * a page pointer the allowlist refuses skips that message with a QOL_BACKLOG_SKIPPED log, never an
    error, and the next message is still captured.

    mod_qol_backlog_test.py -- [emulator] luau_script_runner
"""
from pathlib import Path
import re
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / "mods" / "p4pc.qol" / "main.luau"
DRIVER = ROOT / "tests" / "mod_qol_backlog_test.luau"
CASES = ("table-speaker", "slot-speaker", "slot-unreadable", "slot-unset", "slot-past-end", "no-speaker",
         "index-past-names", "name-at-ram-end", "bad-page", "after-bad-page")


def compose(source, driver):
    """The shared helpers, WINDOW_OBJECTS and the backlog capture of main.luau in place of the driver's marker."""
    head = re.search(r"^local read = p4\.mem\.read\n.*?^local function schedule.*?^end\n", source, re.M | re.S)
    window = re.search(r"^local WINDOW_OBJECTS[^\n]*\n", source, re.M)
    body = re.search(r"^local BIND_RECORD.*?^local function backlog_hook.*?^end\n", source, re.M | re.S)
    assert head and window and body, "the backlog capture moved: update the slices"
    marker = "--@@SLICE@@\n"
    assert marker in driver
    return driver.replace(marker, "\n".join((head.group(0), window.group(0), body.group(0))))


def run(runner, work):
    chunk = work / "composed.luau"
    source = MOD.read_bytes().decode("utf-8").replace("\r\n", "\n")
    driver = DRIVER.read_bytes().decode("utf-8").replace("\r\n", "\n")
    chunk.write_text(compose(source, driver), encoding="utf-8", newline="\n")
    result = subprocess.run([*runner, str(chunk)], capture_output=True, text=True, timeout=120)
    if result.returncode != 0:
        raise AssertionError(f"runner failed ({result.returncode}): {result.stderr}{result.stdout[-2000:]}")
    return result.stdout


def main(argv):
    runner = argv[argv.index("--") + 1:] if "--" in argv else argv
    if not runner:
        print(__doc__, file=sys.stderr)
        return 2
    with tempfile.TemporaryDirectory() as tmp:
        output = run(runner, Path(tmp))
    seen = {}
    for line in output.splitlines():
        found = re.match(r"CASE (\S+) (ok|FAILED)\b", line)
        if found:
            seen[found.group(1)] = (found.group(2), line)
    for case in CASES:
        assert case in seen, (case, "no result", output[-1500:])
        assert seen[case][0] == "ok", seen[case][1]
    assert "SKIPPED 1" in output.splitlines(), output[-500:]
    print("mod_qol_backlog: name-table and slot speakers, unreadable/unset/past-the-end slots, index past the "
          "names, a name at the end of RAM and a refused page pointer: no error, correct speakers")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
