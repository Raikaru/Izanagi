#!/usr/bin/env python3
"""tools/commented_statics.py (statics whose comment names their retail address) and tools/gen_port.py externalize_placed_statics (a placed static becomes the retail object)."""
import pathlib
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import commented_statics as cs  # noqa: E402
import gen_port  # noqa: E402

GP = 0x007690F0

SOURCE = """#include "type.h"

static u8 sFadeRed __attribute__((aligned(4)));   // 007642c8
static s16 sRumbleDuration __attribute__((aligned(4)));  // 0x00764b24
static u32 sFromDat = 3;                    // DAT_00764b30
static s32 sGpWord;                         // iGpffffb1d8
static u32 sAlias;                          // gNamedByTheList
static s32 sTable[4];                       // 00764c00
static const u8 sConstTable[4] = {1};       // 00764c10
static void sFunction(void);                // 00764c20
static u8 sBelowTheData;                    // 00100000
static u8 sAboveTheImage;                   // 00a00000
static u8 sNoAddress;                       // a note
static u8 sTwice;                           // 00764d00
static u8 sPlaced;                          // 00764d10
"""
OTHER = """static u8 sTwice;   // 00764d00
"""


class CommentedStaticsTest(unittest.TestCase):
    def make_decomp(self, tmp):
        d = pathlib.Path(tmp) / "decomp"
        (d / "src").mkdir(parents=True)
        (d / "config").mkdir()
        (d / "src" / "a.c").write_text(SOURCE, encoding="utf-8")
        (d / "src" / "b.c").write_text(OTHER, encoding="utf-8")
        (d / "config" / "symbol_addrs.txt").write_text("gNamedByTheList = 0x00764bf0; // type:data\nsPlaced = 0x00764d10; // type:data\n", encoding="utf-8")
        return d

    def test_every_spelling_of_the_address_and_what_is_left_alone(self):
        with tempfile.TemporaryDirectory() as tmp:
            d = self.make_decomp(tmp)
            symbols = cs.read_symbols(d)
            found = cs.find(d, symbols, GP, 0x52DA00, 0x938A00)
            self.assertEqual({n: sites[0][0] for n, sites in found.items() if len(sites) == 1},
                             {"sFadeRed": 0x7642C8, "sRumbleDuration": 0x764B24, "sFromDat": 0x764B30, "sGpWord": GP + (0xB1D8 - 0x10000), "sAlias": 0x764BF0,
                              "sTable": 0x764C00, "sPlaced": 0x764D10})
            self.assertEqual(len(found["sTwice"]), 2)
            for left_out in ("sConstTable", "sFunction", "sBelowTheData", "sAboveTheImage", "sNoAddress"):
                self.assertNotIn(left_out, found)
            out = cs.rows(found, set(symbols))
            self.assertNotIn("sTwice", "\n".join(out))                       # two units, two variables
            self.assertNotIn("sPlaced", "\n".join(out))                      # the decomp's own list places it
            self.assertIn("sGpWord 0x%08X data  # src/a.c" % (GP - 0x4E28), out)
            self.assertEqual(len(out), 6)

    def test_game_constants_come_from_gen_port_and_the_words_file(self):
        gp, lo, hi = cs.game_constants(ROOT)
        self.assertEqual((gp, lo), (gen_port.GP_VALUE, gen_port.CODE_RANGES[0][1]))
        self.assertGreater(hi, 0x700000)


class ExternalizePlacedStaticsTest(unittest.TestCase):
    PLACED = {"sFadeRed": 0x7642C8, "sTable": 0x764C00, "sInit": 0x764B30, "sOne": 0x764D00, "sMulti": 0x764E00}

    def mirror(self, tmp, files):
        m = pathlib.Path(tmp)
        (m / "src").mkdir(parents=True)
        for name, text in files.items():
            (m / "src" / name).write_text(text, encoding="utf-8")
        return m

    def test_definitions_become_externs_and_everything_else_stays(self):
        with tempfile.TemporaryDirectory() as tmp:
            text = ("static u8 sFadeRed __attribute__((aligned(4)));   // 007642c8\n"
                    "static s32 sTable[4];\n"
                    "static const u8 sKept = 1;\n"
                    "static u32 sInit = 3;\n"
                    "static u8 sOther;\n"
                    "static void sFadeRed2(void);\n"
                    "void f(void)\n{\n    static u8 sFadeRed;\n    sFadeRed = 1;\n    sTable[0] = sInit;\n}\n")
            m = self.mirror(tmp, {"a.c": text})
            count, files = gen_port.externalize_placed_statics(m, self.PLACED)
            out = (m / "src" / "a.c").read_text(encoding="utf-8")
            self.assertEqual((count, files), (3, 1))
            self.assertIn("extern u8 sFadeRed;   /* placed static: retail data at 0x007642c8 (config/port_symbols*.txt) */\n", out)
            self.assertIn("extern s32 sTable[4];   /* placed static: retail data at 0x00764c00", out)
            self.assertIn("extern u32 sInit;   /* placed static: retail data at 0x00764b30", out)     # the initial value is the retail image's
            self.assertIn("static const u8 sKept = 1;\n", out)
            self.assertIn("static u8 sOther;\n", out)
            self.assertIn("static void sFadeRed2(void);\n", out)
            self.assertIn("    static u8 sFadeRed;\n", out)                                         # a function-local static is no file-scope retail word
            self.assertEqual(out.count("sFadeRed = 1;"), 1)

    def test_a_multi_line_initialiser_goes_whole(self):
        with tempfile.TemporaryDirectory() as tmp:
            m = self.mirror(tmp, {"a.c": "static s32 sMulti[2] = {\n    1,\n    2,\n};\nint after;\n"})
            self.assertEqual(gen_port.externalize_placed_statics(m, self.PLACED), (1, 1))
            self.assertEqual((m / "src" / "a.c").read_text(encoding="utf-8"),
                             "extern s32 sMulti[2];   /* placed static: retail data at 0x00764e00 (config/port_symbols*.txt) */\nint after;\n")

    def test_a_name_static_in_several_units_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            m = self.mirror(tmp, {"a.c": "static u8 sOne;\n", "b.c": "static u8 sOne;\n"})
            with self.assertRaises(SystemExit):
                gen_port.externalize_placed_statics(m, self.PLACED)
            self.assertEqual((m / "src" / "a.c").read_text(encoding="utf-8"), "static u8 sOne;\n")      # nothing was written

    def test_no_placed_static_is_a_no_op(self):
        with tempfile.TemporaryDirectory() as tmp:
            m = self.mirror(tmp, {"a.c": "static u8 sOther;\nint g;\n"})
            self.assertEqual(gen_port.externalize_placed_statics(m, self.PLACED), (0, 0))
            self.assertEqual(gen_port.externalize_placed_statics(m, {}), (0, 0))

    def test_the_mirror_runs_the_pass_after_the_retail_data_pass(self):
        source = (ROOT / "tools" / "gen_port.py").read_text(encoding="utf-8")
        i = source.index("contracts.run(externalize_retail_data, stage)")
        j = source.index("contracts.run(externalize_placed_statics, stage")
        self.assertLess(i, j)
        self.assertLess(j, source.index("contracts.run(rename_conflicting_data_declarations, stage)"))


if __name__ == "__main__":
    unittest.main(verbosity=2)
