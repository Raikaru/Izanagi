#!/usr/bin/env python3
"""Game-free check of p4pc.qol's expanded skill descriptions (N40 FULL DESCRIPTIONS).

The real description generator is cut out of mods/p4pc.qol/main.luau and run in the Luau VM
(luau_script_runner) against a synthetic SKILL.TBL image: fictional skills with the record
fields the game's own tables use, no game and no retail byte. Checked:

  * a physical skill with an ailment (public issue 33: Skull Cracker kept the game's text)
    gets power, target, hits, accuracy, crit and the ailment with its chance, in both styles;
  * a physical skill with a KO chance, and the "x2 against a Down target" special 3;
  * a magic skill whose Acc and 100% ailment chance do not share a line;
  * heal + cure, and cure lists too long for one line wrap instead of being dropped;
  * skills whose game code changes the effect (special codes) keep the game's own text;
  * no generated line is longer than the help window's 24 characters, whatever the combination.

    mod_qol_descriptions_test.py -- [emulator] luau_script_runner
"""
from pathlib import Path
import itertools
import re
import struct
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]
MOD = ROOT / "mods" / "p4pc.qol" / "main.luau"
DRIVER = ROOT / "tests" / "mod_qol_descriptions_test.luau"
LINE_LIMIT = 24
KO = 0x80000
# AICALC's buff multipliers (percent, banks of -1/0/+1): fictional, distinct from the game's.
RATES = bytes([50, 100, 150, 50, 100, 150, 80, 100, 120, 80, 100, 120])

PHYS, MAGIC = 1, 2
ONE_FOE, ALL_FOES, ONE_ALLY, ALL_ALLIES = (0, 2, 0), (1, 2, 0), (0, 1, 0), (1, 1, 0)


def record(damage_class=MAGIC, target=ONE_FOE, hit=98, hits=(1, 1), hp=(0, 0), sp=(0, 0), status=(0, 0, 0),
           buff=0, special=0, crit=0):
    row = bytearray(0x28)
    row[2] = damage_class
    row[8], row[9], row[10] = target
    row[0x0E], row[0x0F], row[0x10] = hit, hits[0], hits[1]
    row[0x11] = hp[0]
    struct.pack_into("<h", row, 0x12, hp[1])
    row[0x14] = sp[0]
    struct.pack_into("<h", row, 0x16, sp[1])
    row[0x18], row[0x19] = status[0], status[1]
    struct.pack_into("<II", row, 0x1C, status[2], buff)
    row[0x24], row[0x25] = special, crit
    return bytes(row)


# id -> (element byte, record). Id 2 is the generator's reference skill (power 100, as Agilao).
AILMENTS = {"Dizzy": 0x01, "Rage": 0x02, "Fear": 0x04, "Silence": 0x08, "Confusion": 0x10, "Poison": 0x20,
            "Exhaustion": 0x40, "Enervation": 0x80}
SKILLS = {
    2: (1, record(hp=(1, 100))),
    # physical + one ailment, one and all foes, several hits
    10: (0, record(PHYS, hit=90, hp=(1, 60), status=(1, 20, 0x10), crit=5)),
    11: (0, record(PHYS, ALL_FOES, hit=80, hp=(1, 90), status=(1, 15, 0x10), crit=5)),
    12: (0, record(PHYS, hit=90, hits=(1, 3), hp=(1, 80), status=(1, 10, 0x40), crit=5)),
    13: (0, record(PHYS, ALL_FOES, hit=90, hits=(1, 2), hp=(1, 50), status=(1, 10, 0x04), crit=5)),
    14: (0, record(PHYS, hit=90, hits=(2, 2), hp=(1, 50), status=(1, 15, 0x02), crit=5)),
    # physical + KO chance; physical without ailment (unchanged text)
    15: (0, record(PHYS, ALL_FOES, hit=80, hp=(1, 1100), status=(1, 50, KO), crit=5)),
    16: (0, record(PHYS, hit=90, hp=(1, 60), crit=5)),
    # the Down bonus (special 3)
    17: (0, record(PHYS, hit=80, hp=(1, 120), special=3, crit=5)),
    18: (0, record(PHYS, hit=80, hp=(1, 120), special=3, status=(1, 20, 0x10), crit=5)),
    # a magic skill with an ailment (unchanged text) and with a special code
    20: (1, record(hit=98, hp=(1, 40), status=(1, 20, 0x10))),
    22: (5, record(hit=80, hp=(1, 100), status=(1, 100, 0x40))),
    21: (0, record(PHYS, hit=90, hp=(1, 60), status=(1, 20, 0x10), special=1, crit=5)),
    # heal + cure (Salvation shape), cure wraps
    30: (16, record(target=ALL_ALLIES, hp=(11, 100), status=(2, 100, 0xFF))),
    31: (16, record(target=ONE_ALLY, status=(2, 100, 0x16))),
    32: (16, record(target=ALL_ALLIES, status=(2, 100, 0xC0))),
    33: (16, record(target=ONE_ALLY, status=(2, 100, 0x20))),
    # ailment skills whose game code keys on a special (Ghastly Wail, Roar of Wrath shapes)
    40: (7, record(target=ALL_FOES, hit=100, status=(1, 100, KO), special=1)),
    41: (11, record(target=ALL_FOES, hit=100, status=(1, 100, 0x02), special=8)),
    42: (11, record(target=ALL_FOES, hit=100, status=(1, 30, 0x02))),
    # buffs: single stat (unchanged), and a multi-part one that does not fit three lines
    50: (17, record(target=ONE_ALLY, buff=0x5)),
    51: (17, record(target=ONE_ALLY, buff=0x155)),
    # defense up/down and Power/Mind Charge (hard mode's family 6 factors change what they state)
    52: (17, record(target=ONE_ALLY, buff=0x40)),
    53: (17, record(target=ALL_FOES, buff=0x80)),
    54: (17, record(target=ONE_ALLY, buff=0x400)),
    55: (17, record(target=ONE_ALLY, buff=0x800)),
}
SIMPLE = {
    # Crit is always the last item of the last line, as on a plain physical skill (16); accuracy
    # moves up to the target line, else to the power line, to make room for the ailment.
    10: ["77% Phys dmg.", "1 foe, 1 hit, 90% Acc.", "20% Confusion, 5% Crit."],
    11: ["95% Phys dmg, 80% Acc.", "All foes, 1 hit.", "15% Confusion, 5% Crit."],
    12: ["89% Phys dmg, 90% Acc.", "1 foe, 1-3 hits.", "10% Exhaustion, 5% Crit."],
    13: ["71% Phys dmg, 90% Acc.", "All foes, 1-2 hits.", "10% Fear, 5% Crit."],
    14: ["71% Phys dmg.", "1 foe, 2 hits, 90% Acc.", "15% Rage, 5% Crit."],
    15: ["332% Phys dmg, 80% Acc.", "All foes, 1 hit.", "50% KO, 5% Crit."],
    16: ["77% Phys dmg.", "1 foe, 1 hit.", "90% Acc, 5% Crit."],
    17: ["110% Phys dmg.", "1 foe, 1 hit, 80% Acc.", "Dmg x2 vs Down, 5% Crit."],
    20: ["63% Fire dmg.", "1 foe, 1 hit.", "98% Acc, 20% Confusion."],
    22: ["100% Almighty dmg.", "1 foe, 1 hit, 80% Acc.", "100% Exhaustion."],
    30: ["Restores 100% max HP.", "Cures all ailments.", "All allies."],
    31: ["Cures Rage, Fear,", "Confusion.", "1 ally."],
    32: ["Cures Exhaustion,", "Enervation.", "All allies."],
    33: ["Cures Poison.", "1 ally."],
    42: ["30% base Rage.", "All foes.", "Luck and resists apply."],
    50: ["Dmg dealt x1.50.", "1 ally, 3 turns."],
    52: ["Dmg taken x0.50.", "1 ally, 3 turns."],
    53: ["Dmg taken x1.50.", "All foes, 3 turns."],
    54: ["Next Phys dmg x2.5.", "Self. Lasts until used."],
    55: ["Next Magic dmg x2.5.", "Self. Lasts until used."],
}
# With p4pc.hardmode's contract buff-factors (x1.2/x0.8 ranks, Charge x1.8) only the buffs say something else.
HARD = {
    50: ["Dmg dealt x1.20.", "1 ally, 3 turns."],
    52: ["Dmg taken x0.80.", "1 ally, 3 turns."],
    53: ["Dmg taken x1.20.", "All foes, 3 turns."],
    54: ["Next Phys dmg x1.80.", "Self. Lasts until used."],
    55: ["Next Magic dmg x1.80.", "Self. Lasts until used."],
}
EXACT = {
    10: ["60 power Phys dmg.", "1 foe, 1 hit, 90% Acc.", "20% Confusion, 5% Crit."],
    12: ["80 power Phys dmg.", "1 foe, 1-3 hits.", "90% Acc, 10% Exhaustion."],
    13: ["50 power Phys dmg.", "All foes, 1-2 hits.", "90% Acc, 10% Fear."],
    15: ["1100 power Phys dmg.", "All foes, 1 hit.", "80% Acc, 50% KO."],
    17: ["120 power Phys dmg.", "1 foe, 1 hit, 80% Acc.", "Dmg x2 vs Down, 5% Crit."],
    22: ["100 power Almighty dmg.", "1 foe, 1 hit, 80% Acc.", "100% Exhaustion."],
}
# Kept as the game's own text: a special code, a Down bonus mixed with an ailment, a multi-part buff.
KEPT = (18, 21, 40, 41, 51)


def crit_last(label, got):
    """Crit chance, wherever a layout shows it, is the last item of the last line (public issue 33):
    never on the power or target line, whatever else the skill has to say."""
    for key, lines in got.items():
        if key >= 0x1B8:  # passives ("Crit chance against / you x0.5.") say something else
            continue
        if lines and any("Crit" in line for line in lines[:-1]):
            raise AssertionError((label, key, "crit is not on the last line", lines))
        if lines and "Crit" in lines[-1]:
            assert lines[-1].endswith("Crit."), (label, key, lines)


def image(skills):
    count = max(skills) + 1
    elements, records = bytearray(count * 2), bytearray(count * 0x28)
    for skill, (element, row) in skills.items():
        elements[skill * 2] = element
        records[skill * 0x28:(skill + 1) * 0x28] = row
    return struct.pack("<II", count, len(RATES)) + bytes(elements) + bytes(records) + RATES


def compose(source, driver):
    """The shared helpers, the N40 generator and valid_lines of main.luau in place of the driver's marker."""
    head = re.search(r"^local read = p4\.mem\.read\n.*?^local function u32[^\n]*\n", source, re.M | re.S)
    body = re.search(r"^local HELP_HANDLES.*?(?=^local function item_record)", source, re.M | re.S)
    valid = re.search(r"^local function valid_lines.*?^end\n", source, re.M | re.S)
    reference = re.search(r"^local function description_reference.*?^end\n", source, re.M | re.S)
    assert head and body and valid and reference, "the description generator moved: update the slices"
    marker = "--@@SLICE@@\n"
    assert marker in driver
    return driver.replace(marker, "\n".join((head.group(0), body.group(0), valid.group(0), reference.group(0))))


def generate(runner, workdir, skills, style, hard=False):
    chunk = workdir / "composed.luau"
    source = MOD.read_bytes().decode("utf-8").replace("\r\n", "\n")
    driver = DRIVER.read_bytes().decode("utf-8").replace("\r\n", "\n")
    chunk.write_text(compose(source, driver), encoding="utf-8", newline="\n")
    table = workdir / "skills.img"
    table.write_bytes(image(skills))
    result = subprocess.run([*runner, str(chunk), "--", str(table), style, *(["hard"] if hard else [])],
                            capture_output=True, text=True,
                            timeout=120)
    if result.returncode != 0:
        raise AssertionError(f"runner failed ({result.returncode}): {result.stderr}{result.stdout[-2000:]}")
    lines = {}
    for line in result.stdout.splitlines():
        found = re.fullmatch(r"SKILL (\d+) (.*)", line)
        if found:
            lines[int(found.group(1))] = None if found.group(2) == "-" else found.group(2).split("|")
    return lines


def main(argv):
    runner = argv[argv.index("--") + 1:] if "--" in argv else argv
    if not runner:
        print(__doc__, file=sys.stderr)
        return 2
    with tempfile.TemporaryDirectory() as tmp:
        work = Path(tmp)
        for style, expected in (("Simple", SIMPLE), ("Exact", EXACT)):
            got = generate(runner, work, SKILLS, style)
            for skill, lines in expected.items():
                assert got.get(skill) == lines, (style, skill, got.get(skill), lines)
            for skill in KEPT:
                assert got.get(skill) is None, (style, skill, "must keep the game's text", got.get(skill))
            crit_last(style, got)
            if style == "Simple":
                assert got.get(51) is None, "a three-part buff must keep the game's text"
        got = generate(runner, work, SKILLS, "Simple", hard=True)
        for skill, lines in {**SIMPLE, **HARD}.items():
            assert got.get(skill) == lines, ("hard", skill, got.get(skill), lines)
        assert got.get(51) is None, "a three-part buff must keep the game's text"
        # Every ailment x target x hits x crit x power x style (216 skills): each generated line fits the window.
        grid, skill = {2: SKILLS[2]}, 100
        for (name, mask), target, hits, crit, power in itertools.product(
                list(AILMENTS.items()) + [("KO", KO)], (ONE_FOE, ALL_FOES), ((1, 1), (2, 2), (1, 3)),
                (5, 35), (100, 1100)):
            grid[skill] = (0, record(PHYS, target, 90, hits, hp=(1, power), status=(1, 25, mask), crit=crit))
            skill += 1
        for style in ("Simple", "Exact"):
            got = generate(runner, work, grid, style)
            made = [lines for key, lines in got.items() if 100 <= key < 0x1B8 and lines]
            assert len(made) > len(grid) * 0.7, (style, "most combinations must be described", len(made), len(grid))
            for lines in made:
                assert len(lines) <= 3 and all(0 < len(text) <= LINE_LIMIT for text in lines), (style, lines)
            for key, lines in got.items():
                if 100 <= key < 0x1B8 and lines and "KO" not in lines[-1]:
                    assert re.fullmatch(r"\d+% Acc, 25% [A-Za-z]+\.|25% [A-Za-z]+, \d+% Crit\.", lines[-1]), (style, lines)
            crit_last(style, got)
            shown = [lines for key, lines in got.items() if 100 <= key < 0x1B8 and lines]
            with_crit = [lines for lines in shown if "Crit" in lines[-1]]
            if style == "Simple":  # Exact's longer power text leaves room for crit on a single foe only
                assert len(with_crit) * 2 > len(shown), (style, "crit should fit on most layouts", len(with_crit), len(shown))
            print(f"mod_qol_descriptions: {style}: crit shown on {len(with_crit)} of {len(shown)} grid layouts")
    print("mod_qol_descriptions: physical ailment/KO, Down bonus, heal+cure and wrapped cure texts, special-code "
          "skills kept, every combination within 24 characters")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
