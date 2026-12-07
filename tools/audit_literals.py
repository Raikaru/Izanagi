#!/usr/bin/env python3
"""Evidence for the rows of the retail-literal ledger (tools/check_literals.py), read off the retail executable (an input at run time; nothing of it is stored).

    python tools/audit_literals.py verify  --elf SLUS_217.82 [--root .] [--ledger config/retail_literals.tsv] [--decomp decomp]
    python tools/audit_literals.py propose --elf SLUS_217.82 [--root .] [--decomp decomp]

verify    re-checks every `addr` row against the executable:
            own:<fn> / asm:<fn>   the retail function at <fn> forms the address (lui/addiu/ori pairs, loads and stores off a lui, gp-relative accesses, a base kept through `addu`)
            fn:<addr>             the address is a function start (the decomp's `type:func` symbols, --functions, --starts)
          rows with other evidence (symbol:, gp:, manual:) are listed as not checked here.
propose   lists the literals the ledger does not know, with the first evidence that holds: `own:` for a literal in an override named after its retail address (or in a function of a port source that is named `func_<addr>`) when that function forms it, else `fn:` for a function start, else the functions that do form it, so that a reviewer can tell a wrong address from a right one.
          A literal that the override's own function does not form is the interesting line: a typed address, or the address of another executable.
"""
import argparse
import bisect
import re
import struct
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
sys.path.insert(0, str(Path(__file__).resolve().parent / "abi"))
import abi_game  # noqa: E402
import check_literals as cl  # noqa: E402

# the load/store opcodes (bits 31..26) whose base register forms an address
LOADS = {0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A, 0x2B, 0x2E, 0x2F, 0x1E, 0x1F, 0x31, 0x35, 0x37, 0x39, 0x3D, 0x3F, 0x32, 0x3A}


class Elf:
    def __init__(self, path, gp):
        self.b = Path(path).read_bytes()
        self.gp = gp
        phoff = struct.unpack_from("<I", self.b, 0x1C)[0]
        size, count = struct.unpack_from("<HH", self.b, 0x2A)
        self.segs = []
        for i in range(count):
            t, off, va, _pa, fs, ms, _fl, _al = struct.unpack_from("<IIIIIIII", self.b, phoff + i * size)
            if t == 1:
                self.segs.append((va, off, fs, ms))

    def w(self, a):
        for va, off, fs, ms in self.segs:
            if va <= a < va + fs:
                return struct.unpack_from("<I", self.b, off + a - va)[0]
            if va + fs <= a < va + ms:
                return 0
        return None


def sx(v):
    return v - 0x10000 if v & 0x8000 else v


def formed(elf, start, end):
    """[(index, pc, value, kind)]: the addresses the code in [start, end) forms"""
    out, regs = [], {}
    for k, pc in enumerate(range(start, end, 4)):
        w = elf.w(pc)
        if w is None:
            break
        op, rs, rt, imm = w >> 26, (w >> 21) & 31, (w >> 16) & 31, w & 0xFFFF
        if op == 0x0F:
            regs[rt] = (imm << 16) & 0xFFFFFFFF
        elif op in (0x09, 0x0D) and rs in regs:
            v = (regs[rs] + (imm if op == 0x0D else sx(imm))) & 0xFFFFFFFF
            out.append((k, pc, v, "pair"))
            regs[rt] = v
        elif op in LOADS:
            if rs in regs:
                out.append((k, pc, (regs[rs] + sx(imm)) & 0xFFFFFFFF, "lui-ls"))
            elif rs == 28:
                out.append((k, pc, (elf.gp + sx(imm)) & 0xFFFFFFFF, "gp"))
            if op in (0x1A, 0x1B, 0x1E, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x37):     # an integer load writes GPR rt (lwc1/lwc2/ldc1 write an FPU or VU register: rt is not a GPR there)
                regs.pop(rt, None)
        elif op in (0x09, 0x0D, 0x0C, 0x08, 0x0A, 0x0B, 0x0E):
            if rs == 28 and op == 0x09:
                out.append((k, pc, (elf.gp + sx(imm)) & 0xFFFFFFFF, "gp-addr"))
            regs.pop(rt, None)
        elif op == 0:
            rd, fn = (w >> 11) & 31, w & 63
            if fn in (0x21, 0x2D, 0x25, 0x20, 0x2C) and (rs in regs) != (rt in regs):
                regs[rd] = regs[rs if rs in regs else rt]
            else:
                regs.pop(rd, None)
    return out


class Tables:
    def __init__(self, elf, sizes, starts):
        self.elf = elf
        self.sizes = sizes
        self.starts = sorted(set(starts) | set(sizes))
        self._formed = {}

    def forms(self, fn, value):
        if fn not in self._formed:
            n = self.sizes.get(fn, 128)
            self._formed[fn] = {v for _k, _pc, v, _kd in formed(self.elf, fn, fn + n)}
            # a function a table sizes short: read on to the next function start
            i = bisect.bisect_right(self.starts, fn)
            if i < len(self.starts):
                self._formed[fn] |= {v for _k, _pc, v, _kd in formed(self.elf, fn, min(self.starts[i], fn + 0x2000))}
        return value in self._formed[fn]

    def is_start(self, value):
        return value in self.sizes or value in self.starts


def hexval(s):
    return int(re.match(r"[0-9a-fA-F]+", s).group(0), 16)


def verify(t, rows):
    bad = unchecked = ok = 0
    for (name, value), (cls, ev) in sorted(rows.items()):
        if cls != "addr":
            continue
        kind = ev.split(":", 1)[0]
        if kind in ("own", "asm"):
            good = t.forms(hexval(ev.split(":", 1)[1]), value)
        elif kind == "fn":
            good = t.is_start(value)
        else:
            unchecked += 1
            continue
        if good:
            ok += 1
        else:
            bad += 1
            print("verify: %s %08x (%s) does not hold" % (name, value, ev))
    print("verify: %d rows hold, %d do not, %d not checked here (symbol:/gp:/manual:)" % (ok, bad, unchecked))
    return 1 if bad else 0


DEF_LINE = re.compile(r"^[A-Za-z_][^;=]*\b(?:func|FUN)_([0-9a-fA-F]{8})\s*\(")


def enclosing(lines, ln):
    """the retail address of the function a line of a port source sits in: the nearest definition line above it that is named func_<addr> / FUN_<addr> (a prototype ends in `;`)"""
    for j in range(ln - 1, -1, -1):
        m = DEF_LINE.match(lines[j])
        if m and not lines[j].rstrip().endswith(";"):
            return int(m.group(1), 16)
    return None


def propose(t, rows, root, lo, hi):
    known = set(rows)
    n = 0
    for top in cl.ROOTS:
        for path in sorted((root / top).rglob("*")):
            if path.suffix not in cl.EXTS or not path.is_file():
                continue
            rel = path.relative_to(root).as_posix()
            text = path.read_text(encoding="utf-8", errors="replace")
            if cl.GENERATED in text[:600]:
                continue
            owner = int(path.name[:8], 16) if top == "overrides" and re.match(r"[0-9a-f]{8}", path.name) else None
            for ln, token, value, wrapper in cl.scan(text, lo, hi, {}):
                if (rel, value) in known:
                    continue
                known.add((rel, value))
                fn = owner
                if fn is None:
                    fn = enclosing(text.split(chr(10)), ln)
                if fn and t.forms(fn, value):
                    row = "addr\town:%08x" % fn
                elif t.is_start(value):
                    row = "addr\tfn:%08x" % value
                else:
                    others = [a for a in t.starts if t.forms(a, value)][:3]
                    row = "?\tNOT formed by %s; formed by %s" % (("%08x" % fn) if fn else "its enclosing function", ", ".join("%08x" % a for a in others) or "no retail function")
                    if fn is None:
                        row = "?\tformed by %s" % (", ".join("%08x" % a for a in others) or "no retail function")
                print("%s\t%08x\t%s\t# %s:%d %s" % (rel, value, row, rel, ln, token))
                n += 1
    print("propose: %d literals without a row" % n, file=sys.stderr)
    return 0


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("command", choices=("verify", "propose"))
    ap.add_argument("--elf", required=True)
    ap.add_argument("--root", default=str(Path(__file__).resolve().parent.parent))
    ap.add_argument("--ledger", default="config/retail_literals.tsv")
    ap.add_argument("--decomp", default=None)
    ap.add_argument("--functions", default="", help="a table of function starts and sizes (`<hex addr> <size>`)")
    ap.add_argument("--size-col", type=int, default=1)
    ap.add_argument("--starts", action="append", default=[])
    ap.add_argument("--lo", type=lambda x: int(x, 0), default=None)
    ap.add_argument("--hi", type=lambda x: int(x, 0), default=None)
    a = ap.parse_args()
    root = Path(a.root)
    game = abi_game.Game(root)
    elf = Elf(a.elf, game.require_gp())
    sizes, starts = game.function_table(a.decomp or root / "decomp", a.functions or None, a.size_col, a.starts)
    t = Tables(elf, sizes, starts)
    lo, hi = cl.default_range(root, a.elf)
    lo = lo if a.lo is None else a.lo
    hi = hi if a.hi is None else a.hi
    rows, problems = cl.load_ledger(root / a.ledger)
    if problems:
        print("\n".join(problems), file=sys.stderr)
    return verify(t, rows) if a.command == "verify" else propose(t, rows, root, lo, hi)


if __name__ == "__main__":
    sys.exit(main())
