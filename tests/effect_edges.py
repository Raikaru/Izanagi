#!/usr/bin/env python3
"""Edge coverage of the full-screen effects the widescreen mode has to carry past the 4:3 canvas (issue #12).

Each surface reads the retained window capture (`<capture>.win.png`: the presented drawable, side margins included) and
checks the margins, which a 4:3 canvas leaves empty: the forecast window's noise and its corner ring, the memory-card
screen's circles, the TV-entry tunnel. Statistics, not a reference image: they hold on any renderer, and they fail on
the 4:3-only behaviour (a flat margin)."""
from pathlib import Path
import argparse
import statistics
import sys

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from png_diff import read_png
from margin_motion import margin_motion


def margin(width, height):
    return (width - height * 4 // 3) // 2


def luma(pixels, channels, width, x, y):
    p = (y * width + x) * channels
    return (pixels[p] * 299 + pixels[p + 1] * 587 + pixels[p + 2] * 114) / 1000


def forecast(path):
    width, height, channels, pixels = read_png(path)
    cl = margin(width, height)
    if cl < 40:
        return False, f"no side margin ({cl}px): not a widescreen capture"
    y0, y1 = int(height * .45), int(height * .80)

    def gradient(x0, x1):
        total = count = 0
        for y in range(y0, y1, 2):
            for x in range(x0, x1 - 1, 2):
                total += abs(luma(pixels, channels, width, x, y) - luma(pixels, channels, width, x + 1, y))
                count += 1
        return total / count

    left, right = gradient(8, cl - 8), gradient(width - cl + 8, width - 8)
    ring = 0
    for y in range(0, int(height * .5), 2):
        for x in range(0, cl, 2):
            p = (y * width + x) * channels
            r, g, b = pixels[p:p + 3]
            ring += r > 200 and 120 < g < 200 and b < 80
    ok = left >= 2.0 and right >= 2.0 and ring >= 500
    return ok, f"noise_gradient left={left:.2f} right={right:.2f} (need >=2.0), ring_pixels_in_left_margin={ring} (need >=500)"


def straight_edge(pixels, channels, width, height, x0, x1):
    """The longest run of rows over which a colour change of more than 40 across three pixels (the capture is scaled up, an edge is soft) sits
    in the same column x0 < x < x1: the left edge of an orange block (the circles' colour showing through a stale stencil in the margin) is
    such a run; a circle's edge is curved (a circle of radius 150 px has a column run of about 35 rows, one of 360 px about 55)."""
    best = 0
    for x in range(x0, x1):
        run = 0
        for y in range(height):
            p = (y * width + x) * channels
            if max(abs(pixels[p + channels + k] - pixels[p - 2 * channels + k]) for k in range(3)) > 40:
                run += 1
                best = max(best, run)
            else:
                run = 0
    return best


STRAIGHT_EDGE_LIMIT = 90  # the blocks of the unfixed screen had a left edge of 135 rows


def card_screen(paths):
    results = []
    straight = []
    for path in paths:
        width, height, channels, pixels = read_png(path)
        cl = margin(width, height)
        if cl < 40:
            return False, f"no side margin ({cl}px): not a widescreen capture"
        base = tuple(pixels[(2 * width + 2) * channels:(2 * width + 2) * channels + 3])
        differing = total = 0
        # The dark list band crosses the whole picture; the circles show above and below it.
        for x0, x1 in ((2, cl - 2), (width - cl + 2, width - 2)):
            for ya, yb in ((.04, .27), (.53, .95)):
                for y in range(int(height * ya), int(height * yb), 3):
                    for x in range(x0, x1, 3):
                        p = (y * width + x) * channels
                        differing += max(abs(a - b) for a, b in zip(pixels[p:p + 3], base)) > 6
                        total += 1
        results.append(differing / total)
        straight.append(max(straight_edge(pixels, channels, width, height, 3, cl - 2),
                            straight_edge(pixels, channels, width, height, width - cl + 3, width - 2)))
    ok = all(value >= 0.05 for value in results) and all(value < STRAIGHT_EDGE_LIMIT for value in straight)
    return ok, ("margin_decoration=" + ",".join(f"{value:.3f}" for value in results) + " (each need >=0.05), longest_straight_edge_in_margins=" +
                ",".join(str(value) for value in straight) + f" (each need <{STRAIGHT_EDGE_LIMIT}: circles are curved)")


def tunnel(paths):
    popping = 0
    for path in paths:
        width, height, channels, pixels = read_png(path)
        cl = margin(width, height)
        if cl < 40:
            return False, f"no side margin ({cl}px): not a widescreen capture"

        def region(x0, x1):
            values = [luma(pixels, channels, width, x, y) for y in range(0, height, 6) for x in range(x0, x1, 6)]
            return statistics.mean(values), statistics.pstdev(values)

        centre = region(cl + 2, width - cl - 2)[0]
        for mean, spread in (region(2, cl - 2), region(width - cl + 2, width - 2)):
            popping += spread < 12 and abs(mean - centre) > 40
    ok = popping <= 10
    return ok, f"flat_margins_off_the_picture={popping} over {len(paths)} frames (limit 10; the 4:3-only tunnel had 32 of 60)"


TV_GROW = 27  # the frame's straight edges are 2 x 27 canvas units longer than the retail frame's 575 (Golden's 16:9 frame: 2830 of 3840 pixels)


def tv_warp_x(x):
    """src/render/p4gl_im2d.c tv_warp_x: the retail frame (canvas x 32..607) grows by TV_GROW per side; its 40 end units move unscaled."""
    if x <= 72:
        return x - TV_GROW
    if x >= 567:
        return x + TV_GROW
    return x - TV_GROW + 2 * TV_GROW * (x - 72) / (567 - 72)


def party_x(x):
    """src/render/p4gl_im2d.c party_x: the party portraits are drawn 1.3 times as large, the right end of the circle the COMMAND lettering spins
    on (retail x 589) 4 canvas units from the right edge."""
    return 636 + 1.3 * (x - 589)


def battle_frame_span(width, height):
    """Where the battle TV frame's dark border (retail 4:3 canvas x 40..599, grown as above) and the party portraits' left edge (the retail
    circle at x 497.5 after party_x, hung from the right edge) are in a `width` x `height` window, in pixels: the frame is Golden's width (629
    canvas units), centred, but moves left (src/render/p4gl_im2d.c TV layout) as far as Persona 4 Golden moves it at 16:9 (10.5 % to 84.2 % of the
    width: 22.6 canvas units, none at 21:9 and wider) or as the portraits need to stay 8 canvas units outside it."""
    unit = height * 4 / 3 / 640
    ratio = width / (height * 4 / 3)
    cl = (width - height * 4 / 3) / 2
    left, right = cl + tv_warp_x(40) * unit, cl + tv_warp_x(599) * unit
    portrait = width - (640 - party_x(497.5)) * unit
    wide = (ratio - 1) * 3 if ratio <= 4 / 3 else 1 - (ratio - 4 / 3) / (1.75 - 4 / 3)
    shift = min(0.0, portrait - 8 * unit - (cl + tv_warp_x(607) * unit), -22.6 * unit * max(0.0, wide))
    return left + shift, right + shift, portrait, unit


def dark_columns(pixels, channels, width, height, y0, y1, limit=12, share=0.4):
    """The runs of columns whose rows y0..y1 are mostly near-black (the TV frame's border runs down both sides)."""
    rows = range(int(height * y0), int(height * y1), 3)
    runs, start = [], None
    for x in range(width + 1):
        dark = x < width and sum(luma(pixels, channels, width, x, y) < limit for y in rows) >= share * len(rows)
        if dark and start is None:
            start = x
        elif not dark and start is not None:
            runs.append((start, x - 1))
            start = None
    return runs


def battle_frame(paths):
    """The battle command menu's TV frame is one frame in the picture, not stretched over the target: its dark side borders stand where
    battle_frame_span() puts them (at 16:9 where Golden puts it, 21:9 and wider centred), the right border keeps clear of
    the party portraits hanging from the right edge, and no dark border runs down the right margin. The frame is Golden's width:
    629 canvas units (73.7 % of a 16:9 picture) between its outer edges."""
    report = []
    for path in paths:
        width, height, channels, pixels = read_png(path)
        cl = margin(width, height)
        if cl < 40:
            return False, f"no side margin ({cl}px): not a widescreen capture"
        left, right, portrait, unit = battle_frame_span(width, height)
        tolerance = 12 * unit
        runs = [run for run in dark_columns(pixels, channels, width, height, .25, .65) if run[1] - run[0] >= 4 * unit]
        got_left = any(abs(a - left) <= tolerance for a, _ in runs)
        got_right = any(abs(b - right) <= tolerance for _, b in runs)
        beyond = [run for run in runs if run[1] > right + tolerance]
        clear = not got_right or right < portrait - 4 * unit
        ok = got_left and got_right and not beyond and clear
        report.append((ok, f"left={left:.0f}{'' if got_left else '(missing)'} right={right:.0f}{'' if got_right else '(missing)'} portraits={portrait:.0f}"
                           f" beyond={[(a, b) for a, b in beyond]}"))
    return all(ok for ok, _ in report), "; ".join(detail for _, detail in report) + " (the stretched frame ran down the right margin and into the portraits)"


def calendar(paths):
    """The date-change calendar's weekday row runs on into the side margins (cut at the 4:3 canvas before)."""
    total = 0
    for path in paths:
        width, height, channels, pixels = read_png(path)
        cl = margin(width, height)
        if cl < 40:
            return False, f"no side margin ({cl}px): not a widescreen capture"
        for x0, x1 in ((2, cl - 2), (width - cl + 2, width - 2)):
            for y in range(int(height * .5), int(height * .85), 2):
                for x in range(x0, x1, 2):
                    total += luma(pixels, channels, width, x, y) > 30
    ok = total >= 800
    return ok, f"margin_row_pixels={total} over {len(paths)} frames (need >=800; the 4:3-only calendar had 47)"


def loading(paths):
    """The loading screen is black with the spinner turning at its right corner (the corner is anchored to the right edge of the wide picture, RIGHT layout). The widescreen void
    fill extended the spinner's pixels across the right margin to the edge of the picture (public issue 43): the last 2.5 % of the columns must stay black on every frame, the
    centre of the picture is black, and the spinner itself (the corner, 88 % to 97.5 % of the width, the lower quarter) is there on most frames."""
    worst_strip = spinner_frames = 0
    for path in paths:
        width, height, channels, pixels = read_png(path)
        cl = margin(width, height)
        if cl < 40:
            return False, f"no side margin ({cl}px): not a widescreen capture"

        def lit(x0, x1, y0, y1, step):
            return sum(1 for y in range(y0, y1, step) for x in range(x0, x1, step) if max(pixels[(y * width + x) * channels:(y * width + x) * channels + 3]) > 12)

        if lit(cl, width - cl, 0, height, 8):
            return False, f"{path}: the centre of the picture is not black: not a loading frame"
        worst_strip = max(worst_strip, lit(int(width * .975), width, 0, height, 1))
        spinner_frames += lit(int(width * .88), int(width * .975), int(height * .75), height, 1) >= 200
    ok = worst_strip == 0 and spinner_frames * 2 >= len(paths)
    return ok, (f"right_strip_pixels={worst_strip} (need 0: the smeared spinner had ~2,600 per frame), frames_with_spinner={spinner_frames} of {len(paths)} (need at least half)")


def camp_status(paths):
    """The camp menu's Status page covers the wide picture: its backdrop quad ran from x -4 to 636, so centred it left the margins with the field's wall colour and the weather
    HUD drawn over it (public issue 44). Two things are guarded. (1) No hole: both side margins (rows 5 % to 95 %) are the page's backdrop, yellow except for the nLine stripes
    (>= 0.70 yellow: the 4:3-only backdrop had 0.014, so a field-coloured margin fails by a wide gap). (2) The stripes reach the picture's edge as Golden's do: the outer 12 % of the
    width (rows 5 % to 95 %) holds the stripes' colours in >= 25 % of its samples (the stripes cut at the 4:3 canvas left it plain yellow: 0.03; the one fill measures 0.44)."""
    worst = 1.0
    stripes = 1.0
    for path in paths:
        width, height, channels, pixels = read_png(path)
        cl = margin(width, height)
        if cl < 40:
            return False, f"no side margin ({cl}px): not a widescreen capture"
        yellow = total = 0
        for x0, x1 in ((4, cl - 4), (width - cl + 4, width - 4)):
            for y in range(int(height * .05), int(height * .95), 3):
                for x in range(x0, x1, 3):
                    p = (y * width + x) * channels
                    r, g, b = pixels[p:p + 3]
                    yellow += r > 200 and g > 170 and b < 150
                    total += 1
        worst = min(worst, yellow / total)
        coloured = samples = 0
        for y in range(int(height * .05), int(height * .95), 3):
            for x in range(int(width * .88), width - 2, 2):
                p = (y * width + x) * channels
                r, g, b = pixels[p:p + 3]
                coloured += not (r > 200 and g > 170 and b < 150)
                samples += 1
        stripes = min(stripes, coloured / samples)
    return worst >= 0.70 and stripes >= 0.25, f"yellow_share_of_the_margins_worst={worst:.3f} over {len(paths)} frames (need >=0.70), stripe_share_of_the_outer_12_percent_worst={stripes:.3f} (need >=0.25)"


def beyond_canvas_rows(pixels, channels, width, height, y0, y1):
    """Rows of y0..y1 (shares of the height) where a pixel just right of the 4:3 canvas's right edge (2 to 13 pixels past it) is the pale yellow of the Social Link page's flower and
    portrait glow (255, 255, 127, within 12): the backdrop there is the page's yellow or its stripes (the nLine backdrop fills the picture), never that pale yellow, so it is art the
    page drew past the canvas. Still guarded: the art is whole past the canvas (the cut flower had 0 such rows, the whole one 26 to 37; the portrait list rows 0 cut, 375 whole)."""
    cl = margin(width, height)
    rows = 0
    for y in range(int(height * y0), int(height * y1)):
        for x in range(width - cl + 2, width - cl + 14, 2):
            p = (y * width + x) * channels
            if max(abs(a - b) for a, b in zip(pixels[p:p + 3], (255, 255, 127))) <= 12:
                rows += 1
                break
    return rows


def camp_slink(paths):
    """The camp menu's S.Link page: its portrait and its rotating flower reach past the right edge of the 4:3 screen and are not cut at the 4:3 canvas in a wide picture (public
    issue 44; the flower also turns on the detail pages). The first frame is the list (portrait and flower), the others detail pages (flower): rows in the top 27 % with art just
    past the canvas edge (flower: the cut flower had none, the whole one 31 to 37), and on the list the lower rows (portrait: 0 cut, 152 whole)."""
    flower, portrait = [], 0
    for i, path in enumerate(paths):
        width, height, channels, pixels = read_png(path)
        if margin(width, height) < 40:
            return False, f"no side margin ({margin(width, height)}px): not a widescreen capture"
        flower.append(beyond_canvas_rows(pixels, channels, width, height, 0, .27))
        if i == 0:
            portrait = beyond_canvas_rows(pixels, channels, width, height, .27, 1)
    ok = all(rows >= 15 for rows in flower) and portrait >= 60
    return ok, f"flower_rows_past_the_canvas={flower} (each need >=15; cut: 0), portrait_rows_past_the_canvas={portrait} (need >=60; cut: 0)"


def title_menu(paths):
    """The title menu's photograph hangs from the right edge of the wide picture: its right margin shows the corridor (the beige, wooden photograph), where the
    photograph cut at the 4:3 canvas left the yellow of the backdrop and a vertical edge (public issue 44). Pixels of the right margin (rows 5 % to 62 %) that are
    neither saturated yellow/orange nor white: 0.155 with the photograph, 0 without."""
    best = 0.0
    for path in paths:
        width, height, channels, pixels = read_png(path)
        cl = margin(width, height)
        if cl < 40:
            return False, f"no side margin ({cl}px): not a widescreen capture"
        total = photo = 0
        for y in range(int(height * .05), int(height * .62), 3):
            for x in range(width - cl + 6, width - 6, 3):
                p = (y * width + x) * channels
                r, g, b = pixels[p:p + 3]
                luma = (299 * r + 587 * g + 114 * b) / 1000
                photo += max(r, g, b) - min(r, g, b) < 110 and 60 < luma < 225
                total += 1
        best = max(best, photo / total)
    return best >= 0.08, f"photograph_share_of_the_right_margin_best={best:.3f} over {len(paths)} frames (need >=0.08; the 4:3-only polygon had 0)"


def town_map(paths):
    """The town map (Go into town): the ring around the preview photograph is cut by the left edge of the 4:3 screen and the list of districts hangs from it, so the wide
    picture keeps them at its own left edge, where a centred layout leaves the left margin to the map's photograph (public issue 44, "move the city map interface to
    the left"). The pure yellow and red of the ring in the left margin (rows 35 % to 100 %): about 450 pixels at 16:9 and 2,100 at 21:9 with the interface on the left, 0 centred (the map's own photograph has no pure colours)."""
    best = 0
    for path in paths:
        width, height, channels, pixels = read_png(path)
        cl = margin(width, height)
        if cl < 40:
            return False, f"no side margin ({cl}px): not a widescreen capture"
        ring = 0
        for y in range(int(height * .35), height, 2):
            for x in range(0, cl, 2):
                p = (y * width + x) * channels
                r, g, b = pixels[p:p + 3]
                ring += (r > 235 and g > 205 and b < 45) or (r > 200 and g < 45 and b < 45)
        best = max(best, ring)
    return best >= 100, f"ring_pixels_in_left_margin_best={best} over {len(paths)} frames (need >=100; centred: 0)"
def dojima_edge(paths):
    """The Dojima residence's street (field 7 room 1) at its start camera: the PS2 room ends in a cut of its road a little right of the 4:3 picture, so a 21:9 or wider camera saw black void
    in the lower right (the 16:9 picture a dark corner), which the void fill smeared into a block. The room's ground skirt (kWideSkirts, p4gl_atomic.c) continues the road and the bank:
    the right 15 % of the columns, below the top 40 % of the rows, hold no black pixel (the shadows of the street are not black: the cut had 12.5 % at 21:9)."""
    worst = 0.0
    for path in paths:
        width, height, channels, pixels = read_png(path)
        if margin(width, height) < 40:
            return False, f"no side margin ({margin(width, height)}px): not a widescreen capture"
        black = total = 0
        for y in range(int(height * .4), height, 2):
            for x in range(int(width * .85), width, 2):
                p = (y * width + x) * channels
                black += max(pixels[p:p + 3]) < 12
                total += 1
        worst = max(worst, black / total)
    return worst <= 0.02, f"black_share_of_the_lower_right_worst={worst:.4f} over {len(paths)} frames (need <=0.02; the cut road had 0.125 at 21:9)"


def parity(wide, control, side, region, pred):
    """Share of one 4:3-sized part of a wide capture that differs from the same flip of the 4:3 control, in the pixels `pred` selects: a piece that hangs from the screen's edge at 4:3 hangs
    from it at every aspect, so the part of the wide picture at that edge (the 960x720 canvas, 720 rows tall) must match the 4:3 frame there. region: x0, y0, x1, y1 as fractions of the canvas.
    Returns (differing share of the region, selected pixels of the control in it)."""
    width, height, channels, pixels = read_png(wide)
    cwidth, cheight, cchannels, cpixels = read_png(control)
    canvas = height * 4 // 3
    if cheight != height or cwidth != canvas:
        raise SystemExit(f"effect_edges: the control {cwidth}x{cheight} is not the {canvas}x{height} canvas of the {width}x{height} capture")
    x0 = 0 if side == "left" else width - canvas
    fx0, fy0, fx1, fy1 = region
    differing = selected = total = 0
    for y in range(int(height * fy0), int(height * fy1), 2):
        for x in range(int(canvas * fx0), int(canvas * fx1), 2):
            p = (y * width + x0 + x) * channels
            q = (y * cwidth + x) * cchannels
            a, b = pred(*pixels[p:p + 3]), pred(*cpixels[q:q + 3])
            differing += a != b
            selected += b
            total += 1
    return differing / total, selected


def dark(r, g, b):
    return max(r, g, b) < 70


def dim(r, g, b):
    return max(r, g, b) < 125


def red(r, g, b):
    return r > 200 and g < 110 and b < 80


def edge_parity(paths, control, rows, label):
    """rows: (frame index, side, region, pred, limit, minimum selected pixels of the control). Every row must hold."""
    details = []
    ok = True
    for index, side, region, pred, limit, minimum in rows:
        share, selected = parity(paths[index], control[index], side, region, pred)
        row_ok = share <= limit and selected >= minimum
        ok = ok and row_ok
        details.append(f"{Path(paths[index]).name.split('.')[0]} {side} {pred.__name__}: differs {share:.4f} (need <= {limit}) of {selected} control pixels (need >= {minimum})")
    return ok, f"{label}: " + "; ".join(details)


def portrait_distances(path):
    """Distances, in canvas units (640 across the 4:3 part), from the picture's right edge to the first and the last dark pixel of the Result page's portrait (rows 8 % to 60 %, right 55 %)."""
    width, height, channels, pixels = read_png(path)
    xs = [x for y in range(int(height * .08), int(height * .6), 2) for x in range(int(width * .45), width, 2)
          if max(pixels[(y * width + x) * channels:(y * width + x) * channels + 3]) < 70]
    unit = height * 4 / 3 / 640
    return ((width - min(xs)) / unit, (width - max(xs)) / unit) if xs else (0.0, 0.0)


def battle_results(paths, control):
    """The Shuffle Time card screen's Decline / Start band, the battle Result page and the party member's level-up page hang their pieces from the screen's edges and slide in from beyond
    them (public issue 44: the band's button icons and the word Result were seen inside the wide picture before they had come in, the EXP / MONEY / ITEM icons were cut by the 4:3 canvas's
    edge in the middle of the picture, the level-up's red wedge ended in a vertical line). Frames, in order: 9244 (the band coming in), 9522 (the icons coming in, the lettering still beyond the right edge), 9524 (the portrait
    coming in), 9530 (the page at rest), 9660 (the level-up page)."""
    rows = [
        (0, "right", (0.55, 0.55, 1.0, 1.0), dark, 0.03, 3000),
        (1, "left", (0.0, 0.0, 0.30, 0.60), dim, 0.02, 1500),
        (1, "right", (0.55, 0.45, 1.0, 1.0), dark, 0.01, 0),
        (3, "left", (0.0, 0.0, 0.55, 1.0), dark, 0.02, 6000),
        (4, "right", (0.30, 0.0, 1.0, 0.65), red, 0.03, 6000),
        (4, "left", (0.0, 0.0, 0.55, 0.50), dim, 0.03, 500),
    ]
    ok, detail = edge_parity(paths, control, rows, "battle_results")
    left, right = portrait_distances(paths[3])
    golden = 265.0 <= left <= 299.0
    return ok and golden, detail + f"; portrait at rest (f_9530): its dark art starts {left:.0f} and ends {right:.0f} canvas units from the right edge (Golden's 16:9 Result page: art at 63.7 % to 94.4 % of the picture, the PS2 art is 2 % narrower and centred in that band: its rows 8-60 % start 286 units in; need the start 265 to 299 units in, at every wide aspect)"


def persona_new(paths, control):
    """The Shuffle Time's new-Persona page (shown with the Discard prompt when the stock is full): the black and red band with the words Persona New hangs from the top-left corner
    of the screen (public issue 44: it ended in a vertical line at the 4:3 canvas's left edge)."""
    rows = [(0, "left", (0.0, 0.0, 0.45, 0.40), dark, 0.03, 2500)]
    return edge_parity(paths, control, rows, "persona_new")


def salmon_lines(path):
    """The columns of the part of the capture around the blush glow's quad (canvas x 200..560, y 200..360 of 960x720) that hold a thin vertical line of the glow's salmon colour: at
    least 22 rows of it, with at most 40% of that in each of the two columns beside."""
    width, height, channels, pixels = read_png(path)
    left = (width - height * 4 // 3) // 2
    x0, x1, y0, y1 = left + 200, left + 560, 200, 360
    counts = {}
    for x in range(x0 - 1, x1 + 1):
        n = 0
        for y in range(y0, y1):
            p = (y * width + x) * channels
            r, g, b = pixels[p:p + 3]
            n += r > 170 and r - b > 70 and r - g > 25 and g > b
        counts[x] = n
    return [x - left for x in range(x0, x1) if counts[x] >= 22 and counts[x - 1] <= counts[x] * 0.4 and counts[x + 1] <= counts[x] * 0.4]


def blush_glow(paths):
    """Ayane's blush in the Okina mall event (07/03, event 850:6) is two Im2D draws on the same quad: a textured mask quad that writes the glow's alpha and an untextured quad that adds the
    colour by it. At a wide aspect the colour quad was drawn a sixth of a cell to the left of the mask quad, so the one column the mask did not cover took the colour at full strength: a 1-pixel
    salmon line left of the glow for a flip now and then (public issue 44). Consecutive flips: a line that is in one flip and in neither neighbour is that line."""
    lines = [salmon_lines(path) for path in paths]
    flashes = []
    for i in range(1, len(paths) - 1):
        for x in lines[i]:
            if not any(abs(x - y) <= 1 for y in lines[i - 1] + lines[i + 1]):
                flashes.append(f"{Path(paths[i]).name.split('.')[0]} x={x}")
    return not flashes, f"blush_glow: {len(paths)} consecutive flips, vertical salmon lines that are in one flip only: {', '.join(flashes) if flashes else 'none'}"


def tv_edge(paths):
    """The TV world's noise and glow overlays are textured screen-wide draws: in a wide picture the first pixel column of the target was left without them, a bright column at the left edge whose
    colour changed with the picture (public issue 44, the video of the Entrance). Mean absolute difference of the capture's first column and the fifth, over the rows: about 30 with the bare
    column (23 at 21:9), 13 with it covered (the same difference at 4:3 or in the middle of the picture)."""
    worst = 0.0
    for path in paths:
        width, height, channels, pixels = read_png(path)
        if margin(width, height) < 40:
            return False, f"no side margin ({margin(width, height)}px): not a widescreen capture"
        total = count = 0
        for y in range(0, height, 3):
            a, b = (y * width) * channels, (y * width + 4) * channels
            total += sum(abs(pixels[a + k] - pixels[b + k]) for k in range(3)) / 3
            count += 1
        worst = max(worst, total / count)
    return worst <= 19.0, f"first_column_against_the_fifth_worst={worst:.1f} over {len(paths)} frames (need <=19; the bare column was 23 to 30)"


def parked_walker(paths):
    """In the Okina mall event (07/03, event 850:6) Daisuke waits left of the picture, walking in place, until he walks in: a wide event camera shows the strip at its left edge, where
    his arm and leg moved (public issue 44: "Daisuke walking in place"). Consecutive captures a few flips apart, the strip x < 5% of the picture, y 150..500 (above the dialogue window):
    nothing may change in it while he waits (the room is still there, the people in it are further in), where the build before drew his limbs: some hundred pixels in every pair."""
    details = margin_motion([read_png(path) for path in paths], sides=("left",), fraction=0.05, rows=(150, 500))["left"]
    worst = max(details, default=0)
    return worst <= 40, f"parked_walker: changed pixels of the left strip between {len(paths)} captures: max {worst} (need <= 40): {details}"


def lime(r, g, b):
    return 100 < r < 175 and g > 215 and b < 90


def lime_recall(wide, control, side, region):
    """Of the lime (the analysis panel's colour) pixels of one part of the 4:3 control frame, the share that has a lime pixel within 3 pixels in the same part of the wide capture (the
    960x720 canvas at the left or right edge; the wide render is 4/3 denser across, so the glyphs' edges move by a pixel or two). Returns (share, lime pixels of the control)."""
    width, height, channels, pixels = read_png(wide)
    cwidth, cheight, cchannels, cpixels = read_png(control)
    canvas = height * 4 // 3
    if cheight != height or cwidth != canvas:
        raise SystemExit(f"effect_edges: the control {cwidth}x{cheight} is not the {canvas}x{height} canvas of the {width}x{height} capture")
    x0 = 0 if side == "left" else width - canvas
    fx0, fy0, fx1, fy1 = region
    ya, yb, xa, xb = int(height * fy0), int(height * fy1), int(canvas * fx0), int(canvas * fx1)
    selected = found = 0
    for y in range(ya, yb):
        for x in range(xa, xb):
            q = (y * cwidth + x) * cchannels
            if not lime(*cpixels[q:q + 3]):
                continue
            selected += 1
            near = False
            for yy in range(max(ya - 3, y - 3), min(yb + 3, y + 4)):
                for xx in range(max(xa - 3, x - 3), min(xb + 3, x + 4)):
                    p = (yy * width + x0 + xx) * channels
                    if lime(*pixels[p:p + 3]):
                        near = True
                        break
                if near:
                    break
            found += near
    return (found / selected if selected else 0.0), selected


def analysis(paths, control):
    """The enemy analysis cut-in's panel (callback 00219790: the class tab, the name, the HP and SP, the affinity row, the skill grid) is one piece that hangs from the left edge of the picture; the
    diamond with the enemy hangs from the right. Sorted by the middle of each draw the panel's pieces right of the middle of the 4:3 screen went to the right edge, so the name of a long enemy was
    torn in two ("Monopolizing Cupi" at the left and "d" a quarter of a picture away, the skill grid's right column and its end caps at their 4:3 place, public issue 44). The last letters of the
    name (canvas x 50 % to 53.5 %, rows 30 % to 38 %: the d of Monopolizing Cupid) must be where the 4:3 frame has them in each of the frames: at least 80 % of its lime pixels, and some of them."""
    details = []
    ok = True
    for path, ctl in zip(paths, control):
        share, selected = lime_recall(path, ctl, "left", (0.498, 0.30, 0.535, 0.38))
        row_ok = share >= 0.8 and selected >= 40
        ok = ok and row_ok
        details.append(f"{Path(path).name.split('.')[0]}: {share:.2f} of {selected} lime pixels of the name's end (need >= 0.80 of >= 40)")
    return ok, "analysis: " + "; ".join(details)


def wipe_seam(paths):
    """The scene-change fade's radial mesh (fade mode 3, callback 001221a0) is 36 abutting black quads; once it has closed the screen is black. At a wide aspect the quads that reach the target's
    left or right edge were moved a sixth of a cell by the solid offset and the ones around the top and the bottom were not, so a dotted 1-pixel seam of the scene showed along the two rays
    where they meet, in the middle of the black screen (public issue 44, v0.1.8.4): 165 stray pixels at 16:9, none with the mesh moved as one. Pixels of a captured frame brighter than 12 (of 255):
    at most 8 per frame (a lit room, the fade not closed, has hundreds of thousands)."""
    worst = 0
    details = []
    for path in paths:
        width, height, channels, pixels = read_png(path)
        if margin(width, height) < 40:
            return False, f"no side margin ({margin(width, height)}px): not a widescreen capture"
        stray = sum(1 for p in range(0, width * height * channels, channels) if max(pixels[p:p + 3]) > 12)
        worst = max(worst, stray)
        details.append(stray)
    return worst <= 8, f"wipe_seam: non-black pixels in the closed fade, per frame {details} (need <= 8 each; the unfixed mesh left a seam of 165 at 16:9)"


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("surface", choices=("forecast", "card-screen", "tv-tunnel", "battle-frame", "calendar", "loading", "camp-status", "camp-slink", "title-menu", "town-map", "dojima-edge", "battle-results", "persona-new", "blush-glow", "tv-edge", "parked-walker", "wipe-seam", "analysis"))
    parser.add_argument("images", nargs="+", help="the captures of the wide run")
    parser.add_argument("--control", nargs="+", default=[], help="battle-results, persona-new, analysis: the same frames of the 4:3 run")
    args = parser.parse_args()
    if args.surface == "forecast":
        ok, detail = forecast(args.images[0])
    elif args.surface == "card-screen":
        ok, detail = card_screen(args.images)
    elif args.surface == "tv-tunnel":
        ok, detail = tunnel(args.images)
    elif args.surface == "battle-frame":
        ok, detail = battle_frame(args.images)
    elif args.surface == "loading":
        ok, detail = loading(args.images)
    elif args.surface == "camp-status":
        ok, detail = camp_status(args.images)
    elif args.surface == "camp-slink":
        ok, detail = camp_slink(args.images)
    elif args.surface == "title-menu":
        ok, detail = title_menu(args.images)
    elif args.surface == "town-map":
        ok, detail = town_map(args.images)
    elif args.surface == "dojima-edge":
        ok, detail = dojima_edge(args.images)
    elif args.surface == "tv-edge":
        ok, detail = tv_edge(args.images)
    elif args.surface == "battle-results":
        ok, detail = battle_results(args.images, args.control)
    elif args.surface == "persona-new":
        ok, detail = persona_new(args.images, args.control)
    elif args.surface == "blush-glow":
        ok, detail = blush_glow(args.images)
    elif args.surface == "parked-walker":
        ok, detail = parked_walker(args.images)
    elif args.surface == "wipe-seam":
        ok, detail = wipe_seam(args.images)
    elif args.surface == "analysis":
        ok, detail = analysis(args.images, args.control)
    else:
        ok, detail = calendar(args.images)
    print(f"effect_edges: {args.surface}: {detail}: {'PASS' if ok else 'FAIL'}")
    return int(not ok)


if __name__ == "__main__":
    raise SystemExit(main())
