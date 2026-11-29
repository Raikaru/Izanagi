#!/usr/bin/env python3
"""tools/fall_off_guard.py finds a function whose body clang deleted for reading an uninitialised local (public issue 20), on a real
object compiled the way the mirror is, and stays silent for the initialised twin, ordinary returns, tail jumps and padding."""
import argparse
import contextlib
import io
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
import fall_off_guard

# The shape of shdPersonaEnterCloseState: matching-C filler that reads an uninitialised pointer ahead of the real work.
FILLER = """
extern void sink(int);
extern int g;
void filler(unsigned char *task)
{
    unsigned char *u%(init)s;
    unsigned char *w;
    int flags;
    if ((((!u) && (!u)) && (!u)) != 0) {
    }
    w = task;
    flags = *(int *)(w + 0x534);
    if ((flags & 1) != 0) {
        g = flags | 4;
        sink(1);
        u = w;
        *(unsigned short *)(w + 0x508) = 0;
        sink(u[3]);
    }
}
int plain(int x) { return x + 1; }
void tail(int x) { sink(x); }
"""

TEXT = """
0000000000001000 <good>:
    1000: pushq   %rbp
    1001: retq
    1002: nopw    %cs:(%rax,%rax)

0000000000001010 <bad>:
    1010: pushq   %rbp
    1011: movq    %rsp, %rbp
    1014: movb    %al, 0x10(%rip)
    101a: nopl    (%rax)
    101d: xchgw   %ax, %ax

0000000000001020 <tail>:
    1020: jmp     0x2000 <elsewhere>
    1025: int3

0000000000001030 <noreturn>:
    1030: callq   0x2010 <abort>

0000000000001040 <last>:
    1040: movl    $0x1, %eax
"""


class FallOffGuardTest(unittest.TestCase):
    clang = "clang"
    objdump = "llvm-objdump"

    def test_text_scan(self):
        found = fall_off_guard.scan(TEXT.splitlines())
        self.assertEqual([name for name, _ in found], ["bad", "last"])

    def disassemble(self, init):
        with tempfile.TemporaryDirectory() as tmp:
            source = Path(tmp, "filler.c")
            source.write_text(FILLER % {"init": init}, encoding="ascii")
            obj = Path(tmp, "filler.o")
            subprocess.run([self.clang, "--target=x86_64-linux-gnu", "-O2", "-fno-pic", "-fwrapv", "-fno-strict-aliasing",
                            "-fno-omit-frame-pointer", "-w", "-c", str(source), "-o", str(obj)], check=True)
            return subprocess.run([self.objdump, "-d", "--no-show-raw-insn", str(obj)], check=True, capture_output=True,
                                  text=True).stdout.splitlines()

    def test_deleted_body_is_found(self):
        found = fall_off_guard.scan(self.disassemble(""))
        self.assertEqual([name for name, _ in found], ["filler"], found)

    def test_initialised_twin_is_clean(self):
        self.assertEqual(fall_off_guard.scan(self.disassemble(" = 0")), [])

    def test_exit_code(self):
        with tempfile.TemporaryDirectory() as tmp:
            text = Path(tmp, "bad.txt")
            text.write_text(TEXT, encoding="ascii")
            with contextlib.redirect_stdout(io.StringIO()) as output:
                self.assertEqual(fall_off_guard.main(["--scan-text", str(text)]), 1)
            self.assertIn("bad ends in", output.getvalue())
            text.write_text(TEXT.split("0000000000001010")[0], encoding="ascii")
            with contextlib.redirect_stdout(io.StringIO()):
                self.assertEqual(fall_off_guard.main(["--scan-text", str(text)]), 0)


if __name__ == "__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("--clang", default="clang")
    parser.add_argument("--objdump", default="llvm-objdump")
    parser.add_argument("--nm")  # the zig tool graph passes the CRT tools' triple of arguments
    options, rest = parser.parse_known_args()
    FallOffGuardTest.clang, FallOffGuardTest.objdump = options.clang, options.objdump
    unittest.main(argv=[sys.argv[0]] + rest)
