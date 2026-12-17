#!/usr/bin/env python3
"""tools/abi/: the ABI audit tools' shared pieces, retail_sigs.py on a synthetic executable and check_abi.py on synthetic sources (no retail bytes, no libclang).

The deep audits need clang's AST (tools/abi/abi_facts.py, python `clang` bindings and libclang) and the retail executable; what can be checked without either is checked here:
how a game's constants are found, the stack-word model of an i386 call, the classification of a call against a definition, the register shapes retail_sigs.py reads from
instructions (the synthetic executable of tests/mips2c_ee_test.py), and the cheap checks of check_abi.py with their ledger."""
import json
import os
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
ABI = ROOT / "tools" / "abi"
sys.path.insert(0, str(ABI))
sys.path.insert(0, str(ROOT / "tests"))
import abi_game  # noqa: E402
import abi_lib as L  # noqa: E402
import audit_callview  # noqa: E402
import mips2c_ee_test as syn  # noqa: E402


def run(args, **kw):
    return subprocess.run([sys.executable, *map(str, args)], capture_output=True, text=True, **kw)


class GameTest(unittest.TestCase):
    def test_constants_come_from_gen_port_or_a_profile(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "tools").mkdir()
            (root / "tools" / "gen_port.py").write_text(
                "GP_VALUE = 0x007690F0\nDATA_RANGES = [(0x0052DA00, 0x0070C850), (0x0070E140, 0x00764280)]\n"
                "CODE_RANGES = [(0x00100000, 0x0052DA00), (0x0070C850, 0x0070E140)]\nOTHER = compute()\n", encoding="utf-8")
            g = abi_game.Game(root)
            self.assertEqual(g.gp, 0x7690F0)
            self.assertEqual(g.code_ranges, [(0x100000, 0x52DA00), (0x70C850, 0x70E140)])
            self.assertEqual(g.data_range(0x9ACC80), (0x52DA00, 0x9ACC80))
            profile = root / "profile.json"
            profile.write_text(json.dumps({"gp": 12345, "code_ranges": [[16, 32]], "data_ranges": []}), encoding="utf-8")
            old = os.environ.get("ABI_PROFILE")
            os.environ["ABI_PROFILE"] = str(profile)
            try:
                g = abi_game.Game(root)
            finally:
                if old is None:
                    del os.environ["ABI_PROFILE"]
                else:
                    os.environ["ABI_PROFILE"] = old
            self.assertEqual((g.gp, g.code_ranges), (12345, [(16, 32)]))

    def test_no_gp_is_an_error_only_where_it_is_needed(self):
        with tempfile.TemporaryDirectory() as tmp:
            g = abi_game.Game(tmp)
            self.assertIsNone(g.gp)
            with self.assertRaises(SystemExit):
                g.require_gp()

    def test_function_table_reads_symbols_tables_and_starts(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            (root / "decomp" / "config").mkdir(parents=True)
            (root / "decomp" / "config" / "symbol_addrs.txt").write_text("a = 0x00100100; // type:func size:0x20\nb = 0x00100200; // type:func\nd = 0x00100300; // type:data\n", encoding="utf-8")
            table = root / "functions.tsv"
            table.write_text("00100400 48\n", encoding="utf-8")
            starts = root / "starts.txt"
            starts.write_text("00100500\n", encoding="utf-8")
            sizes, found = abi_game.Game(root).function_table(root / "decomp", table, 1, [starts])
            self.assertEqual(sizes, {0x100100: 0x20, 0x100400: 48})
            self.assertEqual(found, {0x100100, 0x100200, 0x100400, 0x100500})


class StackModelTest(unittest.TestCase):
    def test_stack_words_and_result_classes(self):
        self.assertEqual(L.stack_words(["i", "f", "d", "q", "s12"]), ["i", "f", "d", "d", "q", "q", "s", "s", "s"])
        self.assertEqual([L.rclass(k) for k in ("v", "f", "d", "i", "q", "s8")], ["v", "f", "d", "i", "i", "s"])
        self.assertEqual(L.words_tagged(["q", "d", "i"]), ["q0", "q1", "d0", "d1", "i"])

    def test_word_compat_is_the_view_of_a_32_bit_reader(self):
        self.assertEqual(L.word_compat(["i", "i"], ["i", "i"]), (True, ""))
        self.assertEqual(L.word_compat(["i"], ["i", "i"]), (False, "short"))
        self.assertEqual(L.word_compat(["f", "i"], ["i", "f"]), (False, "kind"))
        self.assertEqual(L.word_compat(["q0", "q1"], ["i"]), (True, ""))        # a u64's low word is what a 32-bit reader of the same argument sees


class CallViewTest(unittest.TestCase):
    @staticmethod
    def call(args, res="i", used=1, proto=True):
        return {"args": [[k, k] for k in args], "res": res, "used": used, "proto": proto}

    @staticmethod
    def dfn(params, ret="i", proto=True, **kw):
        d = {"params": params, "ret": ret, "proto": proto, "variadic": False, "used": None}
        d.update(kw)
        return d

    def test_classes(self):
        c, d = self.call, self.dfn
        self.assertEqual(audit_callview.classify(c(["i", "i"]), d(["i", "i"])), [])
        self.assertEqual(audit_callview.classify(c(["f", "i"]), d(["i", "f"])), ["ORDER"])
        self.assertEqual(audit_callview.classify(c(["q", "i"]), d(["i", "i", "i"])), ["WIDTH"])
        self.assertEqual(audit_callview.classify(c(["i"]), d(["i", "i"])), ["FEWER"])
        self.assertEqual(audit_callview.classify(c(["i"]), d(["i", "i"], used=[1, 0])), [])          # the definition never reads the missing one
        self.assertEqual(audit_callview.classify(c(["i"], res="f"), d(["i"], ret="i")), ["RET"])
        self.assertEqual(audit_callview.classify(c(["i"], res="i", used=1), d(["i"], ret="v")), ["RET"])
        self.assertEqual(audit_callview.classify(c(["i"], res="i", used=0), d(["i"], ret="v")), [])    # a statement: the stale eax is never read
        self.assertEqual(audit_callview.classify(c(["i"], res="s16"), d(["i"], ret="i")), ["RET", "SRET"])
        self.assertEqual(audit_callview.classify({"args": [["d", "f"]], "res": "v", "used": 0, "proto": False}, d(["f"], ret="v")), ["KNRF", "WIDTH"])
        self.assertEqual(audit_callview.classify(c(["i"], used=1), d(["i"], retw=1)) , [])
        self.assertEqual(audit_callview.classify({"args": [["i", "i"]], "res": "i", "resw": 4, "used": 1, "proto": True}, d(["i"], retw=1)), ["RETW"])


class SyntheticRetailTest(unittest.TestCase):
    """retail_sigs.py and check_abi.py over the synthetic executable of tests/mips2c_ee_test.py"""

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.dir = Path(cls.tmp.name)
        cls.prog = syn.build_program()
        cls.elf = cls.dir / "game.elf"
        syn.write_elf(cls.elf, cls.prog.assemble())
        L_ = cls.prog.labels
        rows = ["# function\tsize"] + ["%08x\t%d" % (L_[n], L_["end_" + n] - L_[n]) for n in syn.FUNCTIONS]
        cls.table = cls.dir / "functions.tsv"
        cls.table.write_text("\n".join(rows) + "\n", encoding="ascii")
        cls.sigs = cls.dir / "retail_sigs.tsv"
        r = run([ABI / "retail_sigs.py", "--elf", cls.elf, "--out", cls.sigs, "--decomp", cls.dir / "no-decomp", "--functions", cls.table,
                 "--fnptr-words", cls.dir / "no-words.txt"])
        assert r.returncode == 0, r.stderr
        cls.rows = L.load_retail(cls.sigs)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def row(self, name):
        return self.rows[self.prog.labels[name]]

    def test_argument_registers_pointer_use_and_results(self):
        r = self.row("add3")
        self.assertEqual((r["ni"], r["nf"], r["ret"], r["size"]), (3, 0, "i", 12))
        r = self.row("fadd")
        self.assertEqual((r["ni"], r["nf"], r["ret"]), (0, 2, "f"))
        r = self.row("store_load")
        self.assertEqual((r["ni"], r["ptr"], r["ret"]), (2, 1, "i"))          # a0 is the base of a store and a load: a pointer; a1 is a value
        r = self.row("sum9")
        self.assertEqual(r["ni"], 8)                                           # the registers hold eight; the ninth is the stack's
        self.assertEqual(self.row("call_add3")["ni"], 1)
        self.assertEqual(self.row("mul")["ni"], 2)

    def test_callers_are_counted_and_the_results_they_read(self):
        add3 = self.row("add3")
        # callers: call_add3's jal, thunk's and forward's tail jumps; none reads $v0 itself, each hands the result on (`th`); no table or address pair holds it (`fp`)
        self.assertEqual((add3["nc"], add3["rv"], add3["rf"], add3["th"], add3["fp"]), (3, 0, 0, 3, 0))
        self.assertEqual(self.row("call_add3")["rsrc"], "c")                   # its result is the callee's, handed on

    def test_a_tail_call_thunk_takes_the_shape_of_its_target(self):
        thunk, add3 = self.row("thunk"), self.row("add3")
        self.assertEqual((thunk["ni"], thunk["nf"], thunk["ret"], thunk["rsrc"]), (add3["ni"], add3["nf"], add3["ret"], add3["rsrc"]))   # it reads none of the registers it forwards
        self.assertEqual(thunk["size"], 20)

    def check(self, files, ledger=None, strict=False):
        root = self.dir / "tree"
        if root.exists():
            import shutil
            shutil.rmtree(root)
        for rel, text in files.items():
            p = root / rel
            p.parent.mkdir(parents=True, exist_ok=True)
            p.write_text(text, encoding="utf-8")
        if ledger is not None:
            (root / "config").mkdir(exist_ok=True)
            (root / "config" / "abi_ledger.tsv").write_text(ledger, encoding="utf-8")
        args = [ABI / "check_abi.py", "--root", root, "--mirror", root / "mirror", "--sigs", self.sigs]
        if strict:
            args.append("--strict")
        return run(args)

    def test_check_abi_finds_the_classes_it_checks(self):
        L_ = self.prog.labels
        add3, fadd = L_["add3"], L_["fadd"]
        files = {
            "overrides/%08x.c" % add3: "int32_t func_%08x(int32_t a)\n{\n    return a;\n}\n" % add3,
            "overrides/%08x.c" % fadd: "float func_%08x(float a)\n{\n    return a;\n}\n" % fadd,
            "overrides/%08x.c" % L_["ld_b"]: "// Generated by tools/mips2c_ee.py\nint32_t func_%08x(void)\n{\n    return 0;\n}\n" % L_["ld_b"],
            "mirror/src/a.c": "void f(void)\n{\n    gKinds[3].update();\n}\n",
        }
        r = self.check(files)
        out = r.stdout
        self.assertEqual(r.returncode, 1, out + r.stderr)
        self.assertIn("override-shape %08x.c:%08x: 1 integer parameters, retail reads 3" % (add3, add3), out)
        self.assertIn("override-shape %08x.c:%08x: 1 float parameters, retail reads 2" % (fadd, fadd), out)
        self.assertNotIn("%08x.c:%08x" % (L_["ld_b"], L_["ld_b"]), out)        # a generated override is derived from the same registers
        self.assertIn("table-call src/a.c:gKinds.update", out)

    def test_ledger_accepts_a_finding_and_a_stale_row_fails_under_strict(self):
        L_ = self.prog.labels
        add3 = L_["add3"]
        files = {"overrides/%08x.c" % add3: "int32_t func_%08x(int32_t a)\n{\n    return a;\n}\n" % add3}
        key = "%08x.c:%08x" % (add3, add3)
        ledger = "override-shape\t%s\t1 integer parameters, retail reads 3\tthe override ignores b and c: retail does too\n" % key
        r = self.check(files, ledger)
        self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
        self.assertIn("1 findings, 1 accepted", r.stdout)
        stale = ledger + "table-call\tsrc/gone.c:gX.y\tno longer there\n"
        r = self.check(files, stale)
        self.assertEqual(r.returncode, 0, r.stdout)
        self.assertIn("1 ledger rows no longer match", r.stdout)
        self.assertEqual(self.check(files, stale, strict=True).returncode, 1)


if __name__ == "__main__":
    unittest.main(verbosity=2)
