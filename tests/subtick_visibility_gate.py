#!/usr/bin/env python3
"""Check the All-Out prompt and a flying Shadow over two ticks at 90 FPS.

Run with the same private inputs as save_play_gate.sh and an absolute path to p4pc64.
"""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from png_diff import read_png


def visible_pixels(path, scene):
    width, height, channels, pixels = read_png(path)
    if scene == "allout":
        # The gold stripe behind Yosuke stays clear of the message and HUD.
        box = (0, 0, 190, 200)
    else:
        # Violet body against the orange corridor, away from the minimap.
        box = (240, 120, 370, 220)
    if (width, height) != (853, 448):
        raise ValueError(f"unexpected capture size {width}x{height}")
    left, top, right, bottom = box
    count = 0
    for y in range(top, bottom):
        for x in range(left, right):
            i = (y * width + x) * channels
            r, g, b = pixels[i:i + 3]
            if scene == "allout":
                count += r > 210 and g > 140 and b < 50
            else:
                count += b > r and b > g + 15
    return count


def check(program, scene):
    if scene == "allout":
        seed, walk, date = "story0523tv", "save0523tv_to_bathhouse_5f.walk", "5/23"
        first, minimum = 17242, 8000  # visible ~16,000, absent <200
    else:
        seed, walk, date = "story0522direct", "save0522direct_to_bathhouse_4f.walk", "5/22"
        first, minimum = 4033, 1100  # full body ~1,650, edge-on <700
    frames = range(first, first + 6)
    with tempfile.TemporaryDirectory() as tmp:
        env = dict(os.environ, P4PC_CONFIG="none", P4PC_FRAMERATE="90", P4PC_WALK_GAME="1",
                   P4PC_VIRTUAL_CLOCK="1", P4PC_TURBO_WINDOW="1", P4PC_ASPECT="16:9",
                   P4PC_WINDOW_W="1280", P4PC_WINDOW_H="720", P4PC_RESOLUTION="scale:1",
                   P4PC_PRESENT="blit", P4PC_CAPTURE_FRAMES=",".join(map(str, frames)),
                   P4PC_CAPTURE_PNG=str(Path(tmp) / "frame-%d.png"))
        gate = Path(__file__).resolve().with_name("save_play_gate.sh")
        result = subprocess.run(["sh", str(gate), str(Path(program).resolve()), str(frames.stop),
                                 f"-1:-1,{date}", seed, walk], env=env)
        if result.returncode:
            return result.returncode
        counts = [visible_pixels(Path(tmp) / f"frame-{frame}.png", scene) for frame in frames]
        print(scene, "visible pixels", counts)
        return int(min(counts) < minimum)


if __name__ == "__main__":
    for scene in ("shadow", "allout"):
        status = check(sys.argv[1], scene)
        if status:
            sys.exit(status)
