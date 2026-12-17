#!/usr/bin/env python3
"""group_audit_log.py on synthetic logs (no retail data)."""
from pathlib import Path
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parent))
import group_audit_log as gal

LOG = """p4gl: layoutlog flip 960 key 00219790 cmd 0 layout LEFT clip 1 solid 0x0 bbox (0,0)-(10,10) x4
p4gl: groupaudit flip 961 GROUP analysis/info cls 1 q 00795020 cb 00219790 inst 00bb0000 ph 00040014 layout 1
p4gl: groupaudit flip 961 GROUP analysis/diamond cls 1 q 00794ff0 cb 0021a7b0 inst 00bb1000 ph 00000000 layout 2
p4gl: groupaudit flip 963 VIOLATION transform group analysis/diamond q 00794ff0 cb 0021a7b0 inst 00bb1000 ph 00000000 draws 0 2 count 0 at (0.0,0.0) delta 0.50000
p4gl: groupaudit flip 963 OWNER unnamed q 00794ba0 cb 00000000
"""


def write(text):
    handle = tempfile.NamedTemporaryFile("w", suffix=".txt", delete=False, encoding="utf-8")
    handle.write(text)
    handle.close()
    return handle.name


class JudgeTest(unittest.TestCase):
    def test_open_violation_passes(self):
        ok, lines = gal.judge(LOG, {("analysis/diamond", "transform"): 3}, ["analysis/info", "analysis/diamond"], None)
        self.assertTrue(ok, lines)

    def test_unlisted_violation_fails(self):
        ok, lines = gal.judge(LOG, {}, [], None)
        self.assertFalse(ok)
        self.assertTrue(any("not on the open list" in line for line in lines))

    def test_stale_entry_fails_only_for_a_drawn_group(self):
        # analysis/info was drawn without a violation: its open entry is stale; the radial fade was not drawn: its entry says nothing
        ok, lines = gal.judge(LOG, {("analysis/diamond", "transform"): 1, ("analysis/info", "transform"): 2}, [], None, ratchet=True)
        self.assertFalse(ok)
        self.assertTrue(any("FAIL" in line and "take it off the list" in line for line in lines))
        ok, lines = gal.judge(LOG, {("analysis/diamond", "transform"): 1, ("analysis/info", "transform"): 2}, [], None)
        self.assertTrue(ok, lines)  # reported, not failed: a fix that landed elsewhere does not break this entry
        self.assertTrue(any("note" in line and "take it off the list" in line for line in lines))
        ok, lines = gal.judge(LOG, {("analysis/diamond", "transform"): 1, ("fade/radial", "edge"): 2}, [], None, ratchet=True)
        self.assertTrue(ok, lines)

    def test_unvisited_is_not_a_pass(self):
        ok, lines = gal.judge(LOG, {("analysis/diamond", "transform"): 1}, ["fade/radial"], None)
        self.assertFalse(ok)
        self.assertTrue(any("never drawn" in line for line in lines))

    def test_unnamed_owner_needs_review(self):
        ok, _ = gal.judge(LOG, {("analysis/diamond", "transform"): 1}, [], {("00794ba0", "00000000")})
        self.assertTrue(ok)
        ok, lines = gal.judge(LOG, {("analysis/diamond", "transform"): 1}, [], set())
        self.assertFalse(ok)
        self.assertTrue(any("unnamed producer" in line for line in lines))

    def test_files(self):
        open_file = write("# the shade is drawn by the diamond's callback\nanalysis/diamond transform  # S2 splits the shade out\n")
        self.assertEqual(gal.read_list(open_file), {("analysis/diamond", "transform"): 2})
        bad = write("analysis diamond\n")
        with self.assertRaises(SystemExit):
            gal.read_list(bad)
        owners = write("00794ba0 00000000  # scene overlay queue\n")
        self.assertEqual(gal.read_owners(owners), {("00794ba0", "00000000")})


if __name__ == "__main__":
    unittest.main()
