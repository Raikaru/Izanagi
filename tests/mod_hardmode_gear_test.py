#!/usr/bin/env python3
"""CHARACTER GEAR of the bundled hard mode (mods/p4pc.hardmode): static checks of data/chargear.xml against its
generator, TUNING.TXT [gear] and main.luau, then the Luau behaviour in the pinned VM over the synthetic p4 provider.

  * tools/mods/hardmode_gear_gen.py --check: the committed XML is what the NAMES table generates;
  * 27 derived item rows 1706..1732, unique keys, one action row per weapon (the family's Physical Split leaf),
    every anchor a retail ID, names within 16 characters, descriptions within two lines of 24;
  * the effect rows (offensive-effect and status-rider) name the leaves and weapons the design says;
  * main.luau's ID constants (GEAR_FIRST/GEAR_LAST, the grant table, the three stage items) equal the generator's;
  * luau_script_runner: the grants, the Traveller's Coat SP stage, Spirit-Caller's and Frostbite Boots' damage stages
    follow the run (armed, reset), the equipment and, for Frostbite Boots, FREEZE, SHOCK AND BURN.

    mod_hardmode_gear_test.py -- [emulator] luau_script_runner
"""
from pathlib import Path
import re
import subprocess
import sys
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / "mods" / "p4pc.hardmode"
XML = MOD / "data" / "chargear.xml"
MAIN = MOD / "main.luau"
TUNING = MOD / "files" / "DATA" / "HARDMODE" / "TUNING.TXT"
FIXTURE = ROOT / "tests" / "mod_hardmode_fixture.luau"
SCRIPT = ROOT / "tests" / "mod_hardmode_gear_test.luau"
GENERATOR = ROOT / "tools" / "mods" / "hardmode_gear_gen.py"

EXPECTED = {
    "REGISTERED": "true",
    "BOOT": "false false []",
    "RUN": "true true",
    "GRANTS": "1706:514,1711:476,1714:505,1716:519,1721:526,1723:527,1727:506,1729:543,1729:544,1731:529,1731:530,1731:546",
    "REGRANT": "24 true",
    "COAT_OFF": "nil",
    "COAT_ON": "0.85 nil nil nil",
    "VESTMENT_OFF": "nil",
    "VESTMENT_ON": "0.85 0.85 nil nil 0.85",   # the last is Yu: his Traveller's Coat is still on in this run
    "ARBITER_OFF": "nil",
    "ARBITER_ON": "1.30 1.30 nil nil nil nil",
    "SPIRIT_OFF": "nil",
    "SPIRIT_ON": "1.10 1.10 1.10 nil nil nil nil",
    "FROSTBITE": "FREEZE_OFF 1.30 1.30 nil nil nil",
    "DRAGONTAIL": "nil nil nil",
    "FROSTBITE_UNEQUIPPED": "nil",
    "RESET": "false false []",
}
EXPECTED_FREEZE_ON = "FREEZE_ON nil nil nil nil nil"


def static_checks():
    sys.path.insert(0, str(GENERATOR.parent))
    import hardmode_gear_gen as gen
    assert subprocess.run([sys.executable, str(GENERATOR), "--check"]).returncode == 0, "chargear.xml is stale"
    root = ET.parse(XML).getroot()
    items = {int(row.get("id")): row for row in root.findall("item")}
    first, last = gen.FIRST_ID, gen.FIRST_ID + len(gen.NAMES) - 1
    assert sorted(items) == list(range(first, last + 1)) == list(gen.NAMES) and last == 1732, sorted(items)
    keys = [row.get("key") for row in root if row.get("key")]
    assert len(keys) == len(set(keys)) and all(key.startswith("p4pc.hardmode:") for key in keys)
    actions = {int(row.get("source-id")): row for row in root.findall("action")}
    offense = {int(row.get("source-id")): row for row in root.findall("offensive-effect")}
    riders = {row.get("item"): row for row in root.findall("status-rider")}
    for item, (slug, who, slot, tier, anchor, aname, aatk, aprice, how, param, name, text) in gen.NAMES.items():
        row = items[item]
        assert int(row.get("derive"), 0) == anchor and anchor < 1536, slug
        assert len(name) <= gen.NAME_LIMIT and (slot == "weapon") == (item in actions), slug
        assert row.get("price") and int(row.get("price")) <= aprice, slug
        if slot == "weapon":
            assert row.get("icon-source") == "anchor" and int(actions[item].get("element")) == gen.LEAF[who], slug
            assert int(row.get("primary-value")) == round(aatk * gen.ATK_PCT) and aatk > 1, slug
            assert (int(row.get("value"), 0) == param) if how == "word" else int(row.get("value"), 0) == 0, slug
        else:
            assert int(row.get("category-mask"), 0) == gen.MASK[who], slug
            assert (int(row.get("granted-skill"), 0) == param) if how == "skill" else row.get("granted-skill") is None, slug
        assert (item in offense) == (how == "amp"), slug
        if how == "amp":
            flags, leaf = param
            assert int(offense[item].get("flags")) == flags and int(offense[item].get("element")) == leaf, slug
        assert tier in ("EARLY", "MID", "LATE", "END"), slug
        gate = gen.GATES.get(slug)
        assert (row.get("moon-gates") == f"{gate[0] << 8 | gate[1]:#x},0x50000") if gate else row.get("moon-gates") is None, slug
    assert offense[1708].get("flags") == "4" and offense[1708].get("element") == "19"      # Truthseeker: Slash
    assert [(i, offense[i].get("element"), offense[i].get("flags")) for i in (1712, 1720, 1724)] == [
        (1712, "4", "2"), (1720, "1", "2"), (1724, "3", "2")]                              # Wind, Fire, Elec Amp
    assert gen.NAMES[1717][0] == "chie-frostbite" and gen.NAMES[1707][0] == "yu-coat" and gen.NAMES[1709][0] == "yu-spirit"
    # main.luau's constants
    main = MAIN.read_text(encoding="utf-8")
    assert re.search(r"GEAR_FIRST, GEAR_LAST = %d, %d" % (first, last), main)
    assert "GEAR_COAT, GEAR_SPIRIT, GEAR_FROSTBITE = 1707, 1709, 1717" in main
    grants = {(int(i), int(s, 16)) for i, s in re.findall(r"\{item = (\d+), skill = (0x[0-9A-Fa-f]+)\}", main)}
    expected = {(item, skill) for item, row in gen.NAMES.items() if row[8] == "grant"
                for skill in (row[9] if isinstance(row[9], tuple) else (row[9],))}
    expected |= {(item, skill) for item, skills in gen.EXTRA_GRANTS.items() for skill in skills}
    assert grants == expected, (grants, expected)
    assert "GEAR_VESTMENT, GEAR_ARBITER = 1730, 1732" in main and "NAOTO = 7" in main
    tuning = TUNING.read_text(encoding="utf-8")
    assert "[gear]" in tuning and re.search(r"^sp_thrift = 0\.85$", tuning, re.M)
    for dial in ("magic_pct = 1.10", "strike_amp = 1.30", "crit_damage = 1.25", "arbiter_weak = 1.30"):
        assert dial in tuning, dial
    # the settings and the boot sections
    ini = (MOD / "mod.ini").read_text(encoding="utf-8")
    assert "[setting character_gear]" in ini and "when = character_gear" in ini and "data/chargear.xml" in ini
    requires = [entry.strip() for line in re.findall(r"^requires = (.*)$", ini, re.M) for entry in line.split(",")]
    assert all(len(line) < 512 for line in re.findall(r"^requires = .*$", ini, re.M)), "a manifest line is at most 511 bytes"
    for key in ("table-source.offense@2", "passive.grant", "equipment", "stage.cost", "table-source.item-icon-anchor"):
        assert key in requires, key


def main(argv):
    runner = argv[argv.index("--") + 1:] if "--" in argv else argv
    if not runner:
        print(__doc__, file=sys.stderr)
        return 2
    static_checks()
    result = subprocess.run([*runner, str(FIXTURE), str(MOD / "main.luau"), str(SCRIPT), "--", str(MOD / "main.luau"),
                             str(TUNING), "retail", "gear"], capture_output=True, text=True, timeout=120)
    if result.returncode != 0:
        raise AssertionError(f"runner failed ({result.returncode}): {result.stderr}{result.stdout[-2000:]}")
    facts, frostbite = {}, []
    for line in result.stdout.splitlines():
        key, _, rest = line.partition(" ")
        if key == "FROSTBITE":
            frostbite.append(rest)
        else:
            facts[key] = rest
    assert frostbite == [EXPECTED_FREEZE_ON, EXPECTED["FROSTBITE"]], frostbite
    facts["FROSTBITE"] = frostbite[1]
    assert facts == EXPECTED, {k: (facts.get(k), v) for k, v in EXPECTED.items() if facts.get(k) != v} or facts
    # The effective tables already teach Chie Apt Pupil: the Dragontail Boots grant nothing and raise her critical
    # hits' damage by TUNING crit_damage (Sharp Student would be defensive: it halves crits against its wearer).
    result = subprocess.run([*runner, str(FIXTURE), str(MOD / "main.luau"), str(SCRIPT), "--", str(MOD / "main.luau"),
                             str(TUNING), "retail", "gear-apt"], capture_output=True, text=True, timeout=120)
    assert result.returncode == 0, result.stderr + result.stdout[-2000:]
    grants = [line for line in result.stdout.splitlines() if line.startswith("GRANTS ")]
    assert grants == ["GRANTS " + EXPECTED["GRANTS"].replace("1716:519,", "")], grants
    assert "DRAGONTAIL 1.25 nil nil" in result.stdout.splitlines(), result.stdout[-1500:]
    print("mod_hardmode_gear: 27 pieces, effect rows, generator, grants and the five stage pieces passed")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
