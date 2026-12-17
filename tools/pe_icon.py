#!/usr/bin/env python3
"""Adds an icon to a Windows executable that has no resources: python tools/pe_icon.py p4pc64w.exe packaging/p4pc.ico

The linker output of the player build carries no resource section, so Explorer, the taskbar and the window's title bar show the generic icon. This appends a
`.rsrc` section holding the icon file's images (RT_ICON 1..N) and their directory (RT_GROUP_ICON, id 1: the first icon group, the one SDL's window class and
Explorer use), in place, and updates the section table, SizeOfImage, SizeOfInitializedData and the resource data directory. Nothing else of the file changes.
An lld link that keeps its debug information ends the file with the COFF symbol table and string table (PointerToSymbolTable = the end of the last section;
the debug sections' names "/4", "/18" ... are offsets into that string table): the new section goes before them, and the table, kept whole, moves behind the
section with PointerToSymbolTable updated, so those names still resolve. Refuses (exit 2, file untouched) a file that already has a resource directory, a
certificate (a signature would be invalidated), data after its last section that is not exactly that symbol table and string table, or whose header has no
room for another section header. The package scripts (package_win.sh, package_win.sh) run it on the freshly linked exe.
"""
import struct
import sys

RT_ICON, RT_GROUP_ICON = 3, 14
LANG = 0x0409


def align(n, a):
    return (n + a - 1) // a * a


def read_ico(data):
    reserved, kind, count = struct.unpack_from("<HHH", data, 0)
    if reserved != 0 or kind != 1 or count == 0:
        raise ValueError("not an icon file")
    images = []
    for i in range(count):
        w, h, colors, res, planes, bits, size, off = struct.unpack_from("<BBBBHHII", data, 6 + 16 * i)
        if off + size > len(data):
            raise ValueError("truncated icon image %d" % i)
        images.append((w, h, colors, planes, bits, data[off:off + size]))
    return images


def build_rsrc(images, base_rva):
    """The .rsrc section: three directory levels (type, id, language), the data entries, the group directory and the images."""
    group = struct.pack("<HHH", 0, 1, len(images))
    for i, (w, h, colors, planes, bits, blob) in enumerate(images):
        group += struct.pack("<BBBBHHIH", w, h, colors, 0, planes, bits, len(blob), i + 1)
    leaves = [(RT_ICON, i + 1, blob) for i, (_, _, _, _, _, blob) in enumerate(images)] + [(RT_GROUP_ICON, 1, group)]
    types = [RT_ICON, RT_GROUP_ICON]
    # sizes of the directory area: root; one id directory per type; one language directory per leaf; one data entry per leaf
    root_sz = 16 + 8 * len(types)
    type_dirs = {t: [l for l in leaves if l[0] == t] for t in types}
    id_dir_sz = {t: 16 + 8 * len(type_dirs[t]) for t in types}
    lang_sz = 16 + 8
    off = root_sz
    type_off, id_off = {}, {}
    for t in types:
        type_off[t] = off
        off += id_dir_sz[t]
    for l in leaves:
        id_off[(l[0], l[1])] = off  # the language directory of this leaf
        off += lang_sz
    entry_off = {}
    for l in leaves:
        entry_off[(l[0], l[1])] = off
        off += 16
    data_start = align(off, 8)
    out = bytearray(data_start)

    def dir_hdr(pos, nid):
        struct.pack_into("<IIHHHH", out, pos, 0, 0, 0, 0, 0, nid)

    dir_hdr(0, len(types))
    for k, t in enumerate(types):
        struct.pack_into("<II", out, 16 + 8 * k, t, 0x80000000 | type_off[t])
        dir_hdr(type_off[t], len(type_dirs[t]))
        for j, l in enumerate(type_dirs[t]):
            struct.pack_into("<II", out, type_off[t] + 16 + 8 * j, l[1], 0x80000000 | id_off[(l[0], l[1])])
    pos = data_start
    for l in leaves:
        key = (l[0], l[1])
        dir_hdr(id_off[key], 1)
        struct.pack_into("<II", out, id_off[key] + 16, LANG, entry_off[key])
        struct.pack_into("<IIII", out, entry_off[key], base_rva + pos, len(l[2]), 0, 0)
        out += l[2]
        pos += len(l[2])
        pad = align(pos, 8) - pos
        out += b"\0" * pad
        pos += pad
    return bytes(out)


def checksum(data, checksum_at):
    total = 0
    n = len(data)
    for i in range(0, n - n % 2, 2):
        if i == checksum_at:
            continue
        total += data[i] | (data[i + 1] << 8)
        total = (total & 0xFFFF) + (total >> 16)
    if n % 2:
        total += data[-1]
        total = (total & 0xFFFF) + (total >> 16)
    total = (total & 0xFFFF) + (total >> 16)
    return (total + n) & 0xFFFFFFFF


def add_icon(exe, ico):
    d = bytearray(exe)
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    if d[pe:pe + 4] != b"PE\0\0":
        raise ValueError("not a PE file")
    nsec, = struct.unpack_from("<H", d, pe + 6)
    optsz, = struct.unpack_from("<H", d, pe + 20)
    opt = pe + 24
    magic, = struct.unpack_from("<H", d, opt)
    if magic not in (0x10B, 0x20B):
        raise ValueError("unknown optional header")
    sec_align, file_align = struct.unpack_from("<II", d, opt + 32)
    dd = opt + (96 if magic == 0x10B else 112)
    if struct.unpack_from("<I", d, dd + 16)[0] != 0:
        raise ValueError("the file already has a resource directory")
    if struct.unpack_from("<II", d, dd + 32)[0] != 0:
        raise ValueError("the file carries a certificate")
    sec0 = opt + optsz
    headers_end = sec0 + 40 * nsec
    first_raw = min(struct.unpack_from("<I", d, sec0 + 40 * i + 20)[0] for i in range(nsec) if struct.unpack_from("<I", d, sec0 + 40 * i + 16)[0])
    if headers_end + 40 > first_raw:
        raise ValueError("no room for another section header")
    end_raw = max(struct.unpack_from("<I", d, sec0 + 40 * i + 20)[0] + struct.unpack_from("<I", d, sec0 + 40 * i + 16)[0] for i in range(nsec))
    tail = b""
    if len(d) != end_raw:
        tail = bytes(d[end_raw:])
        psym, nsym = struct.unpack_from("<II", d, pe + 12)
        # only a COFF symbol table with its string table, then at most the zero padding lld rounds the file up with (less than a file alignment), is
        # carried along; anything else is somebody's data
        used = 18 * nsym + struct.unpack_from("<I", tail, 18 * nsym)[0] if psym == end_raw and nsym != 0 and len(tail) >= 18 * nsym + 4 else -1
        if used < 0 or len(tail) < used or len(tail) - used >= file_align or any(tail[used:]):
            raise ValueError("data follows the last section (%d bytes)" % len(tail))
        del d[end_raw:]
    top_va = max(struct.unpack_from("<I", d, sec0 + 40 * i + 12)[0] + max(struct.unpack_from("<I", d, sec0 + 40 * i + 8)[0], struct.unpack_from("<I", d, sec0 + 40 * i + 16)[0])
                 for i in range(nsec))
    va = align(top_va, sec_align)
    rsrc = build_rsrc(read_ico(ico), va)
    raw_size = align(len(rsrc), file_align)
    raw_off = align(len(d), file_align)
    hdr = b".rsrc\0\0\0" + struct.pack("<IIIIIIHHI", len(rsrc), va, raw_size, raw_off, 0, 0, 0, 0, 0x40000040)
    d[headers_end:headers_end + 40] = hdr
    struct.pack_into("<H", d, pe + 6, nsec + 1)
    d += b"\0" * (raw_off - len(d))
    d += rsrc + b"\0" * (raw_size - len(rsrc))
    if tail:
        struct.pack_into("<I", d, pe + 12, len(d))
        d += tail
    init_at = opt + 8
    struct.pack_into("<I", d, init_at, struct.unpack_from("<I", d, init_at)[0] + raw_size)
    struct.pack_into("<I", d, opt + 56, align(va + len(rsrc), sec_align))
    struct.pack_into("<II", d, dd + 16, va, len(rsrc))
    if struct.unpack_from("<I", d, opt + 64)[0] != 0:
        struct.pack_into("<I", d, opt + 64, checksum(bytes(d), opt + 64))
    return bytes(d)


def icons(exe):
    """The (type, id, size) leaves of the resource directory of a PE file: how the tests and the package scripts read the result back."""
    d = exe
    pe = struct.unpack_from("<I", d, 0x3C)[0]
    nsec, = struct.unpack_from("<H", d, pe + 6)
    optsz, = struct.unpack_from("<H", d, pe + 20)
    opt = pe + 24
    magic, = struct.unpack_from("<H", d, opt)
    dd = opt + (96 if magic == 0x10B else 112)
    rva, size = struct.unpack_from("<II", d, dd + 16)
    if not rva:
        return []
    secs = [struct.unpack_from("<IIII", d, opt + optsz + 40 * i + 8) for i in range(nsec)]

    def off(r):
        for vsz, va, rsz, raw in secs:
            if va <= r < va + max(vsz, rsz):
                return raw + r - va
        raise ValueError("rva outside the sections")

    base = off(rva)
    out = []

    def walk(pos, path):
        _, _, _, _, nnamed, nid = struct.unpack_from("<IIHHHH", d, base + pos)
        for i in range(nnamed + nid):
            name, to = struct.unpack_from("<II", d, base + pos + 16 + 8 * i)
            if to & 0x80000000:
                walk(to & 0x7FFFFFFF, path + [name])
            else:
                data_rva, sz, _, _ = struct.unpack_from("<IIII", d, base + to)
                out.append((path[0], path[1], sz, bytes(d[off(data_rva):off(data_rva) + sz])))

    walk(0, [])
    return out


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    exe_path, ico_path = sys.argv[1:]
    try:
        patched = add_icon(open(exe_path, "rb").read(), open(ico_path, "rb").read())
    except ValueError as e:
        print("pe_icon: %s: %s" % (exe_path, e), file=sys.stderr)
        sys.exit(2)
    open(exe_path, "wb").write(patched)
    print("pe_icon: %s: %d images, %d bytes" % (exe_path, len(read_ico(open(ico_path, "rb").read())), len(patched)))
