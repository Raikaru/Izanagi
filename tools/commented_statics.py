#!/usr/bin/env python3
"""The decomp's file-local variables that name their retail address in a trailing comment, as placement rows.

The decomp writes `static u8 sFadeRed __attribute__((aligned(4))); // 007642c8` for a file-local object: the matching build's link order puts it there. The port compiles the
mirror as host code, so such a variable gets host storage, while retail code that reaches the same word by address (`lb v0, -0x4e28(gp)`, which the decomp spells `iGpffffb1d8`,
a different C name for the same word) and the translated functions (overrides/) see the retail image's copy: two objects for one word (public issue 23: custom fade colours drew
black, the rumble state was never cleared). A mutable file-scope variable with a data address in its comment is listed as `name 0xADDR data`; once the row is in
config/port_symbols_manual.txt the mirror makes the definition an extern (tools/gen_port.py externalize_placed_statics) and the tables step defines the name at the address, so
there is one object.

The comment names the address in one of four spellings: `007642c8` / `0x007642c8`, `DAT_007ce338` / `D_007ce338`, the gp-relative Ghidra name `iGpffffb5f0` (gp + (0xb5f0 - 0x10000)),
or **another symbol that the decomp's lists place** (`static Work *sWork; // gWork`). A name that is defined twice with a comment (two units with their own static of one name), or
that the decomp's symbol lists already place, is left alone.

    python tools/commented_statics.py [--decomp decomp] [--lo ADDR --hi ADDR] [--write FILE]

Rows go to stdout (`--write` puts them, with a header, in a file); review each against the code that touches the word before it goes into config/port_symbols_manual.txt: a
static the retail code never reaches by address needs no row, and two names for one word are the case this exists for.
"""
import argparse
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ATTR = r"(?:[ \t]*__attribute__\(\([^;=]*?\)\))*"
LINE_RE = re.compile(r"^static[ \t]+(?!inline\b|const\b)(?P<decl>[A-Za-z_][\w \t\*]*?[ \t\*](?P<name>\w+)(?:\[[^\]]*\])*)" + ATTR + r"[ \t]*(?:=[^;/]*)?;[ \t]*//[ \t]*(?P<comment>.*)$")
ADDR_RE = re.compile(r"^(?:(?:0x|DAT_|D_)?(?P<addr>[0-9A-Fa-f]{8})\b|[a-z]*Gpffff(?P<gp>[0-9a-f]{4})\b)")
SYMBOL_LISTS = ("symbol_addrs.txt", "symbol_data_addrs.txt", "symbols_recovered.txt")


def comment_address(comment, symbols, gp):
    """The retail address a static's trailing comment names, or None."""
    m = ADDR_RE.match(comment)
    if m:
        return int(m["addr"], 16) if m["addr"] else gp + (int(m["gp"], 16) - 0x10000)
    first = re.match(r"[A-Za-z_]\w*", comment)
    if first and first[0] in symbols:
        return symbols[first[0]]
    return None


def read_symbols(decomp):
    symbols = {}
    for f in SYMBOL_LISTS:
        p = Path(decomp) / "config" / f
        if p.is_file():
            for m in re.finditer(r"^(\w+)\s*=\s*(0x[0-9A-Fa-f]+)", p.read_text(encoding="utf-8", errors="replace"), re.M):
                symbols[m[1]] = int(m[2], 16)
    return symbols


def game_constants(root):
    """(gp, data lo, data hi) from tools/gen_port.py and the image line of config/retail_fnptr_words.txt"""
    text = (Path(root) / "tools" / "gen_port.py").read_text(encoding="utf-8")
    gp = int(re.search(r"(?m)^GP_VALUE\s*=\s*(0x[0-9A-Fa-f]+)", text)[1], 16)
    lo = int(re.search(r"(?m)^CODE_RANGES\s*=\s*\[\(\s*0x[0-9A-Fa-f]+\s*,\s*(0x[0-9A-Fa-f]+)", text)[1], 16)     # the data starts where the first code range ends
    hi = None
    words = Path(root) / "config" / "retail_fnptr_words.txt"
    if words.is_file():
        m = re.search(r"(?m)^image\s+[0-9a-f]+\s+([0-9a-f]+)", words.read_text(encoding="ascii"))
        hi = int(m[1], 16) if m else None
    return gp, lo, hi if hi is not None else 0x02000000


def find(decomp, symbols, gp, lo, hi):
    """{name: [(address, source file)]} of the commented statics of the decomp's src/ whose address is in [lo, hi)"""
    found = {}
    for path in sorted((Path(decomp) / "src").rglob("*.c")):
        for line in path.read_text(encoding="utf-8", errors="replace").split("\n"):
            m = LINE_RE.match(line)
            if m and "(" not in re.sub(ATTR, "", line.split("//")[0]):         # a function declaration is no variable
                addr = comment_address(m["comment"].strip(), symbols, gp)
                if addr is not None and lo <= addr < hi:
                    found.setdefault(m["name"], []).append((addr, path.relative_to(decomp).as_posix()))
    return found


def rows(found, placed):
    out = []
    for name, sites in sorted(found.items()):
        if len(sites) > 1 or name in placed:
            continue
        out.append("%s 0x%08X data  # %s" % (name, sites[0][0], sites[0][1]))
    return out


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--decomp", default=str(ROOT / "decomp"))
    ap.add_argument("--root", default=str(ROOT))
    ap.add_argument("--lo", type=lambda x: int(x, 0), default=None)
    ap.add_argument("--hi", type=lambda x: int(x, 0), default=None)
    ap.add_argument("--write", default="")
    a = ap.parse_args()
    gp, lo, hi = game_constants(a.root)
    lo = lo if a.lo is None else a.lo
    hi = hi if a.hi is None else a.hi
    symbols = read_symbols(a.decomp)
    found = find(a.decomp, symbols, gp, lo, hi)
    out = rows(found, set(symbols))
    header = ["# File-local retail variables the decomp places by a trailing address comment (tools/commented_statics.py; addresses only).",
              "# `name 0xADDR data  # decomp file`"]
    if a.write:
        Path(a.write).write_text("\n".join(header + out) + "\n", encoding="utf-8", newline="\n")
    else:
        print("\n".join(out))
    print("commented_statics: %d rows, %d skipped (defined in several files, or already placed by the decomp's lists)" % (len(out), len(found) - len(out)), file=sys.stderr)


if __name__ == "__main__":
    main()
