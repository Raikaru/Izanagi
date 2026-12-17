#!/usr/bin/env python3
"""tools/ra_memrefs.py and tools/ra_compare.py on a synthetic set and synthetic RAM dumps (docs/platform/retroachievements.md)."""
import json
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))


def run(*args):
    return subprocess.run([sys.executable, *args], capture_output=True, text=True)


def main():
    with tempfile.TemporaryDirectory() as tmp:
        plain = {"Sets": [{"Achievements": [
            {"ID": 1, "Title": "byte", "MemAddr": "0xH00200000=5_d0xH00200000=4"},
            {"ID": 2, "Title": "word and dword alt", "MemAddr": "0x 00300004=4660S0xX00300010>=7_0xW00300020=1"},
        ], "Leaderboards": [{"ID": 9, "Title": "lb", "Mem": "STA:0xH00200001=1::CAN:0xH00200001=0::SUB:0xH00200001=2::VAL:0xH00200002"}]}],
            "RichPresencePatch": "Format:Days\nFormatType=VALUE\n\nLookup:Day\n0=Mon\n\nDisplay:\n@Day(0xH00200003) at @Days(0xH00200004)\n"}
        path = os.path.join(tmp, "plain.json")
        json.dump(plain, open(path, "w"))
        out = os.path.join(tmp, "addrs.txt")
        r = run(os.path.join(ROOT, "tools", "ra_memrefs.py"), path, "--addresses", out)
        assert r.returncode == 0, r.stdout + r.stderr
        assert "indirect 0" in r.stdout and "kernel 0" in r.stdout
        lines = open(out).read().split("\n")
        assert "0x00200000 1" in lines and "0x00300004 2" in lines and "0x00300010 4" in lines and "0x00300020 3" in lines
        assert "0x00200003 1" in lines and "0x00200004 1" in lines, lines  # the rich presence reads

        bad = {"PatchData": {"Achievements": [
            {"ID": 3, "Title": "kernel", "MemAddr": "0xH00000010=1"},
            {"ID": 4, "Title": "spr", "MemAddr": "0xH02000000=1"},
            {"ID": 5, "Title": "past", "MemAddr": "0xH02004000=1"},
            {"ID": 6, "Title": "crosses", "MemAddr": "0xX01FFFFFE=1"},
            {"ID": 7, "Title": "pointer", "MemAddr": "I:0xX00200100_0xH00000010=3"},
        ]}}
        path = os.path.join(tmp, "bad.json")
        json.dump(bad, open(path, "w"))
        r = run(os.path.join(ROOT, "tools", "ra_memrefs.py"), path)
        assert r.returncode == 1, r.stdout
        for needle in ("kernel 0x00000010", "scratchpad 0x02000000", "range 0x02004000", "range 0x01fffffe", "indirect 0x00000010"):
            assert needle in r.stdout, (needle, r.stdout)
        assert "ram 1" in r.stdout and "indirect 1" in r.stdout, r.stdout  # the pointer itself is plain RAM; its offset is indirect

        assert run(os.path.join(ROOT, "tools", "ra_memrefs.py")).returncode == 2
        assert run(os.path.join(ROOT, "tools", "ra_memrefs.py"), os.path.join(tmp, "missing.json")).returncode == 2

        # ra_compare: two 4 MiB dumps from 0x00100000 that differ at one wanted address
        size = 4 << 20
        port, retail = bytearray(size), bytearray(size)
        port[0x100000] = retail[0x100000] = 5          # address 0x00200000: equal
        port[0x200004:0x200006] = b"\x34\x12"          # 0x00300004: equal
        retail[0x200004:0x200006] = b"\x34\x12"
        port[0x200010] = 7                             # 0x00300010: different
        open(os.path.join(tmp, "p.bin"), "wb").write(port)
        open(os.path.join(tmp, "r.bin"), "wb").write(retail)
        open(os.path.join(tmp, "a.txt"), "w").write("0x00200000 1\n0x00300004 2  # a word\n")
        r = run(os.path.join(ROOT, "tools", "ra_compare.py"), os.path.join(tmp, "a.txt"), os.path.join(tmp, "p.bin"), os.path.join(tmp, "r.bin"))
        assert r.returncode == 0 and "2 addresses, 0 different, 0 outside" in r.stdout, r.stdout
        open(os.path.join(tmp, "a.txt"), "w").write("0x00200000 1\n0x00300010 1\n0x01f00000 4\n")
        r = run(os.path.join(ROOT, "tools", "ra_compare.py"), os.path.join(tmp, "a.txt"), os.path.join(tmp, "p.bin"), os.path.join(tmp, "r.bin"))
        assert r.returncode == 1 and "DIFFERENT port 07 retail 00" in r.stdout and "outside a dump" in r.stdout, r.stdout
        assert run(os.path.join(ROOT, "tools", "ra_compare.py")).returncode == 2
    print("ra_tools_test: ok")


main()
