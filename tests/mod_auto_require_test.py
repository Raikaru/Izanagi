"""An enabled mod's requirement on a BUNDLED mod that is not enabled is enabled automatically at load, with the setting the
requirement names written and a notice left on the library's page; a requirement that is not bundled, not installed or too old
is left to admission (which refuses the dependent with its reason)."""
import os
from pathlib import Path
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

    def run_case(self, scenario, expected, enabled="dep.mod"):
        ini = self.root / "fixture.ini"
        ini.write_text(f"[mods]\nenabled={enabled}\n", encoding="utf-8")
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


if __name__ == "__main__":
    unittest.main()
