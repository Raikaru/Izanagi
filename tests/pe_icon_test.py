#!/usr/bin/env python3
"""tools/pe_icon.py: a resource-less PE32+ image gets an icon group and its images (read back structurally, and on Windows through the loader's resource API),
the image's other bytes, the section table and the headers stay consistent; files the tool must refuse are refused untouched. No game files."""
import ctypes
import os
import struct
import sys
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(HERE, "..", "tools"))
import make_icons  # noqa: E402
import pe_icon  # noqa: E402


def coff_tail(symbols=3, strings=b"\x00.debug_info\x00"):
    """What an lld link that keeps its debug information appends: `symbols` 18-byte symbol records, then the string table (its size field counts itself)."""
    return b"".join(struct.pack("<8sIhHBB", b"sym%d" % i, i, 1, 0x20, 2, 0) for i in range(symbols)) + struct.pack("<I", 4 + len(strings)) + strings


def synthetic_pe(sections=1, with_resources=False, overlay=b"", cert=False, headers=0x200, checksum=0, symtab=None):
    """A minimal PE32+ image: DOS stub header, NT headers, `sections` sections of 0x200 bytes of code at 0x1000, 0x2000, ..."""
    opt = bytearray(240)
    struct.pack_into("<H", opt, 0, 0x20B)
    struct.pack_into("<I", opt, 8, 0x200 * sections)
    struct.pack_into("<Q", opt, 24, 0x140000000)
    struct.pack_into("<II", opt, 32, 0x1000, 0x200)
    struct.pack_into("<I", opt, 56, 0x1000 * (sections + 1))
    struct.pack_into("<I", opt, 60, headers)
    struct.pack_into("<I", opt, 64, checksum)
    struct.pack_into("<H", opt, 68, 3)
    struct.pack_into("<I", opt, 108, 16)
    if with_resources:
        struct.pack_into("<II", opt, 112 + 16, 0x1000, 0x10)
    if cert:
        struct.pack_into("<II", opt, 112 + 32, 0x400, 0x10)
    coff = struct.pack("<HHIIIHH", 0x8664, sections, 0, 0, 0, len(opt), 0x22)
    secs = b""
    for i in range(sections):
        secs += b".text\0\0\0" + struct.pack("<IIIIIIHHI", 0x200, 0x1000 * (i + 1), 0x200, headers + 0x200 * i, 0, 0, 0, 0, 0x60000020)
    head = bytearray(headers)
    head[0:2] = b"MZ"
    struct.pack_into("<I", head, 0x3C, 0x80)
    head[0x80:0x84] = b"PE\0\0"
    blob = coff + bytes(opt) + secs
    head[0x84:0x84 + len(blob)] = blob
    body = b"".join(bytes([0x90 + i]) * 0x200 for i in range(sections))
    if symtab is not None:  # PointerToSymbolTable / NumberOfSymbols of the file header, which follow its TimeDateStamp
        struct.pack_into("<II", head, 0x84 + 8, headers + 0x200 * sections, len(symtab[0]) // 18)
        overlay = symtab[0] + symtab[1]
    return bytes(head) + body + overlay


class PeIconTest(unittest.TestCase):
    def setUp(self):
        self.ico = make_icons.ico_bytes()
        self.images = pe_icon.read_ico(self.ico)

    def test_icon_file_is_the_project_icon(self):
        self.assertEqual([i[0] or 256 for i in self.images], [16, 24, 32, 48, 64, 128, 256])
        for w, h, _, planes, bits, blob in self.images:
            self.assertEqual(blob[:8], b"\x89PNG\r\n\x1a\n")
            self.assertEqual((planes, bits), (1, 32))

    def test_adds_group_and_images(self):
        exe = synthetic_pe(sections=2)
        out = pe_icon.add_icon(exe, self.ico)
        self.assertEqual(out[:len(exe)].count(b"\x90"), exe.count(b"\x90"))
        self.assertEqual(out[0x200:len(exe)], exe[0x200:])  # the sections' bytes are untouched
        leaves = pe_icon.icons(out)
        self.assertEqual([l[0] for l in leaves], [pe_icon.RT_ICON] * len(self.images) + [pe_icon.RT_GROUP_ICON])
        self.assertEqual([l[1] for l in leaves], list(range(1, len(self.images) + 1)) + [1])
        for leaf, image in zip(leaves, self.images):
            self.assertEqual(leaf[3], image[5])
        group = leaves[-1][3]
        self.assertEqual(struct.unpack_from("<HHH", group, 0), (0, 1, len(self.images)))
        for i, image in enumerate(self.images):
            w, h, c, r, planes, bits, size, rid = struct.unpack_from("<BBBBHHIH", group, 6 + 14 * i)
            self.assertEqual((w, h, planes, bits, size, rid), (image[0], image[1], 1, 32, len(image[5]), i + 1))
        pe = struct.unpack_from("<I", out, 0x3C)[0]
        self.assertEqual(struct.unpack_from("<H", out, pe + 6)[0], 3)
        opt = pe + 24
        va, size = struct.unpack_from("<II", out, opt + 112 + 16)
        self.assertEqual(va, 0x3000)
        sec = opt + 240 + 40 * 2
        self.assertEqual(out[sec:sec + 8], b".rsrc\0\0\0")
        vsz, sva, rsz, raw = struct.unpack_from("<IIII", out, sec + 8)
        self.assertEqual((vsz, sva, raw, len(out)), (size, 0x3000, len(exe), raw + rsz))
        self.assertEqual(rsz % 0x200, 0)
        self.assertEqual(struct.unpack_from("<I", out, opt + 56)[0], 0x3000 + (size + 0xFFF) // 0x1000 * 0x1000)
        self.assertEqual(struct.unpack_from("<I", out, opt + 8)[0], 0x400 + rsz)

    def test_a_trailing_coff_symbol_table_moves_behind_the_new_section(self):
        """The real player exe (lld, debug sections named "/4" ...) ends with its symbol and string tables; tools/package_win.sh failed on it with
        "data follows the last section". The tables stay whole and the file header's PointerToSymbolTable follows them."""
        syms = coff_tail(symbols=5)
        table, strings = syms[:5 * 18], syms[5 * 18:]
        exe = synthetic_pe(sections=2, symtab=(table, strings))
        pe = struct.unpack_from("<I", exe, 0x3C)[0]
        self.assertEqual(struct.unpack_from("<II", exe, pe + 12), (0x600, 5))
        out = pe_icon.add_icon(exe, self.ico)
        end_sections = 0x600
        sec = pe + 24 + 240 + 40 * 2
        vsz, va, rsz, raw = struct.unpack_from("<IIII", out, sec + 8)
        self.assertEqual(raw, end_sections)
        psym, nsym = struct.unpack_from("<II", out, pe + 12)
        self.assertEqual((psym, nsym), (raw + rsz, 5))
        self.assertEqual(out[psym:], table + strings)       # whole, byte for byte
        self.assertEqual(len(out), psym + len(table) + len(strings))
        self.assertEqual(out[0x200:end_sections], exe[0x200:end_sections])
        leaves = pe_icon.icons(out)
        self.assertEqual(len(leaves), len(self.images) + 1)
        for leaf, image in zip(leaves, self.images):
            self.assertEqual(leaf[3], image[5])

    def test_zero_padding_after_the_string_table_travels_with_it(self):
        """lld rounds the file up to the file alignment after the string table (465 zero bytes on the real exe)."""
        syms = coff_tail(symbols=4)
        table, strings = syms[:72], syms[72:] + b"\0" * 100
        exe = synthetic_pe(sections=1, symtab=(table, strings))
        out = pe_icon.add_icon(exe, self.ico)
        pe = struct.unpack_from("<I", out, 0x3C)[0]
        psym = struct.unpack_from("<I", out, pe + 12)[0]
        self.assertEqual(out[psym:], table + strings)
        with self.assertRaises(ValueError):
            pe_icon.add_icon(synthetic_pe(sections=1, symtab=(table, syms[72:] + b"\0" * 0x200)), self.ico)  # a whole alignment unit of zeros is not padding

    def test_other_data_after_the_sections_is_still_refused(self):
        syms = coff_tail(symbols=2)
        table, strings = syms[:36], syms[36:]
        for exe in (synthetic_pe(symtab=(table, strings + b"x")),             # a byte more than the string table says (not zero: somebody's data)
                    synthetic_pe(symtab=(table, strings[:-1])),               # a byte fewer
                    synthetic_pe(overlay=table + strings)):                   # the same bytes, but no PointerToSymbolTable
            with self.assertRaises(ValueError) as e:
                pe_icon.add_icon(exe, self.ico)
            self.assertIn("follows", str(e.exception))

    def test_checksum_only_when_present(self):
        self.assertEqual(struct.unpack_from("<I", pe_icon.add_icon(synthetic_pe(), self.ico), 0x80 + 24 + 64)[0], 0)
        out = pe_icon.add_icon(synthetic_pe(checksum=1), self.ico)
        stored = struct.unpack_from("<I", out, 0x80 + 24 + 64)[0]
        self.assertEqual(stored, pe_icon.checksum(out, 0x80 + 24 + 64))

    def test_refusals(self):
        for exe, why in ((synthetic_pe(with_resources=True), "resource"), (synthetic_pe(cert=True), "certificate"), (synthetic_pe(overlay=b"xx"), "follows"),
                         (synthetic_pe(sections=2, headers=0x140), "room"), (b"MZ" + b"\0" * 200, "PE")):
            with self.assertRaises(ValueError) as e:
                pe_icon.add_icon(exe, self.ico)
            self.assertIn(why, str(e.exception))
        with self.assertRaises(ValueError):
            pe_icon.read_ico(b"\0\0\0\0\0\0")

    @unittest.skipUnless(sys.platform == "win32", "the Windows loader")
    def test_windows_finds_the_group_icon(self):
        out = pe_icon.add_icon(synthetic_pe(), self.ico)
        with tempfile.TemporaryDirectory() as d:
            path = os.path.join(d, "t.exe")
            with open(path, "wb") as f:
                f.write(out)
            k32 = ctypes.WinDLL("kernel32", use_last_error=True)
            k32.LoadLibraryExW.restype = ctypes.c_void_p
            k32.LoadLibraryExW.argtypes = [ctypes.c_wchar_p, ctypes.c_void_p, ctypes.c_uint32]
            k32.FindResourceW.restype = ctypes.c_void_p
            k32.FindResourceW.argtypes = [ctypes.c_void_p, ctypes.c_void_p, ctypes.c_void_p]
            k32.SizeofResource.argtypes = [ctypes.c_void_p, ctypes.c_void_p]
            k32.FreeLibrary.argtypes = [ctypes.c_void_p]
            h = k32.LoadLibraryExW(path, None, 0x2 | 0x20)  # LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_IMAGE_RESOURCE
            self.assertTrue(h, ctypes.get_last_error())
            try:
                grp = k32.FindResourceW(h, 1, 14)
                self.assertTrue(grp)
                self.assertEqual(k32.SizeofResource(h, grp), 6 + 14 * len(self.images))
                for i, image in enumerate(self.images):
                    res = k32.FindResourceW(h, i + 1, 3)
                    self.assertTrue(res)
                    self.assertEqual(k32.SizeofResource(h, res), len(image[5]))
            finally:
                k32.FreeLibrary(h)


if __name__ == "__main__":
    unittest.main()
