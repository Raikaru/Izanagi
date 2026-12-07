#!/usr/bin/env python3
"""Game-free check of p4pc.qol's elemental accessory ("Vow") text table.

The game's datCalcSkillAmount (0x00235520) scales an attack by 1 + percent/100 when the
target-side accessory property byte (item record +0x28) names the attack's element:
Fire (element 1) 0xBD, Ice (2) 0xBE, Wind (4) 0xBF, Elec (3) 0xC0. The QoL mod's help text
must name the same elements (the Wind and Elec properties sit in that order, not in
element-number order)."""
from pathlib import Path
import re
import unittest

ROOT = Path(__file__).resolve().parents[1]
GAME_PROPERTY_ELEMENT = {0xBD: "Fire", 0xBE: "Ice", 0xBF: "Wind", 0xC0: "Elec"}


class QolVowElements(unittest.TestCase):
    def test_vow_text_names_the_element_the_game_applies(self):
        source = (ROOT / "mods/p4pc.qol/main.luau").read_text(encoding="utf-8")
        match = re.search(r"^local VOW_ELEMENTS = \{(.*)\}$", source, re.M)
        self.assertIsNotNone(match, "VOW_ELEMENTS table not found")
        table = {int(key, 16): name for key, name in re.findall(r'\[(0x[0-9A-Fa-f]+)\]\s*=\s*"(\w+)"', match.group(1))}
        self.assertEqual(table, GAME_PROPERTY_ELEMENT)

    def test_passive_skill_rows_name_their_own_elements(self):
        # The 0x1E7..0x1EE passives list Fire, Ice, Elec, Wind pairs in skill order.
        source = (ROOT / "mods/p4pc.qol/main.luau").read_text(encoding="utf-8")
        rows = dict((int(i, 16), e) for i, e in re.findall(r'\[(0x1E[7-9A-E])\] = \{"(\w+) dmg x', source))
        self.assertEqual([rows[i] for i in range(0x1E7, 0x1EF)],
                         ["Fire", "Fire", "Ice", "Ice", "Elec", "Elec", "Wind", "Wind"])


if __name__ == "__main__":
    unittest.main()
