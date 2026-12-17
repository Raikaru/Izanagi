#!/usr/bin/env python3
"""Content-addressed whole-step build fast path: verified bytes, exact keys, cold fallback, audit."""
from contextlib import redirect_stderr
import copy
import io
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile
import tempfile
from types import SimpleNamespace
import unittest
from unittest import mock

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "tools"))
sys.path.insert(0, str(ROOT / "tools/port64"))
import build_cache
import build_fastpath as fastpath
import gen_port
import unit64

STAMP = "e" * 64


class FastPathFixture(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory(prefix="p4pc-fastpath-")
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.cache = self.root / "cache"
        self.log = self.root / "fastpath.log"
        self.environment = mock.patch.dict(os.environ, {
            "P4PC_BUILD_CACHE_DIR": str(self.cache),
            "P4PC_BUILD_CACHE_DISABLE": "0",
            "P4PC_FASTPATH_DISABLE": "",
            "P4PC_BUILD_PROFILE": "fixture",
            "P4PC_BUILD_TOOLCHAIN_ID": "sha256:" + "1" * 64,
            "P4PC_BUILD_TRACE_DIR": "",
            "P4PC_BUILD_UNIT": "",
            "P4PC_TREE_DIGEST": "a" * 64,
            "P4PC_FAST_LOG": str(self.log),
        })
        self.environment.start()
        self.addCleanup(self.environment.stop)
        for name in ("P4_PORT64_TARGET", "P4_PORT64_PIC", "P4_PORT64_DEBUG", "EE_FLOAT_MODE", "P4_EE_FLOAT_REPORT",
                     "P4PC_ZIG_CC", "SOURCE_DATE_EPOCH"):
            patcher = mock.patch.dict(os.environ)
            patcher.start()
            self.addCleanup(patcher.stop)
            os.environ.pop(name, None)

    def entries(self):
        return sorted(self.cache.glob("entries/*/*"))

    def log_lines(self):
        """The audit lines without their unit label: `<result> <kind>`."""
        lines = self.log.read_text(encoding="ascii").splitlines() if self.log.exists() else []
        return [" ".join(line.split()[:2]) for line in lines]

    def raw_log(self):
        return self.log.read_text(encoding="ascii").splitlines() if self.log.exists() else []


class PackTest(FastPathFixture):
    def test_pack_roundtrip_and_unsafe_members_rejected(self):
        files = {"a.json": b"{}\n", "dir/b.d": b"target: x\n"}
        payload = fastpath.pack_files(files)
        self.assertEqual(fastpath.unpack_files(payload), files)
        # deterministic tar bytes for the same mapping
        self.assertEqual(fastpath.pack_files(dict(reversed(list(files.items())))), payload)
        bad = fastpath.pack_files({"../escape": b"x"})
        with self.assertRaises(ValueError):
            fastpath.unpack_files(bad)
        self.assertFalse((self.root / "escape").exists())


class CacheTest(FastPathFixture):
    def test_hit_miss_audit_and_shared_profile(self):
        inputs = {"tree": fastpath.tree(), "unit": "x.c", "flags": ["-O2"]}
        self.assertIsNone(fastpath.lookup("x64.abi", inputs))
        fastpath.publish("x64.abi", inputs, b"abi-bytes")
        self.assertEqual(fastpath.lookup("x64.abi", inputs), b"abi-bytes")
        with mock.patch.dict(os.environ, P4PC_BUILD_PROFILE="another-profile"):
            self.assertEqual(fastpath.lookup("x64.abi", inputs), b"abi-bytes")
        changed = dict(inputs, flags=["-O0"])
        self.assertIsNone(fastpath.lookup("x64.abi", changed))
        with mock.patch.dict(os.environ, P4PC_TREE_DIGEST="b" * 64):
            self.assertIsNone(fastpath.lookup("x64.abi", dict(inputs, tree=fastpath.tree())))
        lines = self.log_lines()
        self.assertEqual(lines.count("hit x64.abi"), 2)
        self.assertEqual(lines.count("miss x64.abi"), 3)
        fastpath.bypass("x64.build")
        summary = fastpath.summarize(str(self.log))
        self.assertEqual(summary, "P4PC fastpath: x64.abi hit=2 miss=3; x64.build hit=0 miss=0 bypass=1; total hit=2 miss=3 bypass=1")
        # default build_cache keys still separate profiles
        build_cache.run_bytes("profile-fixture", {"x": 1}, lambda: b"one")
        with mock.patch.dict(os.environ, P4PC_BUILD_PROFILE="other-profile"):
            self.assertIsNone(build_cache.lookup("profile-fixture", {"x": 1}))
            build_cache.run_bytes("profile-fixture", {"x": 1}, lambda: b"one", shared=True)
            self.assertEqual(build_cache.lookup("profile-fixture", {"x": 1}, shared=True), b"one")

    def test_off_switches_and_invalid_tree_disable_without_entries(self):
        cases = ({"P4PC_TREE_DIGEST": ""}, {"P4PC_TREE_DIGEST": "z" * 64}, {"P4PC_FASTPATH_DISABLE": "1"},
                 {"P4PC_BUILD_CACHE_DISABLE": "1"})
        for environment in cases:
            with self.subTest(environment=environment), mock.patch.dict(os.environ, environment):
                self.assertFalse(fastpath.enabled())
                self.assertIsNone(fastpath.lookup("mirror", {"x": 1}))
                fastpath.publish("mirror", {"x": 1}, b"data")
                self.assertEqual(self.entries(), [])
                self.assertEqual(self.log_lines(), [])
                line = fastpath.summarize(str(self.log))
                self.assertRegex(line, r"^P4PC fastpath: disabled \(.+\); total hit=0 miss=0$")
        with mock.patch.dict(os.environ, P4PC_FASTPATH_DISABLE="1"):
            self.assertIn("P4PC_FASTPATH_DISABLE=1", fastpath.summarize(""))
        with mock.patch.dict(os.environ, P4PC_BUILD_CACHE_DISABLE="1"):
            self.assertIn("P4PC_BUILD_CACHE_DISABLE=1", fastpath.summarize(""))

    def test_audit_line_without_steps_still_reports_totals(self):
        self.assertEqual(fastpath.summarize(str(self.log)), "P4PC fastpath: total hit=0 miss=0")
        self.assertEqual(fastpath.summarize(str(self.root / "missing.log")), "P4PC fastpath: total hit=0 miss=0")

    def test_corrupt_entry_is_a_miss_and_never_replaced(self):
        inputs = {"tree": fastpath.tree(), "x": 2}
        fastpath.publish("mirror", inputs, b"good")
        entry, = self.entries()
        for damage in ("payload", "manifest", "extra-member"):
            with self.subTest(damage=damage):
                (entry / "payload.z").write_bytes(b"corrupted") if damage == "payload" else None
                if damage == "manifest":
                    (entry / "manifest.json").write_bytes(b"{}")
                if damage == "extra-member":
                    (entry / "extra").write_bytes(b"x")
                before = {p.name: p.read_bytes() for p in entry.iterdir()}
                self.assertIsNone(fastpath.lookup("mirror", inputs))
                fastpath.publish("mirror", inputs, b"replacement")
                self.assertEqual({p.name: p.read_bytes() for p in entry.iterdir()}, before)
        self.assertIn("corrupt mirror", self.log_lines())
        self.assertIn("corrupt-publish mirror", self.log_lines())
        self.assertIn("corrupt=", fastpath.summarize(str(self.log)))

    def test_outputs_digest_names_every_64_bit_object(self):
        gen = self.root / "gen"
        for relative, data in (("obj64/units/a.c.64.o", b"A"), ("obj64w/units/b.c.64.o", b"B"),
                               ("obj64/units/a.c.64.o.i", b"ignored"), ("objects.txt", b"ignored")):
            (gen / relative).parent.mkdir(parents=True, exist_ok=True)
            (gen / relative).write_bytes(data)
        line = fastpath.outputs_digest(str(gen))
        self.assertTrue(line.startswith("P4PC build outputs: objects=2 sha256="), line)
        self.assertRegex(line, r" mirror=[0-9a-f]{64} files=0$")
        (gen / "decomp/src").mkdir(parents=True)
        (gen / "decomp/src/u.c").write_bytes(b"int x;\n")
        with_mirror = fastpath.outputs_digest(str(gen))
        self.assertRegex(with_mirror, r" files=1$")
        (gen / "decomp/src/u.c").write_bytes(b"int y;\n")
        self.assertNotEqual(fastpath.outputs_digest(str(gen)), with_mirror)
        (gen / "decomp/src/u.c").unlink()
        (gen / "decomp/src").rmdir()
        (gen / "decomp").rmdir()
        (gen / "obj64/units/a.c.64.o").write_bytes(b"A2")
        self.assertNotEqual(fastpath.outputs_digest(str(gen)), line)
        self.assertTrue(fastpath.outputs_digest(str(self.root / "none")).startswith("P4PC build outputs: objects=0"))

    def test_outputs_digest_ignores_only_the_coff_compile_timestamp(self):
        gen = self.root / "gen"
        (gen / "obj64w/units").mkdir(parents=True)
        (gen / "obj64/units").mkdir(parents=True)
        coff = b"\x64\x86\x05\x00" + b"\x11\x22\x33\x44" + b"rest of the object"
        (gen / "obj64w/units/a.64.o").write_bytes(coff)
        (gen / "obj64/units/b.64.o").write_bytes(b"\x7fELF" + b"\x11\x22\x33\x44" + b"elf object")
        first = fastpath.outputs_digest(str(gen))
        (gen / "obj64w/units/a.64.o").write_bytes(coff[:4] + b"\x99\x88\x77\x66" + coff[8:])   # another compile's time
        self.assertEqual(fastpath.outputs_digest(str(gen)), first)
        (gen / "obj64w/units/a.64.o").write_bytes(coff[:8] + b"REST of the object")               # any other byte
        self.assertNotEqual(fastpath.outputs_digest(str(gen)), first)
        (gen / "obj64w/units/a.64.o").write_bytes(coff)
        (gen / "obj64/units/b.64.o").write_bytes(b"\x7fELF" + b"\x99\x88\x77\x66" + b"elf object")  # ELF bytes all count
        self.assertNotEqual(fastpath.outputs_digest(str(gen)), first)


class MirrorStampTest(FastPathFixture):
    def test_stamp_roundtrip_and_validation(self):
        gen = self.root / "gen"
        gen.mkdir()
        self.assertEqual(fastpath.mirror_stamp(gen), "")
        fastpath.write_mirror_stamp(gen, b"payload")
        stamp = fastpath.mirror_stamp(gen)
        self.assertEqual(stamp, fastpath.digest(b"payload"))
        fastpath.clear_mirror_stamp(gen)
        self.assertEqual(fastpath.mirror_stamp(gen), "")
        Path(fastpath.mirror_stamp_path(gen)).write_text("not a digest")
        self.assertEqual(fastpath.mirror_stamp(gen), "")


def fake_args(namespace, **changes):
    value = copy.copy(namespace)
    for key, new in changes.items():
        setattr(value, key, new)
    return value


class Unit64FastPathTest(FastPathFixture):
    def setUp(self):
        super().setUp()
        self.gen = self.root / "gen"
        self.gen.mkdir()
        (self.gen / "units.txt").write_text("src/sample.c\n")
        (self.gen / fastpath.MIRROR_STAMP).write_text(STAMP)

    def abi_args(self, directory):
        return SimpleNamespace(gen=str(self.gen), root=str(self.root), unit="sample.c", src="",
                               zig_header="", zig_source=[], cflag=[], clang="clang",
                               out=str(directory / "abi" / "sample.c.abi.json"))

    def abi_impl(self, calls):
        def fake_impl(a):
            Path(a.out).parent.mkdir(parents=True, exist_ok=True)
            Path(a.out).write_bytes(b'{"sample": 1}\n')
            Path(a.out + ".d").write_bytes(b"sample.c.abi.json: " + a.unit.encode() + b"\n")
            calls.append(1)
        return mock.patch.object(unit64, "_cmd_abi_impl", side_effect=fake_impl)

    def test_abi_fast_path_restores_identical_bytes(self):
        directory = self.root / "abi-work"
        args = self.abi_args(directory)
        calls = []
        with self.abi_impl(calls):
            unit64.cmd_abi(args)
            cold = (Path(args.out).read_bytes(), Path(args.out + ".d").read_bytes())
            Path(args.out).unlink()
            Path(args.out + ".d").unlink()
            unit64.cmd_abi(args)
            self.assertEqual(len(calls), 1)
            self.assertEqual((Path(args.out).read_bytes(), Path(args.out + ".d").read_bytes()), cold)
        self.assertEqual(self.log_lines(), ["miss x64.abi", "hit x64.abi"])

    def test_abi_every_input_flip_misses(self):
        directory = self.root / "abi-work"
        base = self.abi_args(directory)
        calls = []
        flips = {
            "tree digest": ({"P4PC_TREE_DIGEST": "c" * 64}, {}),
            "toolchain image": ({"P4PC_BUILD_TOOLCHAIN_ID": "sha256:" + "2" * 64}, {}),
            "target": ({"P4_PORT64_TARGET": "--target=aarch64-linux-gnu"}, {}),
            "zig cc": ({"P4PC_ZIG_CC": "1"}, {}),
            "compiler": ({}, {"clang": "clang-other"}),
            "flag": ({}, {"cflag": ["-DFLIP=1"]}),
            "unit": ({}, {"unit": "other.c"}),
            "output path": ({}, {"out": str(directory / "elsewhere" / "sample.abi.json")}),
        }
        with self.abi_impl(calls):
            unit64.cmd_abi(base)
            self.assertEqual(len(calls), 1)
            for name, (environment, changes) in flips.items():
                with self.subTest(flip=name), mock.patch.dict(os.environ, environment):
                    before = len(calls)
                    unit64.cmd_abi(fake_args(base, **changes))
                    self.assertEqual(len(calls), before + 1, name)
            for name, writer in (("mirror stamp", lambda: (self.gen / fastpath.MIRROR_STAMP).write_text("f" * 64)),
                                 ("units.txt", lambda: (self.gen / "units.txt").write_text("src/sample.c\nsrc/new.c\n"))):
                with self.subTest(flip=name):
                    writer()
                    before = len(calls)
                    unit64.cmd_abi(base)
                    self.assertEqual(len(calls), before + 1, name)
                    unit64.cmd_abi(base)  # the flipped state is itself cached afterwards
                    self.assertEqual(len(calls), before + 1, name)

    def test_abi_unknown_mirror_runs_cold_and_is_audited(self):
        directory = self.root / "abi-work"
        args = self.abi_args(directory)
        calls = []
        (self.gen / fastpath.MIRROR_STAMP).unlink()
        with self.abi_impl(calls):
            unit64.cmd_abi(args)
            unit64.cmd_abi(args)
        self.assertEqual(len(calls), 2)
        self.assertEqual(self.entries(), [])
        self.assertEqual(self.log_lines(), ["bypass x64.abi", "bypass x64.abi"])

    def test_abi_of_port_sources_and_zig_modules_always_runs(self):
        """A --src / Zig-module ABI reads headers that configure generates outside the tree identity: never a whole-step entry."""
        directory = self.root / "abi-src"
        directory.mkdir()
        source = directory / "witness.c"
        source.write_text("int one(void) { return 1; }\n")
        cases = (dict(unit="", src=str(source), zig_header=""),
                 dict(unit="", src="", zig_header=str(directory / "exports.h"), zig_source=[str(source)]))
        for changes in cases:
            with self.subTest(changes=changes):
                args = fake_args(self.abi_args(directory), **changes)
                calls = []
                with self.abi_impl(calls):
                    unit64.cmd_abi(args)
                    unit64.cmd_abi(args)
                self.assertEqual(len(calls), 2)
        self.assertEqual(self.entries(), [])
        self.assertEqual(len([line for line in self.log_lines() if line.startswith("bypass x64.abi")]), 4)

    def test_abi_corrupt_entry_falls_back_to_the_cold_step(self):
        directory = self.root / "abi-work"
        args = self.abi_args(directory)
        calls = []
        with self.abi_impl(calls):
            unit64.cmd_abi(args)
            cold = (Path(args.out).read_bytes(), Path(args.out + ".d").read_bytes())
            entry, = self.entries()
            (entry / "payload.z").write_bytes(b"corrupt")
            Path(args.out).unlink()
            Path(args.out + ".d").unlink()
            unit64.cmd_abi(args)
            self.assertEqual(len(calls), 2)
            self.assertEqual((Path(args.out).read_bytes(), Path(args.out + ".d").read_bytes()), cold)
            self.assertEqual((entry / "payload.z").read_bytes(), b"corrupt")  # never replaced
        self.assertIn("corrupt x64.abi", self.log_lines())

    def test_abi_switches_run_the_cold_step_without_entries(self):
        directory = self.root / "abi-work"
        args = self.abi_args(directory)
        calls = []
        with self.abi_impl(calls):
            for environment in ({"P4PC_FASTPATH_DISABLE": "1"}, {"P4PC_BUILD_CACHE_DISABLE": "1"}, {"P4PC_TREE_DIGEST": ""}):
                with mock.patch.dict(os.environ, environment):
                    unit64.cmd_abi(args)
                    unit64.cmd_abi(args)
        self.assertEqual(len(calls), 6)
        self.assertEqual(self.entries(), [])

    # ---- build / compile ----
    def build_args(self, directory):
        abi = directory / "abi.json"
        abi.parent.mkdir(parents=True, exist_ok=True)
        abi.write_text('{"abi": 1}\n')
        return SimpleNamespace(gen=str(self.gen), root=str(self.root), decomp=None, unit="sample.c",
                               out=str(directory / "obj" / "sample.c.64.o"), abi=str(abi), check=True,
                               launcher="", clang="clang", opt="O2", auto_init=None, keep_i=False,
                               src="", cflag=[], generate_only=False, stack_scan=None)

    def start_build_fixture(self, directory, text="int sample(void) { return 1; }\n"):
        original = directory / "original.i"
        original.parent.mkdir(parents=True, exist_ok=True)
        original.write_text("int sample(void) { return 0; }\n", encoding="utf-8")
        state = SimpleNamespace(runs=[], rewrites=[], text=text)

        def fake_rewrite(path, flags, work, root, syms, oracle_flags, clang, abi, deps):
            state.rewrites.append(1)
            stage = directory / ("preprocessed-%d.i" % len(state.rewrites))
            stage.write_text(state.text, encoding="utf-8")
            return str(stage), {"unsupported": "none\n", "census": "rule=1\n", "text": state.text}

        def fake_run(cc, **kwargs):
            state.runs.append(cc)
            out = cc[cc.index("-o") + 1]
            Path(out).write_bytes(b"object-bytes:" + state.text.encode() + b"\n")
            return SimpleNamespace(returncode=0, stderr="sample.c:1: warning: fixture\n")

        for patcher in (mock.patch.object(unit64, "unit_flags", return_value=(str(original), [])),
                        mock.patch.object(gen_port, "read_symbols", return_value={}),
                        mock.patch.object(gen_port, "read_port_symbols", return_value={}),
                        mock.patch.object(unit64, "rewrite_outputs", side_effect=fake_rewrite),
                        mock.patch.object(unit64.subprocess, "run", side_effect=fake_run)):
            patcher.start()
            self.addCleanup(patcher.stop)
        return state

    def read_outputs(self, args):
        return {suffix: Path(args.out + suffix).read_bytes() for suffix in ("", ".uninitialized", ".census", ".unsup")
                if Path(args.out + suffix).exists()}

    def test_build_and_compile_cache_restore_cold_bytes_across_trees(self):
        directory = self.root / "build-work"
        args = self.build_args(directory)
        state = self.start_build_fixture(directory)
        unit64.cmd_build(args)
        cold = self.read_outputs(args)
        self.assertEqual(len(state.runs), 1)
        self.assertEqual(len(state.rewrites), 1)
        self.assertFalse(Path(args.out + ".i").exists())
        for suffix in cold:
            Path(args.out + suffix).unlink()
        # exact same tree: the whole-step entry restores every file without rewriting or compiling
        unit64.cmd_build(args)
        self.assertEqual((len(state.runs), len(state.rewrites)), (1, 1))
        self.assertEqual(self.read_outputs(args), cold)
        self.assertFalse(Path(args.out + ".i").exists())
        # a new tree with the same rewritten unit: the compile cache still skips clang for the unchanged unit
        with mock.patch.dict(os.environ, P4PC_TREE_DIGEST="d" * 64):
            unit64.cmd_build(args)
        self.assertEqual((len(state.runs), len(state.rewrites)), (1, 2))
        self.assertEqual(self.read_outputs(args), cold)
        self.assertEqual(self.log_lines(), ["miss x64.build", "miss x64.compile", "hit x64.build", "miss x64.build", "hit x64.compile"])

    def test_build_every_input_flip_misses(self):
        directory = self.root / "build-work"
        base = self.build_args(directory)
        state = self.start_build_fixture(directory)
        unit64.cmd_build(base)
        flips = {
            "tree digest": ({"P4PC_TREE_DIGEST": "c" * 64}, {}),
            "toolchain image": ({"P4PC_BUILD_TOOLCHAIN_ID": "sha256:" + "2" * 64}, {}),
            "target": ({"P4_PORT64_TARGET": "--target=aarch64-linux-gnu"}, {}),
            "pic": ({"P4_PORT64_PIC": "1"}, {}),
            "debug level": ({"P4_PORT64_DEBUG": "g0"}, {}),
            "source date": ({"SOURCE_DATE_EPOCH": "1"}, {}),
            "zig cc": ({"P4PC_ZIG_CC": "1"}, {}),
            "compiler": ({}, {"clang": "clang-other"}),
            "flag": ({}, {"cflag": ["-DFLIP=1"]}),
            "opt": ({}, {"opt": "O0"}),
            "check": ({}, {"check": False}),
            "auto init": ({}, {"auto_init": "zero"}),
            "stack scan": ({}, {"stack_scan": "warn"}),
            "launcher": ({}, {"launcher": "python3|ee_float_cc.py|--modes=div"}),
            "keep .i": ({}, {"keep_i": True}),
            "unit": ({}, {"unit": "other.c"}),
            "decomp": ({}, {"decomp": str(self.root / "elsewhere")}),
        }
        for name, (environment, changes) in flips.items():
            with self.subTest(flip=name), mock.patch.dict(os.environ, environment):
                before = len(state.rewrites)
                unit64.cmd_build(fake_args(base, **changes))
                self.assertEqual(len(state.rewrites), before + 1, name)
        for name, writer in (("mirror stamp", lambda: (self.gen / fastpath.MIRROR_STAMP).write_text("f" * 64)),
                             ("units.txt", lambda: (self.gen / "units.txt").write_text("src/sample.c\nsrc/new.c\n")),
                             ("abi bytes", lambda: Path(base.abi).write_text('{"abi": 2}\n'))):
            with self.subTest(flip=name):
                writer()
                before = len(state.rewrites)
                unit64.cmd_build(base)
                self.assertEqual(len(state.rewrites), before + 1, name)

    def test_compile_cache_keys_the_rewritten_text_command_and_environment(self):
        directory = self.root / "build-work"
        base = self.build_args(directory)
        state = self.start_build_fixture(directory)
        unit64.cmd_build(base)
        self.assertEqual(len(state.runs), 1)
        with mock.patch.dict(os.environ, P4PC_TREE_DIGEST="d" * 64):
            unit64.cmd_build(base)                        # new tree, same rewritten text: reused
            self.assertEqual(len(state.runs), 1)
            for name, environment, changes in (
                    ("EE float mode", {"EE_FLOAT_MODE": "none"}, {}),
                    ("P4_ variable", {"P4_PORT64_PIC": "1"}, {}),
                    ("toolchain", {"P4PC_BUILD_TOOLCHAIN_ID": "sha256:" + "2" * 64}, {}),
                    ("opt", {}, {"opt": "O0"}),
                    ("launcher", {}, {"launcher": "python3|ee_float_cc.py|--modes=div"}),
                    ("auto init", {}, {"auto_init": "pattern"})):
                with self.subTest(flip=name), mock.patch.dict(os.environ, environment):
                    before = len(state.runs)
                    unit64.cmd_build(fake_args(base, **changes))
                    self.assertEqual(len(state.runs), before + 1, name)
            before = len(state.runs)
            state.text = "int sample(void) { return 2; }\n"  # a changed unit recompiles, and its object differs
            with mock.patch.dict(os.environ, P4PC_TREE_DIGEST="e" * 64):
                unit64.cmd_build(base)
            self.assertEqual(len(state.runs), before + 1)
            self.assertEqual(Path(base.out).read_bytes(), b"object-bytes:" + state.text.encode() + b"\n")

    def test_report_files_bypass_every_cache(self):
        """A hit would not append to the report files the rewrite and the EE launcher write."""
        for name in ("P4_EE_FLOAT_REPORT", "P4_PORT64_VOIDUSE"):
            with self.subTest(variable=name):
                directory = self.root / ("build-" + name)
                base = self.build_args(directory)
                state = self.start_build_fixture(directory)
                before = len(self.entries())
                with mock.patch.dict(os.environ, {name: str(self.root / "report.txt")}):
                    unit64.cmd_build(base)
                    unit64.cmd_build(base)
                    with mock.patch.dict(os.environ, P4PC_TREE_DIGEST="d" * 64):
                        unit64.cmd_build(base)
                self.assertEqual(len(state.runs), 3)
                self.assertEqual(len(self.entries()), before)
                self.assertIn("bypass x64.build", self.log_lines())
                self.assertIn("bypass x64.compile", self.log_lines())

    def test_standalone_src_compile_always_runs(self):
        directory = self.root / "build-work"
        base = fake_args(self.build_args(directory), unit="", src=str(directory / "witness.c"))
        state = self.start_build_fixture(directory)
        unit64.cmd_build(base)
        unit64.cmd_build(base)
        self.assertEqual(len(state.rewrites), 2)
        self.assertEqual(self.raw_log().count("bypass x64.build sample.c.64.o"), 2)

    def test_build_unknown_mirror_runs_cold(self):
        directory = self.root / "build-work"
        base = self.build_args(directory)
        state = self.start_build_fixture(directory)
        (self.gen / fastpath.MIRROR_STAMP).unlink()
        unit64.cmd_build(base)
        unit64.cmd_build(base)
        self.assertEqual(len(state.rewrites), 2)
        self.assertIn("bypass x64.build", self.log_lines())

    def test_build_corrupt_entries_fall_back_to_cold_bytes(self):
        directory = self.root / "build-work"
        args = self.build_args(directory)
        state = self.start_build_fixture(directory)
        unit64.cmd_build(args)
        cold = self.read_outputs(args)
        for entry in self.entries():                       # the whole-step entry and the compile entry
            (entry / "payload.z").write_bytes(b"corrupt")
        for suffix in cold:
            Path(args.out + suffix).unlink()
        unit64.cmd_build(args)
        self.assertEqual((len(state.runs), len(state.rewrites)), (2, 2))
        self.assertEqual(self.read_outputs(args), cold)
        lines = self.log_lines()
        self.assertIn("corrupt x64.build", lines)
        self.assertIn("corrupt x64.compile", lines)

    def test_macho_target_matches_the_rewriters_symbol_prefix(self):
        for flags in (["--target=x86_64-linux-gnu"], ["--target=aarch64-apple-darwin"], ["--target=arm64-apple-macos14"],
                      ["--target=x86_64-w64-mingw32"], ["--target=aarch64-macos"], ["--target=x86_64-macos12.0"],
                      ["-target", "aarch64-macos"], ["--target=a", "--target=x86_64-apple-darwin"], []):
            with self.subTest(flags=flags):
                self.assertEqual(unit64._macho_target(flags), bool(unit64.gr.symbol_prefix(flags)))


class MirrorFastPathTest(FastPathFixture):
    def setUp(self):
        super().setUp()
        self.decomp = self.root / "decomp"
        (self.decomp / "src").mkdir(parents=True)
        (self.decomp / "src/unit.c").write_text("void f(void) {}\n", encoding="utf-8")
        self.build = self.root / "build/gen"
        self.build.mkdir(parents=True)
        self.args = SimpleNamespace(decomp=str(self.decomp), build=str(self.build), mod_hooks=False, refresh_contracts=False)
        self.generated, self.restored, self.published = [], [], []
        self.payload = b"mirror-payload\x00"
        real_publish = fastpath.publish

        def spy_publish(kind, inputs, data):
            self.published.append((kind, data))
            return real_publish(kind, inputs, data)

        patches = [mock.patch.object(gen_port, "mirror_cache_inputs", return_value={"fixture": "inputs"}),
                   mock.patch.object(gen_port, "generate_mirror", side_effect=lambda a: self.generated.append(1) or {}),
                   mock.patch.object(gen_port, "pack_mirror", return_value=self.payload),
                   mock.patch.object(gen_port, "restore_mirror", side_effect=lambda b, p: self.restored.append(p)),
                   mock.patch.object(fastpath, "publish", side_effect=spy_publish)]
        for patcher in patches:
            patcher.start()
            self.addCleanup(patcher.stop)

    def test_hook_restores_on_hit_publishes_on_miss_and_writes_the_stamp(self):
        stamp = Path(fastpath.mirror_stamp_path(self.build))
        with redirect_stderr(io.StringIO()):
            gen_port.cmd_mirror(self.args)
            self.assertEqual(stamp.read_text(), fastpath.digest(self.payload))
            stamp.unlink()
            gen_port.cmd_mirror(self.args)
        self.assertEqual(len(self.generated), 1)
        self.assertEqual(self.restored, [self.payload])
        self.assertEqual(self.published, [("mirror", self.payload)])
        self.assertEqual(stamp.read_text(), fastpath.digest(self.payload))
        self.assertEqual(fastpath.lookup("mirror", gen_port.mirror_fast_inputs(self.args, self.decomp, self.build)), self.payload)

    def test_mirror_inputs_track_hook_mode_tree_and_contracts(self):
        base = gen_port.mirror_fast_inputs(self.args, self.decomp, self.build)
        self.assertEqual(base["tree"], "a" * 64)
        hooked = gen_port.mirror_fast_inputs(SimpleNamespace(**dict(vars(self.args), mod_hooks=True)), self.decomp, self.build)
        self.assertNotEqual(build_cache.canonical(base), build_cache.canonical(hooked))
        (self.build / "units.txt").write_text("a.c\n")
        self.assertNotEqual(build_cache.canonical(base), build_cache.canonical(
            gen_port.mirror_fast_inputs(self.args, self.decomp, self.build)))
        with mock.patch.dict(os.environ, P4PC_TREE_DIGEST="b" * 64):
            self.assertEqual(gen_port.mirror_fast_inputs(self.args, self.decomp, self.build)["tree"], "b" * 64)

    def test_any_mirror_run_without_a_verified_payload_drops_the_stamp(self):
        stamp = Path(fastpath.mirror_stamp_path(self.build))
        for environment, refresh in (({"P4PC_BUILD_CACHE_DISABLE": "1"}, False), ({}, True)):
            with self.subTest(environment=environment, refresh=refresh):
                stamp.write_text(STAMP)
                with mock.patch.dict(os.environ, environment), redirect_stderr(io.StringIO()):
                    gen_port.cmd_mirror(SimpleNamespace(**dict(vars(self.args), refresh_contracts=refresh)))
                self.assertFalse(stamp.exists())

    def test_corrupt_mirror_entry_recomputes_and_keeps_the_entry(self):
        with redirect_stderr(io.StringIO()):
            gen_port.cmd_mirror(self.args)
            entry = build_cache._locate("fast.mirror", fastpath._request(
                gen_port.mirror_fast_inputs(self.args, self.decomp, self.build)), shared=True)[2]
            (entry / "payload.z").write_bytes(b"corrupt")
            self.generated.clear()
            fastpath.clear_mirror_stamp(self.build)
            gen_port.cmd_mirror(self.args)
        self.assertIn("corrupt mirror", self.log_lines())
        self.assertEqual((entry / "payload.z").read_bytes(), b"corrupt")
        self.assertTrue(Path(fastpath.mirror_stamp_path(self.build)).exists())


class MirrorPrefixTest(FastPathFixture):
    """The mirror's passes before the first reader of the port's own src/ and include/ are restored from the cache."""

    def setUp(self):
        super().setUp()
        self.port = self.root / "port"
        (self.port / "config").mkdir(parents=True)
        (self.port / "overrides").mkdir()
        (self.port / "src").mkdir()
        (self.port / "include").mkdir()
        self.contracts_file = self.port / "config/mirror_contracts.json"
        self.facts = {"pass_a": {"src/u.c": {"input_sha256": "0" * 64, "hunks": [[1, 1, "1" * 64, "2" * 64]]}}}
        self.contracts_file.write_text(json.dumps(self.facts))
        (self.port / "config/mirror_fixes.txt").write_text("fix one\n")
        (self.port / "overrides/00100000.c").write_text("int override(void) { return 1; }\n")
        (self.port / "src/native.c").write_text("float native(void) { return 1; }\n")
        (self.port / "include/native.h").write_text("float native(void);\n")
        self.decomp = self.root / "decomp"
        (self.decomp / "src").mkdir(parents=True)
        (self.decomp / "include").mkdir()
        (self.decomp / "config").mkdir()
        (self.decomp / "src/u.c").write_bytes(b"int u;\r\n")
        patcher = mock.patch.object(gen_port, "ROOT", self.port)
        patcher.start()
        self.addCleanup(patcher.stop)
        self.calls = []
        passes = mock.patch.object(gen_port, "_mirror_prefix_passes", side_effect=self.fake_passes)
        passes.start()
        self.addCleanup(passes.stop)
        self.args = SimpleNamespace(refresh_contracts=False)

    def fake_passes(self, decomp, stage, contracts, units):
        self.calls.append(1)
        (stage / "src").mkdir(parents=True, exist_ok=True)
        (stage / "include").mkdir(parents=True, exist_ok=True)
        (stage / "src/u.c").write_bytes(b"int u; /* staged \xff */\r\n")
        (stage / "include/h.h").write_bytes(b"#define H 1\n")
        contracts.record("pass_a", self.facts["pass_a"])
        print("gen_port: mirror: fixture pass ran")
        print("gen_port: warning fixture", file=sys.stderr)
        return 7, 3

    def run_prefix(self, name="stage", args=None, expect_error=False):
        stage = self.root / name
        if stage.exists():
            shutil.rmtree(stage)
        contracts = gen_port.MirrorContracts(stage)
        out, err = io.StringIO(), io.StringIO()
        with mock.patch("sys.stdout", out), mock.patch("sys.stderr", err):
            result = gen_port.run_mirror_prefix(args or self.args, self.decomp, stage, contracts, [])
        files = {p.relative_to(stage).as_posix(): p.read_bytes() for p in stage.rglob("*") if p.is_file()}
        return result, files, contracts, out.getvalue(), err.getvalue()

    def test_hit_restores_the_exact_stage_contracts_and_output(self):
        cold = self.run_prefix("cold")
        warm = self.run_prefix("warm")
        self.assertEqual(len(self.calls), 1)
        self.assertEqual(warm[0], (7, 3))
        self.assertEqual(warm[1], cold[1])
        self.assertEqual(warm[1]["src/u.c"], b"int u; /* staged \xff */\r\n")
        self.assertEqual(warm[2].actual, cold[2].actual)
        self.assertEqual(warm[3:], cold[3:])
        self.assertIn("fixture pass ran", warm[3])
        self.assertEqual(self.log_lines(), ["miss mirror.prefix", "hit mirror.prefix"])

    def test_the_decomp_config_and_overrides_flip_the_key_but_the_ports_src_and_include_do_not(self):
        self.run_prefix()
        flips = {
            "decomp source": lambda: (self.decomp / "src/u.c").write_bytes(b"int u2;\r\n"),
            "decomp header": lambda: (self.decomp / "include/new.h").write_bytes(b"x\n"),
            "decomp config": lambda: (self.decomp / "config/symbol_addrs.txt").write_bytes(b"f = 0x1;\n"),
            "port config": lambda: (self.port / "config/mirror_fixes.txt").write_text("fix two\n"),
            "overrides": lambda: (self.port / "overrides/00100000.c").write_text("int override(void) { return 2; }\n"),
            "new override": lambda: (self.port / "overrides/00100001.c").write_text("int other(void);\n"),
        }
        for name, change in flips.items():
            with self.subTest(flip=name):
                change()
                before = len(self.calls)
                self.run_prefix()
                self.assertEqual(len(self.calls), before + 1, name)
                self.run_prefix()                        # and the new state is itself cached
                self.assertEqual(len(self.calls), before + 1, name)
        before = len(self.calls)
        (self.port / "src/native.c").write_text("float native(void) { return 2; }\nint added(void);\n")
        (self.port / "src/more.c").write_text("int more(void) { return 0; }\n")
        (self.port / "include/native.h").write_text("float native(void);\nint more(void);\n")
        self.run_prefix()
        self.assertEqual(len(self.calls), before, "a change to the port's src/ or include/ must not recompute the prefix")

    def test_the_tools_that_ran_the_passes_are_in_the_key(self):
        inputs = gen_port.mirror_prefix_inputs(self.decomp)
        with mock.patch.object(gen_port, "ROOT", ROOT):
            real = gen_port.mirror_prefix_inputs(self.decomp)
        self.assertTrue(any(name.endswith("gen_port.py") for name in real["tools"]), list(real["tools"])[:5])
        self.assertEqual(inputs["tools"], {})

    def test_a_corrupt_entry_recomputes_and_is_kept(self):
        self.run_prefix()
        entry = build_cache._locate("fast.mirror.prefix", fastpath._request(gen_port.mirror_prefix_inputs(self.decomp)), shared=True)[2]
        (entry / "payload.z").write_bytes(b"corrupt")
        result, files, contracts, out, err = self.run_prefix()
        self.assertEqual(len(self.calls), 2)
        self.assertEqual(result, (7, 3))
        self.assertEqual(files["include/h.h"], b"#define H 1\n")
        self.assertEqual((entry / "payload.z").read_bytes(), b"corrupt")
        self.assertIn("corrupt mirror.prefix", self.log_lines())

    def test_refresh_switches_and_contract_errors_never_use_or_fill_the_cache(self):
        self.run_prefix(args=SimpleNamespace(refresh_contracts=True))
        for environment in ({"P4PC_FASTPATH_DISABLE": "1"}, {"P4PC_BUILD_CACHE_DISABLE": "1"}, {"P4PC_TREE_DIGEST": ""}):
            with mock.patch.dict(os.environ, environment):
                self.run_prefix()
        self.assertEqual(len(self.calls), 4)
        self.assertEqual(self.entries(), [])
        self.contracts_file.write_text(json.dumps({"pass_a": {"src/u.c": {"changed": True}}}))   # the guard rejects the facts
        with redirect_stderr(io.StringIO()):
            _, _, contracts, _, _ = self.run_prefix()
        self.assertTrue(contracts.errors)
        self.assertEqual(self.entries(), [])

    def test_replay_checks_the_current_reviewed_contracts(self):
        self.run_prefix()
        payload = fastpath.lookup("mirror.prefix", gen_port.mirror_prefix_inputs(self.decomp))
        self.assertIsNotNone(payload)
        self.contracts_file.write_text(json.dumps({"pass_a": {}}))
        stage = self.root / "replay"
        contracts = gen_port.MirrorContracts(stage)
        with redirect_stderr(io.StringIO()) as errors:
            gen_port.restore_mirror_prefix(stage, payload, contracts)
            with self.assertRaisesRegex(SystemExit, "reviewed matches"):
                contracts.finish()
        self.assertIn("changed match census", errors.getvalue())

    def test_an_invalid_payload_is_rejected_before_anything_is_written(self):
        stage = self.root / "invalid"
        stage.mkdir()
        (stage / "keep.txt").write_text("keep")
        contracts = gen_port.MirrorContracts(stage)
        good = gen_port.pack_mirror_prefix(self.root / "invalid", {}, 1, 2, "", "")
        for name, kind in (("stage/../escape", tarfile.REGTYPE), ("/abs", tarfile.REGTYPE), ("stage/src/link.c", tarfile.SYMTYPE),
                           ("stage/other/x.c", tarfile.REGTYPE), ("_state.json", tarfile.DIRTYPE)):
            with self.subTest(member=name):
                payload = io.BytesIO()
                with tarfile.open(fileobj=payload, mode="w") as archive:
                    member = tarfile.TarInfo(name)
                    member.type = kind
                    member.linkname = "../../outside"
                    archive.addfile(member, io.BytesIO())
                with self.assertRaises(build_cache.CacheCorruption):
                    gen_port.restore_mirror_prefix(stage, payload.getvalue(), contracts)
                self.assertEqual((stage / "keep.txt").read_text(), "keep")
        with self.assertRaises(build_cache.CacheCorruption):       # no staged file at all
            gen_port.restore_mirror_prefix(stage, good, contracts)
        self.assertEqual(contracts.actual, {})


@unittest.skipUnless(shutil.which("clang"), "requires a real Clang")
class RealCompileTest(FastPathFixture):
    """The real rewrite and compile of one unit: cold (switches off) and cached objects are byte-identical."""

    def setUp(self):
        super().setUp()
        probe = self.root / "probe.c"
        probe.write_text("#include <stddef.h>\nint probe(void) { return 0; }\n")
        try:
            ok = subprocess.run([shutil.which("clang"), "--target=x86_64-linux-gnu", "-fsyntax-only", f"-I{ROOT}/include",
                                 "-include", "p4pc/compat.h", str(probe)], capture_output=True).returncode == 0
        except OSError:
            ok = False
        if not ok:
            self.skipTest("clang cannot compile the port's compat header for the x86_64 Linux target here")

    def build(self, directory, source, tree, **environment):
        gen = self.root / "gen"
        mirror = gen / "decomp" / "src"
        mirror.mkdir(parents=True, exist_ok=True)
        unit = mirror / "witness.c"
        unit.write_bytes(source.read_bytes())
        (gen / "units.txt").write_text("%s|-std=gnu89\t-fno-builtin\n" % unit)
        (gen / fastpath.MIRROR_STAMP).write_text(fastpath.digest(source.read_bytes()))
        decomp = self.root / "decomp-fixture"
        (decomp / "config").mkdir(parents=True, exist_ok=True)
        for name in ("symbol_addrs.txt", "symbol_data_addrs.txt", "symbols_recovered.txt"):
            (decomp / "config" / name).write_text("")
        args = SimpleNamespace(gen=str(gen), root=str(ROOT), decomp=str(decomp), unit="src/witness.c", src="",
                               out=str(directory / "witness.c.64.o"), abi=None, check=False, launcher="",
                               clang=shutil.which("clang"), opt="O2", auto_init=None, keep_i=False, cflag=[],
                               generate_only=False, stack_scan=None)
        with mock.patch.dict(os.environ, dict(environment, P4PC_TREE_DIGEST=tree)), redirect_stderr(io.StringIO()):
            unit64.cmd_build(args)
        out = {suffix: Path(args.out + suffix).read_bytes() for suffix in ("", ".census", ".unsup", ".uninitialized")
               if Path(args.out + suffix).exists()}
        for suffix in out:
            Path(args.out + suffix).unlink()
        return out

    def test_cold_and_cached_objects_are_identical(self):
        directory = self.root / "real"
        directory.mkdir()
        source = directory / "witness.c"
        source.write_text("int witness(int a, int b) { int unused; return a * 3 + b; }\n")
        cold = self.build(directory, source, "", P4PC_FASTPATH_DISABLE="1")
        self.assertIn("", cold)
        first = self.build(directory, source, "a" * 64)
        again = self.build(directory, source, "a" * 64)           # whole-step hit
        other = self.build(directory, source, "b" * 64)           # new tree: compile-cache hit
        self.assertEqual(first, cold)
        self.assertEqual(again, cold)
        self.assertEqual(other, cold)
        self.assertEqual(self.log_lines(), ["miss x64.build", "miss x64.compile", "hit x64.build", "miss x64.build", "hit x64.compile"])
        source.write_text("int witness(int a, int b) { int unused; return a * 5 + b; }\n")
        changed = self.build(directory, source, "b" * 64)         # a changed unit is a miss everywhere
        self.assertNotEqual(changed[""], cold[""])
        self.assertEqual(changed, self.build(directory, source, "", P4PC_FASTPATH_DISABLE="1"))


class ConfigureStampTest(FastPathFixture):
    """A configure is skipped only when this exact configure of this exact tree already succeeded in this directory."""

    def setUp(self):
        super().setUp()
        self.build = self.root / "build"
        self.build.mkdir()
        (self.build / "build.ninja").write_text("rule x\n")
        (self.build / "CMakeCache.txt").write_text("cache\n")
        self.retail = self.root / "SLUS_217.82"
        self.retail.write_bytes(b"retail image")
        self.args = ["-S", "/src", "-B", str(self.build), "-G", "Ninja", "-DP4_RETAIL=" + str(self.retail), "-DP4_PORT64_JOBS=4"]

    def cli(self, action, *args):
        return subprocess.run([sys.executable, str(ROOT / "tools/build_fastpath.py"), "configure-stamp", action,
                               str(self.build), "--", *args], capture_output=True).returncode

    def test_stamp_skips_only_the_same_configure_of_the_same_tree(self):
        self.assertEqual(fastpath.configure_stamp("check", str(self.build), self.args), 1)    # no stamp yet
        self.assertEqual(fastpath.configure_stamp("write", str(self.build), self.args), 0)
        self.assertEqual(fastpath.configure_stamp("check", str(self.build), self.args), 0)
        flips = {
            "tree": ({"P4PC_TREE_DIGEST": "c" * 64}, self.args),
            "argument": ({}, self.args + ["-DP4_AUTO_INIT=zero"]),
            "jobs": ({}, self.args[:-1] + ["-DP4_PORT64_JOBS=8"]),
            "image": ({"P4PC_BUILD_TOOLCHAIN_ID": "sha256:" + "2" * 64}, self.args),
            "path": ({"PATH": os.environ.get("PATH", "") + os.pathsep + "/elsewhere"}, self.args),
            "zig": ({"P4_ZIG": "/opt/zig2"}, self.args),
            "rw clean": ({"P4PC_RW_CLEAN": "gl"}, self.args),
        }
        for name, (environment, args) in flips.items():
            with self.subTest(flip=name), mock.patch.dict(os.environ, environment):
                self.assertEqual(fastpath.configure_stamp("check", str(self.build), args), 1, name)
        self.retail.write_bytes(b"another retail image")
        self.assertEqual(fastpath.configure_stamp("check", str(self.build), self.args), 1)       # the configure-time probe
        self.retail.write_bytes(b"retail image")
        self.assertEqual(fastpath.configure_stamp("check", str(self.build), self.args), 0)
        (self.build / "build.ninja").unlink()
        self.assertEqual(fastpath.configure_stamp("check", str(self.build), self.args), 1)       # the result is gone
        (self.build / "build.ninja").write_text("rule x\n")
        (self.build / "CMakeCache.txt").unlink()
        self.assertEqual(fastpath.configure_stamp("check", str(self.build), self.args), 1)

    def test_switches_never_skip_or_write(self):
        for environment in ({"P4PC_FASTPATH_DISABLE": "1"}, {"P4PC_BUILD_CACHE_DISABLE": "1"}, {"P4PC_TREE_DIGEST": ""}):
            with self.subTest(environment=environment), mock.patch.dict(os.environ, environment):
                self.assertEqual(fastpath.configure_stamp("write", str(self.build), self.args), 1)
                self.assertFalse((self.build / fastpath.CONFIGURE_STAMP).exists())
        fastpath.configure_stamp("write", str(self.build), self.args)
        with mock.patch.dict(os.environ, {"P4PC_FASTPATH_DISABLE": "1"}):
            self.assertEqual(fastpath.configure_stamp("check", str(self.build), self.args), 1)

    def test_command_line_and_clear(self):
        self.assertEqual(self.cli("check", *self.args), 1)
        self.assertEqual(self.cli("write", *self.args), 0)
        self.assertEqual(self.cli("check", *self.args), 0)
        self.assertEqual(self.cli("check", *self.args, "-DX=1"), 1)
        self.assertEqual(self.cli("clear"), 0)
        self.assertFalse((self.build / fastpath.CONFIGURE_STAMP).exists())
        self.assertEqual(self.cli("check", *self.args), 1)

    def test_the_ci_script_clears_before_and_writes_after_a_successful_configure(self):
        text = (ROOT / "tools/p4pc_ci_run.sh").read_text(encoding="utf-8")
        check, clear, write = (text.index("configure-stamp " + word) for word in ("check", "clear", "write"))
        self.assertTrue(check < clear < text.index('run_cmake "$build" configure.log "$@"') < write)
        self.assertNotIn("$cfg_args", text)   # (unquoted arguments would split a path with spaces)
        self.assertIn("[ $rc -ne 0 ] || python3", text)


class WiringTest(unittest.TestCase):
    """The scripts that build must audit every build and hand the exact tree identity to the check containers."""

    def read(self, name):
        return (ROOT / "tools" / name).read_text(encoding="utf-8")

    def test_every_build_prints_the_audit_line(self):
        for name, pattern in (("p4pc_ci_run.sh", r'echo "P4PC (?:win )?build rc='), ("android_ci_run.sh", r'echo "P4PC android (?:units )?build rc=')):
            lines = self.read(name).splitlines()
            builds = [i for i, line in enumerate(lines) if re.search(pattern, line)]
            self.assertTrue(builds, name)
            for index in builds:
                self.assertTrue(lines[index + 1].strip().startswith("fastpath_summary"), "%s:%d" % (name, index + 1))

    def test_a_fast_log_in_a_directory_that_does_not_exist_never_ends_the_script(self):
        """remote_check_test's fixtures run p4pc_ci_run.sh with a check-log directory that is created later; `: > file` on a missing directory ends a
        POSIX shell (the first queue precheck failed 9 fixture tests on exactly that)."""
        for name in ("p4pc_ci_run.sh", "android_ci_run.sh"):
            text = self.read(name)
            self.assertNotIn('\n  : > "$P4PC_FAST_LOG"', text, name)
            line = [l for l in text.splitlines() if l.strip().startswith('( : > "$P4PC_FAST_LOG" )')]
            self.assertEqual(len(line), 1, name)
        shell = shutil.which("sh")
        if shell is None:
            self.skipTest("no sh")
        with tempfile.TemporaryDirectory() as directory:
            missing = Path(directory) / "not yet" / "logs"
            result = subprocess.run([shell, "-c", 'P4PC_FAST_LOG="$1/fastpath.log"; mkdir -p "$(dirname "$P4PC_FAST_LOG")" 2>/dev/null || :; '
                                     '( : > "$P4PC_FAST_LOG" ) 2>/dev/null || :; echo alive', "x", str(missing)], capture_output=True, text=True)
            self.assertEqual((result.returncode, result.stdout.strip()), (0, "alive"))
            dead = Path(directory) / "file"
            dead.write_text("x")
            result = subprocess.run([shell, "-c", 'P4PC_FAST_LOG="$1/fastpath.log"; ( : > "$P4PC_FAST_LOG" ) 2>/dev/null || :; echo alive', "x", str(dead)],
                                    capture_output=True, text=True)
            self.assertEqual((result.returncode, result.stdout.strip()), (0, "alive"))

    def test_check_containers_receive_the_tree_digest(self):
        text = self.read("remote_check.sh")
        self.assertEqual(text.count('-e "P4PC_TREE_DIGEST=${tree_digest:-}"'), 2)
        self.assertIn("p4pc-tree-v1", text)

    def test_audit_line_names_hits_and_misses(self):
        with tempfile.TemporaryDirectory() as directory:
            log = Path(directory) / "fastpath.log"
            log.write_text("hit mirror\nmiss x64.abi\nmiss x64.abi\n", encoding="ascii")
            with mock.patch.dict(os.environ, {"P4PC_BUILD_CACHE_DIR": directory, "P4PC_TREE_DIGEST": "a" * 64,
                                             "P4PC_BUILD_CACHE_DISABLE": "", "P4PC_FASTPATH_DISABLE": ""}):
                line = fastpath.summarize(str(log))
        self.assertRegex(line, r"^P4PC fastpath: mirror hit=1 miss=0; x64\.abi hit=0 miss=2; total hit=1 miss=2$")


if __name__ == "__main__":
    unittest.main()
