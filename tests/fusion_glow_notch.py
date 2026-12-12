#!/usr/bin/env python3
"""Judge the Velvet Room fusion result's glow for the rectangle at the top of the picture (public issue 47, "the top of the shine is cut").

The glow is radial around the Persona (canvas x about 320). The game draws alpha-0 rectangles (288 to 448 by 14 to 50) that clear the destination alpha where the
glow must not be added; they reach the GS with the alpha test on, fail it and write no Z. Written as Z-only quads they hid the depth-tested halo of the glow behind a
rectangle: a step of 3 to 5 levels (of about 60) at the rectangle's edges. Mirrored about the centre of the glow, the two bands of rows 20 to 44 either side of
x 320 (200 to 288 outside the rectangle, 352 to 440 inside) must agree:

    fusion_glow_notch.py FRAME.png [FRAME.png ...]      (a 4:3 capture of the fusion walk's flips 5640 and 5645, any size above 640 wide)
"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from png_diff import read_png

LIMIT = 1.2        # levels of mean luminance between the mirrored bands (fixed 0.2 to 0.4, with the rectangle 2.9 and 4.5)


def band(pixels, width, channels, scale, x0, x1, y0, y1):
    total = count = 0
    for y in range(int(y0 * scale), int(y1 * scale)):
        row = y * width * channels
        for x in range(int(x0 * scale), int(x1 * scale)):
            p = row + x * channels
            total += (pixels[p] + pixels[p + 1] + pixels[p + 2]) / 3.0
            count += 1
    return total / count


def step(path):
    width, height, channels, pixels = read_png(path)
    if width <= 640:
        raise ValueError("a native-size capture: run with a larger target")
    scale = width / 640.0
    inside = band(pixels, width, channels, scale, 352, 440, 20, 44)
    outside = band(pixels, width, channels, scale, 200, 288, 20, 44)
    return outside, inside


def judge(outside, inside):
    if outside < 20.0:
        return False, f"the glow is not in the frame (the band outside the rectangle is {outside:.1f})"
    difference = inside - outside
    if abs(difference) > LIMIT:
        return False, f"the band inside the rectangle is {difference:+.2f} levels from its mirror (limit {LIMIT}): a rectangle is cut out of the glow"
    return True, f"mirrored bands {outside:.1f} and {inside:.1f}, difference {difference:+.2f}"


def main(argv):
    if not argv:
        print(__doc__)
        return 2
    ok = True
    for path in argv:
        try:
            outside, inside = step(path)
        except (OSError, ValueError, AssertionError) as error:
            print(f"fusion_glow_notch: {path}: {error}: FAIL")
            ok = False
            continue
        good, why = judge(outside, inside)
        ok = ok and good
        print(f"fusion_glow_notch: {Path(path).name}: {why}: {'PASS' if good else 'FAIL'}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
