"""The dungeon return specification (docs/golden_mode/specs/re/dungeon-return-golden-vs-ps2.md) against the code that implements it.

The flags, the item, the step and the P4G.exe addresses the document names are checked against src/platform/golden/golden_return.c, the mirror fixes that wire the
four hooks, the removal of the old refusal and the capability, and the flag-array arithmetic (the word offsets the document derives for flags 5121, 3164 and 3165).
No Golden or retail bytes are read."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DOC = (ROOT / 'docs/golden_mode/specs/re/dungeon-return-golden-vs-ps2.md').read_text(encoding='utf-8')
CODE = (ROOT / 'src/platform/golden/golden_return.c').read_text(encoding='utf-8')
HEADER = (ROOT / 'include/p4pc/golden_return.h').read_text(encoding='utf-8')
MIRROR_FIXES = (ROOT / 'config/mirror_fixes.txt').read_text(encoding='utf-8')
BOOT = (ROOT / 'src/platform/golden/golden_mode_boot.c').read_text(encoding='utf-8')
ITEMS_NATIVE = (ROOT / 'src/platform/golden/golden_items_native.c').read_text(encoding='utf-8')


def enum_value(name):
    m = re.search(r'\b%s = (0x[0-9A-Fa-f]+|\d+)' % name, CODE)
    assert m, name
    return int(m.group(1), 0)


class GoldenReturnDoc(unittest.TestCase):
    def test_constants_match_the_code(self):
        self.assertEqual(enum_value('FLAG_RETURN_REQUEST'), 5121)
        self.assertEqual(enum_value('FLAG_ESCAPE_FORBIDDEN'), 3164)
        self.assertEqual(enum_value('FLAG_ESCAPE_FORCED'), 3165)
        self.assertEqual(enum_value('ITEM_SACRED_BRANCH'), 0x375)
        self.assertEqual(enum_value('STEP_BOUNDARY_EXTRA'), 0xA0)
        for text in ('**flag 5121**', '`0x375`', '`0xA0`', 'flag 3164', 'flag 3165'):
            self.assertIn(text, DOC)

    def test_flag_offsets_of_the_document(self):
        """Flag n is bit n & 31 of word n >> 5: the byte offsets and masks the document quotes."""
        def where(flag):
            return (flag >> 5) * 4, 1 << (flag & 31)
        self.assertEqual(where(5121), (0x280, 2))
        self.assertEqual(where(3164), (0x188, 0x10000000))
        self.assertEqual(where(3165), (0x188, 0x20000000))
        self.assertIn('`[flags + 0x280]` mask 2', DOC)
        self.assertIn('`[flags + 0x188]` masks `0x10000000` and `0x20000000`', DOC)

    def test_addresses_are_named(self):
        for address in ('0x51AD40', '0x536D00', '0x65B570', '0x6548A0', '0x643FDF', '0x798FD0', '0x13C700', '0x13F720', '0x170BC0'):
            self.assertIn(address, DOC)

    def test_hooks_are_wired_in_the_mirror(self):
        for needle in ('p4_golden_item_native_return_commit(item)', 'p4_golden_skill_native_return_commit(casterId, hpCost, spCost)',
                       'p4_golden_return_field_left()', 'p4_golden_step_is_return_boundary(stepIndex)'):
            self.assertIn(needle, MIRROR_FIXES)
            self.assertIn(needle.split('(')[0], HEADER)
        # PS2 mode keeps the original flag writes
        self.assertIn('else datSetFlag(5121, 1);', MIRROR_FIXES)
        self.assertIn('else datSetFlag(0x1401, 1);', MIRROR_FIXES)

    def test_the_refusal_is_gone(self):
        self.assertNotIn('M11-return-field-flow', BOOT)
        self.assertNotIn('return_pending', MIRROR_FIXES)
        self.assertNotIn('return_pending', ITEMS_NATIVE)
        self.assertNotIn('return_pending', HEADER)

    def test_item_and_skill_cues_are_the_item_used_cue(self):
        self.assertEqual(CODE.count('sdkSndStartStream(1, 3, 2, 22)'), 2)
        self.assertIn('(4, 0x4EFE)', DOC)


if __name__ == '__main__':
    unittest.main()
