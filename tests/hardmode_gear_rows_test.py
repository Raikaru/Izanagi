"""p4pc.hardmode's CHARACTER GEAR items (data/chargear.xml) through the actual CPU table builder over synthetic ITEM rows.

Every piece derives from a plain anchor item; the builder resolves the derive, the weapon-family icon anchor, the equip
mask, the accessory's granted skill and the strings. This never opens an installed game or admits native tables:
the element rows (action, offensive-effect, status-rider) are not part of it (tests/mod_hardmode_gear_test.py checks them).

    hardmode_gear_rows_test.py <driver...> --driver-end        (driver: game_table_builder_test)
"""
import os
from pathlib import Path
import re
import struct
import subprocess
import sys
import tempfile

from game_elements_inputs_test import input_disc

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools" / "mods"))
import hardmode_gear_gen as gen  # noqa: E402

FAMILY = {1: 1, 2: 2, 3: 4, 4: 8, 6: 16, 7: 32, 8: 64}
SLOT = {"weapon": 0, "armor": 1, "accessory": 2}
ALL_CHARACTERS = 0x1FE0


def item_bank():
    bank = bytearray(struct.pack("<4I", 1536, 0, 0, 0) + bytes(1536 * 68))
    for item, (slug, who, slot, tier, anchor, aname, aatk, aprice, how, param, name, text) in gen.NAMES.items():
        offset = 16 + anchor * 68
        kind = SLOT[slot]
        flags = FAMILY[who] if slot == "weapon" else 0
        struct.pack_into("<IIHH", bank, offset, kind, flags, aatk or 1, 90)
        struct.pack_into("<H", bank, offset + 0x28, 17 + anchor % 7)       # the anchor's own property word
        struct.pack_into("<II", bank, offset + 0x30, 1 << (who + 4) if slot == "weapon" else ALL_CHARACTERS, aprice)
        struct.pack_into("<II", bank, offset + 0x3C, 0x50000 + anchor, 0x50000)   # the anchor's sell gates
    return bytes(bank)


def catalogue():
    lines = []
    for item, (slug, who, slot, tier, anchor, aname, aatk, aprice, how, param, name, text) in gen.NAMES.items():
        mask = gen.MASK[who]   # every piece, weapons included, names its owner as the only user
        price = round(aprice * gen.PRICE_PCT / 100) * 100
        attack = round(aatk * gen.ATK_PCT) if slot == "weapon" else 0
        word = param if how == "word" else 0
        granted = param if how == "skill" else 0
        gate = gen.GATES[slug][0] << 8 | gen.GATES[slug][1] if slug in gen.GATES else 0
        lines.append(f"{item} {anchor} {SLOT[slot]} {mask:x} {price} {attack} {word} {granted} {gate:x} {name}\n")
    return "".join(lines)


def main():
    separator = sys.argv.index("--driver-end")
    driver = sys.argv[1:separator]
    if not driver:
        raise SystemExit("supply native driver before --driver-end")
    assert subprocess.run([sys.executable, str(ROOT / "tools" / "mods" / "hardmode_gear_gen.py"), "--check"]).returncode == 0
    shipped = (ROOT / "mods" / "p4pc.hardmode" / "data" / "chargear.xml").read_text(encoding="utf-8")
    # Items and strings only: the element tables' rows are another consumer's.
    items = "\n".join(line for line in shipped.splitlines()
                      if re.match(r"<(item|string|p4-tables|/p4-tables)", line))
    assert items.count("<item ") == len(gen.NAMES)
    with tempfile.TemporaryDirectory(prefix="p4-gear-rows-") as temporary:
        root = Path(temporary)
        image = root / "fixture.iso"
        image.write_bytes(input_disc(effective_ai=True, item=item_bank()))
        (root / "gear.xml").write_text(items + "\n", encoding="ascii")
        (root / "catalog.txt").write_text(catalogue(), encoding="ascii")
        environment = dict(os.environ, P4PC_ISO=str(image), P4PC_MODS="0", P4PC_PACKS="0", P4PC_INPUT="script")
        environment.pop("P4PC_OVERRIDE_DIR", None)
        result = subprocess.run([*driver, "--gear", str(root / "gear.xml"), str(root / "catalog.txt")], env=environment,
                                capture_output=True, text=True, timeout=60, check=False)
        if result.returncode:
            raise AssertionError(f"exit {result.returncode}\n{result.stdout}\n{result.stderr}")
    print("hardmode_gear_rows: 27 derived rows through the synthetic CPU builder; no game witness")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
