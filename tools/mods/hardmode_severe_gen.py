#!/usr/bin/env python3
"""Generates p4pc.hardmode's data/severe.xml (the severe spell tier of PARTY KIT).

    python tools/mods/hardmode_severe_gen.py            (writes mods/p4pc.hardmode/data/severe.xml, data/severe-deltas.xml,
                                                         data/severe-golden-deltas.xml, data.luau)
    python tools/mods/hardmode_severe_gen.py --check    (exit 1 when a file on disk differs; the ctest runs this)

What it declares (every number is our own design value; the player's disc supplies each anchor row):
  Naoto's Light and Dark DAMAGE spells (wiki family 4, the Kouha/Eiha lines on the Fire ladder, no instant-kill rider), split by
  role (owner 12-10, Neon NAOTO-VERDICT): Light is the SINGLE-TARGET line (702 Kouga 80 power / 8 SP on joining, 704 Kougaon 160 / 12,
  706 Radiant Verdict, the severe single, 325 / 30) and Dark the ALL-TARGET line (716 Maeiga 51 / 12 on joining, 717 Maeigaon 102 / 18,
  707 Umbral Verdict, the severe all-target row, 208 / 45). Each is derived from the matching Fire row (Agilao / Agidyne / Ragnarok;
  Maragion / Maragidyne / Meltdown), plays Hamaon/Mudoon, Mamudo/Mamudoon or God's Judgment/Eternal Black and carries an `action` row
  that makes its HP component Light/Dark DAMAGE instead of the leaf's instant-kill (p4pc.physsplit LIGHT AND DARK DAMAGE gives every
  enemy and Persona the damage-channel affinity those hits read).
  710..713  Light Boost, Light Amp, Dark Boost, Dark Amp (passives): `offensive-effect` rows of source kind 0 (a skill);
            hard mode's offense policy (Boost x1.20, Amp x1.30, cap x1.55) sets the multipliers. Hama/Mudo Boost stay the
            instant-kill chance passives. The four stay separate (no merged Judgment Boost: owner 12-10).
  714, 715  Chie's Frost Lance and Hailfall, 718, 719 Kanji's Thunder Lance and Storm Hammer (severe single / all-target Ice and
            Elec PHYSICAL attacks: Strength, HP cost, critical, Makarakarn rather than Tetrakarn, the element's affinity and Boost/Amp),
            derived from Primal Force and Agneyastra. Kanji's pair REPLACES Thunder Reign / Narukami for him (those retail rows keep
            the severe numbers for Yu's Personas). The Freeze (Chie) and Shock (Kanji) riders (15% single target, 10% all targets) are
            p4pc.ailments' (data/dives.xml): a rider belongs to its side ailment's owner.
Golden's awakened third-tier Personas (rows 0xCF..0xD5, Takehaya Susano-o .. Yamato Sumeragi) are party rows the disc leaves blank. Golden
gives them their own learnsets (second form's, without hard mode's additions), so an awakened member would stop learning the tier: the
same events go onto those rows in data/severe-golden-deltas.xml, a `mode = golden` section (PS2 mode never reads it).
Ids 703, 705, 708, 709 are spare (703/705 were a single-target Dark line the role split replaced before it shipped); 720..727 are
reserved for the rest of wiki family 4 (the light, all-target tiers).
"""
import argparse
import sys
from pathlib import Path

OWNER = "p4pc.hardmode"
PASSIVE_ELEMENT = 19  # a leaf above the retail 19: the row's legacy element byte reads 0xFF, as every retail passive's

# id: (slug, name, description, kind, element, anchor, power, cost, accuracy, critical, delivery, effect-source)
# kind: "damage" (Light/Dark damage action row), "physical" (Ice or Elec), "passive-boost" / "passive-amp"
SKILLS = {
    702: ("kouga", "Kouga", "Medium Light attack on 1 foe.", "damage", 6, 0x02, 80, 8, 98, 0, "magic", 0x3E),
    704: ("kougaon", "Kougaon", "Heavy Light attack on 1 foe.", "damage", 6, 0x03, 160, 12, 98, 0, "magic", 0x3E),
    706: ("radiant-verdict", "Radiant Verdict", "Severe Light attack on 1 foe.", "damage", 6, 0x08, 325, 30, 98, 0, "magic", 0x42),
    707: ("umbral-verdict", "Umbral Verdict", "Severe Dark attack on all foes.", "damage", 7, 0x07, 208, 45, 95, 0, "magic", 0x4C),
    710: ("light-boost", "Light Boost", "Strengthens Light attacks.", "passive-boost", 6, None, None, None, None, None, None, None),
    711: ("light-amp", "Light Amp", "Greatly strengthens Light attacks.", "passive-amp", 6, None, None, None, None, None, None, None),
    712: ("dark-boost", "Dark Boost", "Strengthens Dark attacks.", "passive-boost", 7, None, None, None, None, None, None, None),
    713: ("dark-amp", "Dark Amp", "Greatly strengthens Dark attacks.", "passive-amp", 7, None, None, None, None, None, None, None),
    714: ("frost-lance", "Frost Lance", "Severe physical Ice hit on 1 foe.", "physical", 2, 0x8E, 230, 18, 90, 10, "physical", 0xA9),
    715: ("hailfall", "Hailfall", "Severe physical Ice hit on all foes.", "physical", 2, 0xAD, 225, 26, 80, 5, "physical", 0xAC),
    716: ("maeiga", "Maeiga", "Medium Dark attack on all foes.", "damage", 7, 0x05, 51, 12, 95, 0, "magic", 0x4A),
    717: ("maeigaon", "Maeigaon", "Heavy Dark attack on all foes.", "damage", 7, 0x06, 102, 18, 95, 0, "magic", 0x4B),
    718: ("thunder-lance", "Thunder Lance", "Severe Elec physical hit on 1 foe.", "physical", 3, 0x8E, 225, 18, 90, 10, "physical", 0xA2),
    719: ("storm-hammer", "Storm Hammer", "Severe Elec physical hit, all foes.", "physical", 3, 0xAD, 220, 26, 85, 5, "physical", 0xA2),
}
# THE SEVERE TIER'S DATA, in one place (a ruling that moves a number or a level is a one-line change here; the files are generated and the
# tests and the in-game witness read these tables). Levels are the owner-approved Neon re-review's (12-10): single-target severes at 68-70
# (Kanji, Teddie, Naoto 68; Yosuke 69; Yukiko, Chie 70: 66 would leak them into Kunino-sagiri, a -dyne-era boss), all-target severes at 75-76.
#   ROWS    the retail skills whose numbers the tier sets: skill -> (power, SP). Single targets 325 / 30-32 (the P3-identity rows), the four
#           all-target rows 208 / 45-48 (0.64 of the single's power for 1.5 times its SP, like every lower tier). Kanji does not learn
#           Thunder Reign / Narukami (his Thunder Lance / Storm Hammer replace them); Yu's Personas and the enemies keep the rows.
#   LEARNS  who learns what: ((Persona rows), [(skill, level), ...]); every skill is absent from both baselines, so each is a plain `add`.
#           0xC0/0xC1 Yosuke, 0xC2/0xC3 Chie, 0xC4/0xC5 Yukiko, 0xC6/0xC7 Kanji, 0xCA/0xCB Teddie, 0xCC/0xCD Naoto.
#   MOVES   an existing learn event moved to another level: ((Persona rows), skill, level). Naoto's Deathbound leaves joining so that
#           her two level-0 Light/Dark spells fit beside Golden's seven joining skills.
#   YU_HOSTS  stock Personas (data.luau) that also teach the all-target partner of the severe single they already teach.
ROWS = {0x08: (325, 30), 0x15: (325, 30), 0x21: (325, 32), 0x2E: (325, 32),
        0x07: (208, 45), 0x14: (208, 45), 0x20: (208, 48), 0x2D: (208, 48)}
ROW_NAMES = {0x08: "Ragnarok", 0x15: "Panta Rhei", 0x21: "Niflheim", 0x2E: "Thunder Reign", 0x07: "Meltdown / Prominence",
             0x14: "Divine Wind / Divine Vacuum", 0x20: "Cocytus Pain", 0x2D: "Narukami / Jihad"}
LEARNS = (
    ((0xC0, 0xC1), [(0x15, 69), (0x14, 75)]),                                   # Yosuke: Panta Rhei, Divine Wind
    ((0xC2, 0xC3), [(714, 70), (0x1EA, 72), (715, 76)]),                        # Chie: Frost Lance, Ice Amp, Hailfall
    ((0xC4, 0xC5), [(0x08, 70), (0x07, 76)]),                                   # Yukiko: Ragnarok, Meltdown
    ((0xC6, 0xC7), [(718, 68), (719, 75)]),                                     # Kanji: Thunder Lance, Storm Hammer
    ((0xCA, 0xCB), [(0x21, 68), (0x20, 75)]),                                   # Teddie: Niflheim, Cocytus Pain
    ((0xCC, 0xCD), [(702, 0), (716, 0), (704, 58), (717, 60), (710, 62), (712, 64),      # Naoto: Kouga, Maeiga, Kougaon, Maeigaon,
                    (706, 68), (711, 74), (707, 75), (713, 76)]),               #   Light/Dark Boost, Radiant Verdict, Light Amp, Umbral Verdict, Dark Amp
)
MOVES = (((0xCC, 0xCD), 0x86, 54),)
#   AWAKENED  Golden's third-tier row of each member (the row of the member's LEARNS entry is its first form's): the same events go there,
#             in data/severe-golden-deltas.xml (`mode = golden`). Rise (0xD3) has none. Naoto's awakened row joins with seven skills too,
#             so her Deathbound moves to 54 there as well.
AWAKENED = {0xC0: 0xCF, 0xC2: 0xD0, 0xC4: 0xD1, 0xC6: 0xD2, 0xCA: 0xD4, 0xCC: 0xD5}
GOLDEN_LEARNS = tuple(((AWAKENED[personas[0]],), events) for personas, events in LEARNS)
GOLDEN_MOVES = tuple(((AWAKENED[personas[0]],), skill, level) for personas, skill, level in MOVES)
YU_HOSTS = ((48, 0x07, 80, "Surt: Meltdown (Golden: Prominence), Fire"), (4, 0x20, 76, "Loki: Cocytus Pain, Ice"),
            (77, 0x2D, 76, "Thor: Narukami (Golden: Jihad), Elec"), (28, 0x14, 86, "Odin: Divine Wind (Golden: Divine Vacuum), Wind"))
NAME_LIMIT = 18   # PS2 skill names (Golden mode permits 22)
DESC_LIMIT = 36


def hexbytes(text, limit):
    if not text or len(text) > limit or any(not 0x20 <= ord(c) < 0x7F for c in text):
        raise SystemExit(f"hardmode_severe_gen: not printable text within {limit} characters: {text!r}")
    return text.encode("ascii").hex() + "00"


def render():
    out = ['<?xml version="1.0" encoding="us-ascii"?>',
           "<!-- p4pc.hardmode severe tier (PARTY KIT). GENERATED by tools/mods/hardmode_severe_gen.py: edit the SKILLS",
           "     table there, not this file. 702-707 Naoto's Light/Dark damage spells (skill-rebalance family 4 names and",
           "     ladder; severe 325 / 30 as the P3-identity severe rows), 710-713 her Light/Dark Boost and Amp, 714 and 715",
           "     Chie's severe Ice physicals. Derived rows copy their anchor's retail row at seal (after the rebalance",
           "     deltas) and name only power, cost, accuracy and critical; inheritance rate 0: fusion never passes them on. -->",
           '<p4-tables schema="1">']
    for sid, (slug, name, text, kind, leaf, anchor, power, cost, accuracy, critical, delivery, effect) in SKILLS.items():
        key = f"{OWNER}:{slug}"
        if kind.startswith("passive"):
            # Passive rows carry no battle data: exact zero metadata/presentation, as the native passive range has none.
            out.append(f'<skill id="{sid}" active="0" element="{PASSIVE_ELEMENT}" element-aux="1" inheritance-group="18" '
                       f'inheritance-rate="0" key="{key}" metadata="{"00" * 40}" presentation="{"00" * 4}"/>')
        else:
            group = leaf
            out.append(f'<skill id="{sid}" active="1" element="{leaf}" element-aux="0" inheritance-group="{group}" '
                       f'inheritance-rate="0" key="{key}" derive="0x{anchor:02X}" power="{power}" cost="{cost}" '
                       f'accuracy="{accuracy}" critical="{critical}" delivery="{delivery}" effect-source="0x{effect:02X}"/>')
        out.append(f'<string table="1" id="{sid}" role="0" bytes="{hexbytes(name, NAME_LIMIT)}"/>')
        out.append(f'<string table="1" id="{sid}" role="1" bytes="{hexbytes(text, DESC_LIMIT)}"/>')
        if kind == "damage":
            out.append(f'<action source-kind="0" source-id="{sid}" component="0" element="{leaf}" channel="0" '
                       f'key="{key}-damage"/>')
        elif kind.startswith("passive"):
            flags = 1 if kind == "passive-boost" else 2
            out.append(f'<offensive-effect source-kind="0" source-id="{sid}" element="{leaf}" flags="{flags}" '
                       f'key="{key}-offense"/>')
    out.append("</p4-tables>")
    return "\n".join(out) + "\n"


def learn_lines(learns, moves):
    out = []
    for personas, events in learns:
        for persona in personas:
            for skill, level in events:
                out.append(f'<learn-delta persona="0x{persona:02X}" add="{skill if skill >= 576 else f"0x{skill:X}"}" level="{level}"/>')
    for personas, skill, level in moves:
        for persona in personas:
            out.append(f'<learn-delta persona="0x{persona:02X}" skill="0x{skill:X}" level="{level}"/>')
    return out


def render_golden_deltas():
    out = ['<?xml version="1.0" encoding="us-ascii"?>',
           "<!-- p4pc.hardmode severe tier (PARTY KIT), GOLDEN MODE ONLY (mod.ini `mode = golden`): the awakened third-tier Personas'",
           "     learn events. GENERATED by tools/mods/hardmode_severe_gen.py: edit the LEARNS, MOVES and AWAKENED tables there, not this file.",
           "     Golden's rows 0xCF..0xD5 (Takehaya Susano-o, Haraedo-no-Okami, Sumeo-Okami, Takeji Zaiten, Kamui-Moshiri, Yamato Sumeragi;",
           "     Kouzeon has none) carry their own learnsets, so each member keeps every learn of the first and second forms. The disc",
           "     leaves these rows blank, so PS2 mode never reads this file. -->",
           '<p4-table-deltas schema="1">']
    out += learn_lines(GOLDEN_LEARNS, GOLDEN_MOVES)
    out.append("</p4-table-deltas>")
    return "\n".join(out) + "\n"


def render_deltas():
    out = ['<?xml version="1.0" encoding="us-ascii"?>',
           "<!-- p4pc.hardmode severe tier (PARTY KIT): skill numbers and learn events. GENERATED by tools/mods/hardmode_severe_gen.py: edit",
           "     the ROWS, LEARNS and MOVES tables there, not this file. Severe single targets 325 power / 30-32 SP (the P3-identity",
           "     rows), the four retail enemy-only all-target severe rows 208 / 45-48; every learn event teaches a skill that neither",
           "     the disc's nor Golden's learnsets contain, so it is a plain `add` over either baseline. Naoto's Deathbound leaves joining",
           "     (a Persona holds eight skills and Golden's Naoto already joins with seven). -->",
           '<p4-table-deltas schema="1">']
    for skill, (power, cost) in ROWS.items():
        out.append(f'<skill-delta id="0x{skill:02X}" power="{power}" cost="{cost}"/><!-- {ROW_NAMES[skill]} -->')
    out += learn_lines(LEARNS, MOVES)
    out.append("</p4-table-deltas>")
    return "\n".join(out) + "\n"


def render_luau():
    rows = "\n".join(f"    {{persona = {persona}, skill = 0x{skill:02X}, level = {level}}},  -- {text}"
                     for persona, skill, level, text in YU_HOSTS)
    return f"""--!strict
-- GENERATED by tools/mods/hardmode_severe_gen.py (YU_HOSTS there): edit the table, not this file.
-- Severe tier for Yu (PARTY KIT). The party members' own Personas get their severe spells from data/severe-deltas.xml; Yu's spells come
-- from the fusion Personas he makes, whose learnsets are stock-block rows. The four Personas that already teach a severe single
-- target spell (Surt Ragnarok, Loki Niflheim, Thor Thunder Reign, Odin Panta Rhei) also teach its enemy-only all-target partner,
-- a few levels later, with the rebalance's numbers: so a late Yu can cast severe at one foe or at all. Levels are absolute (the
-- Persona's base level plus the event's own): Surt 69, Loki 64, Thor 65, Odin 74.
local HOSTS: {{{{persona: number, skill: number, level: number}}}} = {{
{rows}
}}

p4.data.edit(function(d: P4DataEdit)
    if not p4.settings.get("party_kit") then
        return
    end
    for _, host in HOSTS do
        d.persona(host.persona).learnset:add({{level = host.level, skill = host.skill}})
    end
end)
"""


OUTPUTS = {"data/severe.xml": render, "data/severe-deltas.xml": render_deltas,
           "data/severe-golden-deltas.xml": render_golden_deltas, "data.luau": render_luau}


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--out", type=Path, default=Path(__file__).resolve().parents[2] / "mods/p4pc.hardmode",
                        help="the p4pc.hardmode directory")
    args = parser.parse_args()
    stale = []
    for name, make in OUTPUTS.items():
        path, text = args.out / name, make()
        if args.check:
            if not path.exists() or path.read_text(encoding="utf-8") != text:
                stale.append(str(path))
        else:
            path.write_text(text, encoding="utf-8", newline="\n")
    if stale:
        print(f"hardmode_severe_gen: stale: {', '.join(stale)}: run tools/mods/hardmode_severe_gen.py", file=sys.stderr)
        return 1
    if not args.check:
        print(f"hardmode_severe_gen: {len(SKILLS)} skills, IDs {min(SKILLS)}..{max(SKILLS)}; {len(ROWS)} rows; "
              f"{sum(len(p) * len(e) for p, e in LEARNS)} learn events "
              f"(+{sum(len(p) * len(e) for p, e in GOLDEN_LEARNS)} on Golden's awakened rows)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
