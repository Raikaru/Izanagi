#!/usr/bin/env python3
"""CHARACTER TRAITS of the bundled hard mode (mods/p4pc.hardmode): static checks of the setting, the PS2 Power Slash learn-delta,
TUNING.TXT [traits] and main.luau's shared stages, then the Luau behaviour in the pinned VM over the synthetic p4 provider.

  * mod.ini: [setting character_traits] (a restart toggle, on by default) and [table-delta traits] (PS2 mode only: Golden's
    learnset already teaches Yosuke Power Slash at 34); the manifest's requires line stays within 511 bytes;
  * data/traits.xml: Jiraiya and Susano-o learn Power Slash (0x90) at 34, nothing else;
  * TUNING.TXT [traits] and the stacking caps of [gear] (damage_cap 1.35, cost_floor 0.70, arms_master_floor 0.40);
  * main.luau: gear and traits share ONE damage stage and ONE cost stage (no stage of their own), the evolved Persona IDs
    (second forms and Golden's third forms) and the heal skills;
  * luau_script_runner: Yu's Wild Resonance, Yosuke's Crosswind Rhythm, Chie's Follow-Through (the HP refund), Teddie's Showstopper (buff age), Yukiko's Ember Grace,
    Kanji's Brawler's Grit and Naoto's Cross-Examination:
    triggers, controls (other characters, items, enemies, estimates, reflected hits), the two-turn window, spending, Naoto's
    no-re-arm rule, both tiers, the shared caps (a lowered damage_cap, cost_floor and arms_master_floor), the stance-panel cues,
    the MODS readout, and nothing registered with the setting off.

    mod_hardmode_traits_test.py -- [emulator] luau_script_runner
"""
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import xml.etree.ElementTree as ET

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / "mods" / "p4pc.hardmode"
MAIN = MOD / "main.luau"
TUNING = MOD / "files" / "DATA" / "HARDMODE" / "TUNING.TXT"
FIXTURE = ROOT / "tests" / "mod_hardmode_fixture.luau"
SCRIPT = ROOT / "tests" / "mod_hardmode_traits_test.luau"

EXPECTED = {
    'REGISTERED': 'true 2',
    'BOOT': 'false false',
    'RUN': 'true true',
    'YOSUKE_WIND_FIRST': 'nil []',
    'YOSUKE_PHYS_AFTER_WIND': '1.15 [CROSSWIND!]',
    'YOSUKE_PHYS_REPEAT': 'nil []',
    'YOSUKE_WIND_AFTER_PHYS': '1.15 1.15 [CROSSWIND!]',
    'YOSUKE_SLASH_SKILL': '1.15 [CROSSWIND!]',
    'YOSUKE_CONTROLS': 'nil nil nil nil',
    'YOSUKE_WINDOW_2': '1.15',
    'YOSUKE_WINDOW_3': 'nil',
    'YOSUKE_ESTIMATE': '1.15 1.15',
    'YOSUKE_AFTER_ESTIMATE': '1.15',
    'YUKIKO_FIRE_UNPRIMED': 'nil []',
    'YUKIKO_HEAL': ' [EMBER READY!]',
    'YUKIKO_COST_BASE': 'nil',
    'YUKIKO_FIRE_PRIMED': '1.15 1.15 [EMBER GRACE!]',
    'YUKIKO_FIRE_SPENT': 'nil []',
    'YUKIKO_KEEP': 'nil 1.15',
    'YUKIKO_EXPIRED': 'nil',
    'YUKIKO_CONTROLS': 'nil nil',
    'KANJI_UNPRIMED': 'nil []',
    'KANJI_NOT_HURT': 'nil',
    'KANJI_PRIMED': '1.15 1.15 [GRIT!]',
    'KANJI_SPENT': 'nil',
    'KANJI_SKILL_2_TURNS': '1.15',
    'KANJI_EXPIRED': 'nil',
    'KANJI_BASE_LOW': '1.15',
    'NAOTO_LIGHT_ARMS': 'nil [VERDICT READY!]',
    'NAOTO_ALMIGHTY_KEEPS': 'nil',
    'NAOTO_DARK_PAYS': '1.20 1.20 [CROSS-EXAM!]',
    'NAOTO_NO_REARM': 'nil [VERDICT READY!]',
    'NAOTO_DARK_AGAIN': '1.20',
    'NAOTO_LIGHT_PAYS': '1.20',
    'NAOTO_FOLLOW_UP': 'nil (a One More turn: no ageing)',
    'NAOTO_WINDOW_2': '1.20',
    'NAOTO_WINDOW_3': 'nil',
    'NAOTO_OTHER_NO_ARM': 'nil [] nil',
    'NAOTO_REFLECTED_NO_ARM': 'nil [] nil',
    'NAOTO_CONTROLS': 'nil nil',
    'YU_NO_SWITCH': 'nil nil',
    'YU_SWITCHED': '0.80 0.80 row_of_the_other_persona=nil no_persona=nil enemy=nil yosuke=nil',
    'YU_DAMAGE_BASE': 'nil',
    'YU_BACK': 'nil',
    'YU_SPENT': 'nil [RESONANCE!]',
    'YU_NEXT_TURN': 'nil',
    'YU_SWITCH_AGAIN': '0.80',
    'YU_AFTER_ATTACK': 'nil',
    'YU_EVOLVED': '0.75 0.75 damage=1.10 attack=nil item=nil yosuke=nil',
    'YU_EVOLVED_SPENT': 'nil damage=nil',
    'YU_TIER_95': 'true',
    'YU_TIER_96': 'true',
    'CHIE_CRIT': 'nil [FOLLOW-THROUGH!] hp=112',
    'CHIE_PLAIN': 'nil [] hp=100',
    'CHIE_DOWN': 'nil [FOLLOW-THROUGH!] hp=112',
    'CHIE_TWO_HITS': 'nil nil [FOLLOW-THROUGH!] hp=112',
    'CHIE_ONCE_PER_TURN': 'nil [] hp=100',
    'CHIE_NEXT_TURN': 'nil [FOLLOW-THROUGH!] hp=112',
    'CHIE_CLAMP': 'nil [FOLLOW-THROUGH!] hp=200',
    'CHIE_DOWNED_SELF': 'nil [] hp=0',
    'CHIE_KO_SELF': 'nil [] hp=100',
    'CHIE_OTHER': 'nil [] hp=100',
    'CHIE_REFLECTED': 'nil [] hp=100',
    'CHIE_ESTIMATE': 'nil [] hp=100',
    'CHIE_ONLY_HER': '100',
    'CHIE_EVOLVED': 'nil [FOLLOW-THROUGH!] hp=120',
    'CHIE_EVOLVED_FOLLOW_UP': '1.10 [] hp=100',
    'CHIE_EVOLVED_BASE_TURN': 'nil',
    'TEDDIE_CAST': '[SHOWSTOPPER!] HARDMODE_TRAIT teddie applied buffs=2 skill=219',
    'TEDDIE_FIRST_ADVANCE': 'yu_new=0 yu_old=3 yosuke_untouched=0',
    'TEDDIE_SECOND_ADVANCE': 'yu_new=1 yu_old=4',
    'TEDDIE_OTHER_UNIT': '0',
    'TEDDIE_EXPIRY_AGE': '2 (3 plus 1 turns: the game ends it when the age reaches 3, one advance later than a plain buff)',
    'TEDDIE_CONTROL_OTHER_CASTER': '[] age=1',
    'TEDDIE_CONTROL_NOT_A_BUFF': '[] age=1',
    'TEDDIE_DEBUFF': '[SHOWSTOPPER!] age=0',
    'TEDDIE_CLEARED_FLAG_DROPPED': '[SHOWSTOPPER!] age=1',
    'TEDDIE_RECAST': '[SHOWSTOPPER!] age=0',
    'TEDDIE_COST_BASE': 'nil',
    'TEDDIE_COST_EVOLVED': '0.85 0.85 dekaja=nil zio=nil hp=nil yosuke=nil',
    'NAOTO_LIGHT_AGAIN': 'nil [] nil',
    'EVOLVED_YOSUKE': '1.20',
    'EVOLVED_YUKIKO_COST': '0.85 nil nil nil nil',
    'EVOLVED_YUKIKO': '1.20',
    'EVOLVED_YUKIKO_COST_SPENT': 'nil',
    'EVOLVED_KANJI': '1.20',
    'EVOLVED_KANJI_LOW': '1.25',
    'EVOLVED_KANJI_HALF': '1.20',
    'EVOLVED_NAOTO': '1.25',
    'RESET_BATTLE': 'nil',
    'RESET_END': 'nil',
    'REFUSED_CHIE': 'nil [] hp=100 lines=1 true',
    'REFUSED_CHIE_AGAIN': '[] hp=100 lines=0',
    'REFUSED_TEDDIE': 'age=1 lines=1 true',
    'PAGE': 'true',
    'PAGE_TEXT': 'false false false false',
    'PAGE_NOT_JOINED': 'true',
    'END': 'false false',
    'END_INERT': 'nil',
}
EXPECTED_CAP = {"CAP_DAMAGE": "1.10", "CAP_COST": "0.90", "CAP_SPELL_MASTER": "0.96 nil"}
EXPECTED_GEAR = {"GEAR_COAT": "0.85 nil", "GEAR_SPIRIT": "1.10", "GEAR_YU_EVOLVED": "0.70 0.75 1.21"}
EXPECTED_GEAR_CAP = {"GEAR_YU_EVOLVED": "0.90 0.90 1.10"}


def static_checks():
    ini = (MOD / "mod.ini").read_text(encoding="utf-8")
    section = re.search(r"^\[setting character_traits\]\n(.*?)(?=^\[|\Z)", ini, re.M | re.S).group(1)
    for line in ("kind = toggle", "default = on", "apply = restart", "label = CHARACTER TRAITS"):
        assert line in section.splitlines(), line
    delta = re.search(r"^\[table-delta traits\]\n(.*?)(?=^\[|\Z)", ini, re.M | re.S).group(1)
    for line in ("when = character_traits", "mode = ps2", "file = data/traits.xml"):
        assert line in delta.splitlines(), line
    assert all(len(line) < 512 for line in re.findall(r"^requires = .*$", ini, re.M)), "a manifest line is at most 511 bytes"
    rows = ET.parse(MOD / "data" / "traits.xml").getroot()
    assert [(row.tag, row.attrib) for row in rows] == [
        ("learn-delta", {"persona": "0xC0", "add": "0x90", "level": "34"}),
        ("learn-delta", {"persona": "0xC1", "add": "0x90", "level": "34"})], list(rows)
    tuning = TUNING.read_text(encoding="utf-8")
    block = re.search(r"^\[traits\]\n(.*?)(?=^\s*$|^#|\Z)", tuning, re.M | re.S).group(1)
    values = dict(line.split(" = ") for line in block.splitlines())
    assert values == {"window": "2", "yu_base": "0.80", "yu_evolved": "0.75", "yu_evolved_damage": "1.10", "yu_compendium": "96",
                      "chie_base": "0.06", "chie_evolved": "0.10", "chie_evolved_follow": "1.10", "teddie_turns": "1", "teddie_evolved_sp": "0.85", "yosuke_base": "1.15", "yosuke_evolved": "1.20", "yukiko_base": "1.15",
                      "yukiko_evolved": "1.20", "yukiko_evolved_sp": "0.85", "kanji_base": "1.15", "kanji_evolved": "1.20",
                      "kanji_low": "1.25", "kanji_low_below": "0.50", "naoto_base": "1.20", "naoto_evolved": "1.25"}, values
    gear = re.search(r"^\[gear\]\n(.*)\Z", tuning, re.M | re.S).group(1)
    for dial in ("damage_cap = 1.35", "cost_floor = 0.70", "arms_master_floor = 0.40"):
        assert dial in gear.splitlines(), dial
    main = MAIN.read_text(encoding="utf-8")
    # ONE damage stage and ONE cost stage for gear and traits: neither has a stage of its own
    assert len(re.findall(r"p4\.cost\.on\(", main)) == 1, "one cost stage"
    assert len(re.findall(r"table\.insert\(GEAR_STAGES, p4\.damage\.on\(", main)) == 1, "one gear damage stage"
    assert "TR.damage(hit)" in main and "TR.cost(cost)" in main and "TR.costFloor(cost)" in main
    assert "math.min(factor, tuning().gear.damageCap)" in main and "math.max(factor, TR.costFloor(cost))" in main
    assert re.search(r"TRAIT_EVOLVED: \{\[number\]: \{number\}\} = \{\[2\] = \{0xC1, 0xCF\}, \[3\] = \{0xC3, 0xD0\}, "
                     r"\[4\] = \{0xC5, 0xD1\}, \[6\] = \{0xC7, 0xD2\},\s*\[8\] = \{0xCB, 0xD4\}, \[7\] = \{0xCD, 0xD5\}\}", main)


def run(runner, tuning, gear, variant=None, baseline="retail"):
    args = [*runner, str(FIXTURE), str(MAIN), str(SCRIPT), "--", str(MAIN), str(tuning), baseline]
    # positions: baseline, gear/traits mode, the game mode (the fixture's GAME), the test's variant
    args += [gear or "-", "-", variant or "-"]
    result = subprocess.run(args, capture_output=True, text=True, timeout=120)
    if result.returncode != 0:
        raise AssertionError(f"runner failed ({result.returncode}): {result.stderr}{result.stdout[-2000:]}")
    return dict(line.partition(" ")[::2] for line in result.stdout.splitlines())


def main(argv):
    runner = argv[argv.index("--") + 1:] if "--" in argv else argv
    if not runner:
        print(__doc__, file=sys.stderr)
        return 2
    static_checks()
    facts = run(runner, TUNING, "traits")
    assert facts == EXPECTED, {k: (facts.get(k), v) for k, v in EXPECTED.items() if facts.get(k) != v} or facts
    # Golden mode: the same rules (the evolved Persona IDs, the skill IDs and the stages are the same in both baselines)
    facts = run(runner, TUNING, "traits", baseline="golden")
    assert facts == EXPECTED, {k: (facts.get(k), v) for k, v in EXPECTED.items() if facts.get(k) != v} or facts
    # The caps are the shared stage's: lower them and the same trait hits meet them (one pool with the gear).
    with tempfile.TemporaryDirectory() as tmp:
        text = TUNING.read_text(encoding="utf-8")
        for old, new in (("damage_cap = 1.35", "damage_cap = 1.10"), ("cost_floor = 0.70", "cost_floor = 0.90"),
                         ("arms_master_floor = 0.40", "arms_master_floor = 0.48")):
            assert old in text
            text = text.replace(old, new)
        capped = Path(tmp) / "TUNING.TXT"
        capped.write_text(text, encoding="utf-8")
        facts = run(runner, capped, "traits", "cap")
    for key, value in EXPECTED_CAP.items():
        assert facts.get(key) == value, (key, facts.get(key), value)
    # With CHARACTER GEAR on too the gear's own factors stand beside the traits'.
    facts = run(runner, TUNING, "traits-gear")
    for key, value in EXPECTED_GEAR.items():
        assert facts.get(key) == value, (key, facts.get(key), value)
    with tempfile.TemporaryDirectory() as tmp:
        text = TUNING.read_text(encoding="utf-8").replace("damage_cap = 1.35", "damage_cap = 1.10").replace("cost_floor = 0.70", "cost_floor = 0.90")
        capped = Path(tmp) / "TUNING.TXT"
        capped.write_text(text, encoding="utf-8")
        facts = run(runner, capped, "traits-gear")
    for key, value in EXPECTED_GEAR_CAP.items():
        assert facts.get(key) == value, (key, facts.get(key), value)
    # The setting off: no stage, no observer of its own, no page.
    facts = run(runner, TUNING, None)
    assert facts == {"OFF": "true true 1 true"}, facts
    print("mod_hardmode_traits: 7 traits x 2 tiers, window, spending, caps, cues, readout, learn-delta and the setting passed")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
