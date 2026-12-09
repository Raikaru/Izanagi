#!/usr/bin/env python3
"""The RenderWare inventory both games share (docs/rw_clean.md, "Plan"): every RenderWare function of the Persona 4 program
with its current implementation, the plan's subsystem id and its Persona 3 twin, and the Persona 3 RenderWare functions that
have no Persona 4 twin.

  python tools/rw_clean_inventory.py --twinmap <twinmap.tsv> --p3-state <function_state.tsv> [--decomp <pinned decomp>] --out src/rwclean/facts/rw_inventory.tsv

Inputs are address tables (no program bytes, no SDK text): the twin map (p4addr p4size p4block p4name p4_izanagi_c p3addr
p3size p3name method confidence) and the Persona 3 decomp's progress census (addr group kind match size file). With
--decomp (a checkout of the pinned decomp) the unit that carries each function's `// FUN_` marker is added; only marker lines
are read.
"""
import argparse
import csv
import re
import subprocess
import sys
from pathlib import Path

P4_RW = (0x38F990, 0x417510)
# (first address, plan id): the plan's subsystems by the retail library layout (docs/rw_clean.md).
RANGES = [
    (0x38F990, "plugins"), (0x3BD4F0, "world"), (0x3D5300, "plcore-leaf"), (0x3D5830, "anim"), (0x3D68B0, "plugins"),
    (0x3D7B40, "unassigned"), (0x3DC490, "math"), (0x3DD000, "plcore-stream"), (0x3DF480, "plcore-leaf"),
    (0x3DF5D0, "plcore-leaf"), (0x3DF8C0, "math"), (0x3E1030, "plcore-mem"), (0x3E1CB0, "plcore-res"),
    (0x3E2650, "plcore-stream"), (0x3E3020, "plcore-registry"), (0x3E3D00, "math"), (0x3E4420, "plcore-res"),
    (0x3E46E0, "plcore-leaf"), (0x3E5110, "math"), (0x3E5250, "core"), (0x3EFDE0, "pipe"), (0x3F2760, "sky2-driver"),
    (0x410420, "pipe"), (0x417510, "ps2sdk"),
]
# Out of scope for the clean layer (owner ruling 2026-12-07): the Sony SDK range after the RenderWare block (libgs, libdma, libmpeg/ipu, kernel stubs, deci2,
# sif, printf) and the sky2 driver glue (DMA, sky state, blits, image conversion, instancing, texture cache, the VU0 providers), which the port's p4gl replaces.
MARKER = re.compile(r"^[ \t]*//[ \t]*FUN_([0-9A-Fa-f]{8})\b", re.M)
UNIT_DIRS = ("src/renderware", "src/rw/", "src/promoted/code1_003", "src/promoted/code1_004")


def plan_id(addr, unit):
    if addr >= P4_RW[1]:
        return "ps2sdk" if addr < 0x430000 else "unassigned"      # the four words at 0x511128.. are neither
    if unit.startswith("src/renderware/plcore/bamatrix") or unit.startswith("src/renderware/plcore/bavector") \
            or unit.startswith("src/renderware/plcore/bacolor") or unit.endswith("babbox.c"):
        return "math"
    if "/world/" in unit and unit.startswith("src/renderware"):
        return "world"
    best = "unassigned"
    for start, name in RANGES:
        if addr >= start:
            best = name
    return best


def decomp_units(decomp, rev):
    out = {}
    names = subprocess.run(["git", "-C", decomp, "ls-tree", "-r", "--name-only", rev, "src"], capture_output=True,
                           text=True, check=True).stdout.splitlines()
    for path in names:
        if not path.endswith(".c") or not path.startswith(UNIT_DIRS):
            continue
        text = subprocess.run(["git", "-C", decomp, "show", "%s:%s" % (rev, path)], capture_output=True, check=True).stdout.decode("utf-8", "replace")
        for m in MARKER.finditer(text):
            out.setdefault(int(m[1], 16), path)
    return out


def main(argv=None):
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--twinmap", required=True)
    p.add_argument("--p3-state", required=True)
    p.add_argument("--decomp")
    p.add_argument("--rev", default="HEAD")
    p.add_argument("--out", required=True)
    a = p.parse_args(argv)
    units = decomp_units(a.decomp, a.rev) if a.decomp else {}
    twin_p3 = set()
    rows = []
    state = [l for l in open(a.p3_state, encoding="utf-8") if not l.startswith("#")]
    p3group = {r["addr"].lower(): r["group"] for r in csv.DictReader(state, delimiter="\t")}
    for r in csv.DictReader(open(a.twinmap, encoding="utf-8", newline=""), delimiter="\t"):
        addr = int(r["p4addr"], 16)
        trusted = r["method"].startswith("norm-exact") and r["confidence"] in ("high", "medium")
        p3 = r["p3addr"] if trusted else ""
        # The RenderWare block, plus rwcore functions the linker placed after it (their Persona 3 twin is RenderWare).
        if not (P4_RW[0] <= addr < P4_RW[1] or p3group.get(p3.lower()) == "renderware"):
            continue
        if p3:
            twin_p3.add(p3.lower())
        unit = units.get(addr, "")
        rows.append(("p4", r["p4addr"].lower(), r["p4size"], r["p4name"], unit, r["p4_izanagi_c"], plan_id(addr, unit),
                     p3.lower(), r["method"], r["confidence"]))
    p3rows = []
    lines = [l for l in open(a.p3_state, encoding="utf-8") if not l.startswith("#")]
    for r in csv.DictReader(lines, delimiter="\t"):
        if r["group"] != "renderware" or r["addr"].lower() in twin_p3:
            continue
        f = r["file"].replace("src/rw/", "")
        p3rows.append(("p3only", r["addr"].lower(), r["size"], "", r["file"], "", "rt2d" if f.startswith("rt2d") else "unassigned",
                       "", "", ""))
    with open(a.out, "w", encoding="utf-8", newline="\n") as f:
        f.write("# RenderWare functions of both games (tools/rw_clean_inventory.py; addresses and census metadata only).\n")
        f.write("# game\taddr\tsize\tname\tunit\tp4_impl\tplan\tp3_twin\tmethod\tconfidence\n")
        for row in sorted(rows, key=lambda x: x[1]) + sorted(p3rows, key=lambda x: x[1]):
            f.write("\t".join(row) + "\n")
    print("p4 %d functions (%d with a trusted p3 twin), p3-only %d" % (len(rows), sum(1 for r in rows if r[7]), len(p3rows)))
    return 0


if __name__ == "__main__":
    sys.exit(main())
