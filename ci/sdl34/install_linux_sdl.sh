#!/bin/sh
# (ci/sdl34 holds a copy for its Docker build context; tests/sdl_pins_test.py keeps them identical.)
# Installs the pinned SDL3 release (SDL_VER and SDL_SHA of the build_deps.sh beside this script) over the Debian package's files in /usr, for one multiarch triplet:
#
#   sh install_linux_sdl.sh x86_64-linux-gnu | i386-linux-gnu
#
# The CI image's Linux builds (the x64/hostunit/gate scopes and the i386 reference) link /usr/lib/<triplet>/libSDL3.so, and the macOS rewriter census reads
# /usr/include/SDL3 (tools/macos_census_linux.sh). Debian 13 ships SDL 3.2.10; this script puts the release the Windows, Android, macOS and package builds use there,
# built from the same SHA-checked tarball with the same options as ci/win32/build_deps.sh. It replaces the old library files and headers (a version bump must
# not leave libSDL3.so.0.2.10 or a 3.2-only header behind) and installs the headers only once (the x86_64 run: both triplets share /usr/include/SDL3).
# Needs the packages libsdl3-dev (and :i386 for i386) installed: they pull the X11/Wayland/ALSA/PulseAudio/... development files the build reads.
set -eu
triplet=${1:?usage: install_linux_sdl.sh x86_64-linux-gnu|i386-linux-gnu}
here=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
SDL_VER=$(sed -n 's/^SDL_VER=//p' "$here/build_deps.sh")
SDL_SHA=$(sed -n 's/^SDL_SHA=//p' "$here/build_deps.sh")
SDL_URL=https://github.com/libsdl-org/SDL/releases/download/release-$SDL_VER/SDL3-$SDL_VER.tar.gz
dl=${P4PC_DL_CACHE:-/tmp/p4pc-sdl-dl}
work=${P4PC_SDL_WORK:-/tmp/p4pc-sdl-work-$triplet}
libdir=/usr/lib/$triplet
case $triplet in
  x86_64-linux-gnu) flags=; proc=x86_64 ;;
  i386-linux-gnu) flags=-m32; proc=i686 ;;
  *) echo "install_linux_sdl: unsupported triplet $triplet" >&2; exit 1 ;;
esac
mkdir -p "$dl" "$work"
if [ ! -f "$dl/SDL3-$SDL_VER.tar.gz" ]; then
  curl -fsSL --retry 6 --retry-all-errors --retry-delay 10 -o "$dl/SDL3-$SDL_VER.tar.gz.part" "$SDL_URL" && mv "$dl/SDL3-$SDL_VER.tar.gz.part" "$dl/SDL3-$SDL_VER.tar.gz"
fi
echo "$SDL_SHA  $dl/SDL3-$SDL_VER.tar.gz" | sha256sum -c - >/dev/null || { echo "install_linux_sdl: checksum mismatch for SDL3-$SDL_VER.tar.gz" >&2; exit 1; }
rm -rf "$work/src" "$work/stage" && mkdir -p "$work/src" "$work/stage"
tar -xzf "$dl/SDL3-$SDL_VER.tar.gz" -C "$work/src" --strip-components=1
export PKG_CONFIG_LIBDIR=$libdir/pkgconfig:/usr/lib/pkgconfig:/usr/share/pkgconfig
cmake -S "$work/src" -B "$work/build" -G Ninja \
  -DCMAKE_C_COMPILER=clang -DCMAKE_CXX_COMPILER=clang++ ${flags:+-DCMAKE_C_FLAGS="$flags" -DCMAKE_CXX_FLAGS="$flags"} \
  -DCMAKE_SYSTEM_PROCESSOR=$proc -DCMAKE_LIBRARY_ARCHITECTURE=$triplet \
  -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=/usr -DCMAKE_INSTALL_LIBDIR=lib/$triplet \
  -DSDL_SHARED=ON -DSDL_STATIC=OFF -DSDL_TEST_LIBRARY=OFF -DSDL_TESTS=OFF -DSDL_INSTALL_TESTS=OFF -DSDL_DISABLE_INSTALL_DOCS=ON
cmake --build "$work/build"
DESTDIR="$work/stage" cmake --install "$work/build"
stage=$work/stage/usr
test -f "$stage/lib/$triplet/libSDL3.so.0" || { echo "install_linux_sdl: no libSDL3.so.0 was built" >&2; exit 1; }
# the staged result replaces the Debian package's files
rm -f "$libdir"/libSDL3.* "$libdir"/libSDL3_test*   # (Debian also ships libSDL3.a)
rm -rf "$libdir/cmake/SDL3" "$libdir/pkgconfig/sdl3.pc"
mkdir -p "$libdir/cmake" "$libdir/pkgconfig"
cp -a "$stage/lib/$triplet"/libSDL3.so* "$libdir/"
cp -a "$stage/lib/$triplet/cmake/SDL3" "$libdir/cmake/"
cp "$stage/lib/$triplet/pkgconfig/sdl3.pc" "$libdir/pkgconfig/"
if [ "$triplet" = x86_64-linux-gnu ]; then
  rm -rf /usr/include/SDL3
  cp -a "$stage/include/SDL3" /usr/include/SDL3
fi
printf '%s' "$SDL_VER" > "$libdir/libSDL3.version"
ldconfig
rm -rf "$work"
echo "install_linux_sdl: SDL $SDL_VER for $triplet is in $libdir"
