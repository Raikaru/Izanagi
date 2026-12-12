#!/usr/bin/env python3
"""Draws the project icon (packaging/org.p4pc.game.svg, an original design of this repository: a Midnight-Channel style rabbit-ear TV with yellow scanlines on a
black tile; it contains no lettering and no art of the game) at every size an icon container needs and writes a Windows .ico (PNG frames) and a macOS .icns
(PNG frames):

    python tools/make_icons.py --ico OUT.ico --icns OUT.icns        (either one, or both)
    python tools/make_icons.py --android-res android/app/src/main/res

--android-res writes the Android launcher icon as XML vector drawables from the same SVG (no binary): an adaptive icon (the shapes other than the rect with
id "tile" are the foreground, the tile's colour is the background) for Android 8+ and a plain vector for Android 7 (minSdk 24), each with a round variant.
The generated files are committed under android/app/src/main/res (the APK build needs no extra step) and tests/make_icons_test.py checks they match the SVG.

Nothing binary is committed: the packagers (package_win.sh, package_win.sh, package_macos.sh) run this at package time. Pure Python (no imaging library):
the SVG file itself is read (the subset the icon uses: rect with rx, path with absolute M/L/C/Z, fill, stroke with round caps, clip-path on a g) and its shapes are
scan-converted into spans at 4x (2x from 128 px up) and reduced with a premultiplied box filter. Anything outside that subset is refused, so a redesign that needs
more fails loudly instead of drawing wrongly.
"""
import argparse
import math
import os
import re
import struct
import sys
import xml.etree.ElementTree as ET
import zlib

SVG_PATH = os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", "packaging", "org.p4pc.game.svg")
ICO_SIZES = (16, 24, 32, 48, 64, 128, 256)
ICNS_TYPES = ((16, b"icp4"), (32, b"icp5"), (64, b"icp6"), (128, b"ic07"), (256, b"ic08"), (512, b"ic09"))
SVG_NS = "{http://www.w3.org/2000/svg}"
ALLOWED = {"svg", "title", "desc", "clipPath", "g", "rect", "path"}


def color(text):
    m = re.fullmatch(r"#([0-9a-fA-F]{6})", text or "")
    if not m:
        raise ValueError("unsupported colour %r (the icon uses #rrggbb)" % text)
    v = int(m.group(1), 16)
    return (v >> 16, (v >> 8) & 255, v & 255, 255)


def flatten_path(d):
    """Subpaths of an absolute M/L/C/Z path as (points, closed); cubics become 24 segments."""
    toks = re.findall(r"[MLCZ]|-?\d*\.?\d+(?:[eE][-+]?\d+)?", d)
    if re.sub(r"[MLCZ\s,.\-+eE\d]", "", d):
        raise ValueError("unsupported path command in %r (only absolute M L C Z)" % d[:40])
    subs, cur, i, cmd = [], None, 0, None
    while i < len(toks):
        if toks[i] in "MLCZ":
            cmd = toks[i]
            i += 1
            if cmd == "Z":
                if cur:
                    subs.append((cur, True))
                cur = None
                continue
        elif cmd is None or cmd == "Z":
            raise ValueError("malformed path")
        n = 6 if cmd == "C" else 2
        v = [float(t) for t in toks[i:i + n]]
        if len(v) < n:
            raise ValueError("malformed path")
        i += n
        if cmd == "M":
            if cur:
                subs.append((cur, False))
            cur, cmd = [(v[0], v[1])], "L"
        elif cmd == "L":
            cur.append((v[0], v[1]))
        else:
            p0 = cur[-1]
            for j in range(1, 25):
                t = j / 24.0
                u = 1 - t
                cur.append(tuple(u ** 3 * p0[q] + 3 * u * u * t * v[q] + 3 * u * t * t * v[2 + q] + t ** 3 * v[4 + q] for q in (0, 1)))
    if cur:
        subs.append((cur, False))
    return subs


def rrect_points(x, y, w, h, r):
    r = min(r, w / 2.0, h / 2.0)
    if r <= 0:
        return [(x, y), (x + w, y), (x + w, y + h), (x, y + h)]
    pts = []
    for cx, cy, a0 in ((x + w - r, y + r, -90), (x + w - r, y + h - r, 0), (x + r, y + h - r, 90), (x + r, y + r, 180)):
        for j in range(13):
            a = math.radians(a0 + 90 * j / 12.0)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def merge(spans):
    spans = sorted(spans)
    out = []
    for a, b in spans:
        if out and a <= out[-1][1]:
            if b > out[-1][1]:
                out[-1][1] = b
        else:
            out.append([a, b])
    return [(a, b) for a, b in out]


def intersect(p, q):
    out, i, j = [], 0, 0
    while i < len(p) and j < len(q):
        lo, hi = max(p[i][0], q[j][0]), min(p[i][1], q[j][1])
        if lo < hi:
            out.append((lo, hi))
        if p[i][1] < q[j][1]:
            i += 1
        else:
            j += 1
    return out


class Region:
    """A set of points in SVG units, queried one sample row (height v) at a time: spans(v) -> disjoint sorted [(x0, x1)]."""

    def __init__(self, polys=(), capsules=(), half=0.0):
        self.edges = []
        for pts in polys:
            for i in range(len(pts)):
                (ax, ay), (bx, by) = pts[i], pts[(i + 1) % len(pts)]
                if ay != by:
                    self.edges.append((min(ay, by), max(ay, by), ax, ay, bx, by))
        self.caps = [(a, b, half) for a, b in capsules]

    def spans(self, v):
        xs = sorted(ax + (v - ay) * (bx - ax) / (by - ay) for lo, hi, ax, ay, bx, by in self.edges if lo <= v < hi)
        out = [(xs[i], xs[i + 1]) for i in range(0, len(xs) - 1, 2)]
        for (ax, ay), (bx, by), hw in self.caps:
            out.append(self._stadium(ax, ay, bx, by, hw, v))
        return merge([s for s in out if s])

    @staticmethod
    def _stadium(ax, ay, bx, by, hw, v):
        """The row slice of the points within hw of the segment (a convex shape: one interval, or None)."""
        xs = []
        for cx, cy in ((ax, ay), (bx, by)):
            if abs(v - cy) < hw:
                e = math.sqrt(hw * hw - (v - cy) ** 2)
                xs += [cx - e, cx + e]
        dx, dy = bx - ax, by - ay
        ln = math.hypot(dx, dy)
        if ln > 0:
            nx, ny = -dy / ln * hw, dx / ln * hw
            quad = [(ax + nx, ay + ny), (bx + nx, by + ny), (bx - nx, by - ny), (ax - nx, ay - ny)]
            for i in range(4):
                (px, py), (qx, qy) = quad[i], quad[(i + 1) % 4]
                if min(py, qy) <= v < max(py, qy):
                    xs.append(px + (v - py) * (qx - px) / (qy - py))
        return (min(xs), max(xs)) if xs else None


def parse_svg(path=SVG_PATH):
    """(width in SVG units, [(rgba, Region, clip Region or None)] in drawing order)."""
    root = ET.parse(path).getroot()
    vb = [float(t) for t in root.get("viewBox").split()]
    if vb[0] != 0 or vb[1] != 0 or vb[2] != vb[3]:
        raise ValueError("the icon needs a square viewBox from 0 0")
    clips, shapes = {}, []

    def region_of(el):
        tag = el.tag.replace(SVG_NS, "")
        if tag == "rect":
            g = lambda k: float(el.get(k, 0))
            return [rrect_points(g("x"), g("y"), g("width"), g("height"), g("rx"))], None
        subs = flatten_path(el.get("d"))
        return [p for p, c in subs if c or el.get("fill", "black") != "none"], subs

    def walk(el, clip):
        tag = el.tag.replace(SVG_NS, "")
        if tag not in ALLOWED:
            raise ValueError("unsupported SVG element <%s>" % tag)
        if el.get("transform") or el.get("opacity") or el.get("fill-opacity") or el.get("stroke-opacity"):
            raise ValueError("transforms and opacity are not supported")
        if tag == "clipPath":
            polys, _ = region_of(next(iter(el)))
            clips[el.get("id")] = Region(polys=[p for p in polys])
            return
        if tag in ("rect", "path"):
            polys, subs = region_of(el)
            fill, stroke = el.get("fill", "#000000"), el.get("stroke")
            if fill != "none":
                shapes.append((color(fill), Region(polys=polys), clip))
            if stroke and stroke != "none":
                if el.get("stroke-linecap") != "round":
                    raise ValueError("strokes must have round caps")
                caps = []
                for pts, closed in (subs or [(polys[0], True)]):
                    seq = pts + pts[:1] if closed else pts
                    caps += [(seq[i], seq[i + 1]) for i in range(len(seq) - 1)]
                shapes.append((color(stroke), Region(capsules=caps, half=float(el.get("stroke-width", 1)) / 2.0), clip))
            return
        ref = el.get("clip-path")
        if ref:
            m = re.fullmatch(r"url\(#([^)]+)\)", ref)
            clip = clips[m.group(1)]
        for child in el:
            if tag == "g" and el.get("fill") and not child.get("fill"):
                child.set("fill", el.get("fill"))
            walk(child, clip)

    walk(root, None)
    return vb[2], shapes


_SVG = None


def draw(size):
    """size x size RGBA bytes."""
    global _SVG
    if _SVG is None:
        _SVG = parse_svg()
    units, shapes = _SVG
    ss = 4 if size < 128 else 2
    n = size * ss
    k = n / units
    out = bytearray(size * size * 4)
    for oy in range(size):
        acc = [[0, 0, 0, 0] for _ in range(size)]
        for sy in range(ss):
            v = (oy * ss + sy + 0.5) / k  # the sample row's centre, in SVG units
            row = [None] * n  # colour per sample column
            for rgba, region, clip in shapes:
                sp = region.spans(v)
                if clip is not None and sp:
                    sp = intersect(sp, clip.spans(v))
                for a, b in sp:
                    lo, hi = max(int(math.floor(a * k + 0.5)), 0), min(int(math.floor(b * k + 0.5)), n)
                    if hi > lo:
                        row[lo:hi] = [rgba] * (hi - lo)
            for ox in range(size):
                cell = acc[ox]
                for x in range(ox * ss, ox * ss + ss):
                    c = row[x]
                    if c is not None:
                        cell[0] += c[0]
                        cell[1] += c[1]
                        cell[2] += c[2]
                        cell[3] += 255
        total = ss * ss
        for ox in range(size):
            r, g, b, a = acc[ox]
            o = (oy * size + ox) * 4
            if a:
                out[o:o + 4] = bytes((min(255, round(r * 255 / a)), min(255, round(g * 255 / a)), min(255, round(b * 255 / a)), min(255, round(a / total))))
    return bytes(out)


def _n(v):
    return ("%.4f" % v).rstrip("0").rstrip(".")


def _argb(text):
    r, g, b, _ = color(text)
    return "#FF%02X%02X%02X" % (r, g, b)


def _rect_d(el):
    x, y, w, h, r = (float(el.get(k, 0)) for k in ("x", "y", "width", "height", "rx"))
    r = min(r, w / 2.0, h / 2.0)
    if r <= 0:
        return "M%s,%sH%sV%sH%sZ" % (_n(x), _n(y), _n(x + w), _n(y + h), _n(x))
    return ("M%s,%sH%sA%s,%s 0 0 1 %s,%sV%sA%s,%s 0 0 1 %s,%sH%sA%s,%s 0 0 1 %s,%sV%sA%s,%s 0 0 1 %s,%sZ" % (
        _n(x + r), _n(y), _n(x + w - r), _n(r), _n(r), _n(x + w), _n(y + r), _n(y + h - r), _n(r), _n(r), _n(x + w - r), _n(y + h),
        _n(x + r), _n(r), _n(r), _n(x), _n(y + h - r), _n(y + r), _n(r), _n(r), _n(x + r), _n(y)))


def _svg_items():
    """([(fill/stroke attributes, pathData, clip pathData or None)] without the tile, tile colour, viewBox size) of the SVG, in drawing order."""
    root = ET.parse(SVG_PATH).getroot()
    units = float(root.get("viewBox").split()[2])
    clips, items, tile = {}, [], None
    flat = lambda el: _rect_d(el) if el.tag == SVG_NS + "rect" else el.get("d")

    def walk(el, clip, fill):
        nonlocal tile
        tag = el.tag.replace(SVG_NS, "")
        if tag == "clipPath":
            clips[el.get("id")] = flat(next(iter(el)))
        elif tag in ("rect", "path"):
            f = el.get("fill", fill or "#000000")
            if el.get("id") == "tile":
                tile = (color(f), flat(el))
                return
            if f != "none":
                items.append((("fill", f), flat(el), clip))
            if el.get("stroke") and el.get("stroke") != "none":
                items.append((("stroke", el.get("stroke"), el.get("stroke-width")), flat(el), clip))
        elif tag in ("svg", "g"):
            ref = el.get("clip-path")
            if ref:
                clip = clips[re.fullmatch(r"url\(#([^)]+)\)", ref).group(1)]
            for child in el:
                walk(child, clip, el.get("fill", fill))

    walk(root, None, None)
    if tile is None:
        raise ValueError('the SVG needs a rect with id="tile" (the launcher background)')
    return items, tile, units


def _vector_body(items, units, indent="    "):
    """<group>/<path> elements for the items, merging consecutive same-colour fills under one clip into one path."""
    out, i = [], 0
    while i < len(items):
        attrs, d, clip = items[i]
        group = [(attrs, d)]
        while attrs[0] == "fill" and i + 1 < len(items) and items[i + 1][0] == attrs and items[i + 1][2] == clip:
            i += 1
            group.append((attrs, items[i][1]))
        i += 1
        if attrs[0] == "fill":
            node = '<path android:fillColor="%s" android:pathData="%s"/>' % (_argb(attrs[1]), "".join(x[1] for x in group))
        else:
            node = ('<path android:strokeColor="%s" android:strokeWidth="%s" android:strokeLineCap="round" android:pathData="%s"/>'
                    % (_argb(attrs[1]), _n(float(attrs[2])), d))
        out.append((clip, node))
    lines, open_clip = [], None
    for clip, node in out:
        if clip != open_clip:
            if open_clip is not None:
                lines.append(indent + "</group>")
            if clip is not None:
                lines += [indent + "<group>", indent + '    <clip-path android:pathData="%s"/>' % clip]
            open_clip = clip
        lines.append(indent + ("    " if clip is not None else "") + node)
    if open_clip is not None:
        lines.append(indent + "</group>")
    return "\n".join(lines)


def android_res():
    """{relative path: text} of the launcher icon resources (see the module docstring)."""
    items, (bg, tile_d), units = _svg_items()
    bgc = _argb("#%02x%02x%02x" % bg[:3])
    # Adaptive foreground: a 108 dp canvas whose centre 66 dp circle is always visible; the TV sits inside it (0.15 dp per SVG unit, centred on the TV's
    # bounding box centre 256,264).
    s, cx, cy = 0.15, 256.0, 264.0
    tx, ty = 54 - cx * s, 54 - cy * s
    fg = ('<?xml version="1.0" encoding="utf-8"?>\n<!-- Generated by tools/make_icons.py (the android-res option) from packaging/org.p4pc.game.svg; do not edit. -->\n'
          '<vector xmlns:android="http://schemas.android.com/apk/res/android" android:width="108dp" android:height="108dp" android:viewportWidth="108" '
          'android:viewportHeight="108">\n    <group android:scaleX="%s" android:scaleY="%s" android:translateX="%s" android:translateY="%s">\n%s\n    </group>\n</vector>\n'
          % (_n(s), _n(s), _n(tx), _n(ty), _vector_body(items, units, "        ")))
    head = '<?xml version="1.0" encoding="utf-8"?>\n<!-- Generated by tools/make_icons.py (the android-res option) from packaging/org.p4pc.game.svg; do not edit. -->\n'
    adaptive = (head + '<adaptive-icon xmlns:android="http://schemas.android.com/apk/res/android">\n    <background android:drawable="@color/ic_launcher_background"/>\n'
                '    <foreground android:drawable="@drawable/ic_launcher_foreground"/>\n</adaptive-icon>\n')
    vec = lambda body: (head + '<vector xmlns:android="http://schemas.android.com/apk/res/android" android:width="48dp" android:height="48dp" '
                        'android:viewportWidth="%s" android:viewportHeight="%s">\n%s\n</vector>\n' % (_n(units), _n(units), body))
    tile = '    <path android:fillColor="%s" android:pathData="%s"/>' % (bgc, tile_d)
    circle = "M0,%sa%s,%s 0 1 0 %s,0a%s,%s 0 1 0 %s,0Z" % (_n(units / 2), _n(units / 2), _n(units / 2), _n(units), _n(units / 2), _n(units / 2), _n(-units))
    round_bg = '    <path android:fillColor="%s" android:pathData="%s"/>' % (bgc, circle)
    # Android 7 has no adaptive icons: the square tile as is, and a round one (a circle of the same colour, the TV a little smaller so it clears the edge).
    r = 0.78
    group = ('    <group android:scaleX="%s" android:scaleY="%s" android:translateX="%s" android:translateY="%s">\n%s\n    </group>'
             % (_n(r), _n(r), _n(units / 2 - cx * r), _n(units / 2 - cy * r), _vector_body(items, units, "        ")))
    return {
        "values/ic_launcher_background.xml": head + '<resources>\n    <color name="ic_launcher_background">%s</color>\n</resources>\n' % bgc,
        "drawable/ic_launcher_foreground.xml": fg,
        "mipmap-anydpi-v26/ic_launcher.xml": adaptive,
        "mipmap-anydpi-v26/ic_launcher_round.xml": adaptive,
        "mipmap/ic_launcher.xml": vec(tile + "\n" + _vector_body(items, units)),
        "mipmap/ic_launcher_round.xml": vec(round_bg + "\n" + group),
    }


def png(size):
    rgba = draw(size)
    raw = b"".join(b"\0" + rgba[y * size * 4:(y + 1) * size * 4] for y in range(size))

    def chunk(tag, data):
        return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data) & 0xFFFFFFFF)

    return b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)) + chunk(b"IDAT", zlib.compress(raw, 9)) + chunk(b"IEND", b"")


def ico_bytes():
    frames = [(n, png(n)) for n in ICO_SIZES]
    out = struct.pack("<HHH", 0, 1, len(frames))
    off = 6 + 16 * len(frames)
    for n, data in frames:
        out += struct.pack("<BBBBHHII", 0 if n >= 256 else n, 0 if n >= 256 else n, 0, 0, 1, 32, len(data), off)
        off += len(data)
    return out + b"".join(d for _, d in frames)


def icns_bytes():
    body = b""
    for n, tag in ICNS_TYPES:
        data = png(n)
        body += tag + struct.pack(">I", 8 + len(data)) + data
    return b"icns" + struct.pack(">I", 8 + len(body)) + body


def main(argv):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--ico")
    ap.add_argument("--icns")
    ap.add_argument("--android-res", help="write the Android launcher icon resources (XML vector drawables) under this res directory")
    ap.add_argument("--png", help="one PNG of the icon (--size px) for a preview")
    ap.add_argument("--size", type=int, default=512)
    a = ap.parse_args(argv)
    if not (a.ico or a.icns or a.png or a.android_res):
        ap.error("nothing to write")
    if a.ico:
        open(a.ico, "wb").write(ico_bytes())
    if a.icns:
        open(a.icns, "wb").write(icns_bytes())
    if a.android_res:
        for rel, text in android_res().items():
            path = os.path.join(a.android_res, rel)
            os.makedirs(os.path.dirname(path), exist_ok=True)
            open(path, "w", encoding="utf-8", newline="\n").write(text)
    if a.png:
        open(a.png, "wb").write(png(a.size))
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
