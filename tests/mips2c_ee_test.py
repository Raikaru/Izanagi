#!/usr/bin/env python3
"""tools/mips2c_ee.py, the general R5900 -> C translator, on a synthetic executable (no retail bytes).

The test assembles a handful of small functions into an ELF32 image (the shapes the translator has to get right: delay slots, branch-likely, memory widths, a ninth integer
argument on the stack, a `jr` jump table, float arguments and results, a direct call, a call through a guest function pointer, a tail-call thunk, a pass-through parameter,
HI/LO), translates them, checks the files and the audits (`RESULT CLASS MISMATCH`, an unsupported opcode, a window that ends on a branch), and with a clang compiles the output
for x86_64 and i386 and runs it (tests/mips2c_ee_run.c is the program that calls the translated functions and checks what they return). A target the clang cannot build for
(no 32-bit headers, a Windows-hosted clang) is left out and said so."""
import argparse
import os
import re
import struct
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
TOOL = ROOT / "tools" / "mips2c_ee.py"
sys.path.insert(0, str(ROOT / "tools"))
import mips2c_ee  # noqa: E402

BASE = 0x00100000
REGS = ["zero", "at", "v0", "v1", "a0", "a1", "a2", "a3", "t0", "t1", "t2", "t3", "t4", "t5", "t6", "t7", "s0", "s1", "s2", "s3", "s4", "s5", "s6", "s7",
        "t8", "t9", "k0", "k1", "gp", "sp", "fp", "ra"]
R = {n: i for i, n in enumerate(REGS)}
CLANG = "clang"


class Asm:
    """A two-pass assembler for the few instructions the test needs: emit() takes a function of (pc, label address lookup) so branches and jumps name labels."""

    def __init__(self, base):
        self.base = base
        self.items = []
        self.labels = {}

    @property
    def pc(self):
        return self.base + 4 * len(self.items)

    def label(self, name):
        assert name not in self.labels, name
        self.labels[name] = self.pc

    def emit(self, f):
        self.items.append(f)

    def word(self, w):
        self.emit(lambda pc, L, w=w: w)

    def data_label(self, name, label_words):
        self.labels[name] = self.pc
        for lw in label_words:
            self.emit(lambda pc, L, lw=lw: L[lw])

    def assemble(self):
        return b"".join(struct.pack("<I", f(self.base + 4 * i, self.labels) & 0xFFFFFFFF) for i, f in enumerate(self.items))

    # ---- encoders
    @staticmethod
    def _r(rs=0, rt=0, rd=0, sa=0, fn=0, op=0):
        return (op << 26) | (rs << 21) | (rt << 16) | (rd << 11) | (sa << 6) | fn

    @staticmethod
    def _i(op, rs, rt, imm):
        return (op << 26) | (rs << 21) | (rt << 16) | (imm & 0xFFFF)

    def r3(self, fn, rd, rs, rt):
        self.word(self._r(R[rs], R[rt], R[rd], 0, fn))

    def addu(self, rd, rs, rt): self.r3(0x21, rd, rs, rt)
    def subu(self, rd, rs, rt): self.r3(0x23, rd, rs, rt)
    def slt(self, rd, rs, rt): self.r3(0x2A, rd, rs, rt)
    def or_(self, rd, rs, rt): self.r3(0x25, rd, rs, rt)
    def nop(self): self.word(0)
    def sll(self, rd, rt, sa): self.word(self._r(0, R[rt], R[rd], sa, 0))
    def jr(self, rs): self.word(self._r(R[rs], 0, 0, 0, 8))
    def jalr(self, rs, rd="ra"): self.word(self._r(R[rs], 0, R[rd], 0, 9))
    def mult(self, rs, rt): self.word(self._r(R[rs], R[rt], 0, 0, 0x18))
    def div(self, rs, rt): self.word(self._r(R[rs], R[rt], 0, 0, 0x1A))
    def mflo(self, rd): self.word(self._r(0, 0, R[rd], 0, 0x12))
    def mfhi(self, rd): self.word(self._r(0, 0, R[rd], 0, 0x10))

    def i3(self, op, rt, rs, imm):
        self.word(self._i(op, R[rs], R[rt], imm))

    def addiu(self, rt, rs, imm): self.i3(0x09, rt, rs, imm)
    def sltiu(self, rt, rs, imm): self.i3(0x0B, rt, rs, imm)
    def lui(self, rt, imm): self.i3(0x0F, rt, "zero", imm)
    def ori(self, rt, rs, imm): self.i3(0x0D, rt, rs, imm)
    def lb(self, rt, off, base): self.i3(0x20, rt, base, off)
    def lh(self, rt, off, base): self.i3(0x21, rt, base, off)
    def lw(self, rt, off, base): self.i3(0x23, rt, base, off)
    def lbu(self, rt, off, base): self.i3(0x24, rt, base, off)
    def lhu(self, rt, off, base): self.i3(0x25, rt, base, off)
    def sw(self, rt, off, base): self.i3(0x2B, rt, base, off)
    def ld(self, rt, off, base): self.i3(0x37, rt, base, off)
    def sd(self, rt, off, base): self.i3(0x3F, rt, base, off)
    def lwl(self, rt, off, base): self.i3(0x22, rt, base, off)

    def lwc1(self, ft, off, base): self.word(self._i(0x31, R[base], ft, off))

    def branch(self, op, rs, rt, target):
        self.emit(lambda pc, L: self._i(op, R[rs], R[rt] if isinstance(rt, str) else rt, (L[target] - (pc + 4)) >> 2))

    def beq(self, rs, rt, target): self.branch(0x04, rs, rt, target)
    def bne(self, rs, rt, target): self.branch(0x05, rs, rt, target)
    def beql(self, rs, rt, target): self.branch(0x14, rs, rt, target)
    def bc1t(self, target): self.emit(lambda pc, L: self._i(0x11, 8, 1, (L[target] - (pc + 4)) >> 2))

    def j(self, target): self.emit(lambda pc, L: (2 << 26) | ((L[target] >> 2) & 0x3FFFFFF))
    def jal(self, target): self.emit(lambda pc, L: (3 << 26) | ((L[target] >> 2) & 0x3FFFFFF))

    # ---- COP1 (single precision)
    def fop(self, fn, fd, fs, ft):
        self.word((0x11 << 26) | (0x10 << 21) | (ft << 16) | (fs << 11) | (fd << 6) | fn)

    def add_s(self, fd, fs, ft): self.fop(0x00, fd, fs, ft)
    def mov_s(self, fd, fs): self.fop(0x06, fd, fs, 0)
    def c_lt_s(self, fs, ft): self.fop(0x34, 0, fs, ft)
    def trunc_w_s(self, fd, fs): self.fop(0x0D, fd, fs, 0)
    def mfc1(self, rt, fs): self.word((0x11 << 26) | (R[rt] << 16) | (fs << 11))
    def mtc1(self, rt, fs): self.word((0x11 << 26) | (4 << 21) | (R[rt] << 16) | (fs << 11))
    def cvt_s_w(self, fd, fs): self.word((0x11 << 26) | (0x14 << 21) | (fs << 11) | (fd << 6) | 0x20)


FUNCTIONS = ["add3", "max2", "likely", "store_load", "ld_b", "ld_bu", "ld_h", "ld_hu", "sum9", "switch3", "fadd", "fmax2", "ftoi", "itof", "mul", "rem",
             "call_add3", "call_ptr", "thunk", "forward", "gp_load"]


def build_program():
    """The synthetic functions. Every function ends with `jr ra` and a delay slot; the label `end_<name>` follows it."""
    a = Asm(BASE)

    def fn(name):
        a.label(name)

    def end(name):
        a.label("end_" + name)

    # int add3(a, b, c): the delay slot of the return computes the result
    fn("add3"); a.addu("v0", "a0", "a1"); a.jr("ra"); a.addu("v0", "v0", "a2"); end("add3")
    # int max2(a, b): a branch with a delay slot that always runs
    fn("max2"); a.slt("t0", "a0", "a1"); a.beq("t0", "zero", "max2_done"); a.addu("v0", "a0", "zero")
    a.addu("v0", "a1", "zero"); a.label("max2_done"); a.jr("ra"); a.nop(); end("max2")
    # int likely(a): a == 0 ? 7 : a + 1, with a branch-likely whose delay slot runs only when taken
    fn("likely"); a.beql("a0", "zero", "likely_done"); a.addiu("v0", "zero", 7); a.addiu("v0", "a0", 1)
    a.label("likely_done"); a.jr("ra"); a.nop(); end("likely")
    # int store_load(int *p, int v): *(p + 1) = v; return *(p + 1)
    fn("store_load"); a.sw("a1", 4, "a0"); a.lw("v0", 4, "a0"); a.jr("ra"); a.nop(); end("store_load")
    # the four sub-word loads: sign and zero extension
    for name, op in (("ld_b", "lb"), ("ld_bu", "lbu"), ("ld_h", "lh"), ("ld_hu", "lhu")):
        fn(name); getattr(a, op)("v0", 0, "a0"); a.jr("ra"); a.nop(); end(name)
    # int sum9(a0..a3, t0..t3, ninth): the ninth integer argument is at 0(sp), where the caller put it
    fn("sum9")
    a.addu("v0", "a0", "a1"); a.addu("v0", "v0", "a2"); a.addu("v0", "v0", "a3")
    a.addu("v0", "v0", "t0"); a.addu("v0", "v0", "t1"); a.addu("v0", "v0", "t2"); a.addu("v0", "v0", "t3")
    a.lw("t8", 0, "sp"); a.jr("ra"); a.addu("v0", "v0", "t8"); end("sum9")
    # int switch3(a): a jump table of three entries (the table is in the data segment below)
    fn("switch3")
    a.sltiu("t0", "a0", 3); a.beq("t0", "zero", "switch3_default"); a.nop()
    a.sll("t1", "a0", 2)
    a.emit(lambda pc, L: Asm._i(0x0F, 0, R["t2"], L["jtab"] >> 16))
    a.emit(lambda pc, L: Asm._i(0x09, R["t2"], R["t2"], L["jtab"] & 0xFFFF)); a.addu("t2", "t2", "t1"); a.lw("t2", 0, "t2")
    a.label("switch3_jr"); a.jr("t2"); a.nop()
    for k, v in enumerate((10, 20, 30)):
        a.label(f"switch3_{k}"); a.jr("ra"); a.addiu("v0", "zero", v)
    a.label("switch3_default"); a.jr("ra"); a.addiu("v0", "zero", -1); end("switch3")
    # float fadd(float a, float b); float fmax2(float a, float b)
    fn("fadd"); a.add_s(0, 12, 13); a.jr("ra"); a.nop(); end("fadd")
    fn("fmax2"); a.c_lt_s(12, 13); a.bc1t("fmax2_b"); a.mov_s(0, 12); a.jr("ra"); a.nop()
    a.label("fmax2_b"); a.jr("ra"); a.mov_s(0, 13); end("fmax2")
    # int ftoi(float): trunc.w.s then mfc1; float itof(int): mtc1 then cvt.s.w
    fn("ftoi"); a.trunc_w_s(0, 12); a.mfc1("v0", 0); a.jr("ra"); a.nop(); end("ftoi")
    fn("itof"); a.mtc1("a0", 12); a.cvt_s_w(0, 12); a.jr("ra"); a.nop(); end("itof")
    # int mul(a, b) = LO of a * b; int rem(a, b) = a % b (HI of the division)
    fn("mul"); a.mult("a0", "a1"); a.mflo("v0"); a.jr("ra"); a.nop(); end("mul")
    fn("rem"); a.div("a0", "a1"); a.mfhi("v0"); a.jr("ra"); a.nop(); end("rem")
    # int call_add3(a): add3(a, a + 1, a + 2), with a frame and the result handed on
    fn("call_add3"); a.addiu("sp", "sp", -16); a.sd("ra", 0, "sp"); a.addiu("a1", "a0", 1); a.addiu("a2", "a0", 2)
    a.jal("add3"); a.nop(); a.ld("ra", 0, "sp"); a.jr("ra"); a.addiu("sp", "sp", 16); end("call_add3")
    # int call_ptr(int fn, int x): (*fn)(x) through a guest function pointer
    fn("call_ptr"); a.addiu("sp", "sp", -16); a.sd("ra", 0, "sp"); a.or_("t9", "a0", "zero")
    a.label("call_ptr_jalr"); a.jalr("t9"); a.or_("a0", "a1", "zero")
    a.ld("ra", 0, "sp"); a.jr("ra"); a.addiu("sp", "sp", 16); end("call_ptr")
    # a tail-call thunk to add3: the arguments go through untouched
    fn("thunk"); a.addiu("sp", "sp", -16); a.sd("ra", 0, "sp"); a.ld("ra", 0, "sp"); a.j("add3"); a.addiu("sp", "sp", 16); end("thunk")
    a.nop()
    # int forward(a): add3(a, 100, 5): a0 is read by no instruction of the function, only handed to add3
    fn("forward"); a.addiu("a1", "zero", 100); a.j("add3"); a.addiu("a2", "zero", 5); end("forward")
    # int gp_load(void): the word at gp + 0x10
    fn("gp_load"); a.lw("v0", 0x10, "gp"); a.jr("ra"); a.nop(); end("gp_load")
    # the two halves of the result class audit: a float getter and a caller that reads v0 after calling it
    fn("getter_f"); a.lwc1(0, 0, "a0"); a.jr("ra"); a.nop(); end("getter_f")
    fn("caller_i"); a.addiu("sp", "sp", -16); a.sd("ra", 0, "sp"); a.jal("getter_f"); a.nop(); a.addu("v0", "v0", "zero")
    a.ld("ra", 0, "sp"); a.jr("ra"); a.addiu("sp", "sp", 16); end("caller_i")
    # a window that ends on a branch (no delay slot), and an opcode the translator does not know (lwl)
    fn("cut_off"); a.addu("v0", "a0", "a1"); a.jr("ra"); a.nop(); a.beq("zero", "zero", "cut_off"); end("cut_off")
    fn("unaligned"); a.lwl("v0", 3, "a0"); a.jr("ra"); a.nop(); end("unaligned")
    a.word(0x12345678)    # not a function start: the data of the jump table follows
    a.data_label("jtab", ["switch3_0", "switch3_1", "switch3_2"])
    return a


def write_elf(path, image, base=BASE, memsz=0x1000000):
    """One PT_LOAD segment of an ELF32 little-endian MIPS executable (all load_elf reads)."""
    hdr = bytearray(52)
    hdr[0:4] = b"\x7fELF"
    hdr[4:7] = bytes((1, 1, 1))
    struct.pack_into("<HHIIIIIHHHHHH", hdr, 16, 2, 8, 1, base, 52, 0, 0x20920001, 52, 32, 1, 0, 0, 0)
    ph = struct.pack("<8I", 1, 0x1000, base, base, len(image), memsz, 7, 0x1000)
    Path(path).write_bytes(bytes(hdr) + ph + b"\0" * (0x1000 - 52 - 32) + image)


def spec_text(a, gp=None, only=None):
    L = a.labels
    lines = []
    if gp is not None:
        lines.append(f"gp {gp:#010x}")
    lines.append(f"code {BASE:#x} {BASE + 0x1000:#x}")
    for n in FUNCTIONS:
        if only is not None and n not in only:
            continue
        opt = f" end={L['end_' + n]:08x}"
        if n == "sum9":
            opt += " args=iiiiiiiii"
        if n == "forward":
            opt += " ret=i"      # a function that only ends in a tail call is `void` unless a translated caller reads its result: say what retail's callers read
        lines.append(f"func {L[n]:08x}{opt}")
    lines.append(f"jt {L['switch3_jr']:08x} {L['jtab']:08x} 3")
    lines.append(f"icall {L['call_ptr_jalr']:08x} i i")
    return "\n".join(lines) + "\n"


def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, **kw)


def translate(elf, spec, out, extra=()):
    out.mkdir(parents=True, exist_ok=True)
    return run([sys.executable, str(TOOL), "--elf", str(elf), "--spec", str(spec), "--out-dir", str(out), "--decomp", str(out / "no-decomp"), *extra])


class TranslatorTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.dir = Path(cls.tmp.name)
        cls.prog = build_program()
        cls.elf = cls.dir / "game.elf"
        write_elf(cls.elf, cls.prog.assemble())
        cls.spec = cls.dir / "t.spec"
        cls.spec.write_text(spec_text(cls.prog), encoding="ascii")
        cls.out = cls.dir / "gen"
        cls.result = translate(cls.elf, cls.spec, cls.out)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def source(self, name):
        return (self.out / f"{self.prog.labels[name]:08x}.c").read_text(encoding="utf-8")

    def test_translates_every_function_and_the_audits_are_quiet(self):
        self.assertEqual(self.result.returncode, 0, self.result.stderr)
        self.assertNotIn("MISMATCH", self.result.stderr)
        written = sorted(p.name for p in self.out.glob("*.c"))
        self.assertEqual(len(written), len(FUNCTIONS), written)

    def test_signatures_are_inferred_from_the_registers(self):
        self.assertIn("int32_t func_%08x(int32_t arg0, int32_t arg1, int32_t arg2)" % self.prog.labels["add3"], self.source("add3"))
        self.assertIn("float func_%08x(float farg0, float farg1)" % self.prog.labels["fadd"], self.source("fadd"))
        self.assertIn("int32_t func_%08x(void * arg0, int32_t arg1)" % self.prog.labels["store_load"], self.source("store_load"))
        # nine integer arguments: the ninth is stored at 0(sp) of the function's own frame
        text = self.source("sum9")
        self.assertIn("int32_t arg8", text)
        self.assertIn("EE_SW(EE_ADDR(R[29], 0), arg8);", text)

    def test_calls_go_through_the_retail_address_and_the_result_class_is_read_where_it_is_used(self):
        text = self.source("call_add3")
        add3 = self.prog.labels["add3"]
        self.assertIn('extern int32_t eec_%08x(int32_t, int32_t, int32_t) __asm__("func_%08x");' % (add3, add3), text)
        self.assertIn("R[2] = EE_S32(eec_%08x((int32_t)R[4], (int32_t)R[5], (int32_t)R[6]));" % add3, text)

    def test_indirect_call_uses_the_icall_line(self):
        text = self.source("call_ptr")
        self.assertIn("((int32_t (*)(int32_t))P4_FN_G2H(t_))((int32_t)R[4])", text)

    def test_jump_table_becomes_a_switch(self):
        text = self.source("switch3")
        for k in range(3):
            self.assertIn("goto L_%06x;" % self.prog.labels[f"switch3_{k}"], text)
        self.assertIn("default: __builtin_trap();", text)

    def test_thunk_is_a_naked_jump(self):
        text = self.source("thunk")
        add3 = self.prog.labels["add3"]
        self.assertIn("EE_NAKED int32_t func_%08x()" % self.prog.labels["thunk"], text)
        self.assertIn("EE_TAIL_JMP(func_%08x, eet_%08x);" % (add3, add3), text)

    def test_pass_through_parameter_is_found(self):
        self.assertIn("pass-through parameters %08x: 'i'" % self.prog.labels["forward"], self.result.stderr)
        self.assertIn("int32_t func_%08x(int32_t arg0)" % self.prog.labels["forward"], self.source("forward"))

    def test_gp_defaults_to_the_macro_and_a_gp_line_is_a_constant(self):
        self.assertIn("R[28] = EE_GP;", self.source("gp_load"))
        spec = self.dir / "gp.spec"
        spec.write_text(spec_text(self.prog, gp=0x00769000, only=("gp_load",)), encoding="ascii")
        out = self.dir / "gp"
        r = translate(self.elf, spec, out)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("R[28] = 0x769000u;", (out / f"{self.prog.labels['gp_load']:08x}.c").read_text(encoding="utf-8"))

    def test_result_class_mismatch_is_reported_and_fails(self):
        L = self.prog.labels
        spec = self.dir / "mismatch.spec"
        spec.write_text(f"func {L['getter_f']:08x} end={L['end_getter_f']:08x}\nfunc {L['caller_i']:08x} end={L['end_caller_i']:08x}\n", encoding="ascii")
        r = translate(self.elf, spec, self.dir / "mismatch")
        self.assertEqual(r.returncode, 1, r.stderr)
        self.assertIn("RESULT CLASS MISMATCH %08x: the body returns 'f', the translated callers read 'i'" % L["getter_f"], r.stderr)
        # `sig` names the callee's real signature: the caller then reads a float, and the audit is quiet
        spec.write_text(f"sig {L['getter_f']:08x} f p\nfunc {L['getter_f']:08x} end={L['end_getter_f']:08x}\nfunc {L['caller_i']:08x} end={L['end_caller_i']:08x}\n", encoding="ascii")
        r = translate(self.elf, spec, self.dir / "mismatch2")
        self.assertEqual(r.returncode, 0, r.stderr)

    def test_unsupported_opcode_and_a_window_ending_on_a_branch_fail_without_stopping_the_rest(self):
        L = self.prog.labels
        spec = self.dir / "bad.spec"
        spec.write_text(f"func {L['unaligned']:08x} end={L['end_unaligned']:08x}\nfunc {L['cut_off']:08x} end={L['end_cut_off']:08x}\nfunc {L['add3']:08x} end={L['end_add3']:08x}\n",
                        encoding="ascii")
        r = translate(self.elf, spec, self.dir / "bad")
        self.assertEqual(r.returncode, 1)
        self.assertIn("opcode 0x22", r.stderr)
        self.assertIn("the window ends on a branch", r.stderr)
        self.assertEqual([p.name for p in (self.dir / "bad").glob("*.c")], ["%08x.c" % L["add3"]])

    def test_function_extent_comes_from_a_table_a_symbol_list_or_the_first_return(self):
        L = self.prog.labels
        size = L["end_add3"] - L["add3"]
        table = self.dir / "functions.tsv"
        table.write_text("addr\tx\ty\tz\tsize\n%08x\ta\tb\tc\t%d\n# a comment\n" % (L["add3"], size), encoding="ascii")
        self.assertEqual(mips2c_ee.read_functions(table, 4), {L["add3"]: size})
        self.assertEqual(mips2c_ee.read_functions(table, 9), {})
        symbols = self.dir / "symbol_addrs.txt"
        symbols.write_text("// a comment\nadd3 = 0x%08X; // type:func size:0x%x\ndata_word = 0x%08X; // type:data\nmax2 = 0x%08X; // type:func\n"
                           % (L["add3"], size, L["jtab"], L["max2"]), encoding="ascii")
        self.assertEqual(mips2c_ee.read_symbols(symbols), ({L["add3"]: size}, {L["add3"], L["max2"]}))
        words = self.dir / "words.txt"
        words.write_text("# header\n00100040\n  00100080  # trailing comment\nnot a start\n00123450 00100040\n", encoding="ascii")
        self.assertEqual(mips2c_ee.read_starts(words), {0x100040, 0x100080})
        # no `end=`: the first `jr $ra` and its delay slot is the window of a function that no table sizes
        spec = self.dir / "noend.spec"
        spec.write_text("func %08x\n" % L["add3"], encoding="ascii")
        r = translate(self.elf, spec, self.dir / "noend")
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("(3 instructions", r.stderr)
        # with a table that gives the size, and with a symbol list whose next start cuts a longer window short
        r = translate(self.elf, spec, self.dir / "noend2", ["--functions", str(table), "--size-col", "4"])
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertIn("(3 instructions", r.stderr)
        # a symbol list and a start list go through the command line too
        r = translate(self.elf, spec, self.dir / "cut", ["--starts", str(words), "--symbols", str(symbols)])
        self.assertEqual(r.returncode, 0, r.stderr)

    def test_generated_files_name_the_tool_and_nothing_of_a_game(self):
        for p in self.out.glob("*.c"):
            text = p.read_text(encoding="utf-8")
            self.assertTrue(text.startswith("/* Generated by tools/mips2c_ee.py"), p.name)
            self.assertNotRegex(text, r"p3|P3|p4_|Persona")


class RunTest(unittest.TestCase):
    """The translated functions, built for the targets the clang supports and run (tests/mips2c_ee_run.c)."""

    TARGETS = (("x86_64", ["--target=x86_64-linux-gnu"]), ("i386", ["--target=i386-linux-gnu", "-m32", "-mfpmath=sse", "-msse2"]))

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        cls.dir = Path(cls.tmp.name)
        cls.prog = build_program()
        cls.elf = cls.dir / "game.elf"
        write_elf(cls.elf, cls.prog.assemble())
        cls.spec = cls.dir / "t.spec"
        cls.spec.write_text(spec_text(cls.prog), encoding="ascii")
        cls.out = cls.dir / "gen"
        r = translate(cls.elf, cls.spec, cls.out)
        assert r.returncode == 0, r.stderr
        (cls.dir / "run.h").write_text("#include <stdint.h>\nextern uint32_t g_gp;\n", encoding="ascii")
        names = {k: v for k, v in cls.prog.labels.items()}
        defs = "".join(f"#define T_{k} func_{names[k]:08x}\n" for k in FUNCTIONS)
        (cls.dir / "addrs.h").write_text(defs, encoding="ascii")
        image = cls.prog.assemble()
        (cls.dir / "image.h").write_text("#define IMAGE_BASE 0x%08xu\nstatic const unsigned char image[] = {%s};\n" % (BASE, ", ".join(str(b) for b in image)), encoding="ascii")

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def target_usable(self, flags):
        probe = self.dir / "probe.c"
        probe.write_text("#include <stdint.h>\n#include <stdio.h>\nint main(void) { printf(\"%d\", (int)sizeof(void *)); return 0; }\n", encoding="ascii")
        exe = self.dir / ("probe-" + flags[0].split("=")[-1] + ".bin")
        try:
            r = run([CLANG, *flags, str(probe), "-o", str(exe)])
            if r.returncode != 0:
                return False
            return run([str(exe)]).returncode == 0
        except OSError:
            return False

    def test_translated_functions_run(self):
        ran = []
        for name, flags in self.TARGETS:
            with self.subTest(target=name):
                if not self.target_usable(flags):
                    print(f"mips2c_ee_test: {name}: the compiler {CLANG} cannot build and run it here, left out")
                    continue
                exe = self.dir / f"run-{name}"
                sources = sorted(str(p) for p in self.out.glob("*.c")) + [str(ROOT / "tests" / "mips2c_ee_run.c")]
                cmd = [CLANG, *flags, "-O1", "-g0", "-std=gnu11", "-Wall", "-Wno-unused-label", "-DP4_PC=1", "-DEE_GP=g_gp", "-include", str(self.dir / "run.h"),
                       "-I", str(ROOT / "include"), "-I", str(ROOT / "engine/include"), "-I", str(ROOT / "engine/games/p4"), "-I", str(self.dir), *sources, "-o", str(exe), "-lpthread"]
                r = run(cmd)
                self.assertEqual(r.returncode, 0, "\n" + " ".join(cmd) + "\n" + r.stderr)
                self.assertEqual(r.stderr.count("warning:"), 0, r.stderr)
                r = run([str(exe)])
                self.assertEqual(r.returncode, 0, r.stdout + r.stderr)
                self.assertIn("mips2c_ee_run: ok", r.stdout)
                ran.append(name)
        print("mips2c_ee_test: the translated functions ran for " + (", ".join(ran) or "no target (only the translation was checked)"))


class ExampleSpecTest(unittest.TestCase):
    """tools/mips2c/p4_example.spec against the retail executable, when the tests have one (P4PC_ELF): every function translates and the C compiles."""

    def test_example_spec(self):
        elf = os.environ.get("P4PC_ELF", "")
        if not elf or not Path(elf).is_file():
            print("mips2c_ee_test: no P4PC_ELF: the example spec is checked for its syntax only")
            spec = mips2c_ee.read_spec(ROOT / "tools" / "mips2c" / "p4_example.spec")
            self.assertTrue(spec["func"])
            return
        with tempfile.TemporaryDirectory() as tmp:
            out = Path(tmp)
            r = run([sys.executable, str(TOOL), "--elf", elf, "--spec", str(ROOT / "tools" / "mips2c" / "p4_example.spec"), "--out-dir", str(out),
                     "--decomp", str(ROOT / "decomp"), "--symbols", str(ROOT / "decomp" / "config" / "symbol_addrs.txt")])
            self.assertEqual(r.returncode, 0, r.stderr)
            spec = mips2c_ee.read_spec(ROOT / "tools" / "mips2c" / "p4_example.spec")
            self.assertEqual(sorted(p.name for p in out.glob("*.c")), sorted("%08x.c" % a for a, _ in spec["func"]))
            for flags in (["--target=x86_64-linux-gnu"], ["--target=i386-linux-gnu", "-m32"]):
                r = run([CLANG, *flags, "-fsyntax-only", "-std=gnu11", "-Wall", "-Wno-unused-label", "-DP4_PC=1", "-I", str(ROOT / "include"), "-I", str(ROOT / "engine/include"), "-I", str(ROOT / "engine/games/p4"), *map(str, sorted(out.glob("*.c")))])
                if r.returncode and "file not found" in r.stderr:
                    continue    # no 32-bit headers in this clang
                self.assertEqual(r.returncode, 0, r.stderr)


def main():
    global CLANG
    ap = argparse.ArgumentParser()
    ap.add_argument("--clang", default="clang")
    args, rest = ap.parse_known_args()
    CLANG = args.clang
    unittest.main(argv=[sys.argv[0]] + rest, verbosity=2)


if __name__ == "__main__":
    main()
