#!/usr/bin/env python3
"""Tests for the fusion glow's rectangle oracle, without retail data."""
import tempfile
from pathlib import Path
import unittest

import fusion_glow_notch
from png_diff import write_png

WIDTH, HEIGHT = 704, 528            # 1.1 times the canvas: wider than the native 640


def glow(cut):
    def fill(x, y):
        cx, cy = x / 1.1, y / 1.1       # canvas units
        d = ((cx - 320.0) ** 2 + (cy - 150.0) ** 2) ** 0.5
        v = max(20.0, 90.0 - d * 0.2)
        if cut and 288 <= cx < 448 and 14 <= cy < 50:
            v -= 5.0
        return (int(v), int(v), int(v))
    return fill


class FusionGlowNotch(unittest.TestCase):
    def setUp(self):
        self.tmp = tempfile.TemporaryDirectory()
        self.addCleanup(self.tmp.cleanup)
        self.dir = Path(self.tmp.name)

    def png(self, name, fill, width=WIDTH, height=HEIGHT):
        pixels = bytearray()
        for y in range(height):
            for x in range(width):
                pixels += bytes(fill(x, y))
        path = self.dir / name
        write_png(path, width, height, bytes(pixels))
        return path

    def test_smooth_glow_passes(self):
        good, _ = fusion_glow_notch.judge(*fusion_glow_notch.step(self.png("smooth.png", glow(False))))
        self.assertTrue(good)

    def test_cut_rectangle_fails(self):
        good, why = fusion_glow_notch.judge(*fusion_glow_notch.step(self.png("cut.png", glow(True))))
        self.assertFalse(good)
        self.assertIn("rectangle", why)

    def test_missing_glow_and_native_size_are_refused(self):
        self.assertFalse(fusion_glow_notch.judge(5.0, 5.0)[0])
        with self.assertRaises(ValueError):
            fusion_glow_notch.step(self.png("native.png", glow(False), 640, 448))


if __name__ == "__main__":
    unittest.main()
