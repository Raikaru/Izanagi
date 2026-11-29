#!/usr/bin/env python3
"""Exercise the same safe-area geometry used by the Android overlay without a device."""
import shutil
import subprocess
import tempfile
import unittest
from pathlib import Path


class PadLayoutTest(unittest.TestCase):
    def test_safe_insets(self):
        javac, java = shutil.which("javac"), shutil.which("java")
        if not javac or not java:
            self.skipTest("JDK unavailable")
        root = Path(__file__).resolve().parent.parent
        with tempfile.TemporaryDirectory() as directory:
            subprocess.run([javac, "-d", directory,
                            str(root / "android/app/src/main/java/org/p4pc/game/PadLayout.java"),
                            str(root / "android/app/src/main/java/org/p4pc/game/PadCustomization.java"),
                            str(root / "tests/PadLayoutTest.java")], check=True)
            subprocess.run([java, "-cp", directory, "org.p4pc.game.PadLayoutTest"], check=True)

    def test_log_bundle(self):
        """The zip of the launcher's "Export logs": its entries, the path-free settings, a cut long log."""
        javac, java = shutil.which("javac"), shutil.which("java")
        if not javac or not java:
            self.skipTest("JDK unavailable")
        root = Path(__file__).resolve().parent.parent
        with tempfile.TemporaryDirectory() as directory:
            subprocess.run([javac, "-d", directory,
                            str(root / "android/app/src/main/java/org/p4pc/game/LogBundle.java"),
                            str(root / "tests/LogBundleTest.java")], check=True)
            subprocess.run([java, "-cp", directory, "org.p4pc.game.LogBundleTest"], check=True)

    def test_mod_import(self):
        """The launcher's mod import and the APK's bundled mods: archive safety, mod lookup, assets copy, p4pc.ini lines."""
        javac, java = shutil.which("javac"), shutil.which("java")
        if not javac or not java:
            self.skipTest("JDK unavailable")
        root = Path(__file__).resolve().parent.parent
        game = root / "android/app/src/main/java/org/p4pc/game"
        with tempfile.TemporaryDirectory() as directory:
            subprocess.run([javac, "-d", directory, str(game / "ModArchive.java"), str(game / "BundledMods.java"),
                            str(game / "ModConfig.java"), str(root / "tests/ModImportTest.java")], check=True)
            subprocess.run([java, "-cp", directory, "org.p4pc.game.ModImportTest"], check=True)

    def test_apk_assets_carry_the_bundled_mods(self):
        """The Android build stages the committed mods/ tree as assets, and the activity hands the unpacked folder to the game."""
        root = Path(__file__).resolve().parent.parent
        script = (root / "tools/android_ci_run.sh").read_text(encoding="utf-8")
        self.assertIn('cp -R "$src/mods/." "$assets/mods/"', script)
        self.assertIn("package-assets", (root / "android/app/build.gradle").read_text(encoding="utf-8"))
        activity = (root / "android/app/src/main/java/org/p4pc/game/P4Activity.java").read_text(encoding="utf-8")
        self.assertIn('nativeSetEnv("P4PC_BUNDLED_MOD_DIR"', activity)
        self.assertLess(activity.index('"P4PC_BUNDLED_MOD_DIR"'), activity.index("final Bundle extras"),
                        "a test launch's own env extras must still be able to replace it")
        manifest = (root / "android/app/src/main/AndroidManifest.xml").read_text(encoding="utf-8")
        self.assertIn(".P4ModsActivity", manifest)
        self.assertTrue(sorted(p.name for p in (root / "mods").iterdir() if (p / "mod.ini").is_file()),
                        "the repository carries mods to ship")


if __name__ == "__main__":
    unittest.main()
