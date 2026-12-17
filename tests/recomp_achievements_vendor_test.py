#!/usr/bin/env python3
"""The vendored Recomp Achievements library (third_party/rl_achievements, docs/platform/recomp_achievements.md): the files are byte-identical to the pinned upstream commit
except the one recorded local change, and the licences travel with every package.

Checks, without a network: the sha256 of every vendored file against upstream commit 89f4c47bbf52bdb0e786273b970b51e8d3a5c075 (rl_achievements.c with its `Izanagi patch`
insertions removed), the licence texts, the REUSE annotations, THIRD_PARTY.md and third_party/README.md, every package notice, and every packager's copy of the three licence files;
and that the port builds the library against its own rcheevos (RL_ACH_WITH_RA is defined nowhere, no second rcheevos copy is vendored)."""
import hashlib
import re
import sys
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
VENDOR = ROOT / "third_party/rl_achievements"
UPSTREAM_COMMIT = "89f4c47bbf52bdb0e786273b970b51e8d3a5c075"

# sha256 of the upstream files at UPSTREAM_COMMIT (sdk/... and the repository's LICENSE).
PINNED = {
    "include/rl_achievements.h": "e6a4149e5c2311091d680572d5f9e4d9fe7cd8eeb3c0e89923448245bf3b3d03",
    "include/rl_retroachievements.h": "653980f1244afe9bd23658260a95fc50b546519725d7a48d2ea1b0da1e3afa29",
    "src/rl_achievements.c": "b52818265b1bafa06e75fd54928b149fe1a56142f3a4643b93b7bd13787f29a6",
    "src/rl_internal.h": "b3756d6433253fb96583deef688923b596020c6abcb105d8f92558ebfd2e14af",
    "src/rl_ra.c": "bb2b32e67781b33c25ae486a7f13576e9b9d58c6fb8be2c8323b4380204a7d92",
    "cjson/cJSON.c": "607e756460fa0de37d20a7a9181f2de29c97bfb7ce5a0e6c2f548243836cd852",
    "cjson/cJSON.h": "25b0145150d500498e4d209cec69c18c42cf818bffcc54690be3b895a2a16dee",
    "cjson/LICENSE": "a36dda207c36db5818729c54e7ad4e8b0c6fba847491ba64f372c1a2037b6d5c",
    "LICENSE": "944f29dc9f176e144627e37b0dea875fc6fd7e35bb419fa6422909b5acdd8b2d",
}

PATCH_BLOCK_1 = '''/* Izanagi patch (third_party/README.md): the read function's contract is "0 bytes for an address the console doesn't have", and on_event already reports a rule disabled for it,
 * but nothing asked rcheevos to check the addresses a list reads: rc_runtime ignores a short read (the value is 0), so a rule on such an address could fire from nothing. */
static int address_exists(uint32_t address) {
  uint8_t byte;
  return g.read && g.read(address, &byte, 1, g.read_ud) != 0;
}

'''
PATCH_BLOCK_2 = '''  /* Izanagi patch: switch off (and report as broken) every rule or leaderboard that reads an address the console doesn't have. */
  if (g.read) rc_runtime_validate_addresses(&g.runtime, on_event, address_exists);
'''

PATCH_BLOCK_3 = '''/* Izanagi patch: SDL3 only. SDL2's SDL_AndroidGet* names do not exist in SDL3, and the port's generator refuses an undefined name (even a weak one) that has no placement. */
#  define SDL_AndroidGetJNIEnv SDL_GetAndroidJNIEnv
#  define SDL_AndroidGetActivity SDL_GetAndroidActivity
'''

LICENSE_COPIES = ("cJSON-MIT.txt", "rcheevos-MIT.txt", "RecompAchievements-License-1.0.txt")


def sha(data):
    return hashlib.sha256(data).hexdigest()


class VendorTest(unittest.TestCase):
    def test_files_match_the_pinned_upstream(self):
        for rel, want in PINNED.items():
            data = (VENDOR / rel).read_bytes()
            if rel == "src/rl_achievements.c":
                text = data.decode("utf-8")
                self.assertEqual(text.count("Izanagi patch"), 3, "the local changes are recorded in exactly three places")
                self.assertIn(PATCH_BLOCK_1, text)
                self.assertIn(PATCH_BLOCK_2, text)
                self.assertIn(PATCH_BLOCK_3, text)
                data = text.replace(PATCH_BLOCK_1, "").replace(PATCH_BLOCK_2, "").replace(PATCH_BLOCK_3, "").encode("utf-8")
            with self.subTest(file=rel):
                self.assertNotIn(b"\r", data, "LF line endings (.gitattributes)")
                self.assertEqual(sha(data), want, f"{rel} differs from upstream {UPSTREAM_COMMIT} outside the recorded patch")

    def test_nothing_else_is_vendored(self):
        have = sorted(str(p.relative_to(VENDOR)).replace("\\", "/") for p in VENDOR.rglob("*") if p.is_file())
        self.assertEqual(have, sorted(PINNED), "third_party/rl_achievements holds exactly the files recorded here (a new file needs a licence review)")

    def test_licence_texts(self):
        text = (VENDOR / "LICENSE").read_text(encoding="utf-8")
        self.assertIn("Recomp Achievements License, version 1.0", text)
        self.assertIn("Free for every game", text)
        self.assertEqual((ROOT / "third_party/licenses/RecompAchievements-License-1.0.txt").read_bytes(), (VENDOR / "LICENSE").read_bytes())
        self.assertEqual((ROOT / "LICENSES/LicenseRef-RecompAchievements-1.0.txt").read_bytes(), (VENDOR / "LICENSE").read_bytes())
        self.assertEqual((ROOT / "third_party/licenses/cJSON-MIT.txt").read_bytes(), (VENDOR / "cjson/LICENSE").read_bytes())
        self.assertIn("Permission is hereby granted", (ROOT / "third_party/licenses/rcheevos-MIT.txt").read_text(encoding="utf-8"))

    def test_records(self):
        reuse = (ROOT / "REUSE.toml").read_text(encoding="utf-8")
        self.assertIn('"third_party/rl_achievements/**"', reuse)
        self.assertIn("LicenseRef-RecompAchievements-1.0", reuse)
        self.assertIn('"third_party/rl_achievements/cjson/**"', reuse)
        for name in ("THIRD_PARTY.md", "third_party/README.md"):
            text = (ROOT / name).read_text(encoding="utf-8")
            with self.subTest(file=name):
                self.assertIn("third_party/rl_achievements/", text)
                self.assertIn("Recomp Achievements License 1.0", text)
                self.assertIn("cJSON", text)
        readme = (ROOT / "third_party/README.md").read_text(encoding="utf-8")
        self.assertIn(UPSTREAM_COMMIT, readme)
        self.assertIn("Izanagi patch", readme)

    def test_package_notices_and_copies(self):
        for notice in sorted((ROOT / "packaging").glob("NOTICES_*.txt")):
            text = notice.read_text(encoding="utf-8")
            with self.subTest(notice=notice.name):
                for name in LICENSE_COPIES:
                    self.assertIn("licenses/" + name, text)
                self.assertIn("Powered by RetroAchievements (retroachievements.org)", text)
        copy_all = re.compile(r"^cp [^\n]*third_party/licenses/\*\.txt[^\n]*$", re.MULTILINE)
        for script in ("package_win.sh", "package_win.sh", "package_linux.sh", "package_linux.sh", "package_macos.sh", "android_ci_run.sh"):
            text = (ROOT / "tools" / script).read_text(encoding="utf-8")
            with self.subTest(script=script):
                if copy_all.search(text):
                    continue
                for name in LICENSE_COPIES:
                    self.assertIn("third_party/licenses/" + name, text, f"{script} must ship licenses/{name}")

    def test_built_against_our_rcheevos(self):
        cmake = (ROOT / "cmake/sources/191-retroachievements.cmake").read_text(encoding="utf-8")
        self.assertIn("third_party/rl_achievements/src/rl_achievements.c", cmake)
        self.assertIn("third_party/rl_achievements/src/rl_ra.c", cmake)
        self.assertNotIn("RL_ACH_WITH_RA", "\n".join(line for line in cmake.splitlines() if not line.lstrip().startswith("#")))
        for path in ROOT.joinpath("zigbuild").rglob("*.zig"):
            self.assertNotIn("RL_ACH_WITH_RA", path.read_text(encoding="utf-8"), path.name)
        self.assertFalse((VENDOR / "third_party").exists(), "the library's own rcheevos copy must not be vendored: the port's runs it")
        listing = ROOT / "tools/public_export/public_paths.txt"
        if not listing.is_file():
            return  # the public tree does not carry the export tooling: the classification is checked where it lives
        public = listing.read_text(encoding="utf-8").splitlines()
        for path in ("docs/platform/recomp_achievements.md", "tests/rl_ach_test.c", "tests/recomp_achievements_vendor_test.py"):
            self.assertIn(path, public, f"{path} must be classified for the public export")


if __name__ == "__main__":
    unittest.main()
