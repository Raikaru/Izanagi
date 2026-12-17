#!/usr/bin/env python3
"""Boundary tests for the widescreen effect-edge oracle, without retail data."""
import random
import tempfile
from pathlib import Path
import unittest

import effect_edges
from png_diff import write_png

WIDTH, HEIGHT = 320, 180          # 16:9; margin = (320 - 240) // 2 = 40


class EffectEdges(unittest.TestCase):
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

    def test_forecast_needs_noise_and_ring_in_both_margins(self):
        rng = random.Random(7)
        margin = effect_edges.margin(WIDTH, HEIGHT)

        def frame(noise, ring):
            def fill(x, y):
                inside = margin <= x < WIDTH - margin
                if ring and x < margin and y < HEIGHT // 3:
                    return (255, 160, 20)
                if inside or noise:
                    value = 40 + rng.randrange(0, 24)
                    return (value, value, value)
                return (30, 30, 30)
            return fill

        self.assertTrue(effect_edges.forecast(self.png("a.png", frame(True, True)))[0])
        self.assertFalse(effect_edges.forecast(self.png("b.png", frame(False, True)))[0])   # flat margins
        self.assertFalse(effect_edges.forecast(self.png("c.png", frame(True, False)))[0])   # ring clipped at the 4:3 edge

    def test_card_screen_needs_decoration_in_the_margins(self):
        def decorated(x, y):
            return (255, 240, 120) if (x // 8 + y // 8) % 3 == 0 else (255, 231, 45)

        def clipped(x, y):
            inside = effect_edges.margin(WIDTH, HEIGHT) <= x < WIDTH - effect_edges.margin(WIDTH, HEIGHT)
            return decorated(x, y) if inside else (255, 231, 45)

        self.assertTrue(effect_edges.card_screen([self.png("a.png", decorated)])[0])
        self.assertFalse(effect_edges.card_screen([self.png("b.png", clipped)])[0])
        self.assertFalse(effect_edges.card_screen([self.png("c.png", decorated), self.png("d.png", clipped)])[0])

    def test_loading_needs_the_spinner_clear_of_the_right_edge(self):
        right = int(WIDTH * .93)

        def spinner(smear):
            def fill(x, y):
                corner = y >= int(HEIGHT * .8) and right - 6 <= x < right + 6
                tail = smear and y >= int(HEIGHT * .85) and right - 6 <= x < WIDTH
                return (230, 230, 230) if corner or tail else (0, 0, 0)
            return fill

        self.assertTrue(effect_edges.loading([self.png("a.png", spinner(False))])[0])
        self.assertFalse(effect_edges.loading([self.png("b.png", spinner(True))])[0])            # the smear to the right edge
        self.assertFalse(effect_edges.loading([self.png("c.png", lambda x, y: (0, 0, 0))])[0])   # no spinner at all
        self.assertFalse(effect_edges.loading([self.png("d.png", lambda x, y: (90, 90, 90))])[0])  # not a loading frame

    def test_camp_status_needs_the_yellow_backdrop_in_both_margins(self):
        margin = effect_edges.margin(WIDTH, HEIGHT)
        yellow, wall = (250, 230, 40), (160, 145, 110)

        stripe = (200, 30, 60)  # the nLine backdrop's stripes stand at the picture's right edge
        self.assertTrue(effect_edges.camp_status([self.png("a.png", lambda x, y: stripe if x >= int(WIDTH * 0.95) else yellow)])[0])
        # the backdrop's stripes cut at the 4:3 canvas: nothing but yellow in the outer 12 % of the picture
        self.assertFalse(effect_edges.camp_status([self.png("a2.png", lambda x, y: yellow)])[0])
        # the backdrop 4 units short of the left edge of the 4:3 screen: the left margin shows the field's wall colour
        self.assertFalse(effect_edges.camp_status([self.png("b.png", lambda x, y: wall if x < margin else (stripe if x >= int(WIDTH * 0.95) else yellow))])[0])
        self.assertFalse(effect_edges.camp_status([self.png("c.png", lambda x, y: wall if x >= WIDTH - margin else yellow)])[0])
        self.assertFalse(effect_edges.camp_status([self.png("d.png", lambda x, y: yellow, 240, 180)])[0])  # a 4:3 capture

    def test_camp_slink_needs_the_art_past_the_canvas(self):
        margin = effect_edges.margin(WIDTH, HEIGHT)
        edge = WIDTH - margin

        def page(flower, portrait):
            def fill(x, y):
                if flower and y < HEIGHT // 4 and edge <= x < edge + 8:
                    return (255, 255, 127)  # the flower's pale yellow
                if portrait and y >= HEIGHT // 3 and edge <= x < edge + 8:
                    return (255, 255, 127)
                return (250, 230, 40)
            return fill

        whole, cut = self.png("w.png", page(True, True)), self.png("c.png", page(False, False))
        self.assertTrue(effect_edges.camp_slink([whole, self.png("w2.png", page(True, False))])[0])
        self.assertFalse(effect_edges.camp_slink([cut, whole])[0])                                      # the flower cut at the canvas
        self.assertFalse(effect_edges.camp_slink([whole, cut])[0])                                      # the flower cut on a detail page
        self.assertFalse(effect_edges.camp_slink([self.png("p.png", page(True, False))])[0])            # the portrait cut on the list

    def test_title_menu_needs_the_photograph_in_the_right_margin(self):
        margin = effect_edges.margin(WIDTH, HEIGHT)
        yellow, floor = (250, 230, 40), (190, 160, 110)

        self.assertTrue(effect_edges.title_menu([self.png("a.png", lambda x, y: floor if x >= WIDTH - margin else yellow)])[0])
        # the photograph cut at the 4:3 canvas: the backdrop's yellow all the way to the edge
        self.assertFalse(effect_edges.title_menu([self.png("b.png", lambda x, y: yellow)])[0])
        self.assertFalse(effect_edges.title_menu([self.png("c.png", lambda x, y: floor, 240, 180)])[0])  # a 4:3 capture

    def test_town_map_needs_the_ring_in_the_left_margin(self):
        margin = effect_edges.margin(WIDTH, HEIGHT)
        ring, map_photo = (250, 230, 40), (120, 130, 60)

        self.assertTrue(effect_edges.town_map([self.png("a.png", lambda x, y: ring if x < margin // 2 and y > HEIGHT // 2 else map_photo)])[0])
        # the interface centred: the left margin is the map's photograph
        self.assertFalse(effect_edges.town_map([self.png("b.png", lambda x, y: map_photo)])[0])
        self.assertFalse(effect_edges.town_map([self.png("c.png", lambda x, y: ring, 240, 180)])[0])  # a 4:3 capture
    def test_dojima_edge_refuses_the_void_in_the_lower_right(self):
        road = (70, 70, 66)

        self.assertTrue(effect_edges.dojima_edge([self.png("a.png", lambda x, y: road)])[0])
        # the road cut at the right: black from the lower right edge in (a 21:9 picture: the 85 % column on)
        self.assertFalse(effect_edges.dojima_edge([self.png("b.png", lambda x, y: (0, 0, 0) if x > WIDTH * 0.9 and y > HEIGHT // 2 else road)])[0])
        self.assertFalse(effect_edges.dojima_edge([self.png("c.png", lambda x, y: road, 240, 180)])[0])  # a 4:3 capture

    def test_card_screen_refuses_blocks_where_circles_belong(self):
        margin = effect_edges.margin(WIDTH, HEIGHT)

        def circle(x, y):          # a disc (radius 50) just inside the left edge of the 4:3 canvas, over a clean margin
            return (255, 174, 32) if (x - margin - 60) ** 2 + (y - 90) ** 2 < 50 ** 2 else (255, 231, 45)

        def block(x, y):           # the same disc with a rectangle in the margin (the stale stencil of the rows drawn before)
            return (255, 174, 32) if (x - margin - 60) ** 2 + (y - 90) ** 2 < 50 ** 2 or (10 <= x < margin and 0 <= y < 150) else (255, 231, 45)

        def straddling(x, y):      # a disc across the edge of the canvas: its edge in the margin is curved
            return (255, 174, 32) if (x - margin) ** 2 + (y - 90) ** 2 < 50 ** 2 else (255, 231, 45)

        self.assertLess(effect_edges.straight_edge(*self.pixels(self.png("c.png", circle)), 3, margin - 2), effect_edges.STRAIGHT_EDGE_LIMIT)
        self.assertLess(effect_edges.straight_edge(*self.pixels(self.png("s.png", straddling)), 3, margin - 2), effect_edges.STRAIGHT_EDGE_LIMIT)
        self.assertGreaterEqual(effect_edges.straight_edge(*self.pixels(self.png("b.png", block)), 3, margin - 2), effect_edges.STRAIGHT_EDGE_LIMIT)

    def pixels(self, path):
        width, height, channels, pixels = effect_edges.read_png(path)
        return pixels, channels, width, height

    def test_tunnel_counts_flat_margins_that_differ_from_the_picture(self):
        def fill(side):
            margin = effect_edges.margin(WIDTH, HEIGHT)

            def pixel(x, y):
                if x < margin or x >= WIDTH - margin:
                    return side
                return (150, 150, 150) if (x + y) % 5 else (60, 60, 60)
            return pixel

        good = [self.png("g%d.png" % i, fill((140, 140, 140))) for i in range(4)]
        bad = [self.png("b%d.png" % i, fill((255, 255, 255))) for i in range(40)]
        self.assertTrue(effect_edges.tunnel(good)[0])
        self.assertFalse(effect_edges.tunnel(bad)[0])

    def test_battle_frame_stands_where_the_layout_puts_it(self):
        # 16:9 (320x180): the frame (border 8 canvas units wide) centred, moved left by the portraits' room; 21:9 (420x180): centred.
        def frame(width, height, border_left, border_right):
            def fill(x, y):
                dark = any(a <= x <= b for a, b in (border_left, border_right)) and 30 < y < 150
                return (0, 0, 0) if dark else (150, 150, 150)
            return fill

        for width in (320, 420):
            left, right, portrait, unit = effect_edges.battle_frame_span(width, HEIGHT)
            border = 8 * unit
            ok = self.png("ok%d.png" % width, frame(width, HEIGHT, (int(left), int(left + border)), (int(right - border), int(right))), width)
            self.assertTrue(effect_edges.battle_frame([ok])[0], effect_edges.battle_frame([ok]))
            # the 4:3-only frame (left alone at the canvas) and the stretched frame (to the target's edges) both fail
            cl = effect_edges.margin(width, HEIGHT)
            stretched = self.png("st%d.png" % width, frame(width, HEIGHT, (int(width * .06), int(width * .06 + border)),
                                                            (int(width * .94 - border), int(width * .94))), width)
            self.assertFalse(effect_edges.battle_frame([stretched])[0])
            hung = self.png("hg%d.png" % width, frame(width, HEIGHT, (cl + int(40 * unit), cl + int(48 * unit)),
                                                      (width - 2 * int(unit) - int(border), width - 2 * int(unit))), width)
            self.assertFalse(effect_edges.battle_frame([hung])[0])
        # 16:9 puts the frame where Persona 4 Golden does (10.5 % to 84.2 % of the width), left of the portraits, with room
        left, right, portrait, unit = effect_edges.battle_frame_span(320, HEIGHT)
        self.assertGreaterEqual(portrait - right, 6 * unit)
        outer_left = left - (effect_edges.tv_warp_x(40) - effect_edges.tv_warp_x(32)) * unit
        outer_right = right + (effect_edges.tv_warp_x(607) - effect_edges.tv_warp_x(599)) * unit
        self.assertAlmostEqual(outer_left / 320, 0.105, delta=0.004)
        self.assertAlmostEqual(outer_right / 320, 0.842, delta=0.004)
        # the spin circle's right end is 4 canvas units from the right edge, Golden's size (the retail portrait 1.3 times as large)
        self.assertAlmostEqual(effect_edges.party_x(589), 636)
        self.assertAlmostEqual(effect_edges.party_x(497.5) - effect_edges.party_x(582), -84.5 * 1.3)
        # a wide picture keeps it centred
        left, right, portrait, unit = effect_edges.battle_frame_span(420, HEIGHT)
        self.assertAlmostEqual((left + right) / 2, 210 + (effect_edges.tv_warp_x(40) + effect_edges.tv_warp_x(599) - 640) / 2 * unit, places=3)
        # Golden's width: 629 canvas units between the outer edges (2830 of 3840 pixels at 16:9), the corner pieces unscaled
        self.assertAlmostEqual(effect_edges.tv_warp_x(607) - effect_edges.tv_warp_x(32), 629)
        self.assertAlmostEqual(effect_edges.tv_warp_x(60) - effect_edges.tv_warp_x(32), 28)
        self.assertAlmostEqual(629 * 0.75 / 640, 2830 / 3840, places=3)

    def test_wipe_seam_refuses_stray_pixels_in_the_closed_fade(self):
        black, seam = (0, 0, 0), (110, 100, 100)

        self.assertTrue(effect_edges.wipe_seam([self.png("a.png", lambda x, y: black)])[0])
        # a dotted seam of the scene along a ray: 1 pixel in 3 of a diagonal of 120 rows
        self.assertFalse(effect_edges.wipe_seam([self.png("b.png", lambda x, y: seam if x == 100 + y // 2 and y % 3 == 0 else black)])[0])
        # the fade not closed (the room still lit)
        self.assertFalse(effect_edges.wipe_seam([self.png("c.png", lambda x, y: (90, 80, 70))])[0])
        self.assertFalse(effect_edges.wipe_seam([self.png("d.png", lambda x, y: black, 240, 180)])[0])  # a 4:3 capture

    def test_analysis_needs_the_names_end_where_the_four_by_three_frame_has_it(self):
        black, lime = (10, 10, 10), (137, 255, 31)
        canvas = HEIGHT * 4 // 3       # 240

        def name_end(x, y):            # the last letter: x 50 % to 53 % of the canvas, rows 30 % to 38 %
            return canvas * 0.50 <= x < canvas * 0.53 and HEIGHT * 0.31 <= y < HEIGHT * 0.37

        control = self.png("ctl.png", lambda x, y: lime if name_end(x, y) else black, canvas, HEIGHT)
        # the wide frame: the panel at the left edge, the letter where the 4:3 frame has it (a pixel off: the render is denser)
        kept = self.png("kept.png", lambda x, y: lime if name_end(x - 1, y) else black)
        # the letter hung from the right edge instead: nothing of it in the left canvas
        moved = self.png("moved.png", lambda x, y: lime if name_end(x - 80, y) else black)

        self.assertTrue(effect_edges.analysis([kept], [control])[0])
        self.assertFalse(effect_edges.analysis([moved], [control])[0])
        self.assertFalse(effect_edges.analysis([kept], [self.png("blank.png", lambda x, y: black, canvas, HEIGHT)])[0])  # no letter in the control: nothing to judge

    def test_a_four_by_three_capture_is_refused(self):
        path = self.png("sq.png", lambda x, y: (1, 2, 3), width=240, height=180)
        self.assertFalse(effect_edges.forecast(path)[0])
        self.assertFalse(effect_edges.card_screen([path])[0])
        self.assertFalse(effect_edges.tunnel([path])[0])


if __name__ == "__main__":
    unittest.main()
