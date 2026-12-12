"""[resource-animation] admission through the real boot handler: synthetic hosts and donors in a developer tree standing in for the disc
(tests/mod_anim_boot_test.c writes them), the real retarget, its content-hash cache and the frozen kit table.

    python tests/mod_anim_boot_test.py [emulator...] <mod_anim_boot_test> --driver-end [unittest arguments]
"""
import os
import pathlib
import re
import subprocess
import sys
import tempfile
import unittest

HERE = pathlib.Path(__file__).resolve().parent
separator = sys.argv.index("--driver-end")
DRIVER = sys.argv[1:separator]
sys.argv = [sys.argv[0], *sys.argv[separator + 1:]]
_HEADER = (HERE / ".." / "include" / "p4pc" / "packages.h").read_text(encoding="utf-8")
MINOR = int(re.search(r"P4_PACKAGE_API_MINOR (\d+)", _HEADER).group(1))
MANIFEST = "[mod]\nid={id}\nname=Kit fixture\nversion=1.0\napi=1.{minor}\npriority=0\norder=0\nrequires=manifest.resource-animation@1\n"
SECTION = """[resource-animation {id}:{name}]
schema=1
revision=1
unit={unit}
host=disc:DATA/MODEL/PACK/BC001.PAC#bc001.RMD
donor=disc:DATA/MODEL/PACK/BC004.PAC#bc004.RMD
donor.row=4
items={items}
"""


class KitBoot(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="p4 kit boot ")
        self.addCleanup(self.temporary.cleanup)
        self.root = pathlib.Path(self.temporary.name)
        self.packages = self.root / "packages"
        self.packages.mkdir()
        developer = self.root / "developer"
        developer.mkdir()
        subprocess.run([*DRIVER, "fixture", str(developer)], check=True, capture_output=True, timeout=120)
        self.env = dict(os.environ, P4PC_OVERRIDE_DIR=str(developer), P4PC_MODEL_CACHE=str(self.root / "cache"))
        self.env.pop("P4PC_ISO", None)
        self.env.pop("P4PC_GOLDEN", None)

    def package(self, ident, section=None, extra=""):
        folder = self.packages / ident
        folder.mkdir(parents=True, exist_ok=True)
        text = MANIFEST.format(id=ident, minor=MINOR)
        text += SECTION.format(id=ident, name="fans", unit=1, items="77-111,150") if section is None else section
        (folder / "mod.ini").write_text(text + extra, encoding="ascii")

    def run_driver(self, enabled, unit=1, item=80, probe=None):
        run = subprocess.run([*DRIVER, "boot", str(self.packages), enabled, str(unit), str(item), *([probe] if probe else [])],
                             capture_output=True, text=True,
                             env=self.env, timeout=300)
        self.assertEqual(run.returncode, 0, run.stderr)
        return run.stdout, run.stderr

    def test_no_declaration_leaves_the_table_inactive(self):
        self.package("kit.a", section="")
        out, _err = self.run_driver("kit.a")
        self.assertIn("publish 0", out)
        self.assertIn("on 0", out)
        self.assertIn("kit none", out)

    def test_valid_declaration_publishes_its_kit_for_its_items(self):
        self.package("kit.a")
        for item in (77, 80, 111, 150):
            out, err = self.run_driver("kit.a", item=item)
            self.assertIn("on 1", out)
            self.assertIn("kit 1 %d kit.a:fans animations 1 row 1" % item, out)
        self.assertIn("kit.a:fans: the disc's animations for unit 1 (1 slot animations, items 77-111", err)

    def test_other_items_and_units_have_no_kit(self):
        self.package("kit.a")
        for unit, item in ((1, 76), (1, 112), (1, 149), (2, 80)):
            out, _err = self.run_driver("kit.a", unit=unit, item=item)
            self.assertIn("on 1", out)
            self.assertIn("kit none", out)

    def test_second_start_uses_the_cache(self):
        self.package("kit.a")
        _out, first = self.run_driver("kit.a")
        self.assertIn("cooked", first)
        out, err = self.run_driver("kit.a")
        self.assertIn("cached cook", err)
        self.assertIn("kit 1 80 kit.a:fans animations 1", out)

    def test_later_package_wins_an_overlap(self):
        self.package("kit.a")
        self.package("kit.b", section=SECTION.format(id="kit.b", name="fans", unit=1, items="80-90"))
        out, _err = self.run_driver("kit.a,kit.b", item=85)
        self.assertIn("kit 1 85 kit.b:fans", out)
        out, _err = self.run_driver("kit.a,kit.b", item=100)
        self.assertIn("kit 1 100 kit.a:fans", out)

    def test_missing_golden_donor_is_skipped_not_refused(self):
        self.package("kit.a", section=SECTION.format(id="kit.a", name="fans", unit=1, items="77") + """[resource-animation kit.a:claws]
schema=1
revision=1
unit=1
host=disc:DATA/MODEL/PACK/BC001.PAC#bc001.RMD
donor=golden:model/pack/bc008_c12.pac#bc008_c12.AMD
donor.row=8
donor.reference=golden:model/pack/bc001.pac#bc001.AMD
grip=disc:DATA/MODEL/PACK/BC004.PAC#bc004.RMD
items=217-255
""")
        out, err = self.run_driver("kit.a", item=230)
        self.assertIn("publish 0", out)
        self.assertIn("kit none", out)
        self.assertIn("kit.a:claws: unavailable (no Golden install is configured (golden.install))", err)
        out, _err = self.run_driver("kit.a", item=77)
        self.assertIn("kit 1 77 kit.a:fans", out)

    def test_missing_disc_donor_is_skipped_not_refused(self):
        self.package("kit.a", section=SECTION.format(id="kit.a", name="fans", unit=1, items="77").replace("BC004", "BC099"))
        out, err = self.run_driver("kit.a", item=77)
        self.assertIn("publish 0", out)
        self.assertIn("kit none", out)
        self.assertIn("BC099.PAC is not on the disc", err)

    def test_probe_answers_for_data_luau_before_the_kits_cook(self):
        """p4.data.kit(key): a declaration whose inputs exist is available; a missing disc donor or an unconfigured Golden donor is not."""
        golden = """[resource-animation kit.a:claws]
schema=1
revision=1
unit=1
host=disc:DATA/MODEL/PACK/BC001.PAC#bc001.RMD
donor=golden:model/pack/bc008_c12.pac#bc008_c12.AMD
donor.row=8
donor.reference=golden:model/pack/bc001.pac#bc001.AMD
grip=disc:DATA/MODEL/PACK/BC004.PAC#bc004.RMD
items=217-255
"""
        missing = SECTION.format(id="kit.a", name="gone", unit=1, items="150").replace("BC004", "BC099")
        self.package("kit.a", section=SECTION.format(id="kit.a", name="fans", unit=1, items="77") + golden + missing)
        out, err = self.run_driver("kit.a", item=77, probe="kit.a:fans,kit.a:claws,kit.a:gone,kit.a:nothing")
        self.assertIn("probe kit.a:fans 1", out)
        self.assertIn("probe kit.a:claws 0", out)
        self.assertIn("probe kit.a:gone 0", out)
        self.assertIn("probe kit.a:nothing 0", out)
        self.assertIn("kit 1 77 kit.a:fans", out)  # the cook is unchanged by having been probed

    def refused(self, section, *fragments):
        self.package("kit.a", section=section)
        out, err = self.run_driver("kit.a")
        self.assertIn("publish -1", out)
        for fragment in fragments:
            self.assertIn(fragment, err)

    def test_malformed_declarations_are_refused(self):
        base = SECTION.format(id="kit.a", name="fans", unit=1, items="77-111")
        self.refused(base.replace("schema=1", "schema=2"), "requires schema=1")
        self.refused(base.replace("revision=1\n", ""), "requires schema=1")
        self.refused(base.replace("items=77-111", "items=111-77"), "items (N, A-B")
        self.refused(base.replace("unit=1", "unit=99"), "unit (1-10)")
        self.refused(base + "frobnicate=1\n", "unknown declaration field")
        self.refused(base.replace("donor=disc:", "donor=file:"), "must be disc:")

    def test_golden_donor_needs_its_reference_and_grip(self):
        base = SECTION.format(id="kit.a", name="claws", unit=1, items="217-255").replace(
            "donor=disc:DATA/MODEL/PACK/BC004.PAC#bc004.RMD", "donor=golden:model/pack/bc008_c12.pac#bc008_c12.AMD")
        self.refused(base, "golden: donor requires donor.reference")
        base_disc = SECTION.format(id="kit.a", name="fans", unit=1, items="77") + "donor.reference=golden:x.pac#x.AMD\n"
        self.refused(base_disc, "donor.reference belongs to a golden: donor")

    def test_the_when_gate_is_a_restart_toggle_only(self):
        self.refused(SECTION.format(id="kit.a", name="fans", unit=1, items="77") + "when=nonexistent\n")


if __name__ == "__main__":
    unittest.main()
