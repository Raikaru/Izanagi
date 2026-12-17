#!/usr/bin/env python3
"""tools/make_icons.py draws packaging/org.p4pc.game.svg (read from the file, not a copy of its shapes): the tile, the TV and its screen land where the design puts
them at every icon size, the .ico/.icns containers list the sizes they promise, and an SVG feature the drawer does not implement is refused instead of
drawn wrongly. No game files."""
import os
import struct
import sys
import tempfile
import unittest
import xml.etree.ElementTree as ET

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools"))
import make_icons  # noqa: E402

TILE, YELLOW = (0x0B, 0x0B, 0x0D), (0xFF, 0xD8, 0x00)


def px(rgba, size, fx, fy):
    o = (int(fy * size) * size + int(fx * size)) * 4
    return tuple(rgba[o:o + 4])


def near(c, want, tol=40):
    return all(abs(a - b) <= tol for a, b in zip(c[:3], want))


class MakeIconsTest(unittest.TestCase):
    def test_design_lands_where_the_svg_puts_it(self):
        for size in (16, 32, 64, 256):
            rgba = make_icons.draw(size)
            self.assertEqual(px(rgba, size, 0.0, 0.0)[3], 0, "the tile's rounded corner is transparent (%d px)" % size)
            self.assertEqual(px(rgba, size, 0.5, 0.02)[3], 255)
            self.assertTrue(near(px(rgba, size, 0.07, 0.5), TILE), "tile, left of the TV (%d px)" % size)
            self.assertTrue(near(px(rgba, size, 0.5, 0.33), YELLOW, 20), "the TV body's top bezel (%d px)" % size)
            self.assertTrue(near(px(rgba, size, 0.5, 0.63), YELLOW, 20) or size < 64, "a yellow scanline in the screen (%d px)" % size)
            self.assertTrue(near(px(rgba, size, 0.83, 0.50), YELLOW, 20), "the TV body's right bezel (%d px)" % size)

    def test_screen_has_dark_gaps_between_scanlines(self):
        size = 256
        rgba = make_icons.draw(size)
        col = [px(rgba, size, 0.62, y / size)[:3] for y in range(int(0.40 * size), int(0.80 * size))]
        dark = sum(1 for c in col if near(c, TILE))
        yellow = sum(1 for c in col if near(c, YELLOW, 20))
        self.assertGreater(dark, 30)
        self.assertGreater(yellow, 30)

    def test_containers(self):
        ico = make_icons.ico_bytes()
        self.assertEqual(struct.unpack_from("<HHH", ico), (0, 1, len(make_icons.ICO_SIZES)))
        icns = make_icons.icns_bytes()
        self.assertEqual(icns[:4], b"icns")
        self.assertEqual(struct.unpack_from(">I", icns, 4)[0], len(icns))
        for tag in (t for _, t in make_icons.ICNS_TYPES):
            self.assertIn(tag, icns)

    def test_android_launcher_icon_matches_the_svg(self):
        """The committed XML vector drawables are what the SVG generates (regenerate with --android-res), and are well-formed with an adaptive icon wired in."""
        res = os.path.join(HERE, "..", "android", "app", "src", "main", "res")
        want = make_icons.android_res()
        self.assertIn("mipmap-anydpi-v26/ic_launcher.xml", want)
        self.assertIn("mipmap/ic_launcher_round.xml", want)
        for rel, text in want.items():
            ET.fromstring(text)
            with open(os.path.join(res, rel), encoding="utf-8", newline="") as f:
                self.assertEqual(f.read(), text, "%s is stale: run tools/make_icons.py --android-res android/app/src/main/res" % rel)
        self.assertIn("#FF0B0B0D", want["values/ic_launcher_background.xml"])
        manifest = open(os.path.join(HERE, "..", "android", "app", "src", "main", "AndroidManifest.xml"), encoding="utf-8").read()
        self.assertIn('android:icon="@mipmap/ic_launcher"', manifest)
        self.assertIn('android:roundIcon="@mipmap/ic_launcher_round"', manifest)

    def test_unsupported_svg_is_refused(self):
        head = '<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 512 512">'
        for body, why in (('<circle cx="1" cy="1" r="1"/>', "element"), ('<rect width="9" height="9" opacity=".5"/>', "opacity"),
                          ('<path d="M0 0l5 5" stroke="#000000"/>', "path"), ('<rect width="9" height="9" fill="red"/>', "colour"),
                          ('<path d="M0 0L5 5" fill="none" stroke="#000000"/>', "round")):
            with tempfile.TemporaryDirectory() as d:
                p = os.path.join(d, "t.svg")
                with open(p, "w") as f:
                    f.write(head + body + "</svg>")
                with self.assertRaises(ValueError, msg=why):
                    make_icons.parse_svg(p)


if __name__ == "__main__":
    unittest.main()
