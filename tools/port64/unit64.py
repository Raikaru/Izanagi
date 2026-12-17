#!/usr/bin/env python3
"""Per-unit steps of the 64-bit mirror build (docs/port64.md, M1). CMake runs them as custom commands, one per unit, so
the work is parallel and incremental:

  unit64.py abi   --gen G --root R --unit U --out U.abi.json     the ABI of the non-static functions U defines
  unit64.py abi   --zig-header H --zig-source Z...               ABI declarations for the actual Zig function exports
  unit64.py merge --root R --abi-files FILE --out abi.json       one table from CMake's live ABI inputs (plus sigs.txt), written
                                                                 only when it changed so Ninja does not rebuild every unit
  unit64.py build --gen G --root R --unit U --abi abi.json --out U.64.o [--opt O0] [--check]
                                                                 preprocess U, rewrite it (gptr_rewrite.py), compile it for
                                                                 x86_64; a pointer/integer conversion is an error
                                                                 --src S instead of --unit U rewrites a standalone override;
                                                                 repeated --cflag F supplies its fixture declarations
                                                                 --generate-only retains rewritten C and rule census, without compiling an object
  unit64.py report --dir D                                       what the rewriter left unsupported, from the *.unsup files

G is the build's gen/ directory (decomp/ mirror and units.txt), R the repository."""
import argparse, hashlib, json, os, re, shlex, shutil, subprocess, sys, tarfile, tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(HERE, ".."))
import build_fastpath as fastpath   # light: no heavy rewrite imports on a fast-path hit

_modules = None


class _LazyModule:
    """Resolve a heavy module on first attribute use (a fast-path hit never imports the rewriter)."""
    def __init__(self, getter):
        self._getter = getter

    def __getattr__(self, name):
        return getattr(self._getter(), name)


def _load():
    """Import gptr_rewrite, build_cache and gen_port once, on a fast-path miss."""
    global _modules
    if _modules is None:
        import gptr_rewrite as gr_module
        import build_cache as cache_module
        import gen_port as gen_port_module
        _modules = (gr_module, cache_module, gen_port_module)
    return _modules


gr = _LazyModule(lambda: _load()[0])
build_cache = _LazyModule(lambda: _load()[1])
gen_port = _LazyModule(lambda: _load()[2])

# the 64-bit target the units are rewritten and compiled for; P4_PORT64_TARGET overrides it (other architectures: M7), e.g.
#   "--target=aarch64-linux-gnu --gcc-install-dir=/usr/lib/gcc-cross/aarch64-linux-gnu/14 -isystem /usr/aarch64-linux-gnu/include -fsigned-char"
T64 = shlex.split(os.environ.get("P4_PORT64_TARGET", "--target=x86_64-linux-gnu"))


def _macho_target(flags):
    target = next((f.split("=", 1)[1] for f in reversed(flags) if f.startswith("--target=")), "")
    return bool(re.search(r"-apple-|-darwin|-macos(?:[.0-9-]|$)", target))


def default_t32(t64):
    """The i386 layout oracle's target for the 64-bit target `t64`: i386 Linux, or for an Apple target i686 macOS against the same SDK (its i386
    headers are the x86_64 ones; the oracle is only compiled to its record layouts, never linked) without Apple's blocks, as the 64-bit side."""
    if os.environ.get("P4PC_ZIG_CC") == "1":
        if _macho_target(t64):
            raise ValueError("P4_PORT32_TARGET is required for a Zig macOS layout oracle")
        return ["--target=x86-linux-gnu"]
    if _macho_target(t64):
        sysroot = next((t64[i:i + 2] for i, f in enumerate(t64) if f == "-isysroot"), [])
        return ["--target=i686-apple-macos10.13", *sysroot, "-fno-blocks"]
    return ["--target=i386-linux-gnu"]


# the i386 oracle of the layout assertions; P4_PORT32_TARGET overrides the target (the Android build: --target=i686-linux-android24, whose headers the NDK has)
T32 = (shlex.split(os.environ["P4_PORT32_TARGET"]) if os.environ.get("P4_PORT32_TARGET") else default_t32(T64)) + \
    ["-m32", "-malign-double", "-mfpmath=sse", "-msse2"]
# the reads of uninitialised locals and the missing return values every unit reports (tools/uninit_guard.py)
UNINIT_WARNINGS = ("-Wuninitialized", "-Wsometimes-uninitialized", "-Wreturn-type")
# the diagnostics that mean an integer stands for a pointer or the reverse: none may be left in the rewritten mirror
PTRINT_ERRORS = ["-Werror=pointer-to-int-cast", "-Werror=int-to-pointer-cast", "-Werror=int-conversion",
                 "-Werror=void-pointer-to-int-cast", "-Werror=int-to-void-pointer-cast"]


def unit_flags(gen, unit):
    gen = os.path.abspath(gen)
    path = os.path.join(gen, "decomp", unit)
    for ln in open(os.path.join(gen, "units.txt")):
        p, _, fl = ln.rstrip("\n").partition("|")
        if os.path.normpath(p) == os.path.normpath(path):
            return path, [x for x in fl.split("\t") if x and x != "-ferror-limit=0"]
    sys.exit(f"unit64: {unit} is not in {gen}/units.txt")


def base_flags(root, uf):
    return ["-DP4_PC=1", "-DP4_DECOMP_UNIT=1", "-include", "p4pc/compat.h", f"-I{root}/include"] + uf


def write_if_changed(path, text):
    if os.path.exists(path) and open(path).read() == text:
        return
    os.makedirs(os.path.dirname(os.path.abspath(path)), exist_ok=True)
    open(path, "w").write(text)

def _zig_export_class(typ):
    """Register class of a directly exported Zig C-ABI type; reject unknowns."""
    typ = typ.strip()
    if typ == "void":
        return None
    if typ.startswith(("*", "?", "[*")):
        return "ptr"
    if re.fullmatch(r"(?:[iu](?:8|16|32|64|128)|[iu]size|c_(?:char|short|ushort|int|uint|long|ulong|longlong|ulonglong))", typ):
        return "int"
    if typ in ("f32", "f64"):
        return "float"
    raise ValueError(f"unsupported Zig export ABI type: {typ}")

def _zig_export_type_matches(typ, ctype):
    typ, ctype = typ.strip(), ctype.strip()
    if _zig_export_class(typ) == "ptr":
        return ctype == "void *"  # collect_abi intentionally canonicalizes object pointers
    names = {
        "void": {"void"}, "u8": {"unsigned char"}, "i8": {"signed char"},
        "u16": {"unsigned short"}, "i16": {"short"},
        "u32": {"unsigned int"}, "i32": {"int"},
        "u64": {"uint64_t", "unsigned long", "unsigned long long"},
        "i64": {"int64_t", "long", "long long"},
        "usize": {"size_t"}, "isize": {"ptrdiff_t", "ssize_t"},
        "c_char": {"char"}, "c_short": {"short"}, "c_ushort": {"unsigned short"},
        "c_int": {"int"}, "c_uint": {"unsigned int"},
        "c_long": {"long"}, "c_ulong": {"unsigned long"},
        "c_longlong": {"long long"}, "c_ulonglong": {"unsigned long long"},
        "f32": {"float"}, "f64": {"double"},
    }
    return ctype in names.get(typ, set())


def _zig_explicit_exports(text, source):
    """Read direct @export declarations and their referenced C-ABI functions."""
    matches = list(re.finditer(
        r'@export\s*\(\s*&([A-Za-z_]\w*)\s*,\s*\.\{\s*\.name\s*=\s*"([A-Za-z_]\w*)"\s*,?\s*\}\s*\)', text))
    if len(matches) != len(re.findall(r"@export\s*\(", text)):
        raise ValueError(f"unsupported @export declaration in {source}")
    result = {}
    for match in matches:
        function, name = match.groups()
        declaration = re.findall(
            rf"(?m)^\s*(?:pub\s+)?fn\s+{re.escape(function)}\s*\(([^()]*)\)\s*callconv\s*\(\s*\.c\s*\)\s*(.*?)\s*\{{",
            text)
        if len(declaration) != 1:
            raise ValueError(f"@export {name} must reference one C-ABI function {function} in {source}")
        args, ret = declaration[0]
        params = []
        for arg in filter(None, (part.strip() for part in args.split(","))):
            if ":" not in arg:
                raise ValueError(f"unsupported Zig export parameter: {arg}")
            params.append(arg.split(":", 1)[1].strip())
        if name in result:
            raise ValueError(f"duplicate Zig function exports in {source}")
        result[name] = (ret.strip(), params)
    return result


# Environment names that can change the compiled bytes: the explicit ones, and every P4_* / EE_* variable (the target, PIC, debug level,
# EE float mode...). Tracing and cache variables are outside the compile and never part of the key.
_COMPILE_ENV = ("SOURCE_DATE_EPOCH", "LC_ALL", "LANG", "P4PC_ZIG_CC", "P4PC_BUILD_TOOLCHAIN_ID", "SDKROOT", "MACOSX_DEPLOYMENT_TARGET")


def _compile_env():
    names = set(_COMPILE_ENV) | {key for key in os.environ if key.startswith(("P4_", "EE_"))}
    return {key: os.environ.get(key, "") for key in sorted(names)}


def _reports_requested():
    """These variables name report files the rewrite / compile append to: a cache hit would skip that side effect."""
    return bool(os.environ.get("P4_EE_FLOAT_REPORT") or os.environ.get("P4_PORT64_VOIDUSE"))


def _mirror_digest(a):
    """The sha256 of the mirror in gen/ (gen_port.py mirror writes it). Unit mode reads the mirror: unknown means no fast path."""
    return fastpath.mirror_stamp(a.gen)


def _abi_fast_inputs(a):
    """Only a mirror unit's ABI is a whole-step entry: its inputs are the mirror (stamp), the tracked tree and the flags.
    A port source or Zig module reads headers that configure generates into the build directory, outside the tree identity:
    those steps always run (their inner content-keyed caches still apply)."""
    mirror = _mirror_digest(a)
    if _reports_requested() or not a.unit or a.src or a.zig_header or not mirror:
        return None
    return {
        "tree": fastpath.tree(), "mirror": mirror,
        "gen": os.path.abspath(a.gen), "root": os.path.abspath(a.root),
        "unit": a.unit or "", "src": os.path.abspath(a.src) if a.src else "",
        "out": os.path.abspath(a.out), "cwd": os.getcwd(),
        "zig_header": os.path.abspath(a.zig_header) if a.zig_header else "",
        "zig_source": [os.path.abspath(p) for p in (a.zig_source or [])],
        "cflag": list(a.cflag),
        "units_txt": fastpath.file_digest(os.path.join(a.gen, "units.txt")),
        "clang": fastpath.compiler_identity(a.clang),
        "env": _compile_env(),
        "versions": fastpath.versions(__file__, os.path.join(HERE, "gptr_rewrite.py"),
                                      os.path.join(HERE, "..", "gen_port.py"),
                                      os.path.join(HERE, "..", "build_cache.py")),
    }


def cmd_abi(a):
    inputs = _abi_fast_inputs(a) if fastpath.enabled() else None
    label = os.path.basename(a.out)
    if fastpath.enabled() and inputs is None:
        fastpath.bypass("x64.abi", label)
    if inputs is not None:
        data = fastpath.lookup("x64.abi", inputs, label)
        if data is not None:
            try:
                files = fastpath.unpack_files(data)
            except (ValueError, tarfile.TarError):
                files = None
            if files is not None and "abi" in files:
                if "dep" in files:
                    fastpath.write_bytes_if_changed(a.out + ".d", files["dep"])
                fastpath.write_bytes_if_changed(a.out, files["abi"])
                for target in (a.out, a.out + ".d"):
                    try:
                        os.utime(target, None)
                    except OSError:
                        pass
                return
        _load()
        _cmd_abi_impl(a)
        files = {}
        for key, path in (("abi", a.out), ("dep", a.out + ".d")):
            try:
                with open(path, "rb") as stream:
                    files[key] = stream.read()
            except OSError:
                pass
        fastpath.publish("x64.abi", inputs, fastpath.pack_files(files), label)
        return
    _load()
    _cmd_abi_impl(a)


def _cmd_abi_impl(a):
    work = os.path.dirname(os.path.abspath(a.out))
    if a.zig_header:
        if a.src or a.unit or not a.zig_source:
            raise ValueError("--zig-header requires --zig-source and excludes --src/--unit")
        exports = set()
        explicit = {}
        for source in a.zig_source:
            with open(source, encoding="utf-8") as stream:
                text = stream.read()
            names = re.findall(r"(?m)^(?:pub\s+)?export\s+fn\s+([A-Za-z_][A-Za-z_0-9]*)\s*\(", text)
            direct = _zig_explicit_exports(text, source)
            names.extend(direct)
            if not names:
                raise ValueError(f"no exported functions in {source}")
            if exports.intersection(names) or len(names) != len(set(names)):
                raise ValueError(f"duplicate Zig function exports in {source}")
            exports.update(names)
            explicit.update(direct)
        flags = ["-DP4_PC=1", "-include", "p4pc/compat.h", f"-I{a.root}/include"] + a.cflag
        defs = gr.collect_abi(os.path.abspath(a.zig_header), T64 + flags, work,
                              os.path.abspath(a.root), a.clang, deps=(a.out + ".d", a.out),
                              declarations=exports)
        for name, (ret, params) in explicit.items():
            declared = defs[name]
            if (declared["skip"] or len(params) != len(declared["params"]) or
                    not _zig_export_type_matches(ret, declared["rt"]) or
                    any(not p or not _zig_export_type_matches(typ, p["ct"])
                        for typ, p in zip(params, declared["params"]))):
                raise ValueError(f"Zig export ABI signature mismatch: {name}")
    elif a.zig_source:
        raise ValueError("--zig-source requires --zig-header")
    elif a.src:
        # a port source (src/...): its non-static definitions are natives the decomp calls, and their ABI is what the decomp's call sites follow
        flags = ["-DP4_PC=1", "-include", "p4pc/compat.h", f"-I{a.root}/include"] + a.cflag
        defs = gr.collect_abi(os.path.abspath(a.src), T64 + flags, work, os.path.join(os.path.abspath(a.root), "src"), a.clang,
                              deps=(a.out + ".d", a.out))
    else:
        path, uf = unit_flags(a.gen, a.unit)
        defs = gr.collect_abi(path, T64 + base_flags(a.root, uf) + a.cflag, work, os.path.join(os.path.abspath(a.gen), "decomp"), a.clang,
                              deps=(a.out + ".d", a.out))
    write_if_changed(a.out, json.dumps(defs, sort_keys=True))


def cmd_merge(a):
    _load()
    per = []
    with open(a.abi_files, encoding="utf-8") as manifest:
        for line in manifest:
            if line.strip():
                with open(line.strip(), encoding="utf-8") as source:
                    per.append(json.load(source))
    table, bad = gr.merge_abi(per, gr.sigs_abi(os.path.join(a.root, "tools/mipsdiff/sigs.txt")))
    # the host library's own functions, by the prototypes its headers give (the mirror calls strcpy, memcpy, ... as `s32` m2c calls)
    for n, d in gr.collect_host_abi(["string.h", "stdio.h", "stdlib.h", "math.h", "ctype.h", "time.h"], T64,
                                    os.path.dirname(os.path.abspath(a.out)), a.clang).items():
        table.setdefault(n, d)
    # one retail function goes by several names (the m2c `func_003e1030` for the compiled `RwFreeListCreateAndPreallocateSpace`): every
    # name that has no C definition of its own gets the ABI of the one that has
    sys.path.insert(0, os.path.join(a.root, "tools"))
    import gen_port
    from pathlib import Path
    names = gen_port.retail_function_names(Path(a.decomp or Path(a.root) / "decomp"), Path(os.path.abspath(a.gen)))
    by_addr = {}
    for n, addr in names.items():
        by_addr.setdefault(addr, []).append(n)
    for addr, group in sorted(by_addr.items()):
        every = [f"func_{addr:08x}", f"FUN_{addr:08X}"] + sorted(group)
        src = next((n for n in every if n in table), None)      # whichever of its names has a definition (or a sigs.txt row)
        if src:
            for alias in every:
                table.setdefault(alias, table[src])
    write_if_changed(a.out, json.dumps(table, sort_keys=True))
    write_if_changed(a.out + ".ambiguous", "\n".join(bad) + "\n")


def rewrite_outputs(path, flags, work, root, syms, oracle_flags, clang, abi, deps):
    """Cache rewritten bytes and their exact unsupported/census facts together."""
    def artifacts(rw, text):
        return {"text": text,
                "unsupported": "".join(f"{w} @ {line}\n" for w, line in sorted(set(rw.unsupported))),
                "census": census_line(rw.census)}
    if not build_cache.enabled():
        with build_cache.timed("rewrite"):
            rw, ipath, text = gr.process(path, flags, work, root, syms, oracle_unit=path,
                                         oracle_flags=oracle_flags, clang=clang, abi=abi, deps=deps)
            return ipath, artifacts(rw, text)
    ipath = os.path.join(work, os.path.basename(path) + ".i")
    # Both targets are real inputs: a header selected only by i386 must still
    # invalidate the layout facts used to rewrite its 64-bit counterpart.
    gr.preprocess(path, flags, ipath, clang, deps)
    oracle_depfile = deps[0] + ".i386" if deps else None
    try:
        layouts = gr.oracle_layouts(path, oracle_flags, clang,
                                   deps=(oracle_depfile, deps[1]) if deps else None)
        if deps:
            # CMake's GCC depfile transform merges the two rules for the same
            # output. Both conditional include trees must dirty the unit.
            with open(deps[0], "ab") as merged, open(oracle_depfile, "rb") as oracle_dependencies:
                merged.write(b"\n")
                shutil.copyfileobj(oracle_dependencies, merged)
    finally:
        if oracle_depfile and os.path.exists(oracle_depfile):
            os.remove(oracle_depfile)
    # The rewriter reads the symbol and ABI tables only by name (get(), and whether the ABI table is empty), and every name it asks
    # for is spelled in the preprocessed text: the key holds those names' rows, not the whole tables, so a change to another unit's
    # symbol or ABI leaves this unit's entry valid. A computed rewrite that asks for any other name, or reads a table another way,
    # fails instead of publishing an entry its key does not cover.
    with open(ipath, encoding="latin-1") as source:
        spelled = set(IDENTIFIER_RE.findall(source.read()))
    sym_rows = {name: syms[name] for name in spelled.intersection(syms)}
    abi_rows = {name: abi[name] for name in spelled.intersection(abi)} if abi else None
    parsed = []
    def produce():
        sym_reads, abi_reads = NameReads(syms), NameReads(abi or {})
        rw, _, text = gr.rewrite_preprocessed(ipath, flags, root, sym_reads, path, oracle_flags,
                                              clang, abi_reads if abi else abi, layouts)
        unkeyed = sorted((sym_reads.names | abi_reads.names) - spelled)
        if unkeyed:
            sys.exit(f"unit64: rewriting {path} read table rows its cache key omits: {', '.join(unkeyed[:8])}")
        value = artifacts(rw, text)
        parsed.append(value)
        return json.dumps(value, ensure_ascii=False, sort_keys=True).encode("utf-8")
    data = build_cache.run_bytes("rewrite", {
        "preprocessed": build_cache.file_digest(ipath), "input_path": os.path.abspath(ipath),
        "flags": flags, "root": os.path.abspath(root), "oracle_flags": oracle_flags,
        "layouts": layouts, "symbol_rows": sym_rows, "abi_rows": abi_rows,
        "compiler": build_cache.compiler_identity(clang),
        "zig_cc": os.environ.get("P4PC_ZIG_CC") == "1", "printf_family": sorted(gr.PRINTF_FAMILY.items()),
        "versions": build_cache.versions(__file__, gr.__file__, gen_port.__file__)}, produce)
    return ipath, parsed[0] if parsed else json.loads(data)


IDENTIFIER_RE = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")


class NameReads:
    """A symbol or ABI table the rewriter may read only with get() (and test for emptiness); records every name asked for."""

    def __init__(self, table):
        self.table, self.names = table, set()

    def __bool__(self):
        return bool(self.table)

    def get(self, name, default=None):
        self.names.add(name)
        return self.table.get(name, default)


def _build_fast_inputs(a):
    abi_digest = fastpath.file_digest(a.abi) if a.abi else ""
    mirror = _mirror_digest(a)
    if _reports_requested() or not a.unit or a.src or not mirror:
        return None   # (a standalone --src compile reads headers outside the tree identity: it always runs)
    return {
        "tree": fastpath.tree(), "mirror": mirror,
        "gen": os.path.abspath(a.gen), "root": os.path.abspath(a.root),
        "decomp": os.path.abspath(a.decomp) if a.decomp else "",
        "unit": a.unit or "", "src": os.path.abspath(a.src) if a.src else "",
        "out": os.path.abspath(a.out),
        "cflag": list(a.cflag), "abi": abi_digest,
        "clang": fastpath.compiler_identity(a.clang),
        "check": bool(a.check), "opt": a.opt, "auto_init": a.auto_init or "",
        "launcher": a.launcher or "", "stack_scan": getattr(a, "stack_scan", None) or "",
        "keep_i": bool(a.keep_i), "generate_only": bool(a.generate_only),
        "units_txt": fastpath.file_digest(os.path.join(a.gen, "units.txt")),
        "env": _compile_env(),
        "cwd": os.getcwd(),
        "versions": fastpath.versions(__file__, os.path.join(HERE, "gptr_rewrite.py"),
                                      os.path.join(HERE, "..", "gen_port.py"),
                                      os.path.join(HERE, "..", "build_cache.py"),
                                      os.path.join(HERE, "..", "ee_float_cc.py")),
    }


def _compile_fast_inputs(a, cc, out_i, text, stack_scan):
    """The compile cache's key: the exact rewritten text, the exact command, the compiler and the launcher's own code.
    None when the compile has a side effect a cache hit would skip (the EE float report file)."""
    if _reports_requested():
        return None
    launcher = [word for word in (a.launcher or "").split("|") if word]
    launcher_tools = [os.path.join(HERE, "..", "port64", "printf_rewrite.py")] if any(
        os.path.basename(word) == "ee_float_cc.py" for word in launcher) else []
    return {
        "input": fastpath.digest(text.encode("latin-1")),
        "command": cc,
        "cwd": os.getcwd(),
        "env": _compile_env(),
        "compiler": fastpath.compiler_identity(a.clang),
        "auto_init": a.auto_init or "", "stack_scan": stack_scan or "",
        "versions": fastpath.versions(__file__, os.path.join(HERE, "gptr_rewrite.py"),
                                      os.path.join(HERE, "..", "gen_port.py"),
                                      os.path.join(HERE, "..", "build_cache.py"),
                                      os.path.join(HERE, "..", "ee_float_cc.py"),
                                      *launcher_tools,
                                      *[word for word in launcher if word.endswith(".py")]),
    }


def cmd_build(a):
    inputs = _build_fast_inputs(a) if fastpath.enabled() else None
    label = os.path.basename(a.out)
    if fastpath.enabled() and inputs is None:
        fastpath.bypass("x64.build", label)
    if inputs is not None:
        data = fastpath.lookup("x64.build", inputs, label)
        if data is not None:
            try:
                files = fastpath.unpack_files(data)
            except (ValueError, tarfile.TarError):
                files = None
            if files is not None:
                os.makedirs(os.path.dirname(os.path.abspath(a.out)), exist_ok=True)
                if "obj" in files:
                    fastpath.write_bytes_if_changed(a.out, files["obj"])
                    try:
                        os.utime(a.out, None)
                    except OSError:
                        pass
                elif "i" in files:
                    fastpath.write_bytes_if_changed(a.out + ".i", files["i"])
                    try:
                        os.utime(a.out + ".i", None)
                    except OSError:
                        pass
                for suffix, key in ((".unsup", "unsup"), (".census", "census"), (".uninitialized", "uninit"),
                                    (".d", "dep"), (".stackscan", "stackscan"), (".i", "i")):
                    target = a.out + suffix
                    if key in files:
                        fastpath.write_bytes_if_changed(target, files[key])
                    else:
                        try:
                            os.unlink(target)
                        except OSError:
                            pass
                return
        _load()
        _cmd_build_impl(a)
        files = {}
        try:
            with open(a.out, "rb") as stream:
                files["obj"] = stream.read()
        except OSError:
            pass
        for suffix, key in ((".unsup", "unsup"), (".census", "census"), (".uninitialized", "uninit"),
                            (".d", "dep"), (".stackscan", "stackscan"), (".i", "i")):
            try:
                with open(a.out + suffix, "rb") as stream:
                    files[key] = stream.read()
            except OSError:
                pass
        fastpath.publish("x64.build", inputs, fastpath.pack_files(files), label)
        return
    _load()
    _cmd_build_impl(a)


def _cmd_build_impl(a):
    os.environ["P4PC_BUILD_UNIT"] = a.src or a.unit
    gen = os.path.abspath(a.gen)
    mirror = os.path.join(gen, "decomp")
    if a.src:
        # Standalone override witnesses use exactly the mirror's layout oracle and
        # rewrite rules, with the fixture's declarations supplied in --cflag.
        path, uf = os.path.abspath(a.src), a.cflag
        mirror = os.path.dirname(path)  # port headers retain their native guest API
    else:
        path, uf = unit_flags(gen, a.unit)
        uf += a.cflag
    base = base_flags(a.root, uf)
    out_dir = os.path.dirname(os.path.abspath(a.out))
    os.makedirs(out_dir, exist_ok=True)
    abi = json.load(open(a.abi)) if a.abi else None
    syms = {}
    sys.path.insert(0, os.path.join(a.root, "tools"))
    from pathlib import Path
    syms = gen_port.read_symbols(Path(a.decomp or Path(a.root) / "decomp"))
    syms.update(gen_port.read_port_symbols())
    extra = ["-DP4_GUEST_CHECK=1"] if a.check else []
    dependency_target = a.out + ".i" if a.generate_only else a.out
    ipath, rewritten = rewrite_outputs(path, T64 + base + extra, out_dir, mirror, syms,
                                      T32 + base, a.clang, abi, (a.out + ".d", dependency_target))
    out_i = a.out + ".i"
    open(out_i, "wb").write(rewritten["text"].encode("latin-1"))
    os.remove(ipath)
    write_if_changed(a.out + ".unsup", rewritten["unsupported"])
    write_if_changed(a.out + ".census", rewritten["census"])
    if a.generate_only:
        return
    cc = [w for w in a.launcher.split("|") if w] + [a.clang] + T64 + ["-w", "-fPIC" if os.environ.get("P4_PORT64_PIC") else "-fno-pic", "-ffp-contract=off", "-mno-implicit-float"] + PTRINT_ERRORS + \
        [f"-{a.opt}", "-fno-strict-aliasing", "-fwrapv", "-" + os.environ.get("P4_PORT64_DEBUG", "g1"), "-fno-omit-frame-pointer"] + \
        gr.stage2_flags(base) + ["-x", "cpp-output", "-c", out_i, "-o", a.out]
    # -w silences warnings, so the -Werror categories are enabled explicitly
    cc = [x for x in cc if x != "-w"] + ["-Wno-everything", "-Wpointer-to-int-cast", "-Wint-to-pointer-cast", "-Wint-conversion",
                                          "-Wvoid-pointer-to-int-cast", "-Wint-to-void-pointer-cast"]
    # Every unit reports its reads of uninitialised locals and its missing return values, in every build (tools/uninit_guard.py compares them with
    # config/uninit_expected.txt): clang treats such a read as undefined and may delete the code that depends on it
    # (public issue 20). The diagnostics are retained beside the object for that guard and not echoed.
    cc += list(UNINIT_WARNINGS)
    if a.auto_init:
        cc += [f"-ftrivial-auto-var-init={a.auto_init}"]
    stack_scan = getattr(a, "stack_scan", None)   # (callers that build their own namespace predate the option)
    if stack_scan:
        cc += STACK_SCAN_FLAGS
    if stack_scan == "trap":
        # No runtime library: every failed check is an inline trap, so the crash handler's instruction address (-g1 lines) names the access.
        cc += ["-fsanitize=array-bounds,local-bounds", "-fsanitize-trap=array-bounds,local-bounds"]
    compile_inputs = None
    if fastpath.enabled():
        compile_inputs = _compile_fast_inputs(a, cc, out_i, rewritten["text"], stack_scan)
        if compile_inputs is None:
            fastpath.bypass("x64.compile", os.path.basename(a.out))
        data = (fastpath.lookup("x64.compile", compile_inputs, os.path.basename(a.out))
                if compile_inputs is not None else None)
        if data is not None:
            try:
                files = fastpath.unpack_files(data)
            except (ValueError, tarfile.TarError):
                files = None
            if files is not None and "obj" in files:
                fastpath.write_bytes_if_changed(a.out, files["obj"])
                try:
                    os.utime(a.out, None)
                except OSError:
                    pass
                stderr = files.get("stderr", b"").decode("utf-8", errors="replace")
                if stack_scan:
                    write_if_changed(a.out + ".stackscan", stderr)
                write_if_changed(a.out + ".uninitialized", stderr)
                if a.auto_init and stderr:
                    sys.stderr.write(stderr)
                if not a.keep_i:
                    try:
                        os.remove(out_i)
                    except OSError:
                        pass
                return
    with build_cache.timed("unit.compile", source=path, output=a.out) as trace:
        p = subprocess.run(cc, capture_output=True, text=True, errors="replace")
        trace["returncode"] = p.returncode
    if stack_scan:
        # Indexing past a local or member array that the MWCC frame let pass (tools/stack_scan.py reads these files).
        write_if_changed(a.out + ".stackscan", p.stderr)
    # Keep each current unit's diagnostics across incremental builds (the nightly logic comparison and the guard read them).
    write_if_changed(a.out + ".uninitialized", p.stderr)
    if a.auto_init and p.stderr and not p.returncode:
        sys.stderr.write(p.stderr)  # Keep source-line candidates for the nightly logic comparison.
    if p.returncode:
        sys.stderr.write(f"$ {' '.join(shlex.quote(c) for c in cc)}\n{p.stderr}")
        sys.exit(p.returncode)
    if compile_inputs is not None:
        files = {}
        try:
            with open(a.out, "rb") as stream:
                files["obj"] = stream.read()
        except OSError:
            pass
        files["stderr"] = p.stderr.encode("utf-8")
        fastpath.publish("x64.compile", compile_inputs, fastpath.pack_files(files), os.path.basename(a.out))
    if not a.keep_i:
        os.remove(out_i)


# The compile-time half of the stack-layout scan (tools/stack_scan.py): clang decides these from the translation unit alone, so the unit's own
# diagnostics are the evidence. -Warray-bounds also covers a constant index into an array member and, at -O2, loop-carried indices it can bound.
STACK_SCAN_FLAGS = ["-Warray-bounds", "-Warray-bounds-pointer-arithmetic", "-Wsizeof-pointer-memaccess", "-Wsizeof-array-argument",
                    "-Wmemset-transposed-args", "-Wsizeof-array-div", "-Wstring-plus-int", "-Wdangling", "-Wreturn-stack-address",
                    "-Wlocal-type-template-args"]


def census_line(census):
    """one line: the rewriter's rule counts of a unit, `rule=count` sorted, spaces in a rule's name written as %20"""
    return " ".join(f"{k.replace(' ', '%20')}={v}" for k, v in sorted(census.items()) if v) + "\n"


def clang_major(clang):
    """the major version of the compiler `clang` ('clang version 23.1.3 ...'), 0 when it cannot be run"""
    try:
        out = subprocess.run([clang, "--version"], capture_output=True, text=True).stdout
    except OSError:
        return 0
    m = re.search(r"clang version (\d+)", out)
    return int(m.group(1)) if m else 0


CENSUS_HEAD = ("# unit<TAB>rule=count ...: the rewriter's rule counts per unit (tools/port64/unit64.py report --census-refresh; review the diff)\n"
               "# The layout oracle is the compiler's own record dump, so a few counts depend on the compiler's major: the first section is the full baseline of the compiler the\n"
               "# project builds with (the llvm-mingw clang of the p4pc-ci image), a later `patch` section lists the units that differ for another supported major.\n")


def read_census_file(path):
    """[{major, patch, units: {unit: {rule: count}}}] in file order; the first is the full baseline"""
    out = []
    for ln in open(path):
        m = re.match(r"# clang-major: (\d+)(.*)", ln)
        if m:
            out.append({"major": int(m.group(1)), "patch": "patch" in m.group(2), "units": {}})
        elif ln.strip() and not ln.startswith("#") and out:
            u, _, rest = ln.rstrip("\n").partition("\t")
            out[-1]["units"][u] = {k.replace("%20", " "): int(v) for k, _, v in (w.rpartition("=") for w in rest.split())}
    return out


def write_census_file(path, sections):
    with open(path, "w", newline="\n") as f:
        f.write(CENSUS_HEAD)
        for s in sections:
            f.write(f"# clang-major: {s['major']}" + (f" patch: the units whose counts differ from the clang {sections[0]['major']} baseline above\n" if s["patch"] else "\n"))
            for u in sorted(s["units"]):
                f.write(u + "\t" + " ".join(f"{k.replace(' ', '%20')}={v}" for k, v in sorted(s["units"][u].items())) + "\n")


def read_census(dir_):
    """unit -> {rule: count} from the *.census files under dir_ (what `build` wrote beside each object)"""
    out = {}
    for dp, _d, fs in os.walk(dir_):
        for f in fs:
            if f.endswith(".census"):
                unit = os.path.relpath(os.path.join(dp, f[:-len(".64.o.census")]), dir_).replace("\\", "/")
                out[unit] = {k: int(v) for k, _, v in (w.rpartition("=") for w in open(os.path.join(dp, f)).read().split())}
    return out


def publish_census_record(baseline, observed, drift):
    """Optionally publish the completed comparison, never a verdict inferred from build output."""
    path = os.environ.get("P4PC_CENSUS_RECORD")
    if not path:
        return
    test = os.environ.get("P4PC_CENSUS_TEST_ID", "")
    scope = os.environ.get("P4PC_CENSUS_SCOPE", "")
    if not re.fullmatch(r"census_macos_(arm64|x86_64)", test) or scope != "macos-" + test.removeprefix("census_macos_"):
        raise ValueError("invalid census test identity")
    def digest(value):
        data = json.dumps(value, sort_keys=True, separators=(",", ":"), ensure_ascii=True).encode("ascii")
        return hashlib.sha256(data).hexdigest()
    record = {"schema": 1, "kind": "census_comparison", "producer": "unit64_census", "scope": scope,
              "test": test, "outcome": "candidate_fail" if drift else "pass", "phase_complete": True,
              "baseline_sha256": digest(baseline), "observed_sha256": digest(observed), "drift_count": len(drift)}
    parent = os.path.dirname(os.path.abspath(path))
    fd, temporary = tempfile.mkstemp(prefix=".census-", dir=parent)
    try:
        with os.fdopen(fd, "w", encoding="utf-8", newline="\n") as stream:
            json.dump(record, stream, sort_keys=True, separators=(",", ":"))
            stream.write("\n")
            stream.flush()
            os.fsync(stream.fileno())
        os.link(temporary, path)  # exclusive: a conflicting second result is never overwritten
        directory = os.open(parent, os.O_RDONLY)
        try:
            os.fsync(directory)
        finally:
            os.close(directory)
    finally:
        os.unlink(temporary)


def cmd_report(a):
    n, rows = 0, []
    for dp, _d, fs in os.walk(a.dir):
        for f in fs:
            if f.endswith(".unsup"):
                for ln in open(os.path.join(dp, f)):
                    if ln.strip():
                        rows.append(ln.strip())
    rows = sorted(set(rows))
    print(f"{len(rows)} constructs the rewriter does not handle")
    for r in rows:
        print("  " + r)
    if a.census_baseline or a.census_refresh:
        # The rewriter's rule counts per unit are a contract: a rule that stops firing, fires elsewhere or fires a different number of times in a unit (the
        # decomp changed under a rule, a pin moved, the rewriter changed) must be reviewed. `--census-refresh` rewrites the baseline; read its diff.
        now = {u: {k.replace("%20", " "): v for k, v in c.items()} for u, c in read_census(a.dir).items()}
        if a.active_units:
            # only the units of the current build count: a .census left by a unit that is no longer compiled must not stand in for it (and a unit without one was not built)
            active = [ln.strip() for ln in open(a.active_units) if ln.strip()]
            if not active:
                sys.exit(f"{a.active_units}: no active units")
            missing = [u for u in active if u not in now]
            if missing:
                sys.exit(f"{len(missing)} active units have no census (not built by this build?): {', '.join(missing[:5])}")
            now = {u: now[u] for u in active}
        path = a.census_baseline or a.census_refresh
        have = clang_major(a.clang)
        if a.census_refresh:
            if not have:
                sys.exit(f"cannot run {a.clang} --version: the baseline records the compiler's major")
            sections = read_census_file(path) if os.path.exists(path) else []
            if sections:
                # record-without-oracle counts records the compiler's layout dump did not cover: a rise means the oracle failed
                # on that unit (2026-11-04: a Bionic header conflict made btlEffect.c's oracle fail, and the refresh recorded 12
                # instead of 7). That is a defect to fix, never a baseline.
                old = dict(sections[0]["units"])
                if have != sections[0]["major"]:
                    old.update(next((s["units"] for s in sections[1:] if s["major"] == have), {}))
                rises = [f"{u}: record-without-oracle {old[u].get('record-without-oracle', 0)} -> {c['record-without-oracle']}"
                         for u, c in sorted(now.items()) if u in old
                         and c.get("record-without-oracle", 0) > old[u].get("record-without-oracle", 0)]
                if rises:
                    sys.exit(f"refusing to refresh {path}: the layout oracle covers fewer records in {len(rises)} units "
                             f"(fix the unit's oracle compile first):\n  " + "\n  ".join(rises[:60]))
            if sections and sections[0]["major"] != have:
                # another compiler than the baseline's: only the units whose counts differ (the layout oracle is the compiler's own record dump) are kept, as a patch
                full = sections[0]["units"]
                patch = {u: c for u, c in now.items() if full.get(u) != c}
                sections = [s for s in sections if s["major"] != have or s is sections[0]] + [{"major": have, "patch": True, "units": patch}]
                write_census_file(path, sections)
                print(f"wrote {path}: the clang {have} patch of {len(patch)} units on the clang {sections[0]['major']} baseline")
            else:
                dropped = [s["major"] for s in sections[1:]]
                write_census_file(path, [{"major": have, "patch": False, "units": now}])
                print(f"wrote {path}: {len(now)} units for clang {have}" + (f" (the clang {dropped} patches are dropped: refresh them too)" if dropped else ""))
        else:
            sections = read_census_file(path)
            if not sections:
                sys.exit(f"{path}: no census baseline in it (tools/port64/unit64.py report --census-refresh {path})")
            base = dict(sections[0]["units"])
            if have != sections[0]["major"]:
                patch = next((s for s in sections[1:] if s["major"] == have), None)
                if patch is None:
                    sys.exit(f"{path} has no baseline for this build's compiler ({a.clang} is clang {have}; the baseline is for clang {sections[0]['major']}"
                             f"{', patches for ' + ', '.join(str(s['major']) for s in sections[1:]) if sections[1:] else ''}). The layout oracle is the compiler's own record\n"
                             f"dump, so a few counts depend on the major: build with a supported compiler, or review and add this one with\n"
                             f"  python tools/port64/unit64.py report --dir <build>/gen/obj64/units --census-refresh {path} --clang {a.clang}")
                base.update(patch["units"])
            # Units the RenderWare clean switch governs (gen/rw_clean_units.txt, docs/rw_clean.md): an inactive one is not part of
            # this build, and an active one is compared once its baseline row exists. A selected default subsystem's clean units are
            # not listed there: the baselines are the default build's, so each needs its row like any other unit.
            governed = {}
            if getattr(a, "rw_clean_units", None):
                for ln in open(a.rw_clean_units):
                    if ln.strip():
                        unit, state = ln.split()
                        governed[unit] = state
            # Units whose definitions a selected clean subsystem took over (the mirror lists them; absent with the switch off):
            # their counts follow the switch until the subsystem becomes the default and the baseline takes them.
            switched = set()
            stripped_list = getattr(a, "rw_clean_stripped", None)
            if stripped_list and os.path.isfile(stripped_list):
                switched = {ln.strip() for ln in open(stripped_list) if ln.strip()}
            drift = []
            for u in sorted(set(base) | set(now)):
                if governed.get(u) == "inactive" and u not in now:
                    continue
                if u not in now:
                    drift.append(f"{u}: unit missing from this build (baseline has it)")
                elif u not in base:
                    if governed.get(u) == "active":
                        print(f"  {u}: RenderWare clean unit without a baseline row, not compared")
                        continue
                    drift.append(f"{u}: unit not in the baseline")
                else:
                    diff = [f"{u}: rule {k}: baseline {base[u].get(k, 0)}, now {now[u].get(k, 0)}"
                            for k in sorted(set(base[u]) | set(now[u])) if base[u].get(k, 0) != now[u].get(k, 0)]
                    if diff and u in switched:
                        print(f"  {u}: changed by the RenderWare clean switch ({len(diff)} rule counts), not compared")
                        continue
                    drift += diff
            publish_census_record(base, now, drift)
            if drift:
                print(f"{len(drift)} rewriter rule counts differ from {path}:")
                for d in drift[:60]:
                    print("  " + d)
                if len(drift) > 60:
                    print(f"  ... and {len(drift) - 60} more")
                print("review them, then `python tools/port64/unit64.py report --dir <build>/gen/obj64/units --census-refresh " + path + " --clang " + a.clang + "` and commit the diff")
                sys.exit(1)
            print(f"rewriter rule counts equal {path} ({len(now)} units, clang {have})")
    if a.baseline:
        known = set(ln.strip() for ln in open(a.baseline) if ln.strip() and not ln.startswith("#"))
        new = [r for r in rows if r not in known]
        if new:
            print("NEW unsupported constructs (fix them, or list them in the baseline with a reason):")
            for r in new:
                print("  " + r)
            sys.exit(1)


def main():
    ap = argparse.ArgumentParser()
    sub = ap.add_subparsers(dest="cmd", required=True)
    for name in ("abi", "build"):
        s = sub.add_parser(name)
        s.add_argument("--gen", required=True)
        s.add_argument("--root", required=True)
        s.add_argument("--decomp", help="decomp checkout (default: root/decomp)")
        s.add_argument("--unit", default="")
        s.add_argument("--out", required=True)
        s.add_argument("--clang", default="clang")
        s.add_argument("--cflag", action="append", default=[])
        s.add_argument("--src", default="", help="a standalone source instead of a mirror unit")
        if name == "abi":
            s.add_argument("--zig-header", default="", help="header declaring Zig function exports")
            s.add_argument("--zig-source", action="append", default=[], help="Zig source whose exports must be declared")
        if name == "build":
            s.add_argument("--abi")
            s.add_argument("--opt", default="O0")
            s.add_argument("--auto-init", choices=("pattern", "zero"), help="initialize rewritten mirror locals too; retain uninitialized-use diagnostics")
            s.add_argument("--stack-scan", nargs="?", const="warn", choices=("warn", "trap"),
                           help="array-bound diagnostics (tools/stack_scan.py) kept in <out>.stackscan; trap also compiles the checks in: an out-of-range array access traps (ud2)")
            s.add_argument("--launcher", default="", help="command that wraps the final compile (ccache; ee_float_cc.py), words joined by '|'")
            s.add_argument("--check", action="store_true", help="P4_GUEST_CHECK: faults on a host pointer stored in guest memory")
            s.add_argument("--keep-i", action="store_true")
            s.add_argument("--generate-only", action="store_true", help="write rewritten source and census only; do not compile an object")
    s = sub.add_parser("merge")
    s.add_argument("--clang", default="clang")
    s.add_argument("--gen", required=True)
    s.add_argument("--root", required=True)
    s.add_argument("--decomp", help="decomp checkout (default: root/decomp)")
    s.add_argument("--abi-files", required=True, help="one live per-source ABI JSON path per line; stale build-directory files are not inputs")
    s.add_argument("--out", required=True)
    s = sub.add_parser("report")
    s.add_argument("--dir", required=True)
    s.add_argument("--baseline")
    s.add_argument("--census-baseline", help="fail when a unit's rewriter rule counts differ from this file (config/port64_census.txt)")
    s.add_argument("--census-refresh", help="write the baseline from the build's counts (review the diff)")
    s.add_argument("--clang", default="clang", help="the build's compiler: the census baseline of that clang major is the one checked")
    s.add_argument("--active-units", help="file listing the units of the current build, one per line: only these are compared (a stale .census of a dropped unit is ignored)")
    s.add_argument("--rw-clean-units", help="gen/rw_clean_units.txt: `<unit> active|inactive` for the units the RenderWare clean switch governs (docs/rw_clean.md)")
    s.add_argument("--rw-clean-stripped", help="the mirror's src/rwclean/stripped_units.txt: units a selected clean subsystem changed (absent when none is selected)")
    a = ap.parse_args()
    {"abi": cmd_abi, "merge": cmd_merge, "build": cmd_build, "report": cmd_report}[a.cmd](a)


if __name__ == "__main__":
    main()
