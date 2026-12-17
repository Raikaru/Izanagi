#!/usr/bin/env python3
"""Forbid new bounds-based anchor decisions in src/render/p4gl_im2d.c.

    layout_heuristics_lint.py [--source FILE] [--baseline FILE] [--update]

A widescreen layout is decided per drawing group by the layout table (src/render/p4gl_layout_table.h), from numbers measured once. What the table replaces
is a decision taken per draw from the draw's own bounds or raster: `box[...]`, `width >= 400`, `vertexCount == 4`, `rasterWidth == 256`, the midpoint of a box. This
lint counts those tests per function of p4gl_im2d.c, and the rows of the per-draw element table (kElementRules), and compares them with
tests/layout_heuristics_baseline.txt:

  * a function that is not in the baseline and has such a test (a new decision function), a function that has more of them than the baseline says, or a new
    kElementRules row, fails;
  * a function or row the baseline lists that has fewer (or is gone) fails too, until the baseline is updated (--update rewrites it): the baseline only shrinks, as screen
    families move to the table, and a shrink that is not written down is not locked in.

Diagnostic-only functions (the layout log and the resolved-draw trace read bounds to describe a draw, they decide nothing) are exempt by name below.
"""
import argparse
import os
import re
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
DEFAULT_SOURCE = os.path.join(HERE, "..", "src", "render", "p4gl_im2d.c")
DEFAULT_BASELINE = os.path.join(HERE, "layout_heuristics_baseline.txt")

# Functions that only describe a draw (diagnostics); nothing reads their result back into a layout.
EXEMPT = {"layout_log", "group_trace_draw", "group_audit_flush", "frame_uv_log", "tv_warp_vertices", "box_warp_vertices", "party_warp_vertices", "im2d_gs_log", "nb_open_batch_push"}

# The tests that decide a layout from a draw's bounds, raster or vertex count.
PATTERNS = [
    ("box", re.compile(r"\bbox\[")),
    ("vertices", re.compile(r"\bvertexCount\s*(?:==|>=|>|<=|<)\s*[0-9]")),
    ("raster", re.compile(r"\b(?:rasterWidth|rasterHeight)\s*(?:==|>=|>|<=|<)\s*[0-9]")),
]
# A comparison of a draw's width or height with a number counts only in a function that also reads the draw's box, raster or vertex count: that is a layout decision.
# (Target sizes, texture sizes and the like elsewhere are not.)
SIZE = re.compile(r"\b(?:width|height)\s*(?:>=|<=|>|<|==)\s*[-0-9.]")

FUNC_HEAD = re.compile(r"^(?:static\s+|inline\s+|__attribute__\(\([a-z_]+\)\)\s+)*[A-Za-z_][A-Za-z0-9_ \t\*]*?\b([A-Za-z_][A-Za-z0-9_]*)\s*\([^;{]*\)\s*$")


def strip_comments(text):
    """Comments and string literals blanked (newlines kept) so that a rule's prose is not a decision."""
    out = []
    i, n = 0, len(text)
    while i < n:
        c = text[i]
        if text.startswith("/*", i):
            j = text.find("*/", i + 2)
            j = n if j < 0 else j + 2
            out.append(re.sub(r"[^\n]", " ", text[i:j]))
            i = j
        elif text.startswith("//", i):
            j = text.find("\n", i)
            j = n if j < 0 else j
            out.append(" " * (j - i))
            i = j
        elif c == '"':
            j = i + 1
            while j < n and text[j] != '"':
                j += 2 if text[j] == "\\" else 1
            out.append('"' + " " * (j - i - 1) + '"')
            i = j + 1
        elif c == "'":
            j = i + 1
            while j < n and text[j] != "'":
                j += 2 if text[j] == "\\" else 1
            out.append("'" + " " * (j - i - 1) + "'")
            i = j + 1
        else:
            out.append(c)
            i += 1
    return "".join(out)


def functions(text):
    """(name, body) of every function defined at column 0: a head line, then `{` alone on a line, closed by `}` at column 0."""
    lines = text.split("\n")
    found = []
    for k, line in enumerate(lines):
        if line.strip() != "{" or line != "{" or k == 0:
            continue
        first = k - 1
        while first > 0 and lines[first].startswith((" ", "\t")):
            first -= 1  # a parameter list that continues over several lines
        head = " ".join(part.strip() for part in lines[first:k])
        m = FUNC_HEAD.match(head)
        if m is None or lines[first].startswith(("#", " ", "\t")) or m.group(1) in ("if", "for", "while", "switch"):
            continue
        end = k + 1
        while end < len(lines) and lines[end] != "}":
            end += 1
        found.append((m.group(1), "\n".join(lines[k + 1:end])))
    return found


def element_rows(text):
    """Rows of kElementRules as `first:last:kind` (the rows that decide a layout per draw)."""
    m = re.search(r"kElementRules\[\]\s*=\s*\{(.*?)\n\};", text, re.S)
    rows = []
    if m is None:
        return rows
    for r in re.finditer(r"\{\s*(0x[0-9a-fA-F]+)u?\s*,\s*(0x[0-9a-fA-F]+)u?\s*,\s*(RULE_[A-Z_]+)\s*,", m.group(1)):
        rows.append("%s:%s:%s" % (r.group(1).lower(), r.group(2).lower(), r.group(3)))
    return rows


def measure(source_text):
    text = strip_comments(source_text)
    counts = {}
    for name, body in functions(text):
        if name in EXEMPT:
            continue
        total = sum(len(p.findall(body)) for _, p in PATTERNS)
        if total:
            total += len(SIZE.findall(body))
        if total:
            counts[name] = counts.get(name, 0) + total
    rows = {}
    for row in element_rows(text):
        rows[row] = rows.get(row, 0) + 1
    return counts, rows


def read_baseline(path):
    counts, rows = {}, {}
    with open(path, encoding="utf-8") as f:
        for line in f:
            line = line.split("#", 1)[0].strip()
            if not line:
                continue
            kind, key, value = line.split()
            (counts if kind == "function" else rows)[key] = int(value)
    return counts, rows


def write_baseline(path, counts, rows):
    with open(path, "w", encoding="utf-8", newline="\n") as f:
        f.write("# Bounds-based layout decisions in src/render/p4gl_im2d.c (tests/layout_heuristics_lint.py; docs/platform/video_presentation.md \"Drawing groups\").\n")
        f.write("# `function <name> <n>`: tests of a draw's bounds, raster or vertex count inside that function; `row <first>:<last>:<kind> <n>`: a row of the per-draw element table.\n")
        f.write("# The file only shrinks: a screen family that moves to the layout table (src/render/p4gl_layout_table.h) deletes its lines in the same change; nothing is added.\n")
        for name in sorted(counts):
            f.write("function %s %d\n" % (name, counts[name]))
        for row in sorted(rows):
            f.write("row %s %d\n" % (row, rows[row]))


def judge(counts, rows, base_counts, base_rows):
    problems = []
    for name in sorted(set(counts) | set(base_counts)):
        have, want = counts.get(name, 0), base_counts.get(name)
        if want is None:
            problems.append("new bounds-based decision in %s (%d tests): a layout is a row of the layout table, not a test of a draw's bounds" % (name, have))
        elif have > want:
            problems.append("%s grew from %d to %d bounds-based tests" % (name, want, have))
        elif have < want:
            problems.append("%s shrank from %d to %d: lock it in (layout_heuristics_lint.py --update)" % (name, want, have))
    for row in sorted(set(rows) | set(base_rows)):
        have, want = rows.get(row, 0), base_rows.get(row)
        if want is None:
            problems.append("new per-draw element rule %s: a screen goes in the layout table" % row)
        elif have > want:
            problems.append("element rule %s was added again (%d, baseline %d)" % (row, have, want))
        elif have < want:
            problems.append("element rule %s is gone: lock it in (layout_heuristics_lint.py --update)" % row)
    return problems


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--source", default=DEFAULT_SOURCE)
    ap.add_argument("--baseline", default=DEFAULT_BASELINE)
    ap.add_argument("--update", action="store_true", help="rewrite the baseline from the source (only to lock in a shrink; refused when anything grew)")
    args = ap.parse_args(argv)
    with open(args.source, encoding="utf-8") as f:
        counts, rows = measure(f.read())
    if args.update:
        if os.path.exists(args.baseline):
            base_counts, base_rows = read_baseline(args.baseline)
            grown = [p for p in judge(counts, rows, base_counts, base_rows) if "shrank" not in p and "is gone" not in p]
            if grown:
                print("layout_heuristics_lint: refusing to update the baseline:\n  " + "\n  ".join(grown), file=sys.stderr)
                return 1
        write_baseline(args.baseline, counts, rows)
        print("layout_heuristics_lint: baseline written (%d functions, %d rows)" % (len(counts), len(rows)))
        return 0
    base_counts, base_rows = read_baseline(args.baseline)
    problems = judge(counts, rows, base_counts, base_rows)
    for p in problems:
        print("layout_heuristics_lint: " + p, file=sys.stderr)
    if problems:
        return 1
    print("layout_heuristics_lint: ok (%d functions, %d rows)" % (len(counts), len(rows)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
