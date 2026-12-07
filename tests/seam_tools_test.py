#!/usr/bin/env python3
"""tools/port64/seam_calls.py and tools/port64/check_alias_rows.py on synthetic tables (no retail bytes, no clang): the host-pointer / guest-word rules of the 64-bit build's port sources
(docs/abi_bug_classes.md "the host-pointer / guest-word seam") and the rows of the linker aliases the tables step writes."""
import json
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools" / "port64"))
import check_alias_rows  # noqa: E402
import seam_calls  # noqa: E402


def run(args, **kw):
    return subprocess.run([sys.executable, *map(str, args)], capture_output=True, text=True, **kw)


def row(ret, *params, **kw):
    d = {"ret": ret, "params": [{"cls": p} for p in params], "skip": False}
    d.update(kw)
    return d


class AliasRowsTest(unittest.TestCase):
    TABLES = "\n".join([
        # an ELF alias (.hidden first, a PLT call), the same without either, the COFF form, an alias with no row, a consistent one
        r'__asm__(".hidden RwFoo\n.globl RwFoo\n.type RwFoo,@function\nRwFoo:\n\tjmp func_00123450@PLT\n");',
        r'__asm__(".globl RwBar\n.type RwBar,@function\nRwBar:\n\tjmp func_00123460\n");',
        r'__asm__(".text\n.globl RwCoff\n.def RwCoff\n.scl 2\n.type 32\n.endef\nRwCoff:\n\tjmp func_00123470\n");',
        r'__asm__(".globl RwNone\n.type RwNone,@function\nRwNone:\n\tjmp func_00123480\n");',
        r'__asm__(".globl RwOk\n.type RwOk,@function\nRwOk:\n\tjmp func_00123490\n");',
    ]) + "\n"

    def test_thunks_of_both_object_formats_are_read(self):
        self.assertEqual(sorted(check_alias_rows.thunks(self.TABLES)),
                         sorted([("RwFoo", "func_00123450"), ("RwBar", "func_00123460"), ("RwNone", "func_00123480"), ("RwOk", "func_00123490"), ("RwCoff", "func_00123470")]))

    def run_check(self, tmp, ledger=None, strict=False):
        tmp = Path(tmp)
        (tmp / "tables.c").write_text(self.TABLES, encoding="utf-8")
        table = {"func_00123450": row("int", "int", "ptr"), "RwFoo": row("int", "ptr", "ptr"),
                 "func_00123460": row("ptr", "ptr"), "RwBar": row("ptr", "ptr", "int"),         # a longer alias row: the extra parameter is not compared
                 "func_00123470": row(None, "float"), "RwCoff": row(None, "int"),
                 "func_00123480": row("int", "ptr"),                                           # the alias has no row at all
                 "func_00123490": row("int", "int"), "RwOk": row("int", "int")}
        (tmp / "abi.json").write_text(json.dumps(table), encoding="utf-8")
        args = [ROOT / "tools" / "port64" / "check_alias_rows.py", "--tables", tmp / "tables.c", "--abi", tmp / "abi.json"]
        if ledger is not None:
            (tmp / "ledger.tsv").write_text(ledger, encoding="utf-8")
            args += ["--ledger", tmp / "ledger.tsv"]
        if strict:
            args.append("--strict")
        return run(args)

    def test_classes_are_compared_and_a_missing_row_is_reported(self):
        with tempfile.TemporaryDirectory() as tmp:
            r = self.run_check(tmp)
            self.assertEqual(r.returncode, 1, r.stdout + r.stderr)
            self.assertIn("alias RwFoo -> func_00123450: the alias's row is int (ptr, ptr), the target's int (int, ptr)", r.stdout)
            self.assertIn("alias RwCoff -> func_00123470: the alias's row is None (int), the target's None (float)", r.stdout)
            self.assertIn("alias RwNone -> func_00123480: the alias's row is - (no row)", r.stdout)
            self.assertNotIn("RwBar", r.stdout)
            self.assertNotIn("RwOk", r.stdout)
            self.assertIn("5 aliases, 3 with another row than their target", r.stderr)

    def test_ledger_accepts_and_strict_reports_stale_rows(self):
        with tempfile.TemporaryDirectory() as tmp:
            ledger = "RwFoo\tthe pointer is a handle\nRwCoff\tfloat is read as int on purpose\nRwNone\tno call adapts it\nGone\tleft over\n"
            r = self.run_check(tmp, ledger, strict=True)
            self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
            self.assertIn("alias_rows: stale ledger row Gone", r.stdout)


class SeamCallsTest(unittest.TestCase):
    @staticmethod
    def call(callee, args, ret=None, **kw):
        c = {"callee": callee, "spelled": callee, "file": "src/a.c", "line": 7, "in": "f", "args": [list(x) for x in args], "ret": ret, "used": True, "proto": False,
             "local": False, "variadic": False, "decl": "src/a.c:1"}
        c.update(kw)
        return c

    def findings(self, table, calls, indirect=()):
        with tempfile.TemporaryDirectory() as tmp:
            f = Path(tmp) / "a.calls.json"
            f.write_text(json.dumps({"calls": calls, "indirect": list(indirect)}), encoding="utf-8")
            return seam_calls.findings(table, [str(f)])

    def test_pointer_where_the_definition_takes_a_guest_word_and_the_reverse(self):
        table = {"func_1": row("int", "int", "ptr"), "func_2": row("ptr", "int")}
        found = self.findings(table, [
            self.call("func_1", [("p", "p", 0, None, None), ("i", "i", 0, None, None)]),                  # arg0 a host pointer for a guest word, arg1 an integer for a pointer
            self.call("func_2", [("i", "i", 0, None, None)], ret="i"),                                    # the result is a pointer the call reads as an integer
            self.call("func_1", [("i", "i", 0, None, None), ("p", "p", 0, None, None)]),                  # consistent
        ])
        self.assertEqual(sorted((r[3], r[4]) for r in found), [("func_1", "arg0"), ("func_1", "arg1"), ("func_2", "ret")])
        self.assertIn("host pointer passed, the definition takes a guest word", [r for r in found if r[4] == "arg0"][0][5])
        self.assertIn("integer passed, the definition takes a host pointer", [r for r in found if r[4] == "arg1"][0][5])

    def test_floats_aggregates_and_local_prototyped_calls_are_not_part_of_the_class(self):
        table = {"func_1": row("int", "float", "other"), "func_9": row("int", "ptr", skip=True)}
        found = self.findings(table, [
            self.call("func_1", [("p", "p", 0, None, None), ("p", "p", 0, None, None)]),
            self.call("func_9", [("i", "i", 0, None, None)]),                                             # a row that is skipped (a struct, a variable part) is not checked
            self.call("func_1", [("i", "i", 0, None, None)], local=True, proto=True),                     # a file-local function with a prototype is the compiler's
        ])
        self.assertEqual(found, [])

    def test_variable_arguments_a_function_passed_and_the_function_table_signature(self):
        table = {"func_va": row("int", "ptr", va="int"), "func_reg": {"ret": "int", "params": [{"cls": "ptr", "fn": True, "fsig": "vpx"}], "skip": False}}
        found = self.findings(table, [
            self.call("func_va", [("p", "p", 0, None, None), ("p", "p", 0, None, None)]),                 # a host pointer in the `...` of a callee that reads them as integers
            self.call("func_reg", [("p", "p", 1, "pi", None)]),                                           # a function with another register ABI than the callee calls it with
        ], indirect=[{"file": "src/a.c", "line": 9, "in": "g", "site": "ipp", "type": "ipi", "known": True},
                     {"file": "src/a.c", "line": 10, "in": "g", "site": "ipp", "type": "ipp", "known": True},
                     {"file": "src/a.c", "line": 11, "in": "g", "site": "ipp", "type": "ipi", "known": False}])
        self.assertEqual(sorted((r[3], r[4]) for r in found), [("func_reg", "fn0"), ("func_va", "va"), ("p4_fn_g2h_sig", "sig")])
        self.assertEqual(sorted(r[1] for r in found if r[4] == "sig"), [9])                              # the P4_SIG site that disagrees with the call it makes; unknown words are not checkable

    def test_signature_words_decode_to_register_letters(self):
        # P4_SIG(3, 1, 0, 1, 1): known | 3 parameters << 8 | a pointer result | parameters 1 and 2 are pointers
        v = 0x80000000 | (3 << 8) | 1 | (1 << 2) | (1 << 3)
        self.assertEqual(seam_calls.decode_sig(v), "pipp")
        v |= 1 << (12 + 1)                                                                                # parameter 1 is also a function pointer
        self.assertEqual(seam_calls.decode_sig(v), "pifp")
        self.assertEqual(seam_calls.decode_sig(0x80000000 | (1 << 8) | (1 << 24) | (1 << 18)), "xx")        # a float result and a float parameter

    def test_ledger_rows_are_callee_and_kind_or_star(self):
        with tempfile.TemporaryDirectory() as tmp:
            f = Path(tmp) / "seam_ledger.tsv"
            f.write_text("# comment\nfunc_1\targ0\tthe row is wrong, not the call\nfunc_2\t*\teverything\n", encoding="utf-8")
            self.assertEqual(seam_calls.load_ledger(str(f)), {("func_1", "arg0"): "the row is wrong, not the call", ("func_2", "*"): "everything"})


if __name__ == "__main__":
    unittest.main(verbosity=2)
