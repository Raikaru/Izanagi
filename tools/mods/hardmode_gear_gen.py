#!/usr/bin/env python3
"""Generates p4pc.hardmode's data/chargear.xml (the CHARACTER GEAR toggle).

Every piece is a DERIVED item row (docs/modding/tables.md "Derived items"): attack, hit, models, stage and the
Daidara sell-gate materials come from the player's own ITEMTBL row of its ANCHOR at seal; this file ships only IDs,
our numbers (attack, price, property word, equip mask, granted skill) and our names and descriptions.

THE NAMES live in NAMES below: edit a name or a description there and run

    python tools/mods/hardmode_gear_gen.py            (writes mods/p4pc.hardmode/data/chargear.xml)
    python tools/mods/hardmode_gear_gen.py --check    (exit 1 when the file on disk differs; the ctest runs this)

Nothing else carries a piece's name (main.luau and TUNING.TXT use item IDs).

Sidegrade rule: a weapon's attack is ATK_PCT of its anchor's (the anchor is a plain weapon the shop stocks at that
tier) and every price is PRICE_PCT of the anchor's, so the plain weapons stay the alternative. Armour and accessory
pieces keep their anchor's numbers and take its slot at the same price tier.

Effect kinds ('how'):
  word     a weapon's property word (`value`): Boost 0x44..0x47, counter 0x48..0x4A (datItemValue)
  grant    main.luau grants a passive (param: a skill ID, or a tuple of them) to whoever wears the item (p4.passive.grant {item=}) while a hard-mode run is armed
  skill    an accessory's own granted skill (+0x24): native, nothing in main.luau
  amp      an `offensive-effect` row (source kind 1, one physical or elemental leaf): flags 1 Boost, 2 Amp, 4 Ignore Resist
  stage    main.luau registers a p4.cost / p4.damage modifier filtered by p4.equipment.get (see GEAR_* in main.luau)
Weapons also get the `action` row that binds them to their family's Physical Split leaf (Slash 19, Strike 20,
Pierce 21), exactly as Fusion Arts binds its forged weapons.
"""
import argparse
import sys
from pathlib import Path

ATK_PCT = 0.90
PRICE_PCT = 0.95
LEAF = {1: 19, 2: 19, 8: 19, 3: 20, 6: 20, 4: 21, 7: 21}   # party ID -> Physical Split leaf
MASK = {1: 0x20, 2: 0x40, 3: 0x80, 4: 0x100, 6: 0x400, 7: 0x800, 8: 0x1000}   # party ID -> equip category bit
ICON = {19: "slash", 20: "strike", 21: "pierce"}
FREEZE_LEAF = 24            # p4pc.ailments' Freeze (hard mode requires it)
DESC_COLUMNS, DESC_LINES, NAME_LIMIT = 24, 2, 16
OWNER = "p4pc.hardmode"
FIRST_ID = 1706

# An accessory's own granted skill is ONE (+0x24): Judgment Scales carries Endure Light (0x221) there and main.luau grants the
# other three (Survive Light 0x211, Survive Dark 0x212, Endure Dark 0x222), see EXTRA_GRANTS.
EXTRA_GRANTS = {1731: (0x211, 0x212, 0x222)}
# id order is the table order. Fields: slug, party ID, slot, tier, anchor item ID, anchor name, anchor attack/0,
# anchor price, how, parameter, NAME, DESCRIPTION.
#   how 'word'/'grant'/'skill'/'amp'/'stage': parameter is the property word, the passive skill ID, the granted skill
#   ID, the tuple (offensive flag mask, leaf), or the stage key.
P = [
    # ---- Yu (Slash) ----
    ("yu-vanguard", 1, "weapon", "EARLY", 8, "Iai Katana", 78, 13600, "grant", 0x202,
     "Vanguard Blade", "Auto-Tarukaja at the start of battle."),
    ("yu-coat", 1, "armor", "MID", 307, "Black Stone Mail", 0, 24000, "stage", "sp_thrift",
     "Traveller's Coat", "Yu only. Skills cost 15% less SP."),
    ("yu-truthseeker", 1, "weapon", "LATE", 23, "Number One", 240, 42000, "amp", (4, 19),
     "Truthseeker", "Slash Resist is ignored by weapon attacks."),
    ("yu-spirit", 1, "weapon", "END", 29, "Yahiro Sword", 320, 54000, "stage", "magic_pct",
     "Spirit-Caller", "Yu only. His magic deals 10% more damage."),
    # ---- Yosuke (Slash) ----
    ("yosuke-fuujin", 2, "weapon", "EARLY", 44, "Poison Kunai", 64, 12000, "word", 0x47,
     "Fuujin Kunai", "Wind skills deal more damage (Wind Boost)."),
    ("yosuke-coat", 2, "armor", "MID", 309, "Knight Scale", 0, 25600, "grant", 0x1DC,
     "Swallow Coat", "Yosuke only. Dodges physical attacks."),
    ("yosuke-kamikaze", 2, "weapon", "LATE", 60, "Basho", 252, 43600, "amp", (2, 4),
     "Kamikaze Kunai", "Wind skills deal much more damage (Wind Amp)."),
    ("yosuke-anklet", 2, "accessory", "END", 582, "Safety Belt", 0, 18000, "skill", 0x204,
     "Hayate Anklet", "Yosuke only. Starts with Auto-Sukukaja."),
    # ---- Chie (Strike) ----
    ("chie-cleats", 3, "weapon", "EARLY", 114, "Shield Boots", 62, 11200, "grant", 0x1F9,
     "Vigor Cleats", "Regenerate 1: recovers HP each turn."),
    ("chie-ribbon", 3, "accessory", "MID", 577, "Tranquil Buddha", 0, 18000, "skill", 0x20B,
     "Marathon Ribbon", "Chie only. Halves the HP cost of skills."),
    ("chie-dragontail", 3, "weapon", "LATE", 129, "Vampire Shoes", 243, 41200, "grant", 0x207,
     "Dragontail Boots", "Apt Pupil: crit rate x2. (Crit damage if known.)"),
    ("chie-frostbite", 3, "weapon", "END", 135, "Demon Boots", 296, 50000, "stage", "strike_amp",
     "Frostbite Boots", "Freeze rider, else Strike damage up 30%."),
    # ---- Yukiko (Pierce) ----
    ("yukiko-hinotori", 4, "weapon", "EARLY", 78, "Silk Fan", 85, 12400, "word", 0x44,
     "Hinotori Fan", "Fire skills deal more damage (Fire Boost)."),
    ("yukiko-charm", 4, "accessory", "MID", 581, "Cool Beads", 0, 18000, "skill", 0x22F,
     "Hanagasa Charm", "Yukiko only. Silence and Enervation fade faster."),
    ("yukiko-scarlet", 4, "weapon", "LATE", 95, "Suzumushi", 235, 40000, "amp", (2, 1),
     "Scarlet Dawn Fan", "Fire skills deal much more damage (Fire Amp)."),
    ("yukiko-gown", 4, "armor", "END", 388, "Kikusui Awase", 0, 50000, "grant", 0x20E,
     "Priestess Gown", "Yukiko only. Her heals restore 50% more."),
    # ---- Kanji (Strike) ----
    ("kanji-bruiser", 6, "weapon", "EARLY", 151, "Steel Plate", 142, 24400, "word", 0x48,
     "Bruiser's Plate", "Counters 10% of physical attacks."),
    ("kanji-happi", 6, "armor", "MID", 328, "Plate Mail", 0, 29800, "grant", 0x20F,
     "Tough-Guy Happi", "Kanji only. Survives a fatal blow once."),
    ("kanji-raijin", 6, "weapon", "LATE", 160, "Golden Plate", 246, 42000, "amp", (2, 3),
     "Raijin Plate", "Elec skills deal much more damage (Elec Amp)."),
    ("kanji-mikazuchi", 6, "weapon", "END", 167, "Sol Breaker", 318, 54000, "word", 0x4A,
     "Mikazuchi Plate", "Counters 20% of physical attacks."),
    # ---- Teddie (Slash) ----
    ("teddie-mitts", 8, "weapon", "MID", 220, "Drunken Fist", 172, 30000, "word", 0x45,
     "Ice Mitts", "Ice skills deal more damage (Ice Boost)."),
    ("teddie-pelt", 8, "armor", "LATE", 347, "Kuroito-odoshi", 0, 36800, "grant", 0x1FA,
     "Soothing Pelt", "Teddie only. Recovers HP each turn."),
    ("teddie-bell", 8, "accessory", "END", 625, "Sigma Drive", 0, 30000, "skill", 0x213,
     "Guardian Bell", "Teddie only. Starts with Auto-Maraku."),
    # ---- Naoto (Pierce; Light and Dark judge) ----
    ("naoto-verdict", 7, "weapon", "LATE", 185, "Raging Bull", 220, 38800, "grant", (0x21F, 0x220),
     "Verdict Revolver", "Hama and Mudo land more often."),
    ("naoto-vestments", 7, "armor", "LATE", 368, "Mythos Robe", 0, 42000, "stage", "ld_sp_thrift",
     "Judge's Vestment", "Naoto only. Light/Dark spells cost 15% less SP."),
    ("naoto-scales", 7, "accessory", "END", 631, "Blessed Hands", 0, 40000, "skill", 0x221,
     "Judgment Scales", "Naoto only. Endures Light/Dark KOs."),
    ("naoto-arbiter", 7, "weapon", "END", 192, "Camel Red", 310, 52800, "stage", "weak_amp",
     "Arbiter Revolver", "Light/Dark weakness hits deal 30% more."),
]
NAMES = {FIRST_ID + n: row for n, row in enumerate(P)}
# A piece whose anchor's own sell-gate material has no enemy dropper in the retail tables gets an explicit gate instead
# (slug: (material item ID, count)); the second gate stays empty. Priestess Gown: its anchor Kikusui Awase asks for
# Royal Blossom, which no enemy drops, so it is gated on Calm Marble (Vehement Idol, level 68, an ordinary shadow),
# the material the November armour 1000-Stud Coat asks for.
GATES = {"yukiko-gown": (0x524, 6)}


def hexbytes(text, limit):
    if not text or len(text) > limit or any(not 0x20 <= ord(c) < 0x7F for c in text):
        raise SystemExit(f"hardmode_gear_gen: not printable text within {limit} characters: {text!r}")
    return text.encode("ascii").hex()


def wrap(text):
    lines, line = [], ""
    for word in text.split():
        if line and len(line) + 1 + len(word) > DESC_COLUMNS:
            lines.append(line)
            line = word
        else:
            line = f"{line} {word}" if line else word
    lines.append(line)
    if len(lines) > DESC_LINES or any(len(entry) > DESC_COLUMNS for entry in lines):
        raise SystemExit(f"hardmode_gear_gen: description over {DESC_LINES} lines of {DESC_COLUMNS}: {text!r}")
    return lines


def description(text):
    return "0a".join(hexbytes(line, DESC_COLUMNS) for line in wrap(text)) + "00"


def render():
    out = ['<?xml version="1.0" encoding="us-ascii"?>',
           "<!-- p4pc.hardmode CHARACTER GEAR. GENERATED by tools/mods/hardmode_gear_gen.py: edit the NAMES table",
           "     there, not this file. One derived item row per piece (anchor: a plain item the shop stocks at its",
           "     tier; attack %d%%, price %d%% of the anchor's; the plain items stay on sale), its string rows, the" % (ATK_PCT * 100, PRICE_PCT * 100),
           "     Physical Split action row for weapons, and the effect rows (offensive-effect, status-rider). IDs",
           "     1706.. are provisional. Effects that run as passives or stages are in main.luau. -->",
           '<p4-tables schema="1">']
    for item, row in NAMES.items():
        slug, who, slot, tier, anchor, aname, aatk, aprice, how, param, name, text = row
        leaf = LEAF[who]
        attrs = [f'id="{item}"', f'key="{OWNER}:gear-{slug}"', f'derive="{anchor:#x}"']
        price = round(aprice * PRICE_PCT / 100) * 100
        # Every piece names its owner as the only user. A derived row copies its anchor's equip mask at seal, AFTER the data edits, so
        # a mod that opens retail weapons to another character (Wild Card Arsenal lets Yu hold the party's fans, shields and revolvers)
        # would open a gear weapon anchored on one of them too: the explicit mask keeps CHARACTER GEAR with its characters.
        if slot == "weapon":
            attrs.append(f'primary-value="{round(aatk * ATK_PCT)}"')
            attrs.append(f'value="{param:#04x}"' if how == "word" else 'value="0x00"')
            attrs.append('icon-source="anchor"')
            attrs.append(f'category-mask="{MASK[who]:#x}"')
        else:
            attrs.append(f'category-mask="{MASK[who]:#x}"')
            if how == "skill":
                attrs.append(f'granted-skill="{param:#x}"')
            attrs.append(f'icon-owner="p4pc.physsplit" icon-key="p4pc.physsplit:{ICON[leaf]}-icon" icon-revision="1"')
        attrs.insert(3, f'price="{price}"')
        if slug in GATES:
            material, count = GATES[slug]
            attrs.append(f'moon-gates="{material << 8 | count:#x},0x50000"')
        out.append(f'<item {" ".join(attrs)}/>')
        out.append(f'<string table="0" id="{item}" role="0" bytes="{hexbytes(name, NAME_LIMIT)}00"/>')
        out.append(f'<string table="0" id="{item}" role="1" bytes="{description(text)}"/>')
        if slot == "weapon":
            out.append(f'<action source-kind="1" source-id="{item}" component="0" element="{leaf}" channel="0" '
                       f'key="{OWNER}:gear-{slug}-action"/>')
        if how == "amp":
            flags, amp_leaf = param
            out.append(f'<offensive-effect source-kind="1" source-id="{item}" element="{amp_leaf}" flags="{flags}" '
                       f'key="{OWNER}:gear-{slug}-offense"/>')
    out.append("</p4-tables>")
    return "\n".join(out) + "\n"


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("--check", action="store_true")
    parser.add_argument("--out", type=Path, default=Path(__file__).resolve().parents[2] / "mods/p4pc.hardmode/data/chargear.xml")
    args = parser.parse_args()
    text = render()
    if args.check:
        if not args.out.exists() or args.out.read_text(encoding="utf-8") != text:
            print(f"hardmode_gear_gen: {args.out} is stale: run tools/mods/hardmode_gear_gen.py", file=sys.stderr)
            return 1
        return 0
    args.out.write_text(text, encoding="utf-8", newline="\n")
    print(f"hardmode_gear_gen: {len(NAMES)} pieces, IDs {FIRST_ID}..{FIRST_ID + len(NAMES) - 1}")
    return 0


if __name__ == "__main__":
    sys.exit(main())
