#!/usr/bin/env python3
"""Judge a Camp Equip frame: the selected weapon's description must stay inside the Info box.

Public issue 25: Weapon Fusion's forged weapons carried a one-line description that the Equip info box never wraps, so it ran
out of the box over the screen's right margin. The check reads the 640x448 frame the menu harness captured (SQUARE shows the
Info box) and measures the orange description glyphs in the box's text area:

  * glyph pixels >= MIN_GLYPHS (the box is open and a description is drawn),
  * the rightmost glyph pixel <= RIGHT_LIMIT (the box's inner edge is at x 596; the one-line text reached the frame edge, 639),
  * the lowest glyph pixel <= BOTTOM_LIMIT (the box's text area ends at y 308; two lines end near y 277).

    equip_text_check.py FRAME.png [FRAME.png ...]
"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from png_diff import read_png

AREA = (240, 228, 640, 312)  # x0, y0, x1, y1 of the Info text area, right of the "Info" label
MIN_GLYPHS = 800
RIGHT_LIMIT = 590
BOTTOM_LIMIT = 300


def measure(path):
    width, height, channels, pixels = read_png(path)
    assert (width, height) == (640, 448), f"{path}: expected the 640x448 menu capture, got {width}x{height}"
    count = right = bottom = 0
    for y in range(AREA[1], AREA[3]):
        for x in range(AREA[0], AREA[2]):
            p = (y * width + x) * channels
            r, g, b = pixels[p], pixels[p + 1], pixels[p + 2]
            if r > 190 and 90 < g < 170 and b < 70:  # the description's orange
                count += 1
                right = max(right, x)
                bottom = max(bottom, y)
    return count, right, bottom


def check(path):
    count, right, bottom = measure(path)
    assert count >= MIN_GLYPHS, f"{path}: only {count} description glyph pixels (the Info box is not open?)"
    assert right <= RIGHT_LIMIT, f"{path}: description reaches x {right} (limit {RIGHT_LIMIT}): it runs out of the Info box"
    assert bottom <= BOTTOM_LIMIT, f"{path}: description reaches y {bottom} (limit {BOTTOM_LIMIT}): too many lines"
    return count, right, bottom


def main():
    if len(sys.argv) < 2:
        raise SystemExit(__doc__)
    for path in sys.argv[1:]:
        count, right, bottom = check(path)
        print(f"equip_text_check: {path}: ok, {count} glyph pixels, right x {right}, bottom y {bottom}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
