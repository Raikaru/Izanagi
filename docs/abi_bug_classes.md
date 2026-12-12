# The recurring bug classes of a MIPS-to-host port, and the checkers that find them

A decomp written for MIPS meets a host that is not MIPS. On MIPS an integer or pointer argument is a register of one file (`a0..`), a float one of another (`f12..`), a `u64` is one
register, a struct argument goes by pointer, a `void` function leaves `$v0` as it likes and a call with fewer arguments than the callee takes finds the caller's registers still in
place. On the i386 host every argument is a stack word in declaration order, a struct returned by value pops a hidden pointer, a `u64` is two words, the result is `eax` or `st(0)`, and
nothing is left in place. On the 64-bit hosts the arguments are registers again, but a guest address (a `u32` of the PS2's memory) and a host pointer are different numbers. Every crash
that came out of this was one instance of a class below. Each class has a checker that lists every instance on the whole mirror, so a fix is a sweep and not a hunt.

## The machinery

```
tools/abi/abi_game.py      the game's constants the tools need ($gp, the code and data ranges: read from tools/gen_port.py, or $ABI_PROFILE; the function starts: the decomp's
                           config/symbol_addrs.txt, --functions, --starts)
tools/abi/retail_sigs.py   the calling-convention shape of every retail function from the executable's instructions (a table of addresses and numbers; it is derived, not committed):
                           integer / float arguments read before written, pointer and 64-bit use, result class and where it comes from, how many callers read it, callback or not
tools/abi/abi_facts.py     clang's AST of every translation unit of the mirror and the port (needs `pip install clang==19.1.7` and libclang; $ABI_CLANG_PY names the directory that holds
                           the package): every function declaration and definition with its parameter and result kinds, every call (callee, arguments after implicit conversion, result
                           used), table initialisers, statics
tools/abi/abi_lib.py       loading, the stack-word model of an i386 call, and the retail call-site reader (`RetailCalls`: what the instructions do with a0..a7 and f12.. at each jal)
tools/abi/audit_*.py       one audit per class, below
tools/abi/check_abi.py     the cheap checks that need neither clang nor the executable (ledger config/abi_ledger.tsv)
tools/port64/seam_calls.py       the host-pointer / guest-word seam of the port's own sources (ledger config/seam_ledger.tsv)
tools/port64/check_alias_rows.py linker aliases against the rows of their targets (ledger config/alias_row_ledger.tsv)
tools/mips2c_ee.py         the translator's own audits: `RESULT CLASS MISMATCH`, pass-through parameters
```

Run the deep audits from a built tree. The decomp mirror is generated at build time (`ninja p4_mirror` of a configured tree is enough for the facts; configure with
`-DCMAKE_EXPORT_COMPILE_COMMANDS=ON` and `-DP4_PORT64=OFF`, the i386 reference mirror). The retail executable is a runtime input, never committed:

```
python3 tools/abi/abi_facts.py --build <build> --out <build>/abi --all -j 3             # clang's AST of the mirror and the port
python3 tools/abi/retail_sigs.py --elf SLUS_217.82 --out <build>/abi/retail_sigs.tsv    # the retail shapes
python3 tools/abi/audit_callview.py --abi <build>/abi                                    # calls against definitions: ORDER WIDTH FEWER RET SRET RETW KNRF
python3 tools/abi/audit_fnptr.py    --abi <build>/abi                                    # table slots against the functions the tables hold
python3 tools/abi/audit_results.py  --abi <build>/abi                                    # void definitions retail returns from
python3 tools/abi/audit_defs.py     --abi <build>/abi                                    # definitions against the retail register classes
python3 tools/abi/audit_externs.py  --abi <build>/abi                                    # translated callers (mips2c_ee output) against the definitions they reach
python3 tools/abi/audit_statics.py  --abi <build>/abi --elf SLUS_217.82                  # statics beside the retail address that overrides use
python3 tools/abi/audit_datafn.py   --mirror <build>/gen/decomp [--tables <build>/gen/..._tables.c]   # data-typed symbols that are retail functions (no clang needed)
python3 tools/abi/check_abi.py --mirror <build>/gen/decomp --sigs <build>/abi/retail_sigs.tsv
python3 tools/port64/seam_calls.py collect-all --ninja <64-bit build>/build.ninja --out-dir <out> && python3 tools/port64/seam_calls.py check --abi <64-bit build>/gen/obj64/abi.json --calls-list <out>/calls.list --report
python3 tools/port64/check_alias_rows.py --tables <64-bit build>/gen/p4pc_tables64.c --abi <64-bit build>/gen/obj64/abi.json
python3 tools/check_literals.py --elf SLUS_217.82 --summary                                 # retail-address literals of src/, include/ and overrides/ against config/retail_literals.tsv (report-only)
python3 tools/audit_literals.py propose --elf SLUS_217.82                                    # the evidence for each: does the retail function an override replaces form this address?
```

Every audit prints one line per instance (`--tsv` writes them) and exits 1 when it found something the build should refuse (`check_*`) or 0 as a report (`audit_*`). The facts and
the retail table are the inputs, so a rerun after a fix costs seconds.

## The classes

| # | class | what goes wrong on the host | tool |
|---|---|---|---|
| 1 | `void` functions and callbacks that retail returns from | a caller or a table slot reads `eax`/`st(0)` of a function the C defines `void`: garbage | `audit_results`, `audit_callview` RET, `audit_fnptr` |
| 2 | float / pointer argument order | `f(float, ptr)` and `f(ptr, float)` are the same call on MIPS (two register files), different stack words on i386 | `audit_callview` ORDER, `audit_fnptr`, `audit_defs` |
| 3 | `u64` parameters read as two stack slots | a `u64` is one register on MIPS; callers that pass an `int` leave the second word to chance | `audit_callview` WIDTH, `audit_defs` WIDE |
| 4 | result-class mismatches | a float getter that returns the pointer in `$v0`, an integer read where retail leaves `$f0`: `eax` against `st(0)` | all calls against `retail_sigs`, `mips2c_ee.py` |
| 5 | pass-through parameters dropped, lost arguments | retail leaves the caller's own `a0` in place for the callee (`callee();`): the host reads a stack word nothing wrote | `tools/audit_live_args.py`, `tools/verify_passthrough.py` (the retail call site of every omitted argument) |
| 6 | `jalr` callbacks typed from every defined register | a translator that types an indirect call from every argument register defined on the way adds integers in front of a float | `mips2c_ee.py` `icall` |
| 7 | file-local statics beside their retail address | the decomp's `static` and a translated function's `lw v0, off(gp)` are two objects for one variable | `audit_statics` ONE / MANY |
| 8 | uninitialised locals that retail's stack happens to zero | the host's stale word is whatever the previous frame left | `tools/uninit_analyze.py` (clang's analyzer, `config/uninit_analyzer_baseline.txt`) |
| 9 | struct-return stack imbalance | i386 pops a hidden pointer the callee does not expect | `audit_callview` SRET |
| 10 | calls without the instance argument in `a0` | a callback table slot called with no arguments: i386 K&R `code` slots push nothing | `audit_fnptr` FEWER, `check_abi` table-call |
| 11 | int / float results read from the wrong register | a double-typed call of a function whose result is the other class | `audit_callview`, double-typed calls of the mirror |
| 12 | K&R calls that promote a float to a double | the callee reads four bytes of the eight | `audit_callview` KNRF |
| 13 | varargs with floats / integers in the wrong slot, or too few | `sprintf(buf, "%d")` reads whatever was on the stack; a `%f` takes eight bytes | the EE printf oracle (`tests/ee_printf_abi_oracle_test.c`) covers the formatter; a static check of call sites against their formats is not part of this set |
| 14 | data symbols that are retail functions | a symbol list that types a code label as data makes `p->update = label;` store the guest number | `audit_datafn` |
| 15 | statics read and never written, named by or placed at a retail word | the retail writer reaches the word under another name | `audit_statics` NEVER / ALIAS |
| 16 | a local smaller than what a callee reaches, relying on the neighbour local retail's frame kept behind it | the host lays the frame out its own way: the callee writes past the local (`mdlCopyIndexedMatrix` stores a whole 0x40-byte `RwMatrix` through `u8 basisMatrix[0x30]`, and `modelPosition[0x10]` was read as its translation row: stack garbage, public issue 51; `cmmScriptSpawnHandle`'s `s64 pos`, public issue 50; the `btlUnit*` three-float getters) | `gen_port.py` `check_local_writers` (`LOCAL_WRITER_SIZES`), `check_local_overlays`, `check_vec3_out_params`: the mirror step dies; a mirror row widens the local |

`check_abi.py` also keeps `override-shape` (a hand-written override whose float count, integer count or result differs from what the retail instructions read) and `u64-param`.

## The host-pointer / guest-word seam of the 64-bit build

On the i386 build a guest address and a host pointer are the same number, so a port native can hand `(void *)func_...`, a buffer or a string to a function that takes a *guest word* (translated
asm, an `int param_1` definition), and a translated or decomp function can hand a guest word to a native that takes a pointer. On the 64-bit builds the two differ: a host pointer truncated
to its low 32 bits is not a guest address, and a guest address used as a host pointer reads the wrong page. The 64-bit rewriter fixes this for every call it rewrites (the whole mirror:
`adapt_call` converts each pointer or integer argument and result to the class of the callee's *definition*, its row of the ABI table `gen/obj64*/abi.json`); the port sources (`src/`) are
never rewritten, so each of their calls follows the declaration its own file wrote for the i386 build.

**`tools/port64/seam_calls.py`** walks the clang AST of every port source (the flags of its `unit64.py abi` step, `collect-all` reads them from the generated `build.ninja`) and records each
direct call with the classes of what the call declares and of the function it names, and each `p4_fn_g2h_sig(addr, P4_SIG(...))` indirect call into guest code with the signature the site
declares to the function table and the type of the call it then makes. `check` compares them with the merged ABI table: a pointer where the row says guest word or the reverse (arguments,
result, the variable part of a `va_arg(ap, s32)` callee), a function passed where the row says integer (it needs `p4_fn_h2g_sig`, not a cast), a function passed to a callback parameter
whose callers' register classes differ (it needs `p4_fn_adapt`), and a `P4_SIG` site whose pointer / function / float classes differ from its call's type. The fix is the declaration: write the
extern the way the definition takes the argument (`uint32_t` for a guest word, converted at the call), which is identical code on i386.

Three more classes that only a 64-bit run shows, each invisible on i386:

* **Retail tail-call thunks.** A retail thunk (`addiu sp,-16; sd ra; ld ra; j F; addiu sp,16`) forwards every argument register untouched; the decomp spells it `void f(void) { g(); }`. Its *row*
  must be its target's, or a guest word reaches a pointer-taking target unconverted and the function table registers the thunk with no parameters.
* **Alias rows.** A name no object defines is bound by the tables step to a function (`jmp target`). A call through the alias is adapted by the row of the *alias name*, so that row has to be the
  row of the function it reaches. `check_alias_rows.py` compares every linker alias of the generated table with its target and fails on a difference or a missing row.
* **Indirect forwarders.** `void f(void) { ((void (*)(void))table[0])(); }` jumps through a function word with its own `a0`: on x86-64 the lookup of the word clobbers the argument registers first.
  The forwarder has to take and pass its argument.

## Retail-address literals

The port names retail data and functions by absolute guest address. `tools/check_literals.py` lists every hexadecimal literal of `src/`, `include/` and `overrides/` that falls inside the
retail image (comments and string bodies skipped) and compares it with a reviewed ledger (`config/retail_literals.tsv`: file, value, class, evidence). It reports and exits 0 unless `--enforce`;
a tree that keeps no ledger sees every literal as unreviewed, which is the census. `tools/audit_literals.py propose` gives the evidence that holds for a literal: `own:<fn>` when the retail
function an override replaces (the file is named after its address) forms the address with a `lui`/`addiu` pair, a load or store off a `lui`, or a gp-relative access; `fn:` when it is a function
start; otherwise the retail functions that do form it, or none: a mistyped address, or the address of another executable (a port begun from another game's tree reads whatever its own image
keeps there). `verify` re-checks the ledger's `own:`/`asm:`/`fn:` rows against the executable. Literals inside a generated translation (`tools/mips2c_ee.py`) were read from the executable and are not reviewed.

## Method notes

* A call is checked against the definition by **stack words** (`abi_lib.stack_words`): `q` and `d` are two, a struct by value its size in words; the low word of a `u64` is what a 32-bit reader of
  the same argument sees.
* A missing argument is judged at the retail call site by `tools/audit_live_args.py` and `tools/verify_passthrough.py`: the caller's entry value reaches the call (a pass-through, fix the call), the
  value is computed before the call (the decomp lost it, read the asm), or the register is clobbered (the callee does not really read it). Struct returns subtract the hidden pointer from the retail count.
* Findings that look like defects and are not: a naked tail-jump thunk returns what its target returns; a translated caller that merely *returns* a void callee's `eax` marks the call `i` (`audit_externs`
  ignores RET unless retail's callee computes the value); a function that reads a2/a3 in a variadic-looking prologue.
* A finding that is right and cannot be fixed (a retail bug the decomp keeps on purpose) is accepted in the checker's ledger with its reason; a ledger row that no longer matches anything is
  reported, and fails under `--strict`.
