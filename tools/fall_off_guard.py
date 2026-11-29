#!/usr/bin/env python3
"""Find functions whose compiled body ends without a return: control falls off the end into the next function.

The mirrored PS2 sources are compiled at -O2. Matching-C filler (`if (!new_var2 && ...) {}`, `ret++; ret--;` on a local that was
never assigned) reads uninitialised locals; clang treats such a read as undefined, may delete every path that follows and then
emits no `ret`, so the function runs on into whatever symbol follows it (public issue 20: shdPersonaEnterCloseState, the Velvet
Room Compendium's L1 page switch). The fall-through is visible in the object code whatever the source looked like: a function
whose last real instruction (alignment padding aside) is not a ret, jmp, ud2, hlt or call is always a defect. A body deleted down
to a final call is not detected here (a genuine noreturn call ends the same way and only the callee's name tells them apart).

usage: fall_off_guard.py --objdump llvm-objdump EXE          one line per defect; exit 1 when there is one
       fall_off_guard.py --scan-text FILE                    the same over saved `objdump -d --no-show-raw-insn` text
"""
import argparse
import re
import subprocess
import sys

SYMBOL = re.compile(r"^([0-9a-fA-F]+) <(.+)>:\s*$")
INSN = re.compile(r"^\s+([0-9a-fA-F]+):\s+(\S+)\s*(.*)$")
ENDS_FLOW = re.compile(r"^(ret[a-z]*|jmp[a-z]*|ud1|ud2|hlt|call[a-z]*)$")


def is_padding(mnemonic, operands):
    """Alignment padding between functions: nops of any width, int3, `xchgw %ax,%ax`, `data16`/`cs` prefixes."""
    if mnemonic.startswith("nop") or mnemonic in ("int3", "data16") or mnemonic.startswith("cs"):
        return True
    return mnemonic.startswith("xchg") and re.fullmatch(r"%(ax|eax|rax),\s*%(ax|eax|rax)", operands.strip()) is not None


def scan(lines):
    """Return [(function, last instruction)] for every function in the disassembly whose last real instruction can fall through."""
    defects = []
    current = None
    last = None
    for line in lines:
        m = SYMBOL.match(line)
        if m:
            if current is not None and last is not None and not ENDS_FLOW.match(last[0]):
                defects.append((current, last[0] + " " + last[1]))
            current, last = m.group(2), None
            continue
        m = INSN.match(line)
        if not m or current is None:
            continue
        mnemonic, operands = m.group(2), m.group(3).strip()
        if not is_padding(mnemonic, operands):
            last = (mnemonic, operands)
    if current is not None and last is not None and not ENDS_FLOW.match(last[0]):
        defects.append((current, last[0] + " " + last[1]))
    return defects


def main(argv=None):
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("exe", nargs="?")
    parser.add_argument("--objdump", default="llvm-objdump")
    parser.add_argument("--scan-text")
    args = parser.parse_args(argv)
    if args.scan_text:
        with open(args.scan_text, encoding="utf-8", errors="replace") as text:
            defects = scan(text)
        subject = args.scan_text
    else:
        if not args.exe:
            parser.error("an executable or --scan-text is required")
        process = subprocess.Popen([args.objdump, "-d", "--no-show-raw-insn", args.exe], stdout=subprocess.PIPE, text=True,
                                   encoding="utf-8", errors="replace")
        defects = scan(process.stdout)
        if process.wait() != 0:
            print("fall_off_guard: %s failed on %s" % (args.objdump, args.exe), file=sys.stderr)
            return 2
        subject = args.exe
    for name, last in defects:
        print("fall_off_guard: %s ends in `%s` and runs into the next symbol" % (name, last))
    if defects:
        print("fall_off_guard: %d function(s) in %s fall off their end; a read of an uninitialised local usually let the compiler "
              "delete the body (initialise it with a config/mirror_fixes.txt row)" % (len(defects), subject))
        return 1
    print("fall_off_guard: no function falls off its end in %s" % subject)
    return 0


if __name__ == "__main__":
    sys.exit(main())
