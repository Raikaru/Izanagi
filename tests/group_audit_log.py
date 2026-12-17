#!/usr/bin/env python3
"""Judge the drawing-group audit a player-mode run logged (P4PC_GROUP_AUDIT=2, src/render/p4gl_layout_group.h, docs/platform/video_presentation.md "Drawing groups").

The run's stderr holds one line per violation of a promise a group's table row makes (`p4gl: groupaudit flip N VIOLATION <kind> group <screen>/<component> ...`), one per
producer no row names (`OWNER unnamed q <queue> cb <callback>`) and, at level 2, one per named group when it first draws (`GROUP <screen>/<component> ...`).

  group_audit_log.py LOG [--open FILE] [--ratchet] [--require screen/component ...] [--owners FILE]

Fails (exit 1) when
  * a violation is not in the open list (a regression, or a screen the list does not know yet);
  * with --ratchet, an entry of the open list belongs to a group this run drew and the run did not violate it (the fix landed: take it off the list; the list only shrinks).
    Without it the entry is only reported, so a fix that lands in another entry cannot break this one; the stage that makes a fix, and the nightly, pass --ratchet;
  * a required group was never drawn (a run that did not reach the screen proves nothing: unvisited is not a pass);
  * an unnamed producer is not in the owners file (a new unclassified owner blocks promotion), when one is given.

The open list is one `<screen>/<component> <kind>` per line (kinds: transform, edge, missing, double), `#` starts a comment."""
import argparse
import re
import sys
from pathlib import Path

VIOLATION = re.compile(r"groupaudit flip (\d+) VIOLATION (\w+) group (\w+)/(\S+) q ([0-9a-f]{8}) cb ([0-9a-f]{8}) inst ([0-9a-f]{8})")
GROUP = re.compile(r"groupaudit flip (\d+) GROUP (\w+)/(\S+) cls (\d+)")
OWNER = re.compile(r"groupaudit flip (\d+) OWNER unnamed q ([0-9a-f]{8}) cb ([0-9a-f]{8})")


def read_list(path):
    entries = {}
    if path is None:
        return entries
    for number, line in enumerate(Path(path).read_text(encoding="utf-8").splitlines(), 1):
        text = line.split("#", 1)[0].split()
        if not text:
            continue
        if len(text) != 2 or "/" not in text[0]:
            raise SystemExit(f"{path}:{number}: want '<screen>/<component> <kind>'")
        entries[(text[0], text[1])] = number
    return entries


def read_owners(path):
    owners = set()
    if path is None:
        return None
    for line in Path(path).read_text(encoding="utf-8").splitlines():
        text = line.split("#", 1)[0].split()
        if len(text) >= 2:
            owners.add((text[0].lower(), text[1].lower()))
    return owners


def judge(text, open_list, required, owners, ratchet=False):
    """Returns (ok, lines): the verdict and what to print."""
    violations, seen, unnamed = {}, set(), set()
    for line in text.splitlines():
        m = VIOLATION.search(line)
        if m:
            violations.setdefault((f"{m.group(3)}/{m.group(4)}", m.group(2)), (int(m.group(1)), m.group(5), m.group(6), m.group(7)))
            seen.add(f"{m.group(3)}/{m.group(4)}")
            continue
        m = GROUP.search(line)
        if m:
            seen.add(f"{m.group(2)}/{m.group(3)}")
            continue
        m = OWNER.search(line)
        if m:
            unnamed.add((m.group(2), m.group(3)))
    out, ok = [], True
    for key, (flip, q, cb, inst) in sorted(violations.items()):
        if key in open_list:
            out.append(f"group_audit: open  {key[0]} {key[1]} (first at flip {flip}, q {q} cb {cb} inst {inst}): on the open list, line {open_list[key]}")
        else:
            ok = False
            out.append(f"group_audit: FAIL {key[0]} {key[1]} at flip {flip} (q {q} cb {cb} inst {inst}): not on the open list")
    for key, number in sorted(open_list.items()):
        if key[0] in seen and key not in violations:
            ok = ok and not ratchet
            out.append(f"group_audit: {'FAIL' if ratchet else 'note'} {key[0]} {key[1]} is on the open list (line {number}) and was drawn without it: take it off the list")
    for group in required:
        if group not in seen:
            ok = False
            out.append(f"group_audit: FAIL required group {group} was never drawn: the run did not reach the screen")
    if owners is not None:
        for q, cb in sorted(unnamed - owners):
            ok = False
            out.append(f"group_audit: FAIL unnamed producer q {q} cb {cb} is not in the owners file: classify it (a table row or a reviewed owner)")
    out.append(f"group_audit: {len(seen)} named groups drawn, {len(violations)} violation kinds, {len(unnamed)} unnamed producers: {'PASS' if ok else 'FAIL'}")
    return ok, out


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("log")
    parser.add_argument("--open", help="the known-open violations")
    parser.add_argument("--ratchet", action="store_true", help="fail on an open entry whose group was drawn without it")
    parser.add_argument("--require", action="append", default=[], help="a screen/component the run must have drawn")
    parser.add_argument("--owners", help="the reviewed unnamed producers: `<queue> <callback>` per line")
    args = parser.parse_args()
    ok, lines = judge(Path(args.log).read_text(encoding="utf-8", errors="replace"), read_list(args.open), args.require, read_owners(args.owners), args.ratchet)
    print("\n".join(lines))
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
