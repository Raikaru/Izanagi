#!/usr/bin/env python3
"""layout_heuristics_lint.py on synthetic sources (no retail data)."""
import os
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import layout_heuristics_lint as lint  # noqa: E402

SOURCE = """
/* a comment with box[0] and width >= 400 is prose */
static const struct { unsigned first, last; int kind; } kElementRules[] = {
    {0x00219790u, 0x00219790u, RULE_ANY, P4GL_LAYOUT_LEFT, OVER_CENTER},
    {0x0021fea0u, 0x0021fea0u, RULE_RESULT, P4GL_LAYOUT_LEFT, OVER_CENTER},
};

static int decide(int rasterWidth, int vertexCount, const float box[4])
{
    const float width = box[2] - box[0];
    if (rasterWidth == 256 && vertexCount == 4) return 1;
    if (width >= 400.0f) return 2;
    return 0;
}

static void layout_log(const float box[4])
{
    (void)box[0];
}

static int quiet(int width)
{
    return width >= 100;
}
"""


class Lint(unittest.TestCase):
    def measure(self, text=SOURCE):
        return lint.measure(text)

    def test_counts(self):
        counts, rows = self.measure()
        self.assertEqual(counts, {"decide": 5})  # box[2], box[0], rasterWidth ==, vertexCount ==, width >=; diagnostics and plain widths are not decisions
        self.assertEqual(rows, {"0x00219790:0x00219790:RULE_ANY": 1, "0x0021fea0:0x0021fea0:RULE_RESULT": 1})

    def test_same_is_ok(self):
        counts, rows = self.measure()
        self.assertEqual(lint.judge(counts, rows, dict(counts), dict(rows)), [])

    def test_new_function_fails(self):
        counts, rows = self.measure(SOURCE + "\nstatic int fresh(const float box[4])\n{\n    return box[0] < 10.0f;\n}\n")
        base_counts, base_rows = self.measure()
        problems = lint.judge(counts, rows, base_counts, base_rows)
        self.assertEqual(len(problems), 1)
        self.assertIn("new bounds-based decision in fresh", problems[0])

    def test_growth_fails(self):
        counts, rows = self.measure(SOURCE.replace("return 0;", "if (box[1] > 3.0f) return 3;\n    return 0;"))
        base_counts, base_rows = self.measure()
        problems = lint.judge(counts, rows, base_counts, base_rows)
        self.assertEqual(len(problems), 1)
        self.assertIn("grew from 5 to 6", problems[0])

    def test_new_row_fails(self):
        counts, rows = self.measure(SOURCE.replace("};", "    {0x00222d20u, 0x00222d20u, RULE_HERO_LVUP, P4GL_LAYOUT_LEFT, OVER_CENTER},\n};"))
        base_counts, base_rows = self.measure()
        problems = lint.judge(counts, rows, base_counts, base_rows)
        self.assertEqual(len(problems), 1)
        self.assertIn("new per-draw element rule", problems[0])

    def test_shrink_must_be_locked_in(self):
        counts, rows = self.measure(SOURCE.replace("    {0x0021fea0u, 0x0021fea0u, RULE_RESULT, P4GL_LAYOUT_LEFT, OVER_CENTER},\n", ""))
        base_counts, base_rows = self.measure()
        problems = lint.judge(counts, rows, base_counts, base_rows)
        self.assertEqual(len(problems), 1)
        self.assertIn("is gone: lock it in", problems[0])

    def test_update_refuses_growth_and_locks_shrink(self):
        with tempfile.TemporaryDirectory() as d:
            src, base = os.path.join(d, "s.c"), os.path.join(d, "b.txt")
            open(src, "w").write(SOURCE)
            self.assertEqual(lint.main(["--source", src, "--baseline", base, "--update"]), 0)
            self.assertEqual(lint.main(["--source", src, "--baseline", base]), 0)
            open(src, "w").write(SOURCE.replace("if (width >= 400.0f) return 2;\n", ""))
            self.assertEqual(lint.main(["--source", src, "--baseline", base]), 1)  # a shrink not written down
            self.assertEqual(lint.main(["--source", src, "--baseline", base, "--update"]), 0)
            self.assertEqual(lint.main(["--source", src, "--baseline", base]), 0)
            open(src, "w").write(SOURCE)  # back to the old, larger source: the baseline does not follow it up
            self.assertEqual(lint.main(["--source", src, "--baseline", base, "--update"]), 1)


if __name__ == "__main__":
    unittest.main()
