#!/usr/bin/env python3
"""Motion in the side margins of consecutive widescreen captures.

A wide picture has margins the 4:3 game never drew into. What is in them is the room, or the picture's own edge art; it is never a character that the staging parked outside the 4:3 frame
(a walker waiting to walk in, an actor placed beyond the edge) animating while the camera is still. `margin_motion` counts, for every pair of consecutive captures, the pixels of a margin strip whose
colour changed by more than `threshold`; a run in which the camera and the scenery stand still must count none (`effect_edges.py parked-walker` holds a ceiling of 40 for capture noise;
the certification sweep (docs/platform/video_presentation.md) reads the same numbers for every shot).

Frames are `(width, height, channels, pixels)` as tools/png_diff.read_png returns them."""


def strip_bounds(width, side, fraction):
    """The columns [x0, x1) of a margin strip: `fraction` of the picture's width from the left or the right edge."""
    span = max(1, int(width * fraction))
    return (0, span) if side == "left" else (width - span, width)


def changed_pixels(a, b, side="left", fraction=0.05, rows=(150, 500), threshold=40):
    """Pixels of the strip whose RGB differs between frames `a` and `b` by more than `threshold` (sum of the three channel differences)."""
    width, height, channels, pa = a
    wb, hb, cb, pb = b
    if (width, height, channels) != (wb, hb, cb):
        raise ValueError("frames of different shapes")
    x0, x1 = strip_bounds(width, side, fraction)
    y0, y1 = max(0, rows[0]), min(height, rows[1])
    changed = 0
    for y in range(y0, y1):
        base = (y * width) * channels
        for x in range(x0, x1):
            p = base + x * channels
            if abs(pa[p] - pb[p]) + abs(pa[p + 1] - pb[p + 1]) + abs(pa[p + 2] - pb[p + 2]) > threshold:
                changed += 1
    return changed


def margin_motion(frames, sides=("left", "right"), fraction=0.05, rows=(150, 500), threshold=40):
    """{side: [changed pixels between frame i and i + 1 ...]} for the frames in order."""
    return {side: [changed_pixels(a, b, side, fraction, rows, threshold) for a, b in zip(frames, frames[1:])] for side in sides}
