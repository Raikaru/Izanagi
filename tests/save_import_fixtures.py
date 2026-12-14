#!/usr/bin/env python3
"""Build private save-container fixtures and exercise the native import surface.

--source accepts a port-made BASLUS-21782SaveN directory; data remains in the
chosen --out tree. With no source, constructs a checksum-valid synthetic image.
No game bytes are checked in. Existing tools/ps2save is used only as a writer.
"""
import argparse

import os
from pathlib import Path
import shutil
import struct
import subprocess
import sys
import tempfile

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from ps2save import build_card, pack_dir, tod
from cbs_fixture_encoder import encode_cbs


def word(b, off, value):
    struct.pack_into("<I", b, off, value)


def checksum(b):
    h = 0
    for value in b:
        h = (h + (value << (h % 24))) & 0xffffffff
    return h


def ecc(chunk):
    cp, l0, l1 = 0x77, 127, 127
    masks = (0x55, 0x33, 15, 0, 0xaa, 0xcc, 0xf0)
    for i, value in enumerate(chunk):
        for bit, mask in enumerate(masks):
            cp ^= ((value & mask).bit_count() & 1) << bit
        if value.bit_count() & 1:
            l0 ^= ~i
            l1 ^= i
    return bytes((cp, l0 & 127, l1))


def ecc_pcsx2(chunk):
    """PCSX2's CalculateECC: the same bytes, but the second one keeps its bit 7 (it is a u8 there, mymc masks it)."""
    cp, l0, l1 = 0x77, 0x7f, 0x7f
    for i, value in enumerate(chunk):
        for bit, mask in enumerate((0x55, 0x33, 15, 0, 0xaa, 0xcc, 0xf0)):
            cp ^= ((value & mask).bit_count() & 1) << bit
        if value.bit_count() & 1:
            l0 ^= ~i & 0xff
            l1 ^= i
    return bytes((cp, l0 & 0xff, l1))


_ECC_CACHE = {}


def spare(page, mode):
    """The 16 spare bytes a card file can carry after a 512-byte page. Real PCSX2 file cards: the game's writes only store data, so the
    spare bytes stay as the erase left them (FF) or are zero; ECC that was valid for another content (a card converted from a plain
    image, then rewritten) is stale; PCSX2's own ECC routine differs from mymc's in one bit."""
    if mode == "zero":
        return bytes(16)
    if mode == "ff":
        return b"\xff" * 16
    key = (mode, page)
    if key not in _ECC_CACHE:
        if mode == "valid":
            chunks = [ecc(page[i:i + 128]) for i in range(0, 512, 128)]
        elif mode == "pcsx2":
            chunks = [ecc_pcsx2(page[i:i + 128]) for i in range(0, 512, 128)]
        else:       # "stale": the ECC of the page as it was before its last rewrite
            chunks = [ecc(bytes(b ^ 0xff for b in page[i:i + 128])) for i in range(0, 512, 128)]
        _ECC_CACHE[key] = b"".join(chunks) + bytes(4)
    return _ECC_CACHE[key]


def raw_card(image, mode):
    """A plain 512-byte-page image as a raw 528-byte-page PCSX2 card file; in the "ff" cards every page after the last one that holds data
    is an erased one (all FF, spare included), as on a card PCSX2 created."""
    out = bytearray()
    last = max((off for off in range(0, len(image), 512) if any(image[off:off + 512])), default=0)
    for off in range(0, len(image), 512):
        page = image[off:off + 512]
        if mode == "ff" and off > last:
            out += b"\xff" * 528
        else:
            out += page + spare(page, mode)
    return bytes(out)


def psv(folder, files):
    data = bytearray(160 + 60 * len(files))
    data[:4] = b"\0VSP"
    word(data, 56, 44)
    word(data, 60, 2)
    word(data, 100, len(files))
    data[104:120] = tod(1700000000) * 2
    word(data, 120, len(files))
    word(data, 124, 0x8427)
    data[128:128 + len(folder)] = folder.encode()
    for i, (name, blob) in enumerate(files):
        off = 160 + i * 60
        data[off:off + 16] = tod(1700000000) * 2
        word(data, off + 16, len(blob))
        word(data, off + 20, 0x8497)
        data[off + 24:off + 24 + len(name)] = name.encode()
        word(data, off + 56, len(data))
        data.extend(blob)
    return bytes(data)


def xps(folder, files):
    def header(name, size, mode):
        b = bytearray(250)
        struct.pack_into("<H", b, 0, 250)
        b[2:2 + len(name)] = name.encode()
        word(b, 66, size)
        struct.pack_into(">H", b, 78, mode)
        b[82:98] = tod(1700000000) * 2
        return b
    body = header(folder, len(files) + 2, 0x8427)
    for name, blob in files:
        body.extend(header(name, len(blob), 0x8497))
        body.extend(blob)
    return b"\x0d\0\0\0SharkPortSave" + bytes(16) + struct.pack("<I", len(body)) + body + struct.pack("<I", checksum(body))


def generate(root, source=None, max_encoder=None):
    root.mkdir(parents=True, exist_ok=True)
    folder = root / "input" / (source.name if source else "BASLUS-21782Save0")
    folder.mkdir(parents=True)
    if source:
        for p in source.iterdir():
            if p.is_file() and not p.name.startswith("."):
                shutil.copy2(p, folder / p.name)
    else:
        records = struct.pack("<II", 1, 4096) + bytes(range(256)) * 16
        summary = bytes(range(50))
        blob = struct.pack("<I", 1) + summary + struct.pack("<H", sum(summary) & 255) + records + struct.pack("<IIBI", 0x2000, 1, sum(records) & 255, 0xffffffff)
        (folder / folder.name).write_bytes(blob)
        (folder / "icon.sys").write_bytes(b"PS2D" + bytes(960))
        (folder / "icon.ico").write_bytes(bytes(range(256)) * 5)
    # PS2 name fields are fixed-width: a full 32-byte filename has no NUL.
    # Empty files also exercise the card's no-allocation-cluster encoding.
    (folder / ("X" * 32)).write_bytes(b"")
    files = sorted((p.name, p.read_bytes()) for p in folder.iterdir())
    paths = []
    for ext, blob in (("psu", pack_dir(str(folder))), ("psv", psv(folder.name, files)), ("xps", xps(folder.name, files)), ("sps", xps(folder.name, files))):
        p = root / ("fixture." + ext)
        p.write_bytes(blob)
        paths.append(p)
    card = build_card([(folder.name, files)], ecc=False)
    (root / "fixture.ps2").write_bytes(card)
    raw_ecc = bytearray()
    for off in range(0, len(card), 512):
        page = card[off:off + 512]
        raw_ecc.extend(page)
        raw_ecc.extend(b"".join(ecc(page[i:i + 128]) for i in range(0, 512, 128)) + bytes(4))
    (root / "ecc.ps2").write_bytes(raw_ecc)
    paths.extend((root / "fixture.ps2", root / "ecc.ps2", folder.parent, folder))
    # PCSX2 file cards, as the game and the BIOS leave them: other games' saves next to the Persona 4 one, fragmented chains, spare bytes
    # that are zero, erased, stale or PCSX2's own ECC (the importer must not refuse a card for them), and the other card sizes PCSX2 creates.
    others = [("BISLPM-6588%d" % n, [("BISLPM-6588%d" % n, bytes([n + 1]) * (30000 + 977 * n)), ("icon.sys", b"PS2D" + bytes(960)),
                                       ("icon.ico", bytes([n + 9]) * 4000)]) for n in range(4)]
    mixed = others[:2] + [(folder.name, files)] + others[2:]
    for name, saves, mode, extra in (("zero-ecc", [(folder.name, files)], "zero", {}), ("ff-ecc", [(folder.name, files)], "ff", {}),
                                     ("pcsx2-ecc", [(folder.name, files)], "pcsx2", {}), ("stale-ecc", [(folder.name, files)], "stale", {}),
                                     ("mixed-fragmented", mixed, "ff", {"fragment": True}),
                                     ("card16", mixed, "zero", {"clusters": 16384}),
                                     ("card32", mixed, "ff", {"clusters": 32768, "fragment": True}),
                                     ("card64", mixed, None, {"clusters": 65536})):
        image = build_card(saves, ecc=False, **extra)
        (root / (name + ".ps2")).write_bytes(image if mode is None else raw_card(image, mode))
        paths.append(root / (name + ".ps2"))
    # A PCSX2 folder card: the superblock file, other games' folders and per-folder indexes beside the Persona 4 save.
    pcsx2 = root / "pcsx2-folder-card"
    pcsx2.mkdir()
    (pcsx2 / "_pcsx2_superblock").write_bytes(build_card([], ecc=False)[:8192])
    for save_name, save_files in others[:2] + [(folder.name, files)]:
        target = pcsx2 / save_name
        target.mkdir()
        entries = {"$ROOT": {"timeCreated": 1209877040, "timeModified": 1210653982}}
        for number, (file_name, blob) in enumerate(save_files, 1):
            (target / file_name).write_bytes(blob)
            entries[file_name] = {"order": number, "timeCreated": 1209799956, "timeModified": 1210654197}
        # PCSX2's own flow style: no space after the commas between the timestamps
        (target / "_pcsx2_index").write_text("{" + ",".join("%s: {%s}" % (key, ",".join("%s: %d" % item for item in value.items()))
                                                             for key, value in entries.items()) + "}", encoding="utf-8")
    paths.append(pcsx2)
    indexed = root / "indexed" / folder.name
    indexed.mkdir(parents=True)
    for name, blob in files:
        (indexed / name).write_bytes(blob)
    index = '"%ROOT":\n  timeCreated: 1700000000\n  timeModified: 1700000060\n'
    for number, (name, _) in enumerate(files):
        index += f"{name}:\n  order: {number}\n  timeCreated: 1700000000\n  timeModified: 1700000060\n"
    (indexed / "_pcsx2_index").write_text(index, encoding="utf-8")
    (indexed / "_pcsx2_meta").mkdir()
    paths.append(indexed.parent)
    import json
    current = {"$ROOT": {"timeCreated": 1700000000, "timeModified": 1700000060}}
    current.update({name: {"order": number, "timeCreated": 1700000000, "timeModified": 1700000060}
                    for number, (name, _) in enumerate(files)})
    for style in ("block", "flow"):
        indexed_current = root / ("indexed-current-" + style) / folder.name
        indexed_current.mkdir(parents=True)
        for name, blob in files:
            (indexed_current / name).write_bytes(blob)
        text = index.replace("%ROOT", "$ROOT") if style == "block" else json.dumps(current)
        (indexed_current / "_pcsx2_index").write_text(text, encoding="utf-8")
        (indexed_current / "_pcsx2_index.invalid.bak").write_text("private metadata")
        paths.append(indexed_current.parent)
    encode_cbs(folder, root / "fixture.cbs")
    paths.append(root / "fixture.cbs")
    if max_encoder:
        encoder = [str(max_encoder)] if isinstance(max_encoder, (str, os.PathLike)) else list(max_encoder)
        subprocess.run(encoder + ["--encode", str(folder), str(root / "fixture.max")], check=True)
        paths.append(root / "fixture.max")
    return folder, paths


def exercise(driver, root, source=None, max_encoder=None):
    driver = [driver] if isinstance(driver, str) else driver
    if max_encoder is None:
        binary = Path(driver[-1])
        if not binary.name.startswith("save_import_test"):
            raise ValueError("--max-encoder is required with a nonstandard driver name")
        # CTest's ABI cloner rewrites the driver and inserts Wine when needed.
        # Select its same-ABI sibling, not an unbuilt 32-bit encoder target.
        encoder_name = "import_max_test" + binary.name[len("save_import_test"):]
        max_encoder = list(driver[:-1]) + [str(binary.with_name(encoder_name))]
    folder, paths = generate(root, source, max_encoder)
    original = {p.name: p.read_bytes() for p in folder.iterdir()}
    def run(src, dest, success=True, slot=None, says=None):
        cmd = list(driver) + ["--import", str(src), str(dest)] + ([str(slot)] if slot is not None else [])
        result = subprocess.run(cmd, text=True, capture_output=True)
        if (result.returncode == 0) != success or (says and says not in result.stderr):
            raise AssertionError((cmd, result.returncode, result.stdout, result.stderr, says))
        return result.stderr
    for index, src in enumerate(paths):
        dest = root / ("card%d" % index)
        run(src, dest)
        imported = dest / folder.name
        for name, blob in original.items():
            assert (imported / name).read_bytes() == blob, (src, name)
        assert (imported / ".p4save-meta").is_file()
        if src.name.startswith("indexed"):
            assert not any(p.name.startswith("_pcsx2_") for p in imported.iterdir())
            metadata = (imported / ".p4save-meta").read_bytes()
            timezone = 32400 if src.name == "indexed" else 0
            assert metadata[8:16] == tod(1700000000 + timezone)
            assert metadata[16:24] == tod(1700000060 + timezone)
            for offset in range(24, len(metadata), 49):
                assert metadata[offset + 33:offset + 41] == tod(1700000000 + timezone)
                assert metadata[offset + 41:offset + 49] == tod(1700000060 + timezone)
        # Second import must choose an empty slot, never replace the first.
        run(src, dest)
        assert len(list(dest.glob("BASLUS-21782Save*"))) == 2
        run(src, dest, slot=0)
        assert not list(dest.glob(".backup-*")) and not list(dest.glob(".import-*"))
        print(src.name, "roundtrip/collision/explicit replacement PASS")
    multi = root / "multi"
    for slot in range(2):
        name = "BASLUS-21782Save%d" % slot
        target = multi / name
        target.mkdir(parents=True)
        for filename, blob in original.items():
            if filename == folder.name:
                if slot:
                    changed = bytearray(blob)
                    changed[12] = (changed[12] + 1) % 100
                    changed[54] = sum(changed[4:54]) & 255
                    blob = bytes(changed)
                filename = name
            (target / filename).write_bytes(blob)
    destination = root / "collision-card"
    occupied = destination / "BASLUS-21782Save0"
    occupied.mkdir(parents=True)
    (occupied / "marker").write_bytes(b"existing data")
    run(multi, destination)
    assert (occupied / "marker").read_bytes() == b"existing data"
    assert (destination / "BASLUS-21782Save2" / "BASLUS-21782Save2").read_bytes() == original[folder.name]
    assert (destination / "BASLUS-21782Save1" / "BASLUS-21782Save1").read_bytes()[12] == (original[folder.name][12] + 1) % 100
    run(multi, root / "explicit-multi-rejected", success=False, slot=0)
    assert not (root / "explicit-multi-rejected").exists()
    badmulti = root / "bad-multi"
    shutil.copytree(multi, badmulti)
    damaged = badmulti / "BASLUS-21782Save1" / "BASLUS-21782Save1"
    data = bytearray(damaged.read_bytes())
    data[60] ^= 1
    damaged.write_bytes(data)
    # A card holds several saves: the damaged one is skipped and named, the good one next to it still arrives.
    run(badmulti, root / "bad-multi-card", says="skipped 1 damaged save(s), first BASLUS-21782Save1")
    assert (root / "bad-multi-card" / "BASLUS-21782Save0" / "BASLUS-21782Save0").read_bytes() == original[folder.name]
    assert not (root / "bad-multi-card" / "BASLUS-21782Save1").exists()
    only_bad = root / "only-bad"
    shutil.copytree(badmulti / "BASLUS-21782Save1", only_bad / "BASLUS-21782Save1")
    run(only_bad, root / "only-bad-rejected", success=False, says="No usable Persona 4 save on this card")
    assert not (root / "only-bad-rejected").exists()
    # the same on a card image
    pair = []
    for slot in range(2):
        name = "BASLUS-21782Save%d" % slot
        blob = (badmulti / name / name).read_bytes()
        pair.append((name, [(name, blob), ("icon.sys", b"PS2D" + bytes(960)), ("icon.ico", b"\1" * 300)]))
    (root / "good-and-bad.ps2").write_bytes(raw_card(build_card(pair, ecc=False, fragment=True), "ff"))
    run(root / "good-and-bad.ps2", root / "good-and-bad-card", says="skipped 1 damaged save(s)")
    assert (root / "good-and-bad-card" / "BASLUS-21782Save0" / "BASLUS-21782Save0").read_bytes() == original[folder.name]
    (root / "bad-only.ps2").write_bytes(raw_card(build_card(pair[1:], ecc=False), "ff"))
    run(root / "bad-only.ps2", root / "bad-only-card", success=False, says="No usable Persona 4 save on this card")
    file_card = root / "file-slot-card"
    file_card.mkdir()
    (file_card / "BASLUS-21782Save0").write_bytes(b"not a save directory")
    run(root / "fixture.psv", file_card, success=False, slot=0)
    assert (file_card / "BASLUS-21782Save0").read_bytes() == b"not a save directory"
    # A directory link is never a replacement target: backup cleanup must not
    # enumerate its external target. Linux CI always exercises this boundary.
    external = root / "external"
    external.mkdir()
    (external / "marker").write_bytes(b"protected")
    link_card = root / "linked-slot-card"
    link_card.mkdir()
    try:
        (link_card / "BASLUS-21782Save0").symlink_to(external, target_is_directory=True)
    except OSError:
        if os.name != "nt":
            raise
    else:
        run(root / "fixture.psv", link_card, success=False, slot=0)
        assert (external / "marker").read_bytes() == b"protected"
    # All malformed inputs leave their destination untouched.
    for kind in ("psu", "psv", "xps", "cbs"):
        good = (root / ("fixture." + kind)).read_bytes()
        bad = root / ("bad." + kind)
        bad.write_bytes(good[:-1])
        dest = root / ("reject-" + kind)
        run(bad, dest, success=False)
        assert not dest.exists()
    duplicate = psv(folder.name, sorted(original.items()) + [("ICON.SYS", b"collision")])
    (root / "case-alias.psv").write_bytes(duplicate)
    run(root / "case-alias.psv", root / "case-alias-rejected", success=False)
    numeric = psv("BASLUS-21782Save9999999999999", sorted(original.items()))
    (root / "bad-slot.psv").write_bytes(numeric)
    run(root / "bad-slot.psv", root / "bad-slot-rejected", success=False)
    oversized = bytearray((root / "fixture.psu").read_bytes())
    word(oversized, 1540, 0xffffffff)
    (root / "overflow.psu").write_bytes(oversized)
    run(root / "overflow.psu", root / "overflow-rejected", success=False)
    bad = bytearray((root / "fixture.psv").read_bytes())
    bad[128:160] = b"../BASLUS-21782Save0".ljust(32, b"\0")
    (root / "traversal.psv").write_bytes(bad)
    run(root / "traversal.psv", root / "rejected", success=False)
    # Spare-byte ECC is not authoritative (PCSX2 cards leave it unwritten or stale): a flipped ECC bit alone is no reason to refuse a card ...
    bad = bytearray((root / "ecc.ps2").read_bytes())
    bad[512] ^= 1
    (root / "bad-ecc.ps2").write_bytes(bad)
    run(root / "bad-ecc.ps2", root / "ecc-only-card")
    assert (root / "ecc-only-card" / folder.name / folder.name).read_bytes() == original[folder.name]
    # ... but damaged data is: found by the save's own checksum, and the refusal says the page ECC disagrees as well.
    bad = bytearray((root / "ecc.ps2").read_bytes())
    at = bad.index(original[folder.name][:64])
    bad[at + 20] ^= 1
    (root / "bad-data.ps2").write_bytes(bad)
    run(root / "bad-data.ps2", root / "rejected", success=False, says="checksum mismatch (1 page(s) of the card also fail their ECC")
    # a card file cut short, and blank / unformatted ones, are named for what they are
    (root / "short.ps2").write_bytes((root / "ecc.ps2").read_bytes()[:-528])
    run(root / "short.ps2", root / "rejected", success=False, says="does not match the size its header declares")
    for fill in (b"\x00", b"\xff"):
        (root / ("blank%d.ps2" % fill[0])).write_bytes(fill * 8650752)
        run(root / ("blank%d.ps2" % fill[0]), root / "rejected", success=False, says="blank or unformatted")
    (root / "garbage.ps2").write_bytes(bytes(range(256)) * (8650752 // 256))
    run(root / "garbage.ps2", root / "rejected", success=False, says="does not start with a PS2 memory-card header")
    # P4's checksum, not the PS3 signature, rejects corrupted game payload.
    bad = bytearray((root / "fixture.psv").read_bytes())
    offset = struct.unpack_from("<I", bad, 160 + 56)[0]
    bad[offset + 60] ^= 1
    (root / "bad-game.psv").write_bytes(bad)
    run(root / "bad-game.psv", root / "rejected", success=False)
    deep = root.joinpath(*(["extended-path-boundary-0123456789"] * 8))
    deep.mkdir(parents=True)
    shutil.copyfile(root / "fixture.psv", deep / "save.psv")
    run(deep / "save.psv", deep / "card")
    assert (deep / "card" / folder.name / folder.name).read_bytes() == original[folder.name]
    run(str(folder) + "/", root / "trailing-slash-card")
    # Extended-length Windows paths must not retain duplicate separators at the
    # card-root/staging boundary. Exercise fresh, collision and replacement.
    windows_driver = Path(driver[-1]).suffix.lower() == ".exe"
    for index, separator in enumerate(("/", "\\") if windows_driver else ("/",)):
        card = root / ("destination-separator-" + str(index))
        destination = str(card) + separator
        run(str(folder) + separator, destination)
        run(root / "fixture.psv", destination)
        run(root / "fixture.psv", destination, slot=0)
        assert (card / folder.name / folder.name).read_bytes() == original[folder.name]
        assert (card / "BASLUS-21782Save1" / "BASLUS-21782Save1").read_bytes() == original[folder.name]
    if windows_driver:
        result = subprocess.run(driver + ["--path-retry", str(root / "windows-path-retry")],
                                capture_output=True, text=True)
        assert result.returncode == 0, (result.returncode, result.stdout, result.stderr)
        print(result.stderr.strip())
    print("bounds, checksums, path confinement PASS")


def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument("--source", type=Path)
    p.add_argument("--out", type=Path)
    p.add_argument("--driver", nargs="+", help="native executable, or an emulator followed by the executable")
    p.add_argument("--max-encoder", nargs="+", help="encoder command prefix (defaults to the driver's same-ABI sibling)")
    a = p.parse_args()
    if a.out:
        if a.driver:
            exercise(a.driver, a.out, a.source, a.max_encoder)
        else:
            generate(a.out, a.source, a.max_encoder)
    else:
        with tempfile.TemporaryDirectory(prefix="p4save-test-") as tmp:
            if not a.driver:
                p.error("--driver or --out required")
            exercise(a.driver, Path(tmp), a.source, a.max_encoder)
    return 0

if __name__ == "__main__":
    raise SystemExit(main())
