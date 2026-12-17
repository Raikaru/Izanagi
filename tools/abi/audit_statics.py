#!/usr/bin/env python3
"""File-local statics that sit beside the retail address translated code uses for the same variable.

The decomp spells a retail data word as a C `static` (or a function-local static); the host gives it its own storage. Retail code that the port translated from the bytes
(overrides/), or that a library the port links in supplies (--bindings), reaches the word by its retail address: two objects for one variable (`sCounter` and `lw v0, -0x4B90(gp)`).
tools/commented_statics.py lists the statics whose comment names an address, and a row of config/port_symbols_manual.txt places a static by hand; this lists the rest as candidates:

  a mutable static or function-local static referenced by a function that is compiled from the decomp's C (not stripped, no override), whose retail body touches a data
  address that a function the port does NOT compile from C (an override or a library function) also touches.

The match of a static with an address inside one function is only certain when the function references one such static and touches one such address (class ONE); several
of either is a list to settle by reading the asm (class MANY).

    python tools/abi/audit_statics.py --abi <build>/abi --elf <retail executable> [--stripped <addr TAB name list of functions the mirror cut to a prototype>]
                                      [--bindings <library bindings: `E TAB addr` rows>] [--ignore-range lo-hi] [--tsv out.tsv]
"""
import argparse
import collections
import glob
import re
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import abi_game  # noqa: E402
import abi_lib as L  # noqa: E402

# names the mirror's externalize_retail_data / the tables step define at the address they spell (D_xxxxxxxx, DAT_xxxxxxxx, iGpffffXXXX)
ADDRESS_NAME = re.compile(r"^(?:D|DAT|iGp|uGp|pGp|fGp|sGp)_?[0-9a-fA-F]{4,8}$|^[a-z]Gpffff[0-9a-f]{4}$")


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--abi", required=True)
    ap.add_argument("--decomp", default=None)
    ap.add_argument("--stripped", default="", help="addresses of the functions the mirror cut to a prototype, one per line (the first tab-separated field)")
    ap.add_argument("--bindings", default="")
    ap.add_argument("--elf", required=True)
    ap.add_argument("--functions", default="", help="a table of function starts and sizes (`<hex addr> <size>`)")
    ap.add_argument("--size-col", type=int, default=1)
    ap.add_argument("--starts", action="append", default=[], help="more function starts, one hex address per line")
    ap.add_argument("--ignore-range", action="append", default=[], help="lo-hi (hex): a data block every library function reads (an engine's globals), not evidence of sharing")
    ap.add_argument("--tsv", default="")
    a = ap.parse_args()
    game = abi_game.load()
    F = L.Facts(a.abi, a.decomp)
    RC = L.RetailCalls(a.elf, a.decomp, a.functions or None, a.size_col, a.starts)
    M = RC.M
    image_hi = RC.word.image[1]
    data_lo, data_hi = game.data_range(image_hi)
    GP = game.require_gp()
    ignore = [tuple(int(x, 16) for x in r.split("-")) for r in a.ignore_range]

    def ignored(x):
        return any(lo <= x < hi for lo, hi in ignore)
    stripped = {int(x.split("\t")[0], 16) for x in open(a.stripped).read().splitlines() if x} if a.stripped else set()
    ovr = {int(Path(p).stem, 16) for p in glob.glob(str(L.ROOT / "overrides" / "*.c")) if re.fullmatch(r"[0-9a-f]{8}", Path(p).stem)}
    lib = set()
    if a.bindings:
        for line in open(a.bindings).read().splitlines():
            f = line.split("\t")
            if f[0] == "E":
                lib.add(int(f[1], 16))
    nonc = ovr | lib
    placed = set()
    for name in ("port_symbols.txt", "port_symbols_manual.txt"):
        if not (L.ROOT / "config" / name).is_file():
            continue
        for line in (L.ROOT / "config" / name).read_text().splitlines():
            m = re.match(r"(\w+)\s+0x", line)
            if m:
                placed.add(m.group(1))
    ta = collections.defaultdict(set)      # data address -> non-C function addresses that touch it
    for addr in sorted(nonc):
        try:
            fn = RC.fn(addr)
        except KeyError:
            continue
        for d in L.data_refs(M, fn, GP, data_lo, data_hi):
            ta[d].add(addr)
    print("statics: %d non-C functions (%d overrides, %d library) touch %d data addresses" % (len(nonc), len(ovr), len(lib), len(ta)))
    rows = []
    for d in F.fns:
        if not d["def"] or d["ukind"] != "mirror" or d["a"] is None or d["a"] in stripped or d["a"] in ovr:
            continue
        sv = [v for v in d.get("vrefs", []) if v["name"] not in placed and v["size"] > 0 and (v["static"] or v["name"] not in F.syms) and not ADDRESS_NAME.match(v["name"])
              and ("w" in F.written.get("%s|%s|%d" % (v["name"], v["file"], v["line"]), ""))]
        if not sv:
            continue
        try:
            fn = RC.fn(d["a"])
        except KeyError:
            continue
        shared = sorted(x for x in L.data_refs(M, fn, GP, data_lo, data_hi) if x in ta and not ignored(x))
        if not shared:
            continue
        cls = "ONE" if len(sv) == 1 and len(shared) == 1 else "MANY"
        rows.append((cls, d, sv, shared))
    # the second kind: two C names for one retail word. A function compiled from C touches a data address that the symbol lists (or the port's placement lists) name, but references
    # no variable placed there and does reference a mutable static that is not placed: the static is probably that word (`static Work *sWork; // 00123450` beside the
    # extern `gWork = 0x00123450`). A function that references the placed name is excluded (it reaches the word through it).
    placed_at = collections.defaultdict(set)
    for name, (a_, isfn_) in F.syms.items():
        if not isfn_:
            placed_at[a_].add(name)
    alias_rows = []
    for d in F.fns:
        if not d["def"] or d["ukind"] != "mirror" or d["a"] is None or d["a"] in stripped or d["a"] in ovr:
            continue
        refs = {v["name"] for v in d.get("vrefs", [])}
        sv = [v for v in d.get("vrefs", []) if v["static"] and v["name"] not in placed and v["name"] not in F.syms and v["size"] > 0 and not ADDRESS_NAME.match(v["name"])
              and "w" in F.written.get("%s|%s|%d" % (v["name"], v["file"], v["line"]), "")]
        if not sv:
            continue
        try:
            fn = RC.fn(d["a"])
        except KeyError:
            continue
        hit = sorted(x for x in L.data_refs(M, fn, GP, data_lo, data_hi) if x in placed_at and not (placed_at[x] & refs) and not ignored(x))
        if hit:
            alias_rows.append(("ALIAS-ONE" if len(sv) == 1 and len(hit) == 1 else "ALIAS-MANY", d, sv, hit, sorted(placed_at[hit[0]])[:2]))
    rows += [(c, d, sv, hit) for c, d, sv, hit, _ in alias_rows]
    alias_names = {id(d): nm for _, d, _, _, nm in alias_rows}
    cnt = collections.Counter(r[0] for r in rows)
    print("statics: %d functions compiled from C reference a static and touch an address that non-C code touches (or that a placed symbol names): %s" % (len(rows), dict(cnt)))
    # a third kind, no retail data needed: a file-scope static that is read and never written anywhere in the mirror (no assignment, increment or address taken) and has no
    # initialiser always reads zero on the host, while its retail word is written by code that reaches it under another name (the translated functions, an extern of the
    # same address: `sWork` read by workIsActive and written through `gWork`). Statics that really are zero buffers show here too and are listed for review.
    refd = collections.defaultdict(set)
    for d in F.fns:
        if d["def"]:
            for v in d.get("vrefs", []):
                if v["static"]:
                    refd["%s|%s|%d" % (v["name"], v["file"], v["line"])].add(d["name"])
    never = []
    for v in F.vars:
        key = "%s|%s|%d" % (v["name"], v["file"], v["line"])
        if v["static"] and not v["const"] and v["size"] > 0 and v["ukind"] == "mirror" and v["name"] not in F.syms and v["name"] not in placed and not v["init"]                 and not F.written.get(key) and key in refd and not ADDRESS_NAME.match(v["name"]):
            never.append(v)
    print("statics: %d file-scope statics are read and never written (listed as NEVER)" % len(never))
    out = open(a.tsv, "w") if a.tsv else None
    for v in sorted(never, key=lambda v: (v["file"], v["line"])):
        s = "NEVER      %s[%d] %s:%d read by %s" % (v["name"], v["size"], F.short(v["file"]), v["line"], ",".join(sorted(refd["%s|%s|%d" % (v["name"], v["file"], v["line"])])[:3]))
        print(s)
        if out:
            out.write(s + chr(10))
    for cls, d, sv, shared in sorted(rows, key=lambda r: (r[0], r[1]["a"])):
        s = "%-10s %08x %s (%s:%d) statics=%s shared=%s by %s" % (cls, d["a"], d["name"], F.short(d["file"]), d["line"], ",".join("%s[%d]@%s:%d" % (v["name"], v["size"], F.short(v["file"]), v["line"]) for v in sv),
                                                                 ",".join("%08x" % x for x in shared), (";".join(sorted({"%08x" % y for x in shared for y in ta[x]}))[:60] if cls in ("ONE", "MANY") else "placed " + "/".join(alias_names.get(id(d), []))))
        print(s)
        if out:
            out.write(s + "\n")


if __name__ == "__main__":
    main()
