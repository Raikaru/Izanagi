#!/usr/bin/env python3
"""Binding the RenderWare clean layer to another game (tools/rw_clean_bind.py)."""
from pathlib import Path
import sys
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
import rw_clean_bind as rcb


def table(rows):
    path = Path(tempfile.mkdtemp()) / "map.tsv"
    path.write_text("# p4addr\tkind\tp3addr\tmethod\tconfidence\n" + "".join("\t".join(r) + "\n" for r in rows), encoding="utf-8")
    return path


class BindTest(unittest.TestCase):
    def setUp(self):
        self.marks = rcb.markers(None, ROOT)
        self.data = rcb.data_symbols(ROOT)

    def test_the_layer_names_its_data_addresses_in_the_binding_header_only(self):
        self.assertTrue(self.marks and self.data)
        for src in sorted((ROOT / "src/rwclean").glob("rwc*")):
            text = src.read_text(encoding="utf-8")
            self.assertFalse(rcb.DATA.search(text), "%s names a data address; it belongs in bind/p4.h" % src.name)

    def test_function_status_follows_method_and_confidence(self):
        rows = rcb.read_map(table([("003df440", "code", "004a0000", "norm-exact", "high"),
                                   ("003df460", "code", "004a0010", "near", "low"),
                                   ("003df8c0", "code", "004a0020", "norm-exact-ambig-resolved", "medium"),
                                   ("003dc490", "code", "004a0030", "norm-exact-ambiguous", "low")]))
        self.assertEqual(rcb.classify(rows, "003df440")[0], "bound")
        self.assertEqual(rcb.classify(rows, "003df460")[0], "review")
        self.assertEqual(rcb.classify(rows, "003df8c0")[0], "bound")
        self.assertEqual(rcb.classify(rows, "003dc490")[0], "review")
        self.assertEqual(rcb.classify(rows, "003dc510")[0], "missing")

    def test_emit_readdresses_every_data_symbol_and_lists_every_marker(self):
        rows = [(a, "data", "%08x" % (int(a, 16) + 0x1000000), "twin-ref", "high") for a in self.data]     # (a shift no real data address is at)
        rows += [(a, "code", "%08x" % (int(a, 16) + 0x20), "norm-exact", "high") for a in self.marks if not a.startswith("p3_")]     # (a function only Persona 3 has is bound to its own address and has no map row)
        out = Path(tempfile.mkdtemp())
        rcb.emit(rcb.read_map(table(rows)), "xg", out, None, ROOT)
        header = (out / "bind/xg.h").read_text(encoding="utf-8")
        for a in self.data:
            self.assertIn("D_%08X" % (int(a, 16) + 0x1000000), header)
            self.assertNotIn("D_" + a.upper(), header)
        fns = [l for l in (out / "bind/xg_fns.tsv").read_text(encoding="utf-8").splitlines() if not l.startswith("#")]
        self.assertEqual(len(fns), len(self.marks))
        self.assertTrue(all(l.split("\t")[2] == "bound" for l in fns))

    def test_a_reviewed_manual_pair_overrides_an_untrusted_row(self):
        rows = rcb.read_map(table([("0076484c", "data", "007ce7f4", "twin-ref-collapsed", "none")]))
        self.assertNotIn(rows[("data", "0076484c")][2], rcb.TRUSTED)
        manual = Path(tempfile.mkdtemp()) / "manual.tsv"
        manual.write_text("# reviewed" + chr(10) + "data 0076484c 007ce7f4   # open count" + chr(10) + "code 003df440 0048dd30" + chr(10), encoding="utf-8")
        rcb.read_manual(manual, rows)
        self.assertEqual(rows[("data", "0076484c")], ("007ce7f4", "manual", "high"))
        self.assertEqual(rcb.classify(rows, "003df440")[0], "bound")

    def test_a_p3_only_marker_is_bound_to_its_own_address(self):
        root = Path(tempfile.mkdtemp())
        (root / "src/rwclean").mkdir(parents=True)
        (root / "config").mkdir()
        (root / "src/rwclean/rwc_x.c").write_text("// FUN_P3_004B0360" + chr(10) + "int a(void){return 0;}" + chr(10) + "// FUN_003DF440 note" + chr(10), encoding="utf-8")
        (root / "config/rw_clean.json").write_text('{"subsystems": {"x": {"sources": ["src/rwclean/rwc_x.c"]}}}', encoding="utf-8")
        mk = rcb.markers(["x"], root)
        self.assertEqual(sorted(mk), ["003df440", "p3_004b0360"])
        self.assertEqual(rcb.classify({}, "p3_004b0360"), ("bound", "004b0360", "p3only", "high"))
        self.assertEqual(rcb.classify({}, "003df440")[0], "missing")

    def test_emit_refuses_an_unmapped_data_symbol(self):
        with self.assertRaises(SystemExit):
            rcb.emit(rcb.read_map(table([])), "xg", Path(tempfile.mkdtemp()), None, ROOT)


if __name__ == "__main__":
    unittest.main()
