#!/usr/bin/env python3
"""List every memory read of a RetroAchievements set and say which ones the port's EE-RAM view can serve (docs/platform/retroachievements.md).

    ra_memrefs.py set.json [--addresses FILE] [--json]

`set.json` is a saved `dorequest.php?r=achievementsets` (or the older `r=patch`) response of an RA account: {"Sets": [{"Achievements": [{"MemAddr": ...}],
"Leaderboards": [{"Mem": ...}]}], "RichPresencePatch": "..."} or {"PatchData": {...}}. Every operand `0x<size><address>` of every logic string is listed with its
size and place:

  ram        System RAM 0x00100000..0x01FFFFFF: the port's guest block, served
  kernel     0x00000000..0x000FFFFF: the BIOS area, not emulated, refused (returns no bytes)
  scratchpad 0x02000000..0x02003FFF: not kept faithfully, refused
  range      past RAM or across a border: refused
  indirect   an operand that is an offset after an AddAddress (`I:`) condition: its true address is a pointer's value plus the offset, correct only if the
             port's heap addresses equal retail's; check the pointer and pointee with ra_compare.py

Exit code 0 when every read is plain System RAM, 1 otherwise, 2 for a usage or input error. --addresses writes `0x<address> <size>` lines for ra_compare.py
(plain System RAM and refused reads alike; indirect ones are not addressable and are left out)."""
import json
import re
import sys

RAM_FIRST, RAM_LAST = 0x00100000, 0x01FFFFFF
KERNEL_LAST = 0x000FFFFF
SPR_FIRST, SPR_LAST = 0x02000000, 0x02003FFF

# 0x<size letter or space><hex address>; sizes as RA writes them
SIZES = {" ": 2, "H": 1, "W": 3, "X": 4, "L": 1, "U": 1, "M": 1, "N": 1, "O": 1, "P": 1, "Q": 1, "R": 1, "S": 1, "T": 1,
         "I": 2, "J": 3, "G": 4, "K": 1, "F": 4, "B": 1, "V": 4}
OPERAND = re.compile(r"0x([ A-Za-z])([0-9A-Fa-f]{1,8})")
FLAG = re.compile(r"^([A-Za-z]):")


def place(address, size):
    last = address + size - 1
    if address >= RAM_FIRST and last <= RAM_LAST:
        return "ram"
    if last <= KERNEL_LAST:
        return "kernel"
    if address >= SPR_FIRST and last <= SPR_LAST:
        return "scratchpad"
    return "range"


def conditions(logic):
    """Yield (flag, text, after_add_address) for every condition of a logic string (groups split by S, conditions by _)."""
    for group in re.split(r"S", logic) if "S" in logic and not re.search(r"0x[ A-Za-z]S", logic) else [logic]:
        offset_next = False
        for condition in group.split("_"):
            if not condition:
                continue
            m = FLAG.match(condition)
            flag = m.group(1) if m else ""
            yield flag, condition, offset_next
            offset_next = flag == "I"


def memrefs(logic):
    out = []
    for flag, condition, offset in conditions(logic):
        for size_letter, address in OPERAND.findall(condition):
            size = SIZES.get(size_letter, 1)
            address = int(address, 16)
            out.append({"address": address, "size": size, "place": "indirect" if (offset and flag != "I") else place(address, size)})
    return out


def collect(document):
    data = document.get("PatchData", document)
    sets = data.get("Sets")
    if sets is None:
        sets = [data]
    rows = []
    for number, game_set in enumerate(sets):
        for a in game_set.get("Achievements", []):
            rows.append(("achievement", a.get("ID"), a.get("Title", ""), a.get("MemAddr", "")))
        for lb in game_set.get("Leaderboards", []):
            rows.append(("leaderboard", lb.get("ID"), lb.get("Title", ""), lb.get("Mem", "")))
    rp = data.get("RichPresencePatch") or ""
    if rp:
        rows.append(("richpresence", 0, "Rich Presence", rp))
    return rows


def main(argv):
    args = [a for a in argv[1:] if not a.startswith("--")]
    options = [a for a in argv[1:] if a.startswith("--")]
    addresses_path = None
    if "--addresses" in argv:
        i = argv.index("--addresses")
        if i + 1 >= len(argv):
            print(__doc__, file=sys.stderr)
            return 2
        addresses_path = argv[i + 1]
        args = [a for a in args if a != addresses_path]
    if len(args) != 1:
        print(__doc__, file=sys.stderr)
        return 2
    try:
        document = json.load(open(args[0], encoding="utf-8"))
    except (OSError, ValueError) as error:
        print(f"ra_memrefs: cannot read {args[0]}: {error}", file=sys.stderr)
        return 2
    rows = collect(document)
    counts = {"ram": 0, "kernel": 0, "scratchpad": 0, "range": 0, "indirect": 0}
    unique = {}
    report = []
    for kind, ident, title, logic in rows:
        refs = memrefs(logic)
        for ref in refs:
            counts[ref["place"]] += 1
            if ref["place"] != "indirect":
                unique[(ref["address"], ref["size"])] = ref["place"]
        bad = [r for r in refs if r["place"] != "ram"]
        report.append({"kind": kind, "id": ident, "title": title, "reads": len(refs), "not_ram": bad})
    if "--json" in options:
        print(json.dumps({"counts": counts, "unique_addresses": len(unique), "items": report}, indent=1))
    else:
        for item in report:
            for ref in item["not_ram"]:
                print(f"{item['kind']} {item['id']} {item['title']!r}: {ref['place']} 0x{ref['address']:08x} size {ref['size']}")
        print(f"{len(rows)} logic strings, {sum(counts.values())} reads, {len(unique)} distinct addresses; "
              + ", ".join(f"{k} {v}" for k, v in counts.items()))
    if addresses_path:
        with open(addresses_path, "w", encoding="utf-8") as out:
            for (address, size) in sorted(unique):
                out.write(f"0x{address:08x} {size}\n")
    return 0 if counts["ram"] == sum(counts.values()) else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv))
