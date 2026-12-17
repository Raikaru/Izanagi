#!/usr/bin/env python3
"""margin_motion.py on synthetic frames (no retail data)."""
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import margin_motion as mm

W, H = 200, 120


def frame(paint=None):
    pixels = bytearray([30, 40, 50] * (W * H))
    for (x0, y0, x1, y1, color) in paint or []:
        for y in range(y0, y1):
            for x in range(x0, x1):
                pixels[(y * W + x) * 3:(y * W + x) * 3 + 3] = bytes(color)
    return (W, H, 3, pixels)


class MarginMotionTest(unittest.TestCase):
    def test_still_margins_count_nothing(self):
        motion = mm.margin_motion([frame(), frame(), frame()], rows=(10, 100))
        self.assertEqual(motion, {"left": [0, 0], "right": [0, 0]})

    def test_a_limb_moving_in_the_left_margin_is_counted_on_that_side_only(self):
        a = frame([(2, 40, 6, 60, (200, 10, 10))])
        b = frame([(4, 40, 8, 60, (200, 10, 10))])
        motion = mm.margin_motion([a, b], rows=(10, 100))
        self.assertEqual(motion["right"], [0])
        self.assertGreater(motion["left"][0], 0)
        self.assertEqual(motion["left"][0], 2 * 20 * 2)  # two columns uncovered, two covered, 20 rows

    def test_rows_and_threshold(self):
        a = frame([(2, 40, 6, 60, (200, 10, 10))])
        b = frame()
        self.assertEqual(mm.changed_pixels(a, b, "left", 0.05, rows=(0, 30)), 0)
        self.assertEqual(mm.changed_pixels(a, b, "left", 0.05, rows=(0, 120), threshold=1000), 0)
        self.assertEqual(mm.changed_pixels(a, b, "left", 0.05, rows=(0, 120)), 4 * 20)

    def test_shapes_must_match(self):
        with self.assertRaises(ValueError):
            mm.changed_pixels(frame(), (W + 1, H, 3, bytearray(3 * (W + 1) * H)))


if __name__ == "__main__":
    unittest.main()
