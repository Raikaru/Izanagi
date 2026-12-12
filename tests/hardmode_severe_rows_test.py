"""p4pc.hardmode's SEVERE SPELLS (PARTY KIT): static checks of the data against the design, and data/severe.xml's skill rows through
the actual CPU table builder over synthetic SKILL anchors.

  * tools/mods/hardmode_severe_gen.py --check: the committed XML is what the SKILLS table generates;
  * ids 702, 704, 706, 707, 710..719: names within 18 characters, descriptions within 36, unique keys; every Light/Dark damage skill has its
    action row (component 0, damage channel), every passive its offensive-effect row (Boost 1 / Amp 2 on leaf 6 or 7), every
    derived row names a retail anchor and a retail effect source; Frost Lance / Hailfall's Freeze and Thunder Lance / Storm Hammer's Shock riders are p4pc.ailments';
  * data/severe-deltas.xml (generated from the generator's ROWS, LEARNS and MOVES): the eight severe skill rows and every learn event
    (adds only, absent from both baselines) and Naoto's Deathbound move, none named twice with data/rebalance.xml;
  * data.luau: Yu's four host Personas;
  * mod.ini wires the section, the require of Physical Split's LIGHT AND DARK DAMAGE, and keeps `requires` within 511 bytes;
  * TUNING.TXT [severe] and main.luau's skill list;
  * the builder: each derived row equals its synthetic anchor row with exactly the authored overrides.

    hardmode_severe_rows_test.py <driver...> --driver-end        (driver: game_table_builder_test)
"""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

from game_elements_inputs_test import input_disc

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / "mods" / "p4pc.hardmode"
sys.path.insert(0, str(ROOT / "tools" / "mods"))
import hardmode_severe_gen as gen  # noqa: E402
REBALANCE, YU_HOSTS = gen.ROWS, {p: (sk, lv) for p, sk, lv, _ in gen.YU_HOSTS}
PAIRS = dict(gen.LEARNS)


def static_checks():
    assert subprocess.run([sys.executable, str(ROOT / "tools" / "mods" / "hardmode_severe_gen.py"), "--check"]).returncode == 0, \
        "severe.xml is stale"
    root = ET.parse(MOD / "data" / "severe.xml").getroot()
    skills = {int(row.get("id")): row for row in root.findall("skill")}
    assert sorted(skills) == sorted(gen.SKILLS) == [702, 704, 706, 707, 710, 711, 712, 713, 714, 715, 716, 717, 718, 719]
    keys = [row.get("key") for row in root if row.get("key")]
    assert len(keys) == len(set(keys)) and all(key.startswith("p4pc.hardmode:") for key in keys)
    actions = {int(row.get("source-id")): row for row in root.findall("action")}
    offense = {int(row.get("source-id")): row for row in root.findall("offensive-effect")}
    for sid, (slug, name, text, kind, leaf, anchor, power, cost, accuracy, critical, delivery, effect) in gen.SKILLS.items():
        row = skills[sid]
        assert len(name) <= gen.NAME_LIMIT and len(text) <= gen.DESC_LIMIT, slug
        assert (sid in actions) == (kind == "damage") and (sid in offense) == kind.startswith("passive"), slug
        if kind == "damage":
            assert int(row.get("element")) == leaf == int(actions[sid].get("element")) and leaf in (6, 7), slug
            assert actions[sid].get("component") == "0" and actions[sid].get("channel") == "0" and actions[sid].get("source-kind") == "0"
            assert row.get("delivery") == "magic" and int(row.get("critical")) == 0, slug
            # the Fire ladder's rows: single Agilao / Agidyne / Ragnarok (98 accuracy), all-target Maragion / Maragidyne / Meltdown (95)
            ladder = {0x02: (80, 8, 98), 0x03: (160, 12, 98), 0x08: (325, 30, 98), 0x05: (51, 12, 95), 0x06: (102, 18, 95), 0x07: (208, 45, 95)}
            assert ladder[anchor] == (power, cost, accuracy) == (power, cost, int(row.get("accuracy"))), slug
        elif kind.startswith("passive"):
            assert row.get("active") == "0" and int(offense[sid].get("element")) == leaf and leaf in (6, 7), slug
            assert int(offense[sid].get("flags")) == (1 if kind == "passive-boost" else 2) and offense[sid].get("source-kind") == "0", slug
        else:
            assert int(row.get("element")) == leaf and leaf in (2, 3) and row.get("delivery") == "physical" and anchor in (0x8E, 0xAD), slug
        if kind != "damage" and not kind.startswith("passive"):
            assert 1 <= int(row.get("derive"), 0) < 440 and 1 <= int(row.get("effect-source"), 0) < 440, slug
    assert not root.findall("status-rider"), "a rider belongs to its side ailment's owner (p4pc.ailments data/dives.xml)"
    dives = {int(row.get("skill")): (row.get("element"), int(row.get("rate")))
             for row in ET.parse(ROOT / "mods" / "p4pc.ailments" / "data" / "dives.xml").getroot().findall("status-rider")}
    assert dives[714] == ("24", 15) and dives[715] == ("24", 10) and dives[700] == ("24", 15) and dives[701] == ("25", 15), dives
    assert dives[718] == ("25", 15) and dives[719] == ("25", 10), dives
    # the same ladder everywhere: Light is the single-target line (Fire's Agilao / Agidyne / Ragnarok rows), Dark the all-target line
    # (Maragion / Maragidyne / Meltdown): the role split of Naoto's Judge kit (owner 12-10)
    assert [gen.SKILLS[s][6:8] for s in (702, 704, 706)] == [(80, 8), (160, 12), (325, 30)]
    assert [gen.SKILLS[s][6:8] for s in (716, 717, 707)] == [(51, 12), (102, 18), (208, 45)]
    assert [gen.SKILLS[s][5] for s in (716, 717, 707)] == [0x05, 0x06, 0x07] and {gen.SKILLS[s][4] for s in (716, 717, 707)} == {7}
    assert {gen.SKILLS[s][4] for s in (702, 704, 706)} == {6}
    # Kanji's physical Elec pair and Chie's Ice pair (the Neon re-review's numbers)
    assert [gen.SKILLS[s][6:10] for s in (714, 715, 718, 719)] == [(230, 18, 90, 10), (225, 26, 80, 5), (225, 18, 90, 10), (220, 26, 85, 5)]

    deltas = {int(row.get("id"), 0): (int(row.get("power")), int(row.get("cost")))
              for row in ET.parse(MOD / "data" / "severe-deltas.xml").getroot().findall("skill-delta")}
    assert deltas == REBALANCE, deltas
    retail = ET.parse(MOD / "data" / "rebalance.xml").getroot().findall("skill-delta")
    assert not {int(row.get("id"), 0) for row in retail} & set(REBALANCE), "a severe row is named twice (rebalance.xml and severe-deltas.xml)"

    party = ET.parse(MOD / "data" / "severe-deltas.xml").getroot().findall("learn-delta")
    adds = {}
    for row in party:
        if row.get("add") is not None:
            adds.setdefault(int(row.get("persona"), 0), []).append((int(row.get("add"), 0), int(row.get("level"))))
    for personas, pairs in gen.LEARNS:
        for persona in personas:
            assert sorted(adds.get(persona, [])) == sorted(pairs), (hex(persona), adds.get(persona))
    assert set(adds) == {p for personas, _ in gen.LEARNS for p in personas}
    moved = sorted((int(row.get("persona"), 0), int(row.get("skill"), 0), int(row.get("level"))) for row in party
                   if row.get("skill") is not None)
    assert moved == sorted((p, skill, level) for personas, skill, level in gen.MOVES for p in personas), moved
    assert not [row for row in party if row.get("replace") is not None], "the severe tier replaces no skill"

    # Golden's awakened third-tier rows (0xCF..0xD5, blank on the disc): the same events as the member's first form, in the golden-only file
    golden = ET.parse(MOD / "data" / "severe-golden-deltas.xml").getroot().findall("learn-delta")
    golden_adds = {}
    for row in golden:
        if row.get("add") is not None:
            golden_adds.setdefault(int(row.get("persona"), 0), []).append((int(row.get("add"), 0), int(row.get("level"))))
    assert gen.AWAKENED == {0xC0: 0xCF, 0xC2: 0xD0, 0xC4: 0xD1, 0xC6: 0xD2, 0xCA: 0xD4, 0xCC: 0xD5}
    for personas, pairs in gen.LEARNS:
        assert sorted(golden_adds[gen.AWAKENED[personas[0]]]) == sorted(pairs), hex(personas[0])
    assert set(golden_adds) == set(gen.AWAKENED.values()) and all(0xCF <= p <= 0xD5 for p in golden_adds), sorted(golden_adds)
    assert sorted((int(r.get("persona"), 0), int(r.get("skill"), 0), int(r.get("level"))) for r in golden if r.get("skill") is not None) \
        == [(0xD5, 0x86, 54)]
    assert not [r for r in golden if r.get("replace") is not None]
    # a Persona holds eight skills: Naoto's awakened row joins with Golden's seven, Deathbound moved out (six), plus Kouga and Maeiga
    assert sum(1 for s, lv in dict(gen.LEARNS)[(0xCC, 0xCD)] if lv == 0) + 6 == 8
    pg = ET.parse(MOD / "data" / "party-golden.xml").getroot().findall("learn-delta")
    base = ET.parse(MOD / "data" / "party.xml").getroot().findall("learn-delta")
    first = {0xC0: 0xCF, 0xC2: 0xD0, 0xC4: 0xD1, 0xC6: 0xD2}
    def shape(rows, persona):
        return sorted(tuple(map(str, (r.get("skill"), r.get("replace"), r.get("add"), r.get("level")))) for r in rows if int(r.get("persona"), 0) == persona)
    for one, awakened in first.items():
        assert shape(pg, awakened) == shape(base, one), (hex(one), hex(awakened))
    assert {int(r.get("persona"), 0) for r in pg} == set(first.values())

    luau = (MOD / "data.luau").read_text(encoding="utf-8")
    hosts = {int(p): (int(s, 16), int(lv)) for p, s, lv in re.findall(r"persona = (\d+), skill = (0x[0-9A-Fa-f]+), level = (\d+)", luau)}
    assert hosts == YU_HOSTS, hosts

    ini = (MOD / "mod.ini").read_text(encoding="utf-8")
    assert "[table-source p4pc.hardmode:severe]" in ini and "data/severe.xml" in ini
    assert re.search(r"\[table-delta severe\]\nwhen = party_kit\nfile = data/severe-deltas\.xml", ini)
    for name, stem in (("severe-golden", "severe-golden-deltas"), ("party-golden", "party-golden")):
        assert re.search(rf"\[table-delta {name}\]\nwhen = party_kit\nmode = golden\nfile = data/{stem}\.xml", ini), name
    assert re.search(r"\[require p4pc\.physsplit\]\s+version = 1\.1\s+setting\.split = on\s+setting\.light_dark = on", ini)
    requires = re.search(r"^requires = (.*)$", ini, re.M).group(0).rstrip()
    assert len(requires) < 512 and "data.edit" in requires and "table-source.offense@2" in requires, len(requires)
    assert len(re.search(r"^help = Skill rebalance for both sides.*$", ini, re.M).group(0)) - len("help = ") <= 511

    tuning = (MOD / "files" / "DATA" / "HARDMODE" / "TUNING.TXT").read_text(encoding="utf-8")
    assert re.search(r"^\[severe\]\s*\ndamage = 1\.00$", tuning, re.M) and re.search(r"^revision = 13$", tuning, re.M)
    epochs = dict(re.findall(r"^\[epoch (7|8)\].*?^hard\.hp = ([0-9.]+)$", tuning, re.M | re.S))
    assert epochs == {"7": "1.30", "8": "1.15"}, epochs
    main = (MOD / "main.luau").read_text(encoding="utf-8")
    listed = {int(x, 0) for x in re.findall(r"\[(0x[0-9A-Fa-f]+|\d+)\] = true", main.split("local SEVERE_SKILLS")[1].split("\n}")[0])}
    assert listed == set(gen.ROWS) | {s for s, row in gen.SKILLS.items() if row[2].startswith("Severe")}, listed


def synthetic_skills():
    """A SKILL span 1 whose anchor rows are distinguishable byte by byte (class byte 1 physical, 2 magic)."""
    metadata = bytearray(440 * 40)
    metadata[0] = 2
    for anchor in (0x02, 0x03, 0x05, 0x06, 0x07, 0x08, 0x8E, 0xAD, 0x3E, 0x49, 0x42, 0x4D, 0x4A, 0x4B, 0x4C, 0xA2, 0xA9, 0xAC):
        row = bytes((anchor * 3 + i) & 0xFF for i in range(40))
        metadata[anchor * 40:anchor * 40 + 40] = row
        metadata[anchor * 40 + 2] = 1 if anchor in (0x8E, 0xAD) else 2
    return bytes(metadata)


def catalogue():
    lines = []
    for sid, (slug, name, text, kind, leaf, anchor, power, cost, accuracy, critical, delivery, effect) in gen.SKILLS.items():
        if kind.startswith("passive"):
            lines.append(f"{sid} 0 0 0 0 0 0 0 {name}\n")
        else:
            lines.append(f"{sid} 1 {anchor:x} {power} {cost} {accuracy} {critical} {effect:x} {name}\n")
    return "".join(lines)


def main():
    separator = sys.argv.index("--driver-end")
    driver = sys.argv[1:separator]
    if not driver:
        raise SystemExit("supply native driver before --driver-end")
    static_checks()
    shipped = (MOD / "data" / "severe.xml").read_text(encoding="utf-8")
    # Skills and strings only, plus a stand-in for Physical Split's Slash leaf (19), the leaf the passive rows borrow so their
    # legacy element byte reads 0xFF: the element tables' rows are another consumer's.
    rows = [line for line in shipped.splitlines() if re.match(r"<(skill|string|p4-tables|/p4-tables)", line)]
    rows.insert(1, '<element id="19" flags="15" family="0" order="19" key="p4pc.hardmode:test-leaf-19" '
                   'display-name="Slash" short-name="Slash"/>')
    assert sum(line.startswith("<skill ") for line in rows) == len(gen.SKILLS)
    with tempfile.TemporaryDirectory(prefix="p4-severe-rows-") as temporary:
        root = Path(temporary)
        image = root / "fixture.iso"
        image.write_bytes(input_disc(effective_ai=True, skill_metadata=synthetic_skills()))
        (root / "severe.xml").write_text("\n".join(rows) + "\n", encoding="ascii")
        (root / "catalog.txt").write_text(catalogue(), encoding="ascii")
        environment = dict(os.environ, P4PC_ISO=str(image), P4PC_MODS="0", P4PC_PACKS="0", P4PC_INPUT="script")
        environment.pop("P4PC_OVERRIDE_DIR", None)
        result = subprocess.run([*driver, "--severe", str(root / "severe.xml"), str(root / "catalog.txt")], env=environment,
                                capture_output=True, text=True, timeout=60, check=False)
        if result.returncode:
            raise AssertionError(f"exit {result.returncode}\n{result.stdout}\n{result.stderr}")
    print("hardmode_severe_rows: 14 skill rows through the synthetic CPU builder; no game witness")
    return 0


if __name__ == "__main__":
    sys.exit(main())
