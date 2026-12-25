#!/usr/bin/env python3
"""Data symbols whose address is a retail function (the class of `packet->updateFunc = formationUpdate;`).

The decomp's symbol lists type some code labels as data (`formationUpdate = 0x00123400; // type:data`, `LAB_00123450`). A reference by name that is no call carries no
relocation that says "function": on the MIPS build the address is right; on the i386 host the name was defined as a number, so `packet->updateFunc = formationUpdate;`
stored the guest address and the packet jumped into MIPS bytes. tools/gen_port.py (`cmd_tables`) defines every such name that the C does not define as a jump to the function
(`name: jmp FUN_<addr>`).

This lists every data-typed name of the symbol lists whose address is a function start (the decomp's `type:func` symbols, --functions, --starts) and that the
mirror or the port refers to (`used`), whether the C has a body for it, and, with `--tables <gen/..._tables.c>`, whether the tables step made it a function. A used name with
no C body that is not a function in the tables is a defect (exit 1).

    python tools/abi/audit_datafn.py --decomp decomp --mirror <build>/gen/decomp [--tables <build>/gen/<game>_tables.c]
"""
import argparse
import collections
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent.parent
sys.path.insert(0, str(Path(__file__).resolve().parent))
import abi_game  # noqa: E402
sys.path.insert(0, str(ROOT / "tools"))
import engine  # noqa: E402

SYM = re.compile(r"^\s*(\w+)\s*=\s*0x([0-9a-fA-F]+);\s*//\s*(.*)$", re.M)


COMMENT = re.compile(r"/\*.*?\*/|//[^\n]*|INCLUDE_ASM\([^)]*\)", re.S)    # comments and the name of an INCLUDE_ASM marker are no references


def has_body(name, text):
    """`name(...) {` at the start of a definition (not a call, not a prototype)"""
    pat = re.compile(r"(?m)^[^;{}#\n]*\b" + re.escape(name) + r"[ \t]*\([^;{}]*\)[ \t]*\r?\n?[ \t]*\{")
    return pat.search(text) is not None


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--decomp", default=str(ROOT / "decomp"))
    ap.add_argument("--mirror", default="")
    ap.add_argument("--tables", default="")
    ap.add_argument("--functions", default="", help="a table of function starts and sizes (`<hex addr> <size>`)")
    ap.add_argument("--starts", action="append", default=[], help="more function starts, one hex address per line")
    a = ap.parse_args()
    sizes, starts = abi_game.load().function_table(a.decomp, a.functions or None, 1, a.starts)
    starts = set(starts) | set(sizes)
    names = {}
    for fn in ("symbol_addrs.txt", "symbol_data_addrs.txt", "symbols_recovered.txt"):
        p = Path(a.decomp) / "config" / fn
        if p.is_file():
            for m in SYM.finditer(p.read_text(errors="replace")):
                if "type:data" in m[3] and int(m[2], 16) in starts:
                    names[m[1]] = int(m[2], 16)
    tables = Path(a.tables).read_text(errors="replace") if a.tables else ""
    roots = [Path(a.mirror)] if a.mirror else []
    roots += engine.source_roots(ROOT)
    text = ""
    for r in roots:
        for p in r.rglob("*"):
            if p.suffix in (".c", ".h") and p.is_file():
                text += COMMENT.sub(" ", engine.read(p, ROOT, errors="replace"))
    bad = 0
    print("datafn: %d data-typed symbols sit at a function start" % len(names))
    # a use by value (an address taken, a callback stored) is an identifier not followed by `(`: one pass over the text counts every identifier
    counted = collections.Counter(re.findall(r"\b([A-Za-z_]\w*)\b(?![ \t]*\()", text))
    for n, addr in sorted(names.items(), key=lambda kv: kv[1]):
        uses = counted.get(n, 0)
        if not uses:
            continue
        defined = has_body(n, text)
        # the tables file gives a name that stays data an absolute symbol (`.set name, 0x...`: the guest number); anything else it does with the name (a `jmp` alias, a trap or native
        # function, no line at all because an object defines it) is a function
        isfn = (".set %s, 0x" % n) not in tables if tables else None
        if tables and not defined and not isfn:
            bad += 1
        print("  %08x %-34s used=%d %s%s" % (addr, n, uses, "defined in C" if defined else "no C body",
                                           "" if isfn is None else (" tables: function" if isfn else ("" if defined else "  NOT A FUNCTION: the name is a number on the host"))))
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
