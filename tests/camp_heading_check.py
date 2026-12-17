#!/usr/bin/env python3
"""Judge the Camp item heading ("Use it on whom?") of an expanded item catalog against the retail catalog.

Public issue 26: with a mod that adds items (Weapon Fusion, Hard Mode's gear, ...) the heading bar drew item 0 ("Blank", a sword
icon and x0) because radarDrawPanel read the retail inline inventory rows, which an expanded catalog never fills (the rows live after
the Camp work). The heading shows the same selected item whatever catalog the game runs, so its bar must be the same pixels in a
frame captured with the mod and in one captured without any mod, from the same save and the same keys.

    camp_heading_check.py FRAME_WITH_MOD.png FRAME_WITHOUT_MOD.png

The band is the heading bar (item icon, name and count) at the top of the 640x448 frame. A wrong item or an empty row differs by
far more than the limit; the rest of the frame is not compared (the party panel is identical anyway, and an unrelated change must
not fail this check).
"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from png_diff import read_png
from scale_diff import box_pixel

# Heading bar in 640x448 game pixels (x0, y0, x1, y1) and the mean absolute channel difference allowed inside it.
BAND = (270, 14, 630, 60)
LIMIT = 1.0


def band_pixels(path):
    width, height, channels, pixels = read_png(path)
    out = []
    for y in range(BAND[1], BAND[3]):
        for x in range(BAND[0], BAND[2]):
            if (width, height) == (640, 448):
                p = (y * width + x) * channels
                out.append((pixels[p], pixels[p + 1], pixels[p + 2]))
            else:
                out.append(box_pixel(pixels, width, height, channels, x, y, 640, 448))
    return out


def difference(with_mod, without_mod):
    a, b = band_pixels(with_mod), band_pixels(without_mod)
    total = sum(abs(p[i] - q[i]) for p, q in zip(a, b) for i in range(3))
    return total / (3.0 * len(a))


def compare(with_mod, without_mod):
    mad = difference(with_mod, without_mod)
    assert mad <= LIMIT, (f"Camp item heading differs between the expanded and the retail catalog: mean abs diff {mad:.3f} "
                          f"> {LIMIT} in band {BAND} ({with_mod} vs {without_mod})")
    return mad


def main():
    if len(sys.argv) != 3:
        raise SystemExit(__doc__)
    mad = compare(sys.argv[1], sys.argv[2])
    print(f"camp_heading_check: ok, heading band mean abs diff {mad:.3f} (limit {LIMIT})")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
