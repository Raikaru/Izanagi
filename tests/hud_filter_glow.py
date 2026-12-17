#!/usr/bin/env python3
"""Judge the HUD filter's sharp mode against the pixel mode on a glow (public issue 38).

The Velvet Room's fusion result is a 32x32 gradient sprite stretched over some 1700 canvas units (54 per texel). Sharp bilinear kept every texel one colour and
blended over a single output pixel, so the glow became a grid of blocks. The glow is bright and carries no interface text, so the sharp frame must equal the
pixel frame up to the filters' own sampling (smooth and the fixed sharp: at most 4 levels apart, mean 0.1; the blocks: 40 and above, mean 3.6):

    hud_filter_glow.py PIXEL.png SHARP.png [PIXEL.png SHARP.png ...]
"""
from pathlib import Path
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from png_diff import read_png

MEAN_LIMIT = 0.8        # mean of the largest channel difference over the frame
OVER_LIMIT = 0.002      # share of pixels more than 8 levels apart
STEP = 2


def compare(pixel_path, sharp_path):
    wa, ha, ca, a = read_png(pixel_path)
    wb, hb, cb, b = read_png(sharp_path)
    if (wa, ha, ca) != (wb, hb, cb):
        raise ValueError(f"the frames differ in size: {wa}x{ha}x{ca} against {wb}x{hb}x{cb}")
    total = over = count = 0
    for y in range(0, ha, STEP):
        row = y * wa * ca
        for x in range(0, wa, STEP):
            p = row + x * ca
            d = max(abs(a[p] - b[p]), abs(a[p + 1] - b[p + 1]), abs(a[p + 2] - b[p + 2]))
            total += d
            over += d > 8
            count += 1
    return wa, ha, total / count, over / count


def judge(width, mean, over):
    if width <= 640:
        return False, "a native-size capture: the HUD filter is not in play (run with a larger target)"
    if mean > MEAN_LIMIT or over > OVER_LIMIT:
        return False, f"mean {mean:.2f} (limit {MEAN_LIMIT}), {over * 100:.2f}% of the pixels more than 8 levels apart (limit {OVER_LIMIT * 100:.2f}%): the glow is blocky"
    return True, f"mean {mean:.2f}, {over * 100:.3f}% over 8 levels"


def main(argv):
    if len(argv) < 2 or len(argv) % 2:
        print(__doc__)
        return 2
    ok = True
    for i in range(0, len(argv), 2):
        try:
            width, height, mean, over = compare(argv[i], argv[i + 1])
        except (OSError, ValueError, AssertionError) as error:
            print(f"hud_filter_glow: {argv[i + 1]}: {error}: FAIL")
            ok = False
            continue
        good, why = judge(width, mean, over)
        ok = ok and good
        print(f"hud_filter_glow: {Path(argv[i + 1]).name} {width}x{height}: {why}: {'PASS' if good else 'FAIL'}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
