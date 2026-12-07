"""The dungeon checkpoint specification (docs/golden_mode/specs/re/dungeon-checkpoint-continue-golden-vs-ps2.md) against the code that implements it.

The guard table of the document (which field ids and rooms take the checkpoint) is evaluated here from the document's own rows and compared, for every field id
and room, with a transcription of src/platform/golden/golden_checkpoint.c's p4_golden_checkpoint_wanted(); the addresses the document names and the places the code
and the scripts name them are checked. No Golden or retail bytes are read."""
import re
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DOC = (ROOT / 'docs/golden_mode/specs/re/dungeon-checkpoint-continue-golden-vs-ps2.md').read_text(encoding='utf-8')
CODE = (ROOT / 'src/platform/golden/golden_checkpoint.c').read_text(encoding='utf-8')
MIRROR_FIXES = (ROOT / 'config/mirror_fixes.txt').read_text(encoding='utf-8')
BF = (ROOT / 'src/platform/golden/golden_bf_field.c').read_text(encoding='utf-8')


def doc_rows():
    """(first field, last field, rooms) of the guard table: `| 40..59 (`0x28..0x3B`) | 0 | ... |`, `| 23 (`0x17`) | 1, 2, 3 | ... |`."""
    rows = []
    for line in DOC.splitlines():
        m = re.match(r'\| (\d+)(?:(?:\.\.|, )(\d+))? \(`0x[0-9A-F]+(?:\.\.0x[0-9A-F]+)?`(?:, `0x[0-9A-F]+`)?\) \| ([0-9, ]+?)( only)? \|', line.strip())
        if m:
            lo = int(m.group(1))
            hi = int(m.group(2) or m.group(1))
            rooms = {int(x) for x in m.group(3).split(',')}
            rows.append((lo, hi, rooms))
    return rows


def code_wanted(major, minor):
    """p4_golden_checkpoint_wanted() of the C file."""
    if ((major & 0xFFFF) - 0x28) & 0xFFFFFFFF <= 0x13 and (minor & 0xFFFF) == 0:
        return True
    if major == 0x17:
        return minor in (1, 2, 3)
    if 0x18 <= major <= 0x1C:
        return minor in (1, 2)
    if major == 0x1D:
        return minor == 2
    if major in (0x1E, 0x1F):
        return minor in (1, 2)
    return False


def doc_wanted(rows, major, minor):
    return any(lo <= major <= hi and minor in rooms for lo, hi, rooms in rows)


class CheckpointDoc(unittest.TestCase):
    def test_guard_table_is_the_code(self):
        rows = doc_rows()
        self.assertEqual(len(rows), 5)
        for major in range(0, 0x80):
            for minor in range(0, 8):
                self.assertEqual(doc_wanted(rows, major, minor), code_wanted(major, minor), (major, minor))

    def test_code_has_the_same_constants(self):
        # the transcription above reads the same numbers as the C file
        for needle in ('0xFFFFu) - 0x28u) <= 0x13u', 'major == 0x17u', 'major >= 0x18u && major <= 0x1Cu', 'major == 0x1Du', 'major == 0x1Eu || major == 0x1Fu'):
            self.assertIn(needle, CODE)

    def test_addresses_named(self):
        for needle in ('0x642D50', '0x643CFC', '0x643C24', '0x68C1D0', '0x68C1A0', '0x72D9E0', '0x72DA10', '0x4DDC3B0', '0x4DE66F8', '0xA344', '0x74DA60',
                       '0x155360', 'dng_decease', 'RESET_FLOOR', 'CALL_DNG_FLOOR', 'E450_002', 'CALL_TITLE', '4148', '4149', '0x1A00'):
            self.assertIn(needle, DOC)

    def test_hook_and_command_are_wired(self):
        self.assertIn('p4_golden_checkpoint_field_ready();', MIRROR_FIXES)
        self.assertIn('state++', MIRROR_FIXES.replace('->state++', 'state++'))
        self.assertIn('FldSlotBroadcastState(0);', MIRROR_FIXES)
        self.assertIn('p4_golden_checkpoint_restore()', BF)
        self.assertIn('{4149u, 0, cmd_snapshot_restore,', BF)

    def test_left_out_sections_are_documented(self):
        m = re.search(r'((?:case 0x[0-9a-f]+: )+)return 0;', CODE)
        self.assertIsNotNone(m)
        tags = sorted(int(t, 16) for t in re.findall(r'case (0x[0-9a-f]+):', m.group(1)))
        self.assertEqual(tags, [0x15, 0x16, 0x17, 0x22, 0x25, 0x26, 0x27, 0x29])
        for needle in ('0x15..0x17', '0x22', '0x25..0x27', '0x29', '63,740', '41,796'):
            self.assertIn(needle, DOC)


if __name__ == '__main__':
    unittest.main()
