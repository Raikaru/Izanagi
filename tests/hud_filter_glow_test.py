#!/usr/bin/env python3
"""Tests for the sharp-against-pixel glow oracle, without retail data."""
import tempfile
from pathlib import Path
import unittest

import hud_filter_glow
from png_diff import write_png

WIDTH, HEIGHT = 704, 64             # wider than the native 640: the HUD filter is in play


class HudFilterGlow(unittest.TestCase):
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

    @staticmethod
    def glow(x, y):                       # a smooth radial gradient
        d = ((x - 352) ** 2 + (y - 32) ** 2) ** 0.5
        v = max(0, 255 - int(d * 0.7))
        return (v, v, 255)

    @staticmethod
    def blocks(x, y):                     # the same gradient sampled once per 32x32 block: what sharp made of a magnified texture
        return HudFilterGlow.glow(x // 32 * 32 + 16, y // 32 * 32 + 16)

    def verdict(self, a, b):
        width, _, mean, over = hud_filter_glow.compare(a, b)
        return hud_filter_glow.judge(width, mean, over)[0]

    def test_a_smooth_glow_matches_itself_and_a_sparse_one_level_drift(self):
        a = self.png("a.png", self.glow)
        self.assertTrue(self.verdict(a, self.png("b.png", lambda x, y: tuple(max(0, c - (x % 4 == 0)) for c in self.glow(x, y)))))

    def test_blocks_fail(self):
        self.assertFalse(self.verdict(self.png("a.png", self.glow), self.png("b.png", self.blocks)))

    def test_a_native_size_capture_is_not_a_judgement(self):
        small = self.png("s.png", self.glow, 640, 8)
        self.assertFalse(self.verdict(small, small))

    def test_different_sizes_are_an_error(self):
        a, b = self.png("a.png", self.glow), self.png("b.png", self.glow, WIDTH, HEIGHT + 2)
        with self.assertRaises(ValueError):
            hud_filter_glow.compare(a, b)


if __name__ == "__main__":
    unittest.main()
