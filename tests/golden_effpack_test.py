#!/usr/bin/env python3
"""docs/golden_mode/specs/re/effect-pack-golden-vs-ps2.md and golden-effpack-ps2-map.json: the PS2 effect pack container
(H_Cdvd_ParseArchive, kind 1) and Golden's PAK v2 effect pack, as executable models with synthetic vectors, plus checks
of the committed data table. Reads only committed documents; no Golden or retail bytes. When the environment names the
owner's extracted packs (P4PC_EFFPACK_GOLDEN / P4PC_EFFPACK_PS2) the same models are also run on them."""
import hashlib
import json
import os
from pathlib import Path
import struct
import unittest

BS = chr(92)
VOL = 'VOL:' + BS
VOL_EFFECT = VOL + 'EFFECT' + BS
RE_DIR = Path(__file__).resolve().parents[1] / 'docs' / 'golden_mode' / 'specs' / 're'
MAP = RE_DIR / 'golden-effpack-ps2-map.json'
DOC = RE_DIR / 'effect-pack-golden-vs-ps2.md'


def ps2_slot_names(count=22):
    """TnInitModule 0x481A20: sprintf("effect/be_%04d.tmx", index + 1) for index 0..21."""
    return ['effect/be_%04d.tmx' % (i + 1) for i in range(count)]


def cache_path(directory, name):
    """The registered path: archive directory + name, upper-cased, '/' -> backslash (H_Cdvd_ParseArchive)."""
    return (directory + name).upper().replace('/', BS)


def parse_ps2_pack(data, directory=VOL_EFFECT, zero_fill_to=2048):
    """H_Cdvd_ParseArchive kind 1: entries {name[0xFC], u32 size, payload}, payload padded to 0x40, ends at an entry whose
    name starts with NUL. The sector read zero-fills past the end of the file, so the scan sees zeros there."""
    sectors = (len(data) + zero_fill_to - 1) // zero_fill_to
    buf = data + bytes(sectors * zero_fill_to + 0x40 - len(data))
    out = []
    off = 0
    while True:
        head = buf[off:off + 0x100]
        if head[0] == 0:
            return out
        name = head[:0xFC].split(b'\0')[0].decode('latin1')
        size, = struct.unpack_from('<I', head, 0xFC)
        out.append((cache_path(directory, name), buf[off + 0x100:off + 0x100 + size]))
        off += 0x100 + (size + 0x3F) // 0x40 * 0x40


def parse_golden_pak2(data):
    """PAK v2: u32 count, then count x {char name[32]; u32 size; payload}; no padding, no terminator."""
    count, = struct.unpack_from('<I', data, 0)
    off = 4
    out = []
    for _ in range(count):
        name = data[off:off + 32].split(b'\0')[0].decode('latin1')
        size, = struct.unpack_from('<I', data, off + 32)
        out.append((name, data[off + 36:off + 36 + size]))
        off += 36 + size
    if off != len(data):
        raise ValueError('trailing bytes after the last PAK v2 member')
    return out


def golden_to_ps2_pack(golden):
    """Section 5 of the document: PS2 archive with be_(i+1) names, 0x40 payload alignment and an explicit terminator."""
    out = bytearray()
    for i, (_, payload) in enumerate(parse_golden_pak2(golden)):
        name = ('be_%04d.tmx' % (i + 1)).encode()
        out += name.ljust(0xFC, b'\0') + struct.pack('<I', len(payload)) + payload
        out += bytes(-len(payload) % 0x40)
    return bytes(out) + bytes(0x100)


def make_pak2(members):
    body = b''.join(n.encode().ljust(32, b'\0') + struct.pack('<I', len(p)) + p for n, p in members)
    return struct.pack('<I', len(members)) + body


def tmx(size, fill):
    return struct.pack('<II', 2, size) + b'TMX0' + bytes([fill]) * (size - 12)


class EffPack(unittest.TestCase):
    def test_slot_names_are_one_based_four_digit(self):
        names = ps2_slot_names()
        self.assertEqual(names[0], 'effect/be_0001.tmx')
        self.assertEqual(names[21], 'effect/be_0022.tmx')
        self.assertEqual(len(set(names)), 22)

    def test_lookup_is_case_insensitive_and_registered_under_the_archive_directory(self):
        self.assertEqual(cache_path(VOL_EFFECT, 'be_0001.tmx'), VOL_EFFECT + 'BE_0001.TMX')
        self.assertEqual(cache_path(VOL, 'effect/be_0001.tmx'), VOL_EFFECT + 'BE_0001.TMX')

    def test_conversion_roundtrip_on_synthetic_members(self):
        sizes = [5184, 2112, 640, 66624, 33856]
        members = [('GENERAL_%02d.tmx' % i, tmx(sizes[i % 5], i + 1)) for i in range(22)]
        pack = golden_to_ps2_pack(make_pak2(members))
        self.assertEqual(len(pack) % 0x40, 0)
        parsed = parse_ps2_pack(pack)
        self.assertEqual([p for p, _ in parsed], [cache_path(VOL, n) for n in ps2_slot_names()])
        self.assertEqual([d for _, d in parsed], [d for _, d in members])

    def test_unaligned_payload_is_padded_and_terminated(self):
        pack = golden_to_ps2_pack(make_pak2([('GENERAL_00.tmx', tmx(100, 7)), ('GENERAL_01.tmx', tmx(64, 9))]))
        parsed = parse_ps2_pack(pack)
        self.assertEqual([len(d) for _, d in parsed], [100, 64])
        self.assertEqual(len(pack), 0x100 + 128 + 0x100 + 64 + 0x100)

    def test_a_pack_ending_on_a_sector_boundary_needs_the_terminator(self):
        payload = tmx(2048 - 0x100, 3)
        full = golden_to_ps2_pack(make_pak2([('GENERAL_00.tmx', payload)]))
        self.assertEqual(len(parse_ps2_pack(full)), 1)
        self.assertEqual(len(full) - 0x100, 2048)
        self.assertEqual(len(parse_ps2_pack(full[:-0x100])), 1)  # the zero fill of the allocation also terminates it

    def test_truncated_golden_pack_is_rejected(self):
        with self.assertRaises(ValueError):
            parse_golden_pak2(make_pak2([('GENERAL_00.tmx', tmx(64, 1))]) + b'\0')

    def test_data_table(self):
        d = json.loads(MAP.read_text(encoding='utf-8'))
        m = d['members']
        self.assertEqual([x['index'] for x in m], list(range(22)))
        self.assertEqual([x['ps2_name'] for x in m], ['be_%04d.tmx' % (i + 1) for i in range(22)])
        self.assertEqual([x['golden_name'] for x in m], ['GENERAL_%02d.tmx' % i for i in range(22)])
        self.assertTrue(all(x['size'] == x['ps2_size'] for x in m))
        self.assertEqual([x['index'] for x in m if not x['identical']], [21])
        for x in m:
            self.assertEqual(x['identical'], x['golden_sha256'] == x['ps2_sha256'])
        payload = sum(x['size'] for x in m)
        self.assertEqual(d['golden']['size'], 4 + 22 * 36 + payload)
        self.assertEqual(d['ps2']['size'], 22 * 0x100 + payload)
        self.assertTrue(d['z0']['identical'])
        self.assertEqual(d['z0']['size'], 8320)

    def test_member21_record(self):
        m = json.loads(MAP.read_text(encoding='utf-8'))['member21']
        self.assertGreater(m['golden']['max_alpha'], m['ps2']['max_alpha'])
        self.assertEqual(m['ps2']['opaque_ge_128_pixels'], 0)
        self.assertIn('0x4B0CE0', m['consumer'])
        text = DOC.read_text(encoding='utf-8')
        self.assertIn('## 6. Member 21', text)
        self.assertIn('full-texture quad', text)

    def test_document_states_the_key_facts(self):
        text = DOC.read_text(encoding='utf-8')
        for needle in ('be_%04d.tmx', 'GENERAL_%02d.tmx', '21 of 22', '0xFC', '0x40', 'byte-identical',
                       json.loads(MAP.read_text(encoding='utf-8'))['z0']['sha256']):
            self.assertIn(needle, text)

    @unittest.skipUnless(os.environ.get('P4PC_EFFPACK_GOLDEN') and os.environ.get('P4PC_EFFPACK_PS2'), 'owner packs not provided')
    def test_owner_packs(self):
        g = Path(os.environ['P4PC_EFFPACK_GOLDEN']).read_bytes()
        p = Path(os.environ['P4PC_EFFPACK_PS2']).read_bytes()
        d = json.loads(MAP.read_text(encoding='utf-8'))
        self.assertEqual(hashlib.sha256(g).hexdigest(), d['golden']['sha256'])
        self.assertEqual(hashlib.sha256(p).hexdigest(), d['ps2']['sha256'])
        gold = parse_golden_pak2(g)
        ps2 = parse_ps2_pack(p)
        self.assertEqual(len(ps2), 22)
        for i, (x, (_, gp), (pp, pd)) in enumerate(zip(d['members'], gold, ps2)):
            self.assertEqual(pp, cache_path(VOL, ps2_slot_names()[i]))
            self.assertEqual(hashlib.sha256(gp).hexdigest(), x['golden_sha256'])
            self.assertEqual(hashlib.sha256(pd).hexdigest(), x['ps2_sha256'])
        rebuilt = parse_ps2_pack(golden_to_ps2_pack(g))
        self.assertEqual([d_ for _, d_ in rebuilt], [gp for _, gp in gold])
        m21 = d['member21']
        for blob, key in ((gold[21][1], 'golden'), (ps2[21][1], 'ps2')):
            pal = [blob[0x40 + i * 4:0x44 + i * 4] for i in range(256)]
            pal = [pal[i + 8 if 8 <= i % 32 < 16 else i - 8 if 16 <= i % 32 < 24 else i] for i in range(256)]
            px = blob[0x40 + 1024:0x40 + 1024 + 4096]
            alpha = [255 if pal[v][3] >= 0x7F else pal[v][3] * 255 >> 7 for v in px]
            self.assertEqual(len(set(px)), m21[key]['distinct_indices'])
            self.assertEqual(max(alpha), m21[key]['max_alpha'])
            self.assertEqual(sum(1 for a in alpha if a >= 128), m21[key]['opaque_ge_128_pixels'])
        built = golden_to_ps2_pack(g)
        self.assertEqual(len(built), len(p) + 0x100)
        self.assertEqual(built[:208256], p[:208256])
        self.assertEqual(built[len(p):], bytes(0x100))
        self.assertEqual(sum(1 for x, y in zip(built, p) if x != y), 5102)


if __name__ == '__main__':
    unittest.main()
