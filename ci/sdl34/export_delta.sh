#!/bin/sh
# Exports the SDL 3.4 generation's delta from a container of the Dockerfile.build result: SDL's files in both Windows prefixes and in /usr
# (headers, the x86_64 and i386 libraries, pkg-config and CMake files, the stamp files) plus the files of libxtst-dev (:i386 too), which the
# X11 driver of SDL 3.4 builds against and which the HCA/VP9 image lacks.
#   sh export_delta.sh <image> <out.tar>
set -eu
image=${1:?usage: export_delta.sh <image> <out.tar>}
out=${2:?usage: export_delta.sh <image> <out.tar>}
case $out in /*) ;; *) out=$PWD/$out ;; esac
engine=${P4PC_ENGINE:-podman}
$engine run --rm --network none -v "$(dirname "$out"):/out" "$image" sh -ec '
cd /
{
  for prefix in opt/p4win32 opt/p4win64; do
    echo $prefix/sdl.version; echo $prefix/bin/SDL3.dll; echo $prefix/lib/libSDL3.dll.a
    echo $prefix/lib/cmake/SDL3; echo $prefix/lib/pkgconfig/sdl3.pc; echo $prefix/include/SDL3; echo $prefix/share/licenses/SDL3
  done
  echo usr/include/SDL3
  for triplet in x86_64-linux-gnu i386-linux-gnu; do
    ls -d usr/lib/$triplet/libSDL3.so* usr/lib/$triplet/libSDL3.version usr/lib/$triplet/cmake/SDL3 usr/lib/$triplet/pkgconfig/sdl3.pc
  done
  for package in libxtst-dev:amd64 libxtst-dev:i386 libxtst6:amd64 libxtst6:i386; do dpkg -L $package | while read -r path; do [ -f "$path" ] || [ -L "$path" ] && echo "${path#/}"; done; done
} | sort -u > /tmp/delta.list
tar -cf /out/'"$(basename "$out")"' -T /tmp/delta.list
wc -l /tmp/delta.list
'
