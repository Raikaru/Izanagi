#!/usr/bin/env python3
"""The shared Freeze and Shock library (mods/p4pc.ailments) plus hard mode's remaining side tables carry exactly the rows that
hard mode's own data/freezeshock.xml and data/freezeshock-dives.xml held before the library existed: the same elements,
side ailments, riders and affinities (keys aside: rows now keyed by their new owner), so hard mode's tables are unchanged.
The digest pins that row set; a change to any row fails here and needs a reviewed new digest.

    mod_ailments_identity_test.py   [host]
"""
import hashlib
import sys
import xml.etree.ElementTree as ET
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
FILES = [ROOT / "mods/p4pc.ailments/data/ailments.xml", ROOT / "mods/p4pc.ailments/data/riders.xml",
         ROOT / "mods/p4pc.ailments/data/dives.xml", ROOT / "mods/p4pc.hardmode/data/freezeshock.xml"]
# sha256 of the sorted normalised rows (tag + sorted attributes except key) of the pre-library hard mode files, plus the four
# riders of the severe tier (reviewed 2026-12-10: 714 Frost Lance 15% Freeze, 715 Hailfall 10% Freeze, 718 Thunder Lance 15% Shock,
# 719 Storm Hammer 10% Shock, data/dives.xml; the digest before them was b4419df44a7a2a567d452e265982234bab23c8f0529d8ce22b11c4ba009be9e5,
# with the two Freeze riders only 27a0d93095e2f3bd4dd65ed97a1884d9bd4cd1c972bd3ad46640dbe5806bf3d8)
EXPECTED = "911c3a4b5c92346f5ec0986f4d46a9d54035748cce8e425dbb16167c81ad8091"


def rows():
    out = []
    for path in FILES:
        for row in ET.parse(path).getroot():
            attrs = {k: v for k, v in row.attrib.items() if k != "key"}
            out.append(row.tag + "|" + "|".join(f"{k}={v}" for k, v in sorted(attrs.items())))
    return sorted(out)


def keys():
    found = []
    for path in FILES:
        found += [row.get("key") for row in ET.parse(path).getroot() if row.get("key")]
    return found


def main():
    r = rows()
    digest = hashlib.sha256("\n".join(r).encode("ascii")).hexdigest()
    print(f"{len(r)} rows, digest {digest}")
    assert digest == EXPECTED, "the Freeze/Shock/Burn row set changed: " + digest
    k = keys()
    assert len(k) == len(set(k)), "duplicate keys"
    for path in FILES[:3]:
        for key in (row.get("key") for row in ET.parse(path).getroot()):
            assert key is None or key.startswith("p4pc.ailments:"), key
    for row in ET.parse(FILES[3]).getroot():
        key = row.get("key")
        assert key is None or key.startswith("p4pc.hardmode:"), key
    print("mod_ailments_identity ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())
