#!/bin/sh
# Installs the pinned Zig (cmake/zig/pin.cmake: the nightly version and the SHA-256 of each official archive) into <dir>, so <dir>/zig
# is the compiler CMake takes with -DP4_ZIG=<dir>/zig (or P4_ZIG in the environment). Used by ci/macos/build_deps.sh; any Linux,
# macOS or Windows (MSYS/Git Bash) host can run it directly. ci/Dockerfile and ci/android/Dockerfile install the same archive inline.
#
#   sh ci/zig/fetch_zig.sh <dir> [host]       host: x86_64-linux, aarch64-linux, x86_64-macos, aarch64-macos, x86_64-windows
#   sh ci/zig/fetch_zig.sh --print-version    prints the pinned version (for install paths such as <prefix>/zig-<version>)
#
# An existing <dir> whose zig reports the pinned version is reused as is. Any other existing <dir> is never touched: the script
# fails, so pick an unused directory (a version-named one keeps older installs usable). The archive is unpacked beside <dir> and
# renamed into place only once it is complete and reports the pinned version, so an interrupted run leaves no <dir> behind.
# The archive is cached in $P4PC_DL_CACHE when set (ziglang.org/builds drops old nightlies: a cached archive outlives that; it is
# checked against the pinned SHA-256 on every use). Sources, in order (ci/zig/sources.txt, cmake/zig/pin.cmake): our own release asset
# (P4_ZIG_URL_OWN), the community mirrors (P4_ZIG_URL_MIRRORS, P4_ZIG_URL_MORE_MIRRORS), ziglang.org (P4_ZIG_URL_BASE); a source that fails or whose bytes differ from the pinned SHA-256 is
# skipped for the next one, and the run fails only when none is left. Environment: P4_ZIG_URL_BASES (the whole list, space separated),
# P4PC_ZIG_CURL_RETRY / P4PC_ZIG_CURL_RETRY_DELAY (per source, default 3 / 5 s), P4PC_ZIG_CURL_PROTO (default =https). An unknown host fails.
# Needs: curl, tar and xz (unzip on Windows), and sha256sum or shasum.
set -eu
root=$(CDPATH= cd -- "$(dirname -- "$0")/../.." && pwd)
pin="$root/cmake/zig/pin.cmake"
sources="$root/ci/zig/sources.txt"
value() { sed -n "s/^set($1 *\"\\([^\"]*\\)\")\$/\\1/p" "$pin"; }
source_value() { sed -n "s/^set($1 *\"\\([^\"]*\\)\")\$/\\1/p" "$sources" 2>/dev/null || :; }
version=$(value P4_ZIG_VERSION)
[ -n "$version" ] || { echo "fetch_zig: no P4_ZIG_VERSION in $pin" >&2; exit 1; }
url_base=$(value P4_ZIG_URL_BASE)
[ -n "$url_base" ] || { echo "fetch_zig: no P4_ZIG_URL_BASE in $pin" >&2; exit 1; }
if [ "${1:-}" = --print-version ]; then
  printf '%s\n' "$version"
  exit 0
fi
dir=${1:?usage: fetch_zig.sh <dir> [host] | fetch_zig.sh --print-version}

host=${2:-}
if [ -z "$host" ]; then
  case $(uname -m) in
    x86_64|amd64) arch=x86_64 ;;
    aarch64|arm64) arch=aarch64 ;;
    *) echo "fetch_zig: unsupported host architecture $(uname -m)" >&2; exit 1 ;;
  esac
  case $(uname -s) in
    Linux) os=linux ;;
    Darwin) os=macos ;;
    MINGW*|MSYS*|CYGWIN*) os=windows ;;
    *) echo "fetch_zig: unsupported host system $(uname -s)" >&2; exit 1 ;;
  esac
  host=$arch-$os
fi
sha=$(value "P4_ZIG_SHA256_$host")
[ -n "$sha" ] || { echo "fetch_zig: no pinned archive for host $host in $pin" >&2; exit 1; }
case $host in
  *-windows) ext=zip; exe=zig.exe ;;
  *) ext=tar.xz; exe=zig ;;
esac
# The official name, "+" included (zig-x86_64-linux-0.18.0-dev.935+ead8f5a7a.tar.xz); the archive's top directory has the same name.
name=zig-$host-$version
url=$url_base/$name.$ext

if [ -x "$dir/$exe" ] && [ "$("$dir/$exe" version 2>/dev/null)" = "$version" ]; then
  echo "fetch_zig: Zig $version already in $dir"
  exit 0
fi
if [ -e "$dir" ] || [ -L "$dir" ]; then
  echo "fetch_zig: $dir exists and is not Zig $version; it is left untouched. Choose an unused install directory" >&2
  exit 1
fi

parent=$(dirname -- "$dir")
mkdir -p "$parent"
stage=
tmp_dl=
cleanup() {
  [ -z "$stage" ] || rm -rf "$stage"
  [ -z "$tmp_dl" ] || rm -rf "$tmp_dl"
}
trap cleanup EXIT
trap 'exit 1' HUP INT TERM

if [ -n "${P4PC_DL_CACHE:-}" ]; then
  dl=$P4PC_DL_CACHE
  mkdir -p "$dl"
else
  tmp_dl=$(mktemp -d)
  dl=$tmp_dl
fi
archive="$dl/$name.$ext"
sha_of() {
  if command -v sha256sum >/dev/null 2>&1; then
    sha256sum "$1" | cut -d' ' -f1
  else
    shasum -a 256 "$1" | cut -d' ' -f1
  fi
}
# a cached archive is used only when it matches the pin; a damaged one is dropped and fetched again
if [ -f "$archive" ] && [ "$(sha_of "$archive")" != "$sha" ]; then
  echo "fetch_zig: cached $archive does not match the pinned SHA-256; fetching it again" >&2
  rm -f "$archive"
fi
if [ ! -f "$archive" ]; then
  # Our own release asset first (P4_ZIG_URL_OWN), then each community mirror (P4_ZIG_URL_MIRRORS), ziglang.org last (it deleted this
  # nightly); P4_ZIG_URL_BASES (space separated) replaces that whole list. A source that fails or serves bytes with another SHA-256
  # is skipped for the next: the pin decides, so no source is trusted.
  bases=${P4_ZIG_URL_BASES:-"$(source_value P4_ZIG_URL_OWN) $(value P4_ZIG_URL_MIRRORS) $(source_value P4_ZIG_URL_MORE_MIRRORS) $url_base"}
  retry=${P4PC_ZIG_CURL_RETRY:-3}
  fetched=0
  for base in $bases; do
    try=$base/$name.$ext
    if curl -fsSL --proto "${P4PC_ZIG_CURL_PROTO:-=https}" --retry "$retry" --retry-all-errors --retry-delay "${P4PC_ZIG_CURL_RETRY_DELAY:-5}" -o "$archive.part" "$try"; then
      got=$(sha_of "$archive.part")
      if [ "$got" = "$sha" ]; then
        fetched=1
        url=$try
        break
      fi
      echo "fetch_zig: $try has SHA-256 $got, pinned $sha" >&2
    else
      echo "fetch_zig: $try failed" >&2
    fi
    rm -f "$archive.part"
  done
  [ "$fetched" = 1 ] || { echo "fetch_zig: no source has $name.$ext with the pinned SHA-256" >&2; exit 1; }
  mv "$archive.part" "$archive"
  echo "fetch_zig: $url"
fi

stage=$(mktemp -d "$parent/.fetch_zig.XXXXXX")
if [ "$ext" = zip ]; then
  unzip -q "$archive" -d "$stage"
else
  tar -xJf "$archive" -C "$stage"
fi
[ -d "$stage/$name" ] || { echo "fetch_zig: $archive has no top directory $name" >&2; exit 1; }
got_version=$("$stage/$name/$exe" version) || { echo "fetch_zig: the unpacked $exe does not run on this host" >&2; exit 1; }
[ "$got_version" = "$version" ] || { echo "fetch_zig: the unpacked $exe reports '$got_version', not $version" >&2; exit 1; }
if [ -e "$dir" ] || [ -L "$dir" ]; then
  echo "fetch_zig: $dir appeared during the install; it is left untouched" >&2
  exit 1
fi
mv "$stage/$name" "$dir"
echo "fetch_zig: Zig $version for $host is in $dir"
