#!/usr/bin/env python3
"""p4pc.physsplit's LIGHT AND DARK DAMAGE (data/lightdark.xml): static checks of the generated rows and the manifest.

No retail table is read (the generator's classification needs the disc; this checks the shipped result):
  * one damage-channel row per enemy 0..335 and Persona 1..255 for each of Light (6) and Dark (7), no duplicate pair;
  * the boss-class enemies and boss-summoned units are NEUTRAL, the optional superbosses (Margaret 274, the nine
    Reapers 288..297) RESIST, every other row is either neutral (a blanket anti-KO enemy) or a retail-row copy;
  * every Persona row copies its retail word, on physsplit's Persona profile (4096 + ID);
  * mod.ini: a restart toggle light_dark (default off) gates the table source, physical split is untouched.

    physsplit_lightdark_rows_test.py
"""
from pathlib import Path
import re
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / "mods" / "p4pc.physsplit"
BOSSES = set(range(256, 276)) | set(range(288, 298)) | set(range(304, 320))   # story, optional and floor bosses (+ summon 269)
SUPERBOSSES = {274} | set(range(288, 298))


def main():
    rows = ET.parse(MOD / "data" / "lightdark.xml").getroot().findall("affinity")
    seen, neutral, resist, copied = set(), {}, {}, {}
    for row in rows:
        kind, entity, profile, element = (int(row.get(k)) for k in ("kind", "entity", "profile", "element"))
        assert row.get("channel") == "0" and element in (6, 7)
        assert (kind, entity, profile, element) not in seen
        seen.add((kind, entity, profile, element))
        if kind == 1 and profile != entity:
            # Margaret's phase profiles (a physsplit alias each): a superboss row of their own.
            assert entity == 274 and 320 <= profile < 328 and row.get("retail-row") is None
            assert int(row.get("value"), 0) == 0x10000032 and row.get("scalar") == "50"
        elif kind == 1:
            assert 0 <= entity < 336
            if row.get("retail-row") is not None:
                assert (row.get("retail-row"), row.get("retail-element")) == (str(entity), str(element))
                copied.setdefault(entity, set()).add(element)
            elif int(row.get("value"), 0) == 100:
                assert row.get("scalar") == "100"
                neutral.setdefault(entity, set()).add(element)
            else:
                assert int(row.get("value"), 0) == 0x10000032 and row.get("scalar") == "50"
                resist.setdefault(entity, set()).add(element)
        else:
            assert kind == 0 and 1 <= entity < 256 and profile == 4096 + entity
            assert (row.get("retail-row"), row.get("retail-element")) == (str(entity), str(element))
    assert {(k, e, l) for (k, e, p, l) in seen if k == 1 and p == e} == {(1, e, l) for e in range(336) for l in (6, 7)}
    assert {(k, e, l) for (k, e, p, l) in seen if k == 0} == {(0, e, l) for e in range(1, 256) for l in (6, 7)}
    # Every affinity alias physsplit declares answers both leaves on the damage channel (the Analyze layout with the
    # LIGHT AND DARK DAMAGE toggle on refuses the whole mod otherwise: element columns, unresolved table reference).
    aliases = {(int(k), int(e), int(p)) for k, e, p in re.findall(
        r'<alias kind="(\d+)" entity="(\d+)" native-profile="\d+" profile="(\d+)"',
        (MOD / "data" / "split.xml").read_text(encoding="ascii"))}
    missing = [(k, e, p, l) for k, e, p in aliases for l in (6, 7) if (k, e, p, l) not in seen]
    assert not missing, missing[:8]
    # Golden mode's extra enemies (split-golden.xml aliases) have their own mode-gated rows, a copy of each retail word.
    golden = {(int(k), int(e), int(p)) for k, e, p in re.findall(
        r'<alias kind="(\d+)" entity="(\d+)" native-profile="\d+" profile="(\d+)"',
        (MOD / "data" / "split-golden.xml").read_text(encoding="ascii"))}
    rows_golden = ET.parse(MOD / "data" / "lightdark-golden.xml").getroot().findall("affinity")
    got = {(int(r.get("kind")), int(r.get("entity")), int(r.get("profile")), int(r.get("element"))) for r in rows_golden}
    assert got == {(k, e, p, l) for k, e, p in golden for l in (6, 7)} and len(got) == len(rows_golden) == 64
    assert all(r.get("retail-row") == r.get("entity") and r.get("retail-element") == r.get("element") for r in rows_golden)
    assert set(resist) == SUPERBOSSES and all(v == {6, 7} for v in resist.values())
    # A unit is neutral on both leaves or copies both (the rule is per unit, not per leaf).
    assert all(v == {6, 7} for v in neutral.values()) and all(v == {6, 7} for v in copied.values())
    assert set(neutral) | set(copied) | set(resist) == set(range(336))
    # Every boss-class enemy that appears in a formation is neutral or resists; none copies its retail KO-null word.
    assert (BOSSES - {269}) - {e for e in range(256, 320)} == set() and not (BOSSES & set(copied)), BOSSES & set(copied)
    assert {269} <= set(neutral)
    ini = (MOD / "mod.ini").read_text(encoding="utf-8")
    block = re.search(r"\[setting light_dark\]\n(.*?)\n\n", ini, re.S).group(1)
    assert "kind = toggle" in block and "default = off" in block and block.count("apply = restart") == 1
    assert re.search(r"\[table-source p4pc\.physsplit:lightdark\]\nwhen = light_dark\nfile = data/lightdark\.xml", ini)
    assert re.search(r"\[table-source p4pc\.physsplit:lightdark-golden\]\nwhen = light_dark\nmode = golden\nfile = data/lightdark-golden\.xml", ini)
    assert re.search(r"\[table-source p4pc\.physsplit:split\]\nwhen = split\nfile = data/split\.xml", ini)
    print("physsplit_lightdark_rows: 336 enemies and 255 Personas x Light/Dark damage rows, rule classes and the toggle passed")
    return 0


if __name__ == "__main__":
    sys.exit(main())
