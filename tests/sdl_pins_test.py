#!/usr/bin/env python3
"""One SDL3 release everywhere: every script and notice that names the SDL version or its tarball checksum agrees with ci/win32/build_deps.sh.

The pins used to live in nine places (2026-12-09: all of them said 3.2.10, Debian's package version, and moving them was a hunt). This test fails when
one is moved without the others, and when a recipe copy that Docker's build context needs (ci/hcavp9, ci/sdl34) differs from ci/win32/build_deps.sh.
"""
import re
import sys
from pathlib import Path

root = Path(sys.argv[1]) if len(sys.argv) > 1 else Path(__file__).resolve().parents[1]
failures = []


def text(rel):
    return (root / rel).read_text(encoding="utf-8")


def pin(rel, name):
    match = re.search(r"^%s=(\S+)$" % name, text(rel), re.M)
    if not match:
        failures.append("%s has no %s=" % (rel, name))
    return match.group(1) if match else None


version = pin("ci/win32/build_deps.sh", "SDL_VER")
sha = pin("ci/win32/build_deps.sh", "SDL_SHA")
if not version or not re.fullmatch(r"3\.\d+\.\d+", version) or not sha or not re.fullmatch(r"[0-9a-f]{64}", sha):
    failures.append("ci/win32/build_deps.sh: SDL_VER=%r SDL_SHA=%r are not a release and a sha256" % (version, sha))

for rel in ("ci/hcavp9/build_deps.sh", "ci/macos/build_deps.sh", "ci/android/build_deps.sh", "ci/sdl34/build_deps.sh"):
    for name, want in (("SDL_VER", version), ("SDL_SHA", sha)):
        if pin(rel, name) != want:
            failures.append("%s: %s differs from ci/win32/build_deps.sh (%s)" % (rel, name, want))
for rel in ("ci/hcavp9/build_deps.sh", "ci/sdl34/build_deps.sh"):
    if text(rel) != text("ci/win32/build_deps.sh"):
        failures.append("%s is not a copy of ci/win32/build_deps.sh (Docker's build context needs the copy; they must stay identical)" % rel)
if text("ci/sdl34/install_linux_sdl.sh") != text("ci/win32/install_linux_sdl.sh"):
    failures.append("ci/sdl34/install_linux_sdl.sh is not a copy of ci/win32/install_linux_sdl.sh")
for rel in ("ci/hcavp9/ffmpeg-7.1.1-hca-window-alignment.patch", "ci/sdl34/ffmpeg-7.1.1-hca-window-alignment.patch"):
    if text(rel) != text("ci/ffmpeg-7.1.1-hca-window-alignment.patch"):
        failures.append("%s differs from ci/ffmpeg-7.1.1-hca-window-alignment.patch" % rel)

tarball = "SDL3-%s.tar.gz" % version
for rel, needles in {
    "ci/android/build_phone_sdl.sh": (tarball, sha),
    "tools/appimage_build.sh": ("release-%s/%s" % (version, tarball), sha),
    "tools/android_ci_run.sh": (tarball,),
    "packaging/NOTICES_android.txt": ("SDL %s:" % version,),
    "THIRD_PARTY.md": ("| SDL %s |" % version,),
    "docs/platform/windows.md": ("SDL3 %s" % version,),
    "docs/platform/macos.md": ("**SDL3 %s**" % version,),
}.items():
    body = text(rel)
    for needle in needles:
        if needle not in body:
            failures.append("%s does not name %s" % (rel, needle))
    for old in re.findall(r"SDL3?-(3\.\d+\.\d+)\.tar\.gz", body):
        if old != version:
            failures.append("%s names SDL3-%s.tar.gz, not %s" % (rel, old, version))

if failures:
    print("\n".join(failures))
    sys.exit(1)
print("SDL %s (%s...) in every pin" % (version, sha[:12]))
