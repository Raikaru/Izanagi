#!/usr/bin/env python3
"""Content-addressed fast path for whole build steps.

remote_check.sh exports P4PC_TREE_DIGEST: the sha256 of the exact checked-out source commit's git
tree object and the pinned decomp tree object. With P4PC_BUILD_CACHE_DIR set (the toolchain cache)
and P4PC_BUILD_CACHE_DISABLE / P4PC_FASTPATH_DISABLE not set, a step that names its exact inputs
restores its complete outputs from the build cache without running the Python/clang work again.
No tree digest or no cache directory means disabled: the old path runs unchanged.

Entries live in the same immutable, sha256-verified build cache as tools/build_cache.py (so the
host janitor's size cap and age-out cover them) under the kind "fast.<kind>". A fast-path key is
the step's inputs plus this module's version; its request intentionally omits P4PC_BUILD_PROFILE so
identical content shared by two scopes (e.g. the mirror of an x64 and an x64w check) has one entry.
A corrupt or unreadable entry is logged and treated as a miss; the caller recomputes cold.
"""
import argparse
import hashlib
import io
import json
import os
import sys
import tarfile
import time

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import build_cache


def tree_digest():
    value = os.environ.get("P4PC_TREE_DIGEST", "")
    if len(value) != 64 or any(ch not in "0123456789abcdef" for ch in value):
        return ""
    return value


def tree():
    """Short name used by the step wrappers."""
    return tree_digest()


def enabled():
    return (bool(tree_digest()) and build_cache.enabled()
            and os.environ.get("P4PC_FASTPATH_DISABLE", "") != "1")


def digest(data):
    return hashlib.sha256(data).hexdigest()


def file_digest(path):
    return build_cache.file_digest(path) if os.path.isfile(path) else ""


MIRROR_STAMP = "mirror.fastpath-stamp"


def mirror_stamp_path(gen):
    return os.path.join(str(gen), MIRROR_STAMP)


def clear_mirror_stamp(gen):
    """Called whenever a mirror step starts: a stamp never outlives the mirror files it names."""
    try:
        os.unlink(mirror_stamp_path(gen))
    except OSError:
        pass


def write_mirror_stamp(gen, payload):
    """Record the sha256 of the exact mirror payload (the verified tar of every generated mirror file) now on disk."""
    write_bytes_if_changed(mirror_stamp_path(gen), digest(bytes(payload)).encode("ascii"))


def mirror_stamp(gen):
    """The digest of the mirror in `gen`, or "" when it is unknown (the step then takes the cold path)."""
    try:
        with open(mirror_stamp_path(gen), "rb") as stream:
            value = stream.read().decode("ascii").strip()
    except (OSError, UnicodeDecodeError):
        return ""
    return value if len(value) == 64 and all(ch in "0123456789abcdef" for ch in value) else ""


def versions(*paths):
    existing = [path for path in paths if path and os.path.exists(path)]
    return build_cache.versions(*existing) if existing else {}


def compiler_identity(compiler):
    return build_cache.compiler_identity(compiler)


def _log(result, kind, label=""):
    """One audit line `<hit|miss|bypass|corrupt|error> <kind> [<unit or output name>]` (append-only; small writes are atomic)."""
    path = os.environ.get("P4PC_FAST_LOG", "")
    if not path:
        return
    try:
        directory = os.path.dirname(os.path.abspath(path))
        if directory:
            os.makedirs(directory, exist_ok=True)
        fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_APPEND, 0o644)
        try:
            text = "%s %s" % (result, kind)
            if label:
                text += " " + "".join(ch if ch.isalnum() or ch in "._-/" else "_" for ch in os.path.basename(label))
            os.write(fd, (text + "\n").encode("ascii"))
        finally:
            os.close(fd)
    except OSError:
        pass


def bypass(kind, label=""):
    """A step that cannot name all of its inputs (no mirror stamp, an input it cannot hash) runs cold; counted in the audit."""
    _log("bypass", kind, label)


def _request(inputs):
    return {"fastpath_schema": 1, "fastpath_engine": build_cache.versions(__file__), "inputs": inputs}


def lookup(kind, inputs, label=""):
    """The verified payload bytes of this exact request, else None (records hit/miss in the trace and audit log)."""
    if not enabled():
        return None
    request = _request(inputs)
    with build_cache.timed("fastpath." + kind) as trace:
        trace["kind"] = kind
        try:
            data = build_cache.lookup("fast." + kind, request, shared=True)
        except build_cache.CacheCorruption:
            trace["cache"] = "corrupt"
            _log("corrupt", kind, label)
            return None
        except (OSError, ValueError, TypeError) as error:
            # An unreadable cache (permissions, a vanished directory) is never a build failure: the step runs cold.
            trace["cache"] = "error"
            trace["error"] = str(error)
            _log("error", kind, label)
            return None
        if data is None:
            trace["cache"] = "miss"
            _log("miss", kind, label)
            return None
        trace["cache"] = "hit"
        _log("hit", kind, label)
        return data


def publish(kind, inputs, data, label=""):
    """Publish the payload of a computed step (atomic, immutable; an existing entry is kept)."""
    if not enabled() or not isinstance(data, (bytes, bytearray)):
        return
    request = _request(inputs)
    for attempt in range(3):
        try:
            build_cache.run_bytes("fast." + kind, request, lambda: bytes(data), shared=True)
            return
        except build_cache.CacheCorruption:
            _log("corrupt-publish", kind, label)
            return
        except (OSError, ValueError, TypeError):
            # A failed publish (full disk, permissions, a virus scanner holding the new entry on Windows) costs only the
            # entry, never the build: retried twice, then dropped.
            if attempt == 2:
                _log("error-publish", kind, label)
            else:
                time.sleep(0.05 * (attempt + 1))


def pack_files(files):
    """files: {name: bytes} -> tar bytes (members sorted; only plain relative names)."""
    buffer = io.BytesIO()
    with tarfile.open(fileobj=buffer, mode="w") as archive:
        for name in sorted(files):
            data = files[name]
            info = tarfile.TarInfo(name)
            info.size = len(data)
            info.mode = 0o644
            archive.addfile(info, io.BytesIO(data))
    return buffer.getvalue()


def unpack_files(data):
    """tar bytes -> {name: bytes}; only plain relative file members are accepted."""
    out = {}
    with tarfile.open(fileobj=io.BytesIO(data), mode="r:") as archive:
        for member in archive.getmembers():
            name = member.name
            parts = name.replace("\\", "/").split("/")
            if (not member.isfile() or name.startswith("/") or ".." in parts or "\\" in name):
                raise ValueError("unsafe fast-path member %r" % (name,))
            handle = archive.extractfile(member)
            if handle is not None:
                out[name] = handle.read()
    return out


def write_bytes_if_changed(path, data):
    try:
        with open(path, "rb") as existing:
            if existing.read() == data:
                return
    except OSError:
        pass
    directory = os.path.dirname(os.path.abspath(path))
    if directory:
        os.makedirs(directory, exist_ok=True)
    temporary = path + ".fasttmp.%d" % os.getpid()
    with open(temporary, "wb") as output:
        output.write(data)
    os.replace(temporary, path)


CONFIGURE_STAMP = ".p4pc-configure-stamp"
_CONFIGURE_ENV = ("PATH", "CC", "CXX", "CFLAGS", "CXXFLAGS", "LDFLAGS", "P4_ZIG", "P4PC_RW_CLEAN", "P4PC_LLVM_MINGW",
                  "P4PC_BUILD_TOOLCHAIN_ID", "SOURCE_DATE_EPOCH")


def configure_key(args):
    """The identity of one `cmake` configure: the exact tree, every argument, the environment CMake reads, the image and the
    size of the retail image named by -DP4_RETAIL (a configure-time probe)."""
    retail = ""
    for word in args:
        if word.startswith("-DP4_RETAIL="):
            try:
                retail = str(os.stat(word.split("=", 1)[1]).st_size)
            except OSError:
                retail = "absent"
    return digest(build_cache.canonical({"schema": 1, "tree": tree_digest(), "args": list(args), "retail": retail,
                                         "env": {name: os.environ.get(name, "") for name in _CONFIGURE_ENV}}))


def configure_stamp(action, build, args):
    """check: 0 when this build directory was configured by exactly this configure and nothing was dropped since; write: record
    a configure that has just succeeded. A directory without its manifest, or any switch that disables the fast path, never skips."""
    stamp = os.path.join(build, CONFIGURE_STAMP)
    if not enabled():
        return 1
    if action == "write":
        write_bytes_if_changed(stamp, configure_key(args).encode("ascii"))
        return 0
    if not (os.path.isfile(os.path.join(build, "build.ninja")) and os.path.isfile(os.path.join(build, "CMakeCache.txt"))):
        return 1
    try:
        with open(stamp, "rb") as stream:
            return 0 if stream.read().decode("ascii") == configure_key(args) else 1
    except (OSError, UnicodeDecodeError):
        return 1


def disabled_reason():
    if os.environ.get("P4PC_BUILD_CACHE_DISABLE", "") == "1":
        return "P4PC_BUILD_CACHE_DISABLE=1"
    if os.environ.get("P4PC_FASTPATH_DISABLE", "") == "1":
        return "P4PC_FASTPATH_DISABLE=1"
    if not os.environ.get("P4PC_BUILD_CACHE_DIR"):
        return "no build cache"
    if not tree_digest():
        return "no tree digest"
    return ""


def summarize(path):
    """One audit line: `P4PC fastpath: <kind> hit=N miss=M; ...; total hit=N miss=M` (never raises)."""
    counts = {}
    try:
        if path and os.path.isfile(path):
            with open(path, "r", encoding="ascii", errors="replace") as stream:
                for line in stream:
                    parts = line.split()
                    if len(parts) >= 2:
                        row = counts.setdefault(parts[1], {"hit": 0, "miss": 0, "corrupt": 0, "error": 0, "bypass": 0})
                        key = parts[0] if parts[0] in row else (
                            "corrupt" if parts[0].startswith("corrupt") else "error" if parts[0].startswith("error") else None)
                        if key:
                            row[key] += 1
    except OSError:
        pass
    reason = disabled_reason()
    rows = []
    totals = {"hit": 0, "miss": 0, "corrupt": 0, "error": 0, "bypass": 0}
    for kind in sorted(counts):
        row = counts[kind]
        text = "%s hit=%d miss=%d" % (kind, row["hit"], row["miss"])
        for extra in ("corrupt", "error", "bypass"):
            if row[extra]:
                text += " %s=%d" % (extra, row[extra])
            totals[extra] += row[extra]
        totals["hit"] += row["hit"]
        totals["miss"] += row["miss"]
        rows.append(text)
    total = "total hit=%d miss=%d" % (totals["hit"], totals["miss"])
    for extra in ("corrupt", "error", "bypass"):
        if totals[extra]:
            total += " %s=%d" % (extra, totals[extra])
    state = "disabled (%s)" % reason if reason else ""
    return "P4PC fastpath: " + "; ".join(([state] if state else []) + rows + [total])


_COFF_MACHINES = (b"\x64\x86", b"\x4c\x01", b"\x64\xaa")   # x86-64, i386, ARM64


def object_digest(path):
    """sha256 of an object file. A COFF object's header holds the wall-clock time of the compile (bytes 4-7; the linker zeroes
    it), so two compiles of one input differ there: it is hashed as zero. Every other byte counts."""
    with open(path, "rb") as stream:
        data = stream.read()
    if data[:2] in _COFF_MACHINES and len(data) >= 8:
        data = data[:4] + b"\0\0\0\0" + data[8:]
    return digest(data)


def mirror_tree_digest(gen):
    """sha256 over the sorted names and file digests of <gen>/decomp, the mirror as it is on disk (independent of any cache)."""
    rows = []
    base = os.path.join(gen, "decomp")
    try:
        for directory, _dirs, files in os.walk(base):
            for filename in files:
                path = os.path.join(directory, filename)
                rows.append("%s %s" % (os.path.relpath(path, base).replace(os.sep, "/"), build_cache.file_digest(path)))
    except OSError:
        pass
    rows.sort()
    return digest("\n".join(rows).encode("utf-8")), len(rows)


def outputs_digest(gen, listing=""):
    """`P4PC build outputs: objects=N sha256=H`: H covers the sorted names and sha256 of every 64-bit unit object under
    <gen>/obj64*/ (the build's compiled mirror; COFF compile timestamps zeroed), so two builds of one tree (cold, cached)
    compare by one line of their logs."""
    rows = []
    try:
        for name in sorted(os.listdir(gen)):
            base = os.path.join(gen, name)
            if not name.startswith("obj64") or not os.path.isdir(base):
                continue
            for directory, _dirs, files in os.walk(base):
                for filename in files:
                    if filename.endswith(".o"):
                        path = os.path.join(directory, filename)
                        rel = os.path.relpath(path, gen).replace(os.sep, "/")
                        rows.append("%s %s" % (rel, object_digest(path)))
    except OSError:
        pass
    rows.sort()
    if listing:
        try:
            with open(listing, "w", encoding="utf-8", newline="\n") as stream:
                stream.write("\n".join(rows) + ("\n" if rows else ""))
        except OSError:
            pass
    mirror, mirror_files = mirror_tree_digest(gen)
    return "P4PC build outputs: objects=%d sha256=%s mirror=%s files=%d" % (
        len(rows), digest("\n".join(rows).encode("utf-8")), mirror, mirror_files)


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    sub = parser.add_subparsers(dest="cmd", required=True)
    summary = sub.add_parser("summary")
    summary.add_argument("path", nargs="?", default="")
    configure = sub.add_parser("configure-stamp", help="check|write the stamp of a build directory's cmake configure")
    configure.add_argument("action", choices=("check", "write", "clear"))
    configure.add_argument("build")
    configure.add_argument("args", nargs=argparse.REMAINDER)
    summary.add_argument("--list", default="", help="with --gen: also write every object's name and sha256 here")
    summary.add_argument("--gen", default="", help="a build's gen/ directory: also print the digest of its 64-bit unit objects")
    args = parser.parse_args()
    if args.cmd == "configure-stamp":
        words = args.args[1:] if args.args[:1] == ["--"] else args.args
        if args.action == "clear":
            try:
                os.unlink(os.path.join(args.build, CONFIGURE_STAMP))
            except OSError:
                pass
            return 0
        return configure_stamp(args.action, args.build, words)
    if args.cmd == "summary":
        print(summarize(args.path or os.environ.get("P4PC_FAST_LOG", "")))
        if args.gen:
            print(outputs_digest(args.gen, args.list))
    return 0


if __name__ == "__main__":
    sys.exit(main())
