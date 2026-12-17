#!/usr/bin/env python3
"""Event shots in the wide picture (src/render/p4gl_camera.c, docs/platform/video_presentation.md "Event shots"): what the retained window captures and the run's
P4PC_EVENT_SHOT_LOG lines must show. Statistics on the side margins, no reference image: they hold on any renderer.

  event_shot_margins.py matte  <boot.log> <event> <frame.png.win.png>...   every shot of the event is matted, the 3D band of both margins is black in every frame (zero motion), the centre is not
  event_shot_margins.py wide   <boot.log> <event> <frame.png.win.png>...   every shot is wide, and the margins show the room in some frame
  event_shot_margins.py cut    <boot.log> <event> <F> <flip:png>...      shot <event>@<F> is the only wide one; the frames (flip:png pairs) are wide up to the next shot's first flip F and matted from F + 1 (the picture of the update at flip F is presented as flip F + 1)
"""
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from png_diff import read_png

SHOT = re.compile(r"p4gl: event shot (\d+):(\d+)@(-?\d+) sub (\d+) camera ([0-9a-f]+) tick (\d+) flip (\d+) -> (matte|wide)")
UNKNOWN = re.compile(r"p4gl: event shot unknown camera tick (\d+) flip (\d+) -> (matte|wide)")
# The rows of each margin that only the 3D scene can reach: the message window and its stripe run across the bottom of both margins (from 66 % down) and the speaker's bust stands at the right edge
# from about 28 % down, so the left margin is judged down to 50 % (the choice window starts near 55 %) and the right one down to 18 % (a bust may start at 20 %) (the 2D layers keep their wide layout over a matted shot: they are not scissored).
BANDS = {"left": (0.08, 0.50), "right": (0.08, 0.18), "centre": (0.10, 0.60)}
TRIM = 4  # columns next to the 4:3 edge left out: the present blit's filter leaks the picture over them


def shots(log, event):
    """[(shot, frame, flip, state)] of the event's shot lines, in order; unknown-camera lines come back with shot -1."""
    major, minor = (int(v) for v in event.split(":")[:2])
    out = []
    for line in Path(log).read_text(errors="replace").splitlines():
        m = SHOT.search(line)
        if m and int(m.group(1)) == major and int(m.group(2)) == minor:
            out.append((int(m.group(3)), int(m.group(3)), int(m.group(7)), m.group(8)))
            continue
        m = UNKNOWN.search(line)
        if m:
            out.append((-1, -1, int(m.group(2)), m.group(3)))
    return out


def margin(width, height):
    return (width - height * 4 // 3) // 2


def strips(path):
    """(left, right, centre) pixel lists (r, g, b) of the bands above."""
    width, height, channels, pixels = read_png(path)
    m = margin(width, height)
    if m < 40:
        raise SystemExit(f"event_shot_margins: no side margin ({m}px): not a widescreen capture: {path}")
    out = {}
    for side, (fa, fb) in BANDS.items():
        xs = {"left": range(0, m - TRIM), "right": range(width - m + TRIM, width), "centre": range(m + TRIM, width - m - TRIM, 4)}[side]
        out[side] = [tuple(pixels[(y * width + x) * channels:(y * width + x) * channels + 3]) for y in range(int(height * fa), int(height * fb)) for x in xs]
    return out["left"], out["right"], out["centre"]


def black(pixels, limit=1):
    return max((max(p) for p in pixels), default=0) <= limit


def flat(pixels, spread=12):
    """The pixels are one flat colour (within `spread` levels): a matte, with or without a fade over it."""
    return all(max(c) - min(c) <= spread for c in zip(*pixels)) if pixels else True


def lit(pixels):
    return sum(1 for p in pixels if max(p) > 24)


def verdict(ok, text):
    print(("event_shot_margins: PASS " if ok else "event_shot_margins: FAIL ") + text)
    return 0 if ok else 1


def main(argv):
    if len(argv) < 4:
        print(__doc__, file=sys.stderr)
        return 2
    mode, log, event = argv[1:4]
    seen = shots(log, event)
    if not seen:
        return verdict(False, f"{event}: the log has no event shot line (the event never ran, or P4PC_EVENT_SHOT_LOG is off)")
    if mode in ("matte", "wide"):
        states = {s[3] for s in seen if s[0] >= 0}  # the lines before the event's own camera (shot -1: a scene camera no event track drives yet) are matted by the default and not part of the event
        if states != {mode}:
            return verdict(False, f"{event}: {len(seen)} shots, expected every one to be {mode}, saw {sorted(states)}: {seen[:6]}")
        pngs = argv[4:]
        if not pngs:
            return verdict(False, "no frames")
        motion, lit_frames, centre_lit = 0, 0, 0
        for path in pngs:
            left, right, centre = strips(path)
            if mode == "matte":
                if not (black(left) and black(right)):
                    motion += 1
            else:
                lit_frames += 1 if lit(left) + lit(right) > 200 else 0
            centre_lit += 1 if lit(centre) > 200 else 0
        if centre_lit == 0:
            return verdict(False, f"{event}: the 4:3 centre is black in every frame: nothing was drawn (vacuous)")
        if mode == "matte":
            return verdict(motion == 0, f"{event}: {len(seen)} shots all matte; {motion} of {len(pngs)} frames have a margin that is not black (need 0); centre drawn in {centre_lit}")
        return verdict(lit_frames > 0, f"{event}: {len(seen)} shots all wide; the margins show the room in {lit_frames} of {len(pngs)} frames (need >= 1)")
    if mode == "cut":
        shot = int(argv[4])
        wide = [s for s in seen if s[0] == shot]
        if not wide or any(s[3] != "wide" for s in wide) or any(s[3] != "matte" for s in seen if s[0] != shot):
            return verdict(False, f"{event}: shot @{shot} must be the only wide one: {seen[:8]}")
        order = [s[2] for s in seen]
        start = wide[0][2]
        later = [f for f in order if f > start]
        if not later:
            return verdict(False, f"{event}: shot @{shot} has no cut after it in the log: {seen[:8]}")
        end = later[0]  # the next shot's first flip: the update that decides the picture runs at flip F (p4pc_flip_count, the presents so far) and the picture is presented as flip F + 1, so the frames
        #                 start < n <= end are wide and the frames n > end are matted
        frames = {}
        for pair in argv[5:]:
            n, path = pair.split(":", 1)
            frames[int(n)] = path
        before = [n for n in frames if start < n <= end]
        after = [n for n in frames if n > end]
        if not before or not after:
            return verdict(False, f"{event}: no captured frame on both sides of the cut at flip {end}: {sorted(frames)}")
        state = {}
        for n, path in frames.items():
            left, right, _ = strips(path)
            state[n] = "matte" if flat(left) and flat(right) else "wide"  # a matte is one flat colour (black, or the colour of a fade over it); a wide margin shows the room
        bad = [(n, state[n]) for n in before if state[n] != "wide"] + [(n, state[n]) for n in after if state[n] != "matte"]
        return verdict(not bad, f"{event}@{shot}: the cut is decided at flip {end} (frames up to {end} wide, from {end + 1} matted): frames {sorted(state.items())}; wrong side: {bad}")
    print(__doc__, file=sys.stderr)
    return 2


if __name__ == "__main__":
    sys.exit(main(sys.argv))
