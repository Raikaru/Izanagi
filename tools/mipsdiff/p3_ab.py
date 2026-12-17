#!/usr/bin/env python3
"""Compare a Persona 3 and a Persona 4 run of the same ovdiff scenario seeds (P4_SCEN_DUMP=<file> P4_SCEN_DUMPMEM=1, the Persona 3 run with P4_ENGINE_P3=1).

usage: p3_ab.py <p3 dump> <p4 dump>

Per seed, the two records must hold the same steps (address, arguments, results: the engine's statics already mapped by the harness), the same allocator calls and
the same changed words at the same addresses. A changed word that differs is allowed only when it is a program address in each image (a pointer to a static, a
callback: the two programs link the same library at other addresses) and the pairs form a bijection over the whole run (one Persona 3 address always stands for one
Persona 4 address). Any other difference is a divergence. Prints the pair table and exits 1 on a divergence, 0 when the runs agree."""
import sys


def seeds(path):
    out, cur = {}, None
    for line in open(path, encoding="utf-8"):
        t = line.split()
        if not t:
            continue
        if t[0] == "seed":
            cur = out.setdefault(int(t[1]), {"rec": [], "words": {}})
            cur["rec"].append(line.rstrip("\n"))
        elif t[0] == "word":
            cur["words"][int(t[1], 16)] = int(t[2], 16)
        elif t[0] != "mem" and cur is not None:
            cur["rec"].append(line.rstrip("\n"))
    return out


def image_addr(v):
    return 0x100000 <= v < 0x9B0000


def main():
    a, b = seeds(sys.argv[1]), seeds(sys.argv[2])
    bad = 0
    if sorted(a) != sorted(b):
        print("seed sets differ: only P3 %s, only P4 %s" % (sorted(set(a) - set(b))[:10], sorted(set(b) - set(a))[:10]))
        bad += 1
    fwd, rev, npairs = {}, {}, 0
    for s in sorted(set(a) & set(b)):
        x, y = a[s], b[s]
        if x["rec"] != y["rec"]:
            i = next((k for k, (p, q) in enumerate(zip(x["rec"], y["rec"])) if p != q), min(len(x["rec"]), len(y["rec"])))
            print("seed %d: record differs at line %d: P3 %r / P4 %r" % (s, i, x["rec"][i:i + 1], y["rec"][i:i + 1]))
            bad += 1
            continue
        if sorted(x["words"]) != sorted(y["words"]):
            print("seed %d: different words changed (%d vs %d)" % (s, len(x["words"]), len(y["words"])))
            bad += 1
            continue
        for at, v3 in x["words"].items():
            v4 = y["words"][at]
            if v3 == v4:
                continue
            if not (image_addr(v3) and image_addr(v4)):
                print("seed %d: word %08x: P3 %08x / P4 %08x (not program addresses)" % (s, at, v3, v4))
                bad += 1
            elif fwd.setdefault(v3, v4) != v4 or rev.setdefault(v4, v3) != v3:
                print("seed %d: word %08x: P3 %08x / P4 %08x contradicts the pair table" % (s, at, v3, v4))
                bad += 1
            else:
                npairs += 1
    print("seeds compared %d, address pairs %d distinct %d, divergences %d" % (len(set(a) & set(b)), npairs, len(fwd), bad))
    for v3 in sorted(fwd):
        print("  P3 %08x = P4 %08x (offset %+x)" % (v3, fwd[v3], v3 - fwd[v3]))
    return 1 if bad else 0


sys.exit(main())
