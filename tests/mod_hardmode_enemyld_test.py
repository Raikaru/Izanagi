#!/usr/bin/env python3
"""ENEMY LIGHT AND DARK of the bundled hard mode (mods/p4pc.hardmode): static checks of data/enemyld.xml against its
generator, TUNING.TXT [enemy_light_dark], mod.ini and main.luau, then the Luau behaviour in the pinned VM over the synthetic
p4 provider.

  * tools/mods/hardmode_enemyld_gen.py --check: the committed XML is what the SKILLS table generates;
  * four derived all-target magic skills 728..731 (Maragion / Maragidyne anchors, Mahama/Mahamaon/Mamudo/Mamudoon effects), one
    Light (leaf 6) or Dark (leaf 7) damage `action` row each, unique keys, names within 18 characters;
  * main.luau's KO-to-damage table names exactly these skills, mod.ini declares the toggle, the table source and
    `setting.light_dark = on`, TUNING.TXT has the share dial;
  * luau_script_runner: the substitution follows the counter (first pick retail, then every `share`-th), never on a One More,
    a boss, a party actor or after the run, with the table's tiers.

    mod_hardmode_enemyld_test.py -- [emulator] luau_script_runner
"""
from pathlib import Path
import re
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / "mods" / "p4pc.hardmode"
XML = MOD / "data" / "enemyld.xml"
MAIN = MOD / "main.luau"
TUNING = MOD / "files" / "DATA" / "HARDMODE" / "TUNING.TXT"
FIXTURE = ROOT / "tests" / "mod_hardmode_fixture.luau"
SCRIPT = ROOT / "tests" / "mod_hardmode_enemyld_test.luau"
GENERATOR = ROOT / "tools" / "mods" / "hardmode_enemyld_gen.py"

KO_TO_DAMAGE = {0x3D: 728, 0x3E: 728, 0x3F: 728, 0x40: 729, 0x48: 730, 0x49: 730, 0x4A: 730, 0x4B: 731}
EXPECTED = {
    "REGISTERED": "true false",
    "RUN": "true",
    "HAMA": "- 5000>728 - 5000>728",
    "MUDOON": "- 5200>730 - 5200>730",
    "PHANTOM_HERO": "- 5400>729 - 5400>731 - 5400>728",
    "EXTRA": "- - - 5600>728",
    "OTHER": "- -",
    "REFUSED": "- 5000>728",
    "TIERS": "3d=728,3e=728,3f=728,40=729,48=730,49=730,4a=730,4b=731",
    "BOSS": "- - -",
    "RESTART": "- 5000>728",
    "PARTY": "- -",
    "RESET": "false",
}


def static_checks():
    sys.path.insert(0, str(GENERATOR.parent))
    import hardmode_enemyld_gen as gen
    assert subprocess.run([sys.executable, str(GENERATOR), "--check"]).returncode == 0, "enemyld.xml is stale"
    root = ET.parse(XML).getroot()
    skills = {int(row.get("id")): row for row in root.findall("skill")}
    assert sorted(skills) == sorted(gen.SKILLS) == [728, 729, 730, 731]
    actions = {int(row.get("source-id")): row for row in root.findall("action")}
    keys = [row.get("key") for row in root if row.get("key")]
    assert len(keys) == len(set(keys)) and all(key.startswith("p4pc.hardmode:") for key in keys)
    for sid, (slug, name, text, leaf, anchor, power, cost, accuracy, effect) in gen.SKILLS.items():
        row = skills[sid]
        assert len(name) <= gen.NAME_LIMIT and row.get("delivery") == "magic" and row.get("inheritance-rate") == "0", slug
        assert int(row.get("derive"), 0) == anchor and anchor in (0x05, 0x06), slug
        assert int(row.get("power")) == (51 if anchor == 0x05 else 102) and int(row.get("cost")) == (12 if anchor == 0x05 else 18), slug
        assert int(row.get("element")) == leaf == int(actions[sid].get("element")) and leaf in (6, 7), slug
        assert actions[sid].get("component") == "0" and actions[sid].get("channel") == "0", slug
        # effect-source: the matching all-target KO skill's cast (Mahama/Mahamaon Light, Mamudo/Mamudoon Dark)
        assert int(row.get("effect-source"), 0) == {(6, 5): 0x3F, (6, 6): 0x40, (7, 5): 0x4A, (7, 6): 0x4B}[(leaf, anchor)], slug
    main = MAIN.read_text(encoding="utf-8")
    table = dict((int(a, 16), int(b)) for a, b in re.findall(r"\[(0x[0-9A-Fa-f]+)\] = (7[23]\d)", main))
    assert table == KO_TO_DAMAGE, table
    assert all(sid in skills for sid in table.values())
    for ko, sid in KO_TO_DAMAGE.items():   # Light KO skills (below 0x48) go to a Light row (leaf 6), Dark KO skills to a Dark row
        assert int(skills[sid].get("element")) == (6 if ko < 0x48 else 7)
    assert re.search(r"^\[enemy_light_dark\]\nshare = 0\.50$", TUNING.read_text(encoding="utf-8"), re.M)
    ini = (MOD / "mod.ini").read_text(encoding="utf-8")
    assert "[setting enemy_light_dark]" in ini and "when = enemy_light_dark" in ini and "data/enemyld.xml" in ini
    assert re.search(r"\[require p4pc\.physsplit\]\nversion = 1\.1\nsetting\.split = on\nsetting\.light_dark = on", ini)
    assert "battle.substitute" in ini and len(re.search(r"^requires = .*$", ini, re.M).group(0)) < 512


def main(argv):
    runner = argv[argv.index("--") + 1:] if "--" in argv else argv
    if not runner:
        print(__doc__, file=sys.stderr)
        return 2
    static_checks()
    result = subprocess.run([*runner, str(FIXTURE), str(MAIN), str(SCRIPT), "--", str(MAIN), str(TUNING), "retail", "enemyld"],
                            capture_output=True, text=True, timeout=120)
    if result.returncode != 0:
        raise AssertionError(f"runner failed ({result.returncode}): {result.stderr}{result.stdout[-2000:]}")
    facts = {}
    for line in result.stdout.splitlines():
        key, _, rest = line.partition(" ")
        facts[key] = rest
    assert facts == EXPECTED, {k: (facts.get(k), v) for k, v in EXPECTED.items() if facts.get(k) != v} or facts
    print("mod_hardmode_enemyld: 4 rows, the KO table, the pick counter, One More, boss and party guards passed")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
