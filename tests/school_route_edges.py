#!/usr/bin/env python3
"""The rainy morning's walk to school at a wide aspect (public issue 42, version 0.1.8.4: "almost the entire infinite location disappeared").

The road with its fence, bushes and trees is drawn by animated models of the field, which a wide event camera sees outside the 4:3 view all the time. The hide of a character parked at
the picture's edge (public issue 44) took them for waiting characters and drew nothing but fog. The same walk with P4PC_PARK=0 (no character is parked) is the reference: the captures
must be the same, a few pixels apart at most; the build before changed hundreds of thousands of pixels in every capture.

  school_route_edges.py <captures of the run...> --control <the same captures of the P4PC_PARK=0 run...>
"""
from pathlib import Path
import argparse
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from png_diff import read_png

LIMIT = 40          # changed pixels allowed per capture
COLOUR_STEP = 40    # sum of the three channels' differences that makes a pixel changed


def changed(path, reference):
    width, height, channels, pixels = read_png(path)
    rwidth, rheight, rchannels, rpixels = read_png(reference)
    if (width, height) != (rwidth, rheight):
        raise ValueError(f"{path} and {reference} differ in size")
    return sum(1 for i in range(width * height) if sum(abs(pixels[i * channels + k] - rpixels[i * rchannels + k]) for k in range(3)) > COLOUR_STEP)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("images", nargs="+", help="the captures of the run")
    parser.add_argument("--control", nargs="+", required=True, help="the same captures of the P4PC_PARK=0 run")
    args = parser.parse_args()
    if len(args.images) != len(args.control):
        print("school_route: needs the same frames of the run and of its control")
        return 1
    try:
        counts = [changed(path, ref) for path, ref in zip(args.images, args.control)]
    except (OSError, ValueError) as error:
        print(f"school_route: {error}")
        return 1
    ok = max(counts) <= LIMIT
    print(f"school_route: changed pixels against the run with no character parked, per capture: {counts} (need <= {LIMIT} each): {'PASS' if ok else 'FAIL'}")
    return int(not ok)


if __name__ == "__main__":
    raise SystemExit(main())
