#!/usr/bin/env python3
"""Compare the bytes a RetroAchievements set reads in a port RAM dump and in a retail RAM dump (docs/platform/retroachievements.md).

    ra_compare.py addresses.txt port-ram.bin retail-ram.bin [--base 0x00100000] [--symbols decomp/config/symbol_addrs.txt]

addresses.txt: lines `0x<address> <size>` (tools/ra_memrefs.py --addresses). The dumps are the PS2's System RAM starting at --base (default 0x00100000, 31 MB: P4PC_DUMP_RAM
of the port, the PCSX2 hook's dump of retail) taken at the same game state. Prints one line per address, equal or different with both values and the nearest decomp symbol,
and a summary. Exit code 0 when every address is equal, 1 when any differs or lies outside a dump, 2 for a usage error."""
import bisect
import re
import sys


def load_symbols(path):
    rows = []
    if path:
        pattern = re.compile(r"^\s*(\S+)\s*=\s*0x([0-9A-Fa-f]+)\s*;")
        for line in open(path, errors="replace"):
            m = pattern.match(line)
            if m:
                rows.append((int(m.group(2), 16), m.group(1)))
    rows.sort()
    return [a for a, _ in rows], [n for _, n in rows]


def symbol(addrs, names, address):
    i = bisect.bisect_right(addrs, address) - 1
    return f"{names[i]}+0x{address - addrs[i]:x}" if i >= 0 else "?"


def main(argv):
    args = []
    base = 0x00100000
    symbols = None
    i = 1
    while i < len(argv):
        if argv[i] == "--base" and i + 1 < len(argv):
            base = int(argv[i + 1], 0)
            i += 2
        elif argv[i] == "--symbols" and i + 1 < len(argv):
            symbols = argv[i + 1]
            i += 2
        else:
            args.append(argv[i])
            i += 1
    if len(args) != 3:
        print(__doc__, file=sys.stderr)
        return 2
    try:
        wanted = []
        for line in open(args[0], encoding="utf-8"):
            parts = line.split("#")[0].split()
            if len(parts) >= 2:
                wanted.append((int(parts[0], 0), int(parts[1])))
        port = open(args[1], "rb").read()
        retail = open(args[2], "rb").read()
    except (OSError, ValueError) as error:
        print(f"ra_compare: {error}", file=sys.stderr)
        return 2
    addrs, names = load_symbols(symbols)
    different = outside = 0
    for address, size in wanted:
        offset = address - base
        if offset < 0 or offset + size > len(port) or offset + size > len(retail):
            print(f"0x{address:08x} size {size}: outside a dump")
            outside += 1
            continue
        a, b = port[offset:offset + size], retail[offset:offset + size]
        name = symbol(addrs, names, address) if addrs else ""
        if a == b:
            print(f"0x{address:08x} size {size}: equal   {a.hex()} {name}")
        else:
            different += 1
            print(f"0x{address:08x} size {size}: DIFFERENT port {a.hex()} retail {b.hex()} {name}")
    print(f"{len(wanted)} addresses, {different} different, {outside} outside a dump")
    return 0 if different == 0 and outside == 0 else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
