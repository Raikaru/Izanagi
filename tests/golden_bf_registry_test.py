#!/usr/bin/env python3
"""docs/golden_mode/specs/re/bf-i386-registry.json: the 2020 i386 BF registry reading, checked for internal consistency and
against the two Markdown documents derived from it (bf-field-commands-i386.md, bf-handler-catalogue-i386.md).
Reads only committed documents; no Golden or retail bytes."""
import json
from pathlib import Path
import re
import unittest

RE_DIR = Path(__file__).resolve().parents[1] / 'docs' / 'golden_mode' / 'specs' / 're'
REGISTRY = RE_DIR / 'bf-i386-registry.json'
SHAPES = {'no-op', 'other', 'task-name-query', 'task-name-wait', 'task-spawn-or-wait'}
GROUPS = {0: 'common', 1: 'field', 2: 'battle-ai', 3: 'event', 4: 'facility', 5: 'none (the image has groups 0..4)'}
# Registry group sizes of the 2020 image (field doc, section 2): the highest valid index of a group is count - 1.
GROUP_RECORDS = {0: 189, 1: 80, 2: 294, 3: 76, 4: 7}
FIELD_ROW = re.compile(r'^\| (\d+) \(0x[0-9A-Fa-f]+\) \| (\d+) \| (\d+) \| `(0x[0-9A-Fa-f]+)` \|')
FACILITY_ROW = re.compile(r'^\| (\d+) \| (\d+) \| (\d+) \| `(0x[0-9A-Fa-f]+)` \|')
FACILITY_ROW = re.compile(r'^\| (\d{5}) \| (\d+) \| (\d+|not in the census) \| `(0x[0-9A-Fa-f]+)` \|')
CATALOGUE_ROW = re.compile(r'^\| (\d+) \(0x[0-9A-Fa-f]+\) \| (\w+) \| (\d+) \| (\d+) \| `(0x[0-9A-Fa-f]+)` \|')


def load():
    return json.loads(REGISTRY.read_text(encoding='utf-8'))


def rows(name, pattern):
    for line in (RE_DIR / name).read_text(encoding='utf-8').splitlines():
        match = pattern.match(line)
        if match:
            yield match.groups()


class RegistryTest(unittest.TestCase):
    def setUp(self):
        self.doc = load()
        self.by_id = {row['id']: row for row in self.doc['commands']}

    def test_schema_and_source(self):
        self.assertEqual(self.doc['schema'], 'golden-bf-i386-registry-v1')
        self.assertEqual(self.doc['source']['sha256'],
                         '045df0f213fd65fd2477a7a394bbfb2e2e717b451adb5433995abf728019dfda')
        self.assertEqual(self.doc['source']['image_base'], '0x400000')

    def test_census_shape(self):
        ids = [row['id'] for row in self.doc['commands']]
        self.assertEqual(ids, sorted(set(ids)))
        self.assertEqual(len(ids), 227)
        classes = {}
        for row in self.doc['commands']:
            classes[row['census_class']] = classes.get(row['census_class'], 0) + 1
            self.assertEqual((row['id'] >> 12, row['id'] & 0xfff), (row['group'], row['index']))
            self.assertIn(row['group'], GROUPS)
        self.assertEqual(classes, {'native': 127, 'outside': 95, 'null': 5})
        self.assertEqual(sum(row['uses'] for row in self.doc['commands']), 36904)
        self.assertEqual(sum(row['uses'] for row in self.doc['commands'] if row['census_class'] != 'native'), 6903)

    def test_i386_rows_agree_with_the_pinned_arities(self):
        present = [row for row in self.doc['commands'] if row['i386']]
        self.assertEqual(len(present), 122)
        missing = sorted(row['id'] for row in self.doc['commands'] if row['census_class'] == 'native' and not row['i386'])
        self.assertEqual(missing, [189, 190, 191, 12364, 12365])
        for row in present:
            self.assertEqual(row['census_class'], 'native')
            self.assertEqual(row['i386']['argc'], row['steam_argc'], row['id'])
            self.assertRegex(row['i386']['handler'], r'^0x[0-9A-F]+$')
            self.assertGreaterEqual(int(row['i386']['handler'], 16), 0x401000)
            self.assertLess(int(row['i386']['handler'], 16), 0xA00000)
            self.assertIn(row['shape'], SHAPES)
            self.assertLess(row['index'], GROUP_RECORDS[row['group']], row['id'])
            if row['shape'] in ('task-name-query', 'task-name-wait', 'task-spawn-or-wait'):
                self.assertTrue(row.get('task_names'), row['id'])
        for row in self.doc['commands']:
            if not row['i386']:
                self.assertNotIn('shape', row)

    def test_unresolved_ids_have_no_descriptor_anywhere(self):
        for row in self.doc['commands']:
            if row['census_class'] in ('outside', 'null'):
                self.assertIsNone(row['i386'])
                self.assertNotIn('steam_argc', row)
            if row['census_class'] == 'outside':
                self.assertTrue(row['group'] not in GROUP_RECORDS or row['index'] >= GROUP_RECORDS[row['group']], row['id'])

    def test_field_document_table_matches(self):
        parsed = list(rows('bf-field-commands-i386.md', FIELD_ROW))
        self.assertEqual(len(parsed), 27)
        for ident, argc, uses, handler in parsed:
            row = self.by_id[int(ident)]
            self.assertEqual(row['group'], 1)
            self.assertEqual((row['i386']['argc'], row['uses'], row['i386']['handler'].lower()),
                             (int(argc), int(uses), handler.lower()), ident)

    def test_catalogue_document_table_matches(self):
        parsed = list(rows('bf-handler-catalogue-i386.md', CATALOGUE_ROW))
        self.assertEqual(len(parsed), 95)
        for ident, bank, argc, uses, handler in parsed:
            row = self.by_id[int(ident)]
            self.assertNotEqual(row['group'], 1)
            self.assertEqual((row['i386']['argc'], row['uses'], row['i386']['handler'].lower()),
                             (int(argc), int(uses), handler.lower()), ident)
        self.assertEqual(len({int(p[0]) for p in parsed}) + 27, 122)

    def test_facility_document_table_matches(self):
        parsed = list(rows('bf-facility-another-world-i386.md', FACILITY_ROW))
        self.assertEqual([int(p[0]) for p in parsed], [16384, 16385, 16386, 16387, 16388, 16389])
        for ident, argc, uses, handler in parsed:
            row = self.by_id.get(int(ident))
            if row is None:   # 16388 exists on the PS2 and is not a census ID
                self.assertEqual((int(ident), uses), (16388, 'not in the census'))
                continue
            self.assertEqual((row['group'], row['i386']['argc'], row['uses'], row['i386']['handler'].lower()),
                             (4, int(argc), int(uses), handler.lower()), ident)


if __name__ == '__main__':
    unittest.main()
