#!/usr/bin/env python3
"""The certified event-shot list (config/widescreen_event_certified.txt) and the table compiled from it (src/render/p4gl_event_certified.inc)."""
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
sys.path.insert(0, str(ROOT / "tools"))
import gen_event_certified as gen  # noqa: E402


class CertifiedList(unittest.TestCase):
    def test_table_is_the_list(self):
        self.assertEqual(gen.TABLE.read_text(encoding="utf-8"), gen.table(gen.parse(gen.LIST.read_text(encoding="utf-8"))))
        self.assertEqual(subprocess.call([sys.executable, str(ROOT / "tools" / "gen_event_certified.py"), "--check"]), 0)

    def test_parse(self):
        self.assertEqual(gen.parse("# c\n850:6@3\n\n 12:7 \n"), [(850, 6, 3), (12, 7, -1)])
        self.assertEqual(gen.table([(850, 6, 3)]).splitlines()[1], "    {850, 6, 3},")

    def test_refuses_bad_ids(self):
        for bad in ("850", "850:6@", "850:6#3", "a:b", "850:6@3 x", "850:6@3\n850:6@3"):
            with self.assertRaises(SystemExit, msg=bad):
                gen.parse(bad)

    def test_never_empty_array(self):
        self.assertIn("{-1, -1, -1}", gen.table([]))


if __name__ == "__main__":
    unittest.main()
