"""An enabled mod's requirement on a BUNDLED mod that is not enabled is enabled automatically at load, with the setting the
requirement names written and a notice left on the library's page; a requirement that is not bundled, not installed or too old
is left to admission (which refuses the dependent with its reason)."""
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile
import unittest

separator = sys.argv.index("--driver-end")
DRIVER = sys.argv[1:separator]
sys.argv = [sys.argv[0], *sys.argv[separator + 1:]]


def mod(root, folder, ident, name, version, extra=""):
    path = root / folder
    path.mkdir(parents=True)
    (path / "mod.ini").write_text(f"[mod]\nid={ident}\nname={name}\nversion={version}\napi=1.6\npriority=0\norder=0\n{extra}",
                                  encoding="utf-8")


LIB_SETTINGS = "[setting riders]\nkind=toggle\ndefault=off\nlabel=RIDERS\nhelp=x\napply=restart\n"
REQUIRE = "[require lib.base]\nversion=1.0\nsetting.riders=on\n"


class AutoRequire(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="p4-auto-require-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        (self.root / "mods").mkdir()

    def run_case(self, scenario, expected, enabled="dep.mod", ini_text=None):
        ini = self.root / "fixture.ini"
        ini.write_text(ini_text if ini_text is not None else f"[mods]\nenabled={enabled}\n", encoding="utf-8")
        env = dict(os.environ, P4PC_CONFIG=str(ini), P4PC_MODS="0", P4PC_PACKS="0", P4PC_INPUT="script",
                   P4PC_BUNDLED_MOD_DIR=str(self.root / "bundled"))
        env.pop("P4PC_MOD_DIR", None)
        result = subprocess.run([*DRIVER, str(self.root), scenario, expected], env=env, capture_output=True, text=True,
                                check=False)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        return ini

    def test_hard_mode_player_without_the_library_gets_it(self):
        mod(self.root / "bundled", "lib", "lib.base", "Library", "1.0.0", LIB_SETTINGS)
        mod(self.root / "bundled", "dep", "dep.mod", "Dependent", "1.0.0", REQUIRE)
        ini = self.run_case("missing-library", "dep.mod,lib.base")
        self.assertRegex(ini.read_text(encoding="utf-8"), r"enabled\s*=\s*dep\.mod,lib\.base")  # persisted
        self.assertIn("riders = on", (self.root / "mod-settings" / "lib.base.ini").read_text(encoding="ascii"))

    def test_already_enabled_library_is_left_alone(self):
        mod(self.root / "bundled", "lib", "lib.base", "Library", "1.0.0", LIB_SETTINGS)
        mod(self.root / "bundled", "dep", "dep.mod", "Dependent", "1.0.0", REQUIRE)
        self.run_case("already-enabled", "same", enabled="lib.base,dep.mod")

    def test_player_copy_is_not_auto_enabled(self):
        mod(self.root / "bundled", "dep", "dep.mod", "Dependent", "1.0.0", REQUIRE)
        mod(self.root / "mods", "lib", "lib.base", "Library", "1.0.0", LIB_SETTINGS)
        self.run_case("player-copy", "same")

    def test_missing_library_is_left_to_admission(self):
        mod(self.root / "bundled", "dep", "dep.mod", "Dependent", "1.0.0", REQUIRE)
        self.run_case("not-installed", "same")

    def test_too_old_library_is_left_to_admission(self):
        mod(self.root / "bundled", "lib", "lib.base", "Library", "0.9.0", LIB_SETTINGS)
        mod(self.root / "bundled", "dep", "dep.mod", "Dependent", "1.0.0", REQUIRE)
        self.run_case("too-old", "same")

    # The Yu weapon classes moved from Physical Split and FES Weapons into Wild Card Arsenal (mods_config.c `moved`).
    def moved_mods(self, split="on", extra=""):
        for folder, ident, name, version in (("split", "p4pc.physsplit", "Physical Split", "1.1.0"),
                                             ("fes", "p4pc.fes-weapons", "FES Weapons", "1.0.0"),
                                             ("arsenal", "p4pc.yu-arsenal", "Wild Card Arsenal", "1.0.0")):
            if not (self.root / "bundled" / folder).exists():
                mod(self.root / "bundled", folder, ident, name, version)
        (self.root / "mod-settings").mkdir(exist_ok=True)
        if split is not None:
            (self.root / "mod-settings" / "p4pc.physsplit.ini").write_text(f"split = {split}\n{extra}", encoding="ascii")

    def test_moved_physical_split_player_gets_the_arsenal_once(self):
        self.moved_mods()
        ini = self.run_case("moved-split", "p4pc.physsplit,p4pc.yu-arsenal", enabled="p4pc.physsplit")
        self.assertRegex(ini.read_text(encoding="utf-8"), r"migrated\s*=\s*yu-arsenal")
        # the player turns the arsenal off: the move does not run again
        ini.write_text(ini.read_text(encoding="utf-8").replace("p4pc.physsplit,p4pc.yu-arsenal", "p4pc.physsplit"), encoding="utf-8")
        self.run_case("moved-once", "same", ini_text=ini.read_text(encoding="utf-8"))

    def test_moved_fes_weapons_player_gets_the_arsenal(self):
        self.moved_mods(split=None)
        self.run_case("moved-fes", "p4pc.fes-weapons,p4pc.yu-arsenal", enabled="p4pc.fes-weapons")

    def test_moved_setting_turned_off_or_split_off_is_not_moved(self):
        self.moved_mods(extra="yu-classes = off\n")
        self.run_case("moved-off", "same", enabled="p4pc.physsplit")
        self.moved_mods(split="off")
        self.run_case("moved-split-off", "same", enabled="p4pc.physsplit")

    def test_moved_default_on_counts_as_on(self):
        self.moved_mods(extra="yu-classes = on\n")
        self.run_case("moved-explicit", "p4pc.physsplit,p4pc.yu-arsenal", enabled="p4pc.physsplit")

    def test_moved_arsenal_already_enabled_or_not_bundled_is_left_alone(self):
        self.moved_mods()
        self.run_case("moved-listed", "same", enabled="p4pc.physsplit,p4pc.yu-arsenal")
        shutil.rmtree(self.root / "bundled" / "arsenal")
        self.run_case("moved-absent", "same", enabled="p4pc.physsplit")

    def test_first_start_without_mods_stamps_so_a_later_player_is_not_moved(self):
        self.moved_mods()
        ini = self.run_case("stamp", "unused", enabled="")
        self.assertRegex(ini.read_text(encoding="utf-8"), r"migrated\s*=\s*yu-arsenal")
        later = ini.read_text(encoding="utf-8").replace("enabled=", "enabled=p4pc.physsplit")
        self.run_case("moved-later", "same", ini_text=later)


if __name__ == "__main__":
    unittest.main()
