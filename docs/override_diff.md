# Override differential testing

`tools/mipsdiff/ovdiff` compares a compiled native implementation with the
corresponding retail instructions interpreted on the same guest memory. It
uses POSIX process and signal facilities and is not built on Windows or macOS.
It requires the executable from your own USA disc; no game data is included in the
repository. Keep the executable and any resulting captures outside the checkout.

The harness generates deterministic test cases, runs each side from the same
initial state and compares results and guest-memory writes. It can use native
implementations for callees or interpret them as well. Invalid inputs,
unsupported instructions and missing callees are not evidence of equivalence.
Floating-point differences require special care: a tolerance match alone is not
proof that the underlying arithmetic is identical.

After building the tool, its command line accepts a retail executable and a
function address, a list of addresses or `all`. For example:

```sh
ovdiff -n 40 -o out.tsv /path/to/SLUS_217.82 all
```

Use `-c N -v` to replay a case with diagnostics. `P4_TRACE=1` enables the
interpreter's instruction trace. The `ovdiff_subset` CTest uses the checked-in
subset when its game input is available; without the required game data it skips.
Consult `tools/mipsdiff/` for signatures, supported instructions and harness
options. The comparison complements, but does not replace, integration tests or
real gameplay.

## VU0 sums

VU0 arithmetic differs from ordinary host floating-point arithmetic. Preserve the
original operation order and use the port's VU0 helpers where required; see
[porting](porting.md) for the guest arithmetic model. A passing generated case
covers only the inputs and effects actually compared.

## Started engine (`-X`, `X:`, `%engine`)

A bare harness has zeroed engine globals, so code that reads module records, the engine's free lists, the vector and matrix
providers or the error module either cannot be compared or, as an unstarted engine hides, reports nothing. `ovdiff -X` (or a list
file marking functions `X:<addr>`, or `%engine`, which also runs every function of the file a second time this way) first starts
the retail engine in the child, from the loaded image, on the interpreter (`tools/mipsdiff/engine.c`): `RwEngineInit` with the
engine's memory slots served by a boot allocator (zeroed memory in a heap of its own, `0x01A00000..0x01BF0000`; the resource
arena is 512 KiB instead of the game's 8 MiB), `RwEngineOpen`, `RwEngineStart`. Only the sky driver's hardware entries stay
unrun (device open `0x003fe700`, device start `0x003ff5b0`, `0x0040d110`): they answer TRUE. Every module record, free list and
provider the start-up builds is then retail's own. Each case starts from that state (the dirty-page tracker restores it).

In this mode the retail side interprets everything, callees included (`-F`), so a callee the native replaces is compared through
its effects; memcpy, memset, sinf and cosf (the interpreter's soft libm differs from the PCSX2-exact one) stay the port's on
both sides. The harness's stand-in free list and the engine-slot natives are not installed: the real free list serves both sides
(a function that reaches an error path now also meets the real error module). A function needs a quarter of its cases valid.
`P4_ENGINE_TRACE=1` prints the boot's call tree, `P4_CALL_TRACE=1` with `-v` the calls of a case. The mode is 64-bit only
(the i386 build patches the device handle's data words with host functions: the start would run the GL device); its targets are
skipped there.

`ovdiff --probe` with `P4_PROBE_NOBOOT=1` skips the engine start: the call runs on the image as loaded (zeroed engine memory), which is how a
program's first start is observed (`--poke` puts words in first). A scenario may pre-poke engine words (`S:memopen`: the memory module's
words, the list of lists and the descriptors' list overwritten with zeros or random words before the first open) and may contain stores by the
program's own code between calls (`S:freeblock`: a list's entry written after it was released); both sides apply them at the same step.
A function that calls callbacks the program stores in data (the plugin registry's constructors, destructors, copies, stream, size, always and rights callbacks, a free list's
`ForAllUsed` callback) is compared against host callbacks both sides share (`ov_cb5_body`, tools/mipsdiff/engine.c: five-, four-, three- and two-argument functions that log every argument and
return an argument, -5, or skip or write on the stream they are given: `S:registry`, `S:freelist`); in a cold start such a native (the registry's `InitObject`, whose callbacks are the engine
modules' own open functions) stays retail (`g_hyb_retail`): a native reaches a callback through the port's table, which holds the port's translation of the callee, not the retail code the
interpreter runs. `P4_SCEN_ERRSTEP=1` also compares the error module's two words after every step of a scenario (the first step that reports a different error).
