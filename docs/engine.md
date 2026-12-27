# The shared engine (`engine/`)

`engine/` is a submodule: [PersonaPS2-engine](https://github.com/Raikaru/PersonaPS2-engine), the platform code that Orpheus and Izanagi both use. Its
README explains the layout, the address symbols and the rules for what may go in. This page is about how Izanagi uses it.

A clone needs both submodules: `git submodule update --init`.

## Where a file is

An engine file keeps the path it had here, under `engine/`: `src/platform/ps2_kernel.c` is `engine/src/platform/ps2_kernel.c`. Includes did not change
(`#include "p4pc/guest.h"`), because `engine/include` is on the include path after `include`, and so are the source directories of
both trees (`cmake/sources/050-platform-flags.cmake`, and `engineIncludes` in `zigbuild/core.zig`). Two headers in those directories must not have the same name.

Engine sources name retail functions by symbol. `engine/games/p4/ps2e/game_addrs.h` gives each one its Persona 4 address, so `EN_dpadd` compiles as
`func_0044e0a8` and the rest of the build links against it as before.

## Tools that read sources as text

`tools/engine.py` lists the source and include directories and reads a file with the symbols replaced. A tool that looks for `func_<address>` in the
port's sources must use it (`engine.source_roots`, `engine.include_roots`, `engine.read`); otherwise it misses the engine's natives without an error.
`tools/gen_port.py`, `tools/check_literals.py`, `tools/mipsdiff/sigs.py` and the seam, prototype and call audits do. A test or audit that lists the port's own files
must list `engine/src` and `engine/include` too.

## Changing engine code

1. Commit the change in `engine/`, and add new address symbols to every game's header.
2. Run `sh tests/run.sh` there.
3. Commit the new submodule revision here.

A change that only one game wants belongs in that game: move the file back out of the engine, or split it.
