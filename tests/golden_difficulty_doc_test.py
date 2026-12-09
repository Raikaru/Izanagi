"""The difficulty specification (docs/golden_mode/specs/re/difficulty-golden-vs-ps2.md) against the code that implements it.

The factor table of the document is compared with the constants of src/platform/golden/golden_difficulty.c; the flag ids, the word's script value index, the named
addresses, the overrides and the damage-tail table against golden_difficulty.h and the overrides. No Golden or retail bytes are read."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DOC = (ROOT / 'docs/golden_mode/specs/re/difficulty-golden-vs-ps2.md').read_text(encoding='utf-8')
HEADER = (ROOT / 'include/p4pc/golden_difficulty.h').read_text(encoding='utf-8')
CODE = (ROOT / 'src/platform/golden/golden_difficulty.c').read_text(encoding='utf-8')
AMOUNT = (ROOT / 'overrides/00235520.c').read_text(encoding='utf-8')


class DifficultyDocTest(unittest.TestCase):
    def test_flags_and_word(self):
        for flag, name in ((4100, 'TAKEN_UP'), (4101, 'TAKEN_DOWN'), (4102, 'GIVEN_UP'), (4103, 'GIVEN_DOWN'), (4104, 'EXP_UP'), (4105, 'EXP_DOWN'),
                           (4106, 'MONEY_UP'), (4107, 'MONEY_DOWN'), (4108, 'DUNGEON_RETRY_OFF'), (4109, 'BATTLE_RETRY')):
            self.assertRegex(HEADER, r'P4_GOLDEN_FLAG_%s = %d' % (name, flag))
            self.assertIn(str(flag), DOC)
        self.assertRegex(HEADER, r'P4_GOLDEN_VALUE_DIFFICULTY = 127')
        self.assertIn('script value 127', DOC)

    def test_factor_table(self):
        """`| 4100 / 4101 | enemy damage x1.6 / x0.5 ...` rows against the returns of the C file."""
        rows = {}
        for line in DOC.splitlines():
            m = re.match(r'\| (\d+) / (\d+) \| (enemy damage|party damage|EXP|money) x([0-9.]+) / x([0-9.]+)', line)
            if m:
                rows[m.group(3)] = (int(m.group(1)), int(m.group(2)), float(m.group(4)), float(m.group(5)))
        self.assertEqual(sorted(rows), ['EXP', 'enemy damage', 'money', 'party damage'])
        funcs = {'enemy damage': 'damage_taken', 'party damage': 'damage_given', 'EXP': 'exp', 'money': 'money'}
        for key, (first, second, a, b) in rows.items():
            body = CODE[CODE.index('p4_golden_difficulty_%s(' % funcs[key]):]
            body = body[:body.index('\n}')]
            # the document lists the winning flag first: "4100 / 4101" = x1.6 / x0.5 for damage taken (4100 wins), "4103 / 4102" for given
            self.assertIn('return %sf;' % repr(a), body, key)
            self.assertIn('return %sf;' % repr(b), body, key)
            self.assertIn('%d' % first, DOC)
            self.assertEqual(body.index('FLAG_') < body.index('return %sf;' % repr(a)), True)

    def test_constants_named(self):
        for needle in ('0x490E70', '0x490EB0', '0x490EF0', '0x490F30', '0x490F70', '0x493180', '0x4659C0', '0x496EC0', '0x934E90', '0x719780', '0x71CCC0', '0x719920',
                       '0x71DEB0', '0x53F5B0', '0x478800', '0x4797A0', '0x478D90', '0x31E', 'modeTable.bin', 'dng_decease', 'BTL_REVIVAL_SEL'):
            self.assertIn(needle, DOC)

    def test_overrides_exist_and_are_named(self):
        for override in ('00235520', '00243950', '002439c0', '00193260', '001b4630', '001b3f00'):
            self.assertTrue((ROOT / 'overrides' / (override + '.c')).exists(), override)
            self.assertIn(override, DOC)

    def test_damage_tail_constants(self):
        """The Golden column of section 8 against the override: 1.2 (hit kind 2), 1.2, 0.7, 1.2, the cap 99999 and the PS2's 31000."""
        self.assertIn('attack *= 1.2f;', AMOUNT)
        self.assertIn('golden ? 1.2f : 1.25f', AMOUNT)
        self.assertIn('golden ? 0.7f : 0.5f', AMOUNT)
        self.assertIn('golden ? 1.2f : 1.5f', AMOUNT)
        self.assertIn('golden ? 99999 : 31000', AMOUNT)
        for needle in ('x1.2 both', '99999', '31000', 'x0.7', 'x1.25', 'x1.3 enemy'):
            self.assertIn(needle, DOC)
        # the PS2 values read from the retail program (fGpffff82c8 / fGpffff80bc / iGpffff8170)
        self.assertIn('x1.6 party', DOC)
        self.assertIn('x0.6 / x1.5', DOC)

    def test_table_layout_documented(self):
        for needle in ('modeInitTitleName.dat', 'modeCustomTitleName.dat', 'modeListTable.dat', 'modePresetTable_', 'Damage taken', 'Retries in battles'):
            self.assertIn(needle, DOC)


if __name__ == '__main__':
    unittest.main()
