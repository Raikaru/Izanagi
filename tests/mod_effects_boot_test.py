"""[resource-effect] admission through the real boot handler: synthetic packages (an EPL written here in the layout
src/platform/models/p4model_effect.h describes, and synthetic RMDs/PACs in a developer tree standing in for the disc).
No retail bytes.

    python tests/mod_effects_boot_test.py [emulator...] <mod_effects_boot> --driver-end [unittest arguments]
"""
import os
import pathlib
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import models_fixture  # noqa: E402

separator = sys.argv.index("--driver-end")
DRIVER = sys.argv[1:separator]
sys.argv = [sys.argv[0], *sys.argv[separator + 1:]]
KEY = "DATA/MODEL/WEAPON/WP004.RMD"
SOURCE = "DATA/MODEL/WEAPON/WP900.RMD"
MANIFEST = "[mod]\nid={id}\nname=Effect fixture\nversion=1.0\napi=1.{minor}\npriority=0\norder=0\n"
_HEADER = (HERE / ".." / "include" / "p4pc" / "packages.h").read_text(encoding="utf-8")
MINOR = int(re.search(r"P4_PACKAGE_API_MINOR (\d+)", _HEADER).group(1))


def epl(texture0=8, texture1=0, life=22):
    """Two spiral emitters: root 0x90, two 0xC0 nodes, two 0x130 sources; node 0 has two colour keys, node 1 three."""
    b = bytearray(0x470)
    struct.pack_into("<I", b, 0x80, 2)
    struct.pack_into("<I", b, 0x88, 0x90)
    keys = [(0xFF0A50D6, 0xFF0A0E6E), (0xFF0032E0, 0xFF0A0E14, 0xFF0018F6)]
    for i in range(2):
        node, source = 0x90 + 0xC0 * i, 0x210 + 0x130 * i
        struct.pack_into("<II", b, node + 0x84, 1, 8)
        struct.pack_into("<I", b, node + 0x90, source)
        b[node + 0x9C:node + 0x9C + 8] = b"P-SPIRL\0"
        struct.pack_into("<10I", b, source, 0xD2, 1, 0, 3, 0x2C, 0xF4, 0, 4, 0x120, 4)
        params = source + 0x2C
        struct.pack_into("<I", b, params + 0x24, 1)
        struct.pack_into("<I", b, params + 0xB8, life)
        b[params + 0x2C] = len(keys[i]) - 2          # colour mode: 0 = two keys, 1 = three
        for k, value in enumerate(keys[i]):
            struct.pack_into("<I", b, params + (0x30, 0x34, 0x38, 0x40)[k], value)
        if len(keys[i]) == 3:
            struct.pack_into("<f", b, params + 0x3C, 0.5)  # the middle key's time fraction, not a colour
        struct.pack_into("<I", b, source + 0x120, texture1 if i else texture0)
    return bytes(b)


def chunk(block, first=20, last=20):
    """An effect chunk: 12-byte header, 20-byte record, 2 skipped bytes, the EPL."""
    return (struct.pack("<III", 0xF0F000E0, len(block) + 20, 0x40000000) +
            struct.pack("<HHIIII", first, last, len(block), 2, 0, 0) + b"\0\0" + block)


def rmd_with(*blocks):
    return struct.pack("<III", 0xF0F000F0, 2, 0x40000000) + b"\x0b\0" + b"".join(chunk(b) for b in blocks) + \
        struct.pack("<III", 0x16, 4, 0x40000000) + b"\0" * 4


def pack(name, payload):
    """A flat pack of one member: 252-byte name, u32 size, payload."""
    return name.encode().ljust(252, b"\0") + struct.pack("<I", len(payload)) + payload


class EffectBoot(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="p4 effect boot ")
        self.addCleanup(self.temporary.cleanup)
        self.root = pathlib.Path(self.temporary.name)
        self.packages = self.root / "packages"
        self.packages.mkdir()
        developer = self.root / "developer" / "DATA" / "MODEL"
        (developer / "WEAPON").mkdir(parents=True)
        (developer / "PACK").mkdir()
        (developer / "WEAPON" / "WP004.RMD").write_bytes(models_fixture.static_weapon()[0])
        (developer / "WEAPON" / "WP900.RMD").write_bytes(rmd_with(epl(8, 0), epl(5, 2)))
        (developer / "PACK" / "EM00A.PAC").write_bytes(pack("em00A.RMD", rmd_with(epl(8, 0))))
        self.env = dict(os.environ, P4PC_OVERRIDE_DIR=str(self.root / "developer"))
        self.env.pop("P4PC_ISO", None)

    def package(self, ident, lines, block=None, minor=None, section=True, file="effects/flame.epl", extra=""):
        minor = MINOR if minor is None else minor
        folder = self.packages / ident
        shutil.rmtree(folder, ignore_errors=True)  # a test may declare the same package twice
        (folder / "effects").mkdir(parents=True)
        (folder / "effects" / "flame.epl").write_bytes(block if block is not None else epl())
        manifest = MANIFEST.format(id=ident, minor=minor)
        if section:
            manifest += "requires=manifest.resource-effect@1\n"
            manifest += f"[resource-effect {ident}:flame]\nschema=1\nrevision=1\n" + "\n".join(lines) + "\n"
            manifest += extra
        (folder / "mod.ini").write_text(manifest, encoding="ascii")

    def run_driver(self, mode, enabled, key=KEY):
        run = subprocess.run([*DRIVER, mode, str(self.packages), enabled, key], capture_output=True, text=True,
                             env=self.env, timeout=300)
        self.assertEqual(run.returncode, 0, run.stderr)
        return run.stdout, run.stderr

    def skipped(self, lines, *fragments, **package):
        """A declaration that cannot be applied drops only that effect: the package still publishes (nothing else refused it),
        no effect is in the table and the log names the reason."""
        self.package("boot.a", lines, **package)
        out, err = self.run_driver("refused", "boot.a")
        self.assertIn("publish 0", out)
        self.assertIn("active 0", out)
        self.assertIn("effect none", out)
        self.assertIn("warning boot.a: resource-effect boot.a:flame", err)
        self.assertIn(": skipped, the rest of the mod loads", err)
        self.assertIn("warnings 1", out)
        for fragment in fragments:
            self.assertIn(fragment, err)

    def test_empty_table_is_inactive(self):
        self.package("boot.a", [], section=False)
        out, _err = self.run_driver("empty", "boot.a")
        self.assertIn("publish 0", out)
        self.assertIn("active 0", out)
        self.assertIn("effect none", out)

    def test_file_effect_publishes(self):
        self.package("boot.a", [f"replaces={KEY}", "helper=101", "file=effects/flame.epl"])
        out, err = self.run_driver("valid", "boot.a")
        self.assertIn("active 1", out)
        self.assertIn(f"effect {KEY} boot.a:flame boot.a 1136 first 101 last 101 flags 0 "
                      "node0 D6500A 6E0E0A tex 8 life 22 node1 tex 0", out)
        self.assertIn(f"on {KEY} helper 101", err)
        self.assertIn("warnings 0", out)

    def test_disc_source_block_with_patches(self):
        self.package("boot.a", [f"replaces={KEY}", "helper=100", f"source=disc:{SOURCE}", "block=1",
                                "node0.colors=D67808,6E0E0A", "node0.texture=3", "node0.life=30", "node0.size=50", "node1.texture=4"])
        out, err = self.run_driver("valid", "boot.a")
        # block 1 of the source is the second chunk (textures 5 and 2); node 0 is patched, node 1 only its texture
        self.assertIn(f"effect {KEY} boot.a:flame boot.a 1136 first 100 last 100 flags 0 "
                      "node0 D67808 6E0E0A tex 3 life 30 node1 tex 4", out)

    def test_disc_source_from_a_pack_member(self):
        self.package("boot.a", [f"replaces={KEY}", "helper=101", "source=disc:DATA/MODEL/PACK/EM00A.PAC#EM00A.RMD"])
        out, err = self.run_driver("valid", "boot.a")
        self.assertIn("active 1", out, err)
        self.assertIn("DATA/MODEL/PACK/EM00A.PAC#em00A.RMD", err)

    def test_later_package_wins_and_is_reported(self):
        self.package("boot.a", [f"replaces={KEY}", "helper=101", "file=effects/flame.epl"])
        self.package("boot.b", [f"replaces={KEY}", "helper=100", "file=effects/flame.epl"], block=epl(1, 2))
        out, err = self.run_driver("override", "boot.a,boot.b")
        self.assertIn(f"effect {KEY} boot.b:flame boot.b 1136 first 100 last 100 flags 0 node0 D6500A 6E0E0A tex 1 "
                      "life 22 node1 tex 2", out)
        self.assertIn("from provider boot.b overrides boot.a:flame", err)

    def test_missing_target_skipped(self):
        self.skipped(["replaces=DATA/MODEL/WEAPON/WP999.RMD", "helper=101", "file=effects/flame.epl"],
                     "DATA/MODEL/WEAPON/WP999.RMD: not on the disc")

    def test_missing_source_member_skipped(self):
        self.skipped([f"replaces={KEY}", "helper=101", "source=disc:DATA/MODEL/PACK/EM00A.PAC#nothere.RMD"],
                     "the pack has no member nothere.RMD")

    def test_missing_block_number_skipped(self):
        self.skipped([f"replaces={KEY}", "helper=101", f"source=disc:{SOURCE}", "block=2"],
                     "no effect block with that block= number")

    def test_source_must_be_disc(self):
        self.skipped([f"replaces={KEY}", "helper=101", "source=http://x"], "source must be disc:")

    def test_needs_exactly_one_source(self):
        self.skipped([f"replaces={KEY}", "helper=101"], "exactly one of source=disc:")
        self.skipped([f"replaces={KEY}", "helper=101", "file=effects/flame.epl", f"source=disc:{SOURCE}"],
                     "exactly one of source=disc:")

    def test_helper_range_skipped(self):
        self.skipped([f"replaces={KEY}", "helper=4096", "file=effects/flame.epl"], "helper=0..4095")
        self.skipped([f"replaces={KEY}", "file=effects/flame.epl"], "helper=0..4095")

    def test_helper_zero_is_the_model_matrix(self):
        self.package("boot.a", [f"replaces={KEY}", "helper=0", "file=effects/flame.epl"])
        out, err = self.run_driver("valid", "boot.a")
        self.assertIn("first 0 last 0", out, err)

    def test_helper_range(self):
        self.package("boot.a", [f"replaces={KEY}", "helper=101..105", "file=effects/flame.epl"])
        out, err = self.run_driver("valid", "boot.a")
        self.assertIn("first 101 last 105", out, err)
        self.assertIn(f"on {KEY} helper 101..105", err)
        self.skipped([f"replaces={KEY}", "helper=105..101", "file=effects/flame.epl"], "helper=0..4095")
        self.skipped([f"replaces={KEY}", "helper=100..108", "file=effects/flame.epl"], "helper=0..4095")
        self.skipped([f"replaces={KEY}", "helper=1..", "file=effects/flame.epl"], "helper=0..4095")

    def test_placement_knobs_publish(self):
        self.package("boot.a", [f"replaces={KEY}", "helper=0", "file=effects/flame.epl", "node0.local=true", "node0.offset=0,24,-2.5",
                                "node0.axis=y", "node0.blend=add", "node0.alpha=200", "node0.speed=30", "node0.height=85",
                                "node0.radius=120", "node1.local=false", "node1.axis=-y", "node1.blend=alpha"])
        out, err = self.run_driver("valid", "boot.a")
        self.assertIn("active 1", out, err)

    def test_unknown_field_and_scope_skipped(self):
        self.skipped([f"replaces={KEY}", "helper=101", "file=effects/flame.epl", "speed=3"], "unknown declaration field")
        self.skipped([f"replaces={KEY}", "helper=101", "file=effects/flame.epl", "scope=slot"], "scope, when given, is model")

    def test_invalid_epl_skipped(self):
        self.skipped([f"replaces={KEY}", "helper=101", "file=effects/flame.epl"], "texture index 22 is out of range",
                     block=epl(22, 0))
        self.skipped([f"replaces={KEY}", "helper=101", "file=effects/flame.epl"], "must be", block=b"\0" * 64)

    def test_bad_patches_skipped(self):
        base = [f"replaces={KEY}", "helper=101", "file=effects/flame.epl"]
        self.skipped(base + ["node0.colors=ZZZZZZ"], "one to four RRGGBB")
        self.skipped(base + ["node0.texture=22"], "texture index from 0 to 21")
        self.skipped(base + ["node0.life=0"], "1 to 240 frames")
        self.skipped(base + ["node0.size=5"], "10 to 400 percent")
        self.skipped(base + ["node0.rate=9"], "1 to 8 particles per frame")
        self.skipped(base + ["node0.local=maybe"], "nodeN.local is true")
        self.skipped(base + ["node0.offset=1,2"], "x,y,z in centimetres")
        self.skipped(base + ["node0.offset=1,2,300"], "each axis is -200 to 200")
        self.skipped(base + ["node0.axis=z"], "nodeN.axis is y or -y")
        self.skipped(base + ["node0.blend=mul"], "nodeN.blend is alpha or add")
        self.skipped(base + ["node0.alpha=256"], "nodeN.alpha is 0 to 255")
        self.skipped(base + ["node0.speed=401"], "percents from 0 to 400")
        self.skipped(base + ["node0.duration=0"], "endless or 1 to 3600 frames")
        self.skipped(base + ["node0.duration=3601"], "endless or 1 to 3600 frames")
        self.skipped(base + ["node2.life=5"], "names a node the effect does not have")
        self.skipped(base + ["node0.colors=010203,040506,070809"], "node has 2 colour keys")
        self.skipped(base + ["node0.shape=1"], "unknown declaration field")

    GOOD = f"[resource-effect boot.a:good]\nschema=1\nrevision=1\nreplaces={KEY}\nhelper=101\nfile=effects/flame.epl\n"

    def test_bad_effect_drops_only_itself(self):
        """The bad declaration comes first and a good one after it in the same package: the good one is published, with
        its own patches, and the log names the bad one."""
        self.package("boot.a", [f"replaces={KEY}", "helper=101", "file=effects/flame.epl", "node0.life=0"],
                     extra=self.GOOD + "node0.texture=3\n")
        out, err = self.run_driver("valid", "boot.a")
        self.assertIn("publish 0", out)
        self.assertIn("active 1", out)
        self.assertIn(f"effect {KEY} boot.a:good boot.a 1136 first 101 last 101 flags 0 node0 D6500A 6E0E0A tex 3 life 22 node1 tex 0", out)
        self.assertIn("warnings 1", out)
        self.assertIn("warning 0 resource-effect boot.a:flame: nodeN.life is a particle lifetime of 1 to 240 frames: skipped, the rest of the mod loads", out)
        self.assertIn("warning boot.a: resource-effect boot.a:flame: nodeN.life is a particle lifetime of 1 to 240 frames: skipped, the rest of the mod loads", err)

    def test_bad_effect_after_a_good_one_leaves_it_alone(self):
        self.package("boot.a", [f"replaces={KEY}", "helper=101", "file=effects/flame.epl"],
                     extra="[resource-effect boot.a:bad]\nschema=1\nrevision=1\nreplaces=DATA/MODEL/WEAPON/WP999.RMD\nhelper=101\n"
                           "file=effects/flame.epl\n")
        out, err = self.run_driver("valid", "boot.a")
        self.assertIn("publish 0", out)
        self.assertIn("active 1", out)
        self.assertIn(f"effect {KEY} boot.a:flame boot.a 1136 first 101 last 101", out)
        self.assertIn("warnings 1", out)
        self.assertIn("warning 0 resource-effect boot.a:bad (effects/flame.epl)", out)
        self.assertIn("warning boot.a: resource-effect boot.a:bad (effects/flame.epl): DATA/MODEL/WEAPON/WP999.RMD: not on the disc: skipped, the rest of the mod loads", err)

    def test_old_api_can_use_effect_capability(self):
        self.package("boot.a", [f"replaces={KEY}", "helper=101", "file=effects/flame.epl"], minor=1)
        out, err = self.run_driver("valid", "boot.a")
        self.assertIn("active 1", out, err)


if __name__ == "__main__":
    unittest.main()
