#!/usr/bin/env python3
"""The printf family of the 64-bit rewriter is a per-game table (config/printf_family.txt) on top of the C library's four names.

tools/port64/gptr_rewrite.py used to hold the retail entries of this game's formatter in a literal; a port of another executable has other addresses. The table of this tree must
be exactly what the literal was, and a malformed row must stop the build."""
import pathlib
import sys
import tempfile
import unittest

ROOT = pathlib.Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools" / "port64"))
import gptr_rewrite as gr  # noqa: E402
import printf_rewrite  # noqa: E402

THE_LITERAL = {
    "sprintf": "sprintf", "snprintf": "snprintf",
    "printf": "printf", "fprintf": "fprintf",
    "func_00442088": "sprintf", "func_00440b68": "printf",
}


class PrintfFamilyTest(unittest.TestCase):
    def test_this_trees_table_is_the_literal_it_replaced(self):
        self.assertEqual(gr.PRINTF_FAMILY, THE_LITERAL)
        self.assertEqual(gr.read_printf_family(ROOT / "config" / "printf_family.txt"), THE_LITERAL)

    def test_the_retail_entries_are_the_names_libc_rename_binds(self):
        text = (ROOT / "include" / "p4pc" / "libc_rename.h").read_text(encoding="utf-8")
        for name, family in THE_LITERAL.items():
            if name.startswith("func_"):
                self.assertIn(f"#define {family} {name}\n", text)

    def test_no_file_is_the_c_library_alone_and_rows_add_to_it(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / "printf_family.txt"
            self.assertEqual(sorted(gr.read_printf_family(path)), ["fprintf", "printf", "snprintf", "sprintf"])
            path.write_text("# a game's own\n\nfunc_00523ac8 sprintf   # trailing comment\nfunc_005225a8 printf\nfunc_00001230 fprintf\n", encoding="utf-8")
            table = gr.read_printf_family(path)
            self.assertEqual(table["func_00523ac8"], "sprintf")
            self.assertEqual(table["func_00001230"], "fprintf")
            self.assertEqual(len(table), 7)

    def test_a_malformed_row_stops_the_build(self):
        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / "printf_family.txt"
            for bad in ("func_1 puts\n", "func_1\n", "func_1 sprintf extra\n"):
                path.write_text(bad, encoding="utf-8")
                with self.assertRaises(SystemExit):
                    gr.read_printf_family(path)

    def test_the_rewriters_canonical_rows_cover_every_name_of_the_table(self):
        rows = printf_rewrite.printf_abi()
        self.assertEqual(sorted(rows), sorted(THE_LITERAL))
        self.assertEqual(rows["func_00442088"]["params"][1]["ct"], "const char *")      # sprintf(dst, fmt, ...)
        self.assertEqual(rows["func_00440b68"]["params"][0]["ct"], "const char *")      # printf(fmt, ...)

    def test_the_rewrite_cache_key_holds_the_table(self):
        source = (ROOT / "tools" / "port64" / "unit64.py").read_text(encoding="utf-8")
        self.assertIn('"printf_family": sorted(gr.PRINTF_FAMILY.items())', source)

    def test_a_change_to_the_file_dirties_the_rewrite_commands(self):
        source = (ROOT / "cmake" / "sources" / "080-port64-profile.cmake").read_text(encoding="utf-8")
        self.assertIn('"${CMAKE_SOURCE_DIR}/config/printf_family.txt"', source.split("set(P4_PORT64_TOOLS", 1)[1].split("set(P4_PORT64_ABIS)", 1)[0])


if __name__ == "__main__":
    unittest.main(verbosity=2)
