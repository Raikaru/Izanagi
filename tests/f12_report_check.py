#!/usr/bin/env python3
"""Checks the zip the F12 gate made: usage f12_report_check.py <crash-reports folder> [<notice picture.png>]."""
import struct
import sys
import zipfile
from pathlib import Path


def fail(message):
    print("f12_report: FAIL " + message)
    sys.exit(1)


def png_size(data):
    if data[:8] != b"\x89PNG\r\n\x1a\n" or data[12:16] != b"IHDR":
        fail("not a PNG")
    return struct.unpack(">II", data[16:24])


def main():
    folder = Path(sys.argv[1])
    zips = sorted(folder.glob("p4pc-report-*.zip"))
    if len(zips) != 1:
        fail("expected one report zip in %s, found %d" % (folder, len(zips)))
    if list(folder.glob("*.part")):
        fail("a half-written .part file is left")
    with zipfile.ZipFile(zips[0]) as z:
        if z.testzip() is not None:
            fail("a zip entry fails its CRC")
        names = z.namelist()
        for wanted in ("report.txt", "screenshot.png", "p4pc.log", "mods.txt"):
            if wanted not in names:
                fail("%s is missing (has %s)" % (wanted, names))
        report = z.read("report.txt").decode("utf-8", "replace")
        for text in ("diagnostic report", "the player asked for it (F12 in the game)", "area: ", "Saves: not included"):
            if text not in report:
                fail("report.txt lacks %r" % text)
        width, height = png_size(z.read("screenshot.png"))
        if width < 320 or height < 224:
            fail("the picture is %dx%d" % (width, height))
        if not z.read("p4pc.log"):
            fail("the log is empty")
        for name in names:
            if name.startswith("saves/") or name.lower().endswith((".iso", ".elf", ".bin")):
                fail("%s must not be in the report" % name)
    if len(sys.argv) > 2:
        shot = Path(sys.argv[2])
        if not shot.is_file():
            fail("the notice picture %s was not taken" % shot)
        png_size(shot.read_bytes())
    print("f12_report: zip ok (%s, %d entries, picture %dx%d)" % (zips[0].name, len(names), width, height))


if __name__ == "__main__":
    main()
