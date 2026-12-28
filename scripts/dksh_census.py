#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""DKSH census: name, type, GPRs, per-warp scratch and code size of every DKSH in a folder (gen-pgraph-dksh.sh output)
and, optionally, of every program in a combiner pack.  Usage: dksh_census.py <dksh-dir> [combiner-pack-dk.bin]"""
import glob, os, struct, sys
TYPES = {0: "vert", 1: "frag", 2: "geom", 3: "tcs", 4: "tes", 5: "comp"}
def parse(d):
    magic, hsz, csz, code, poff, n = struct.unpack_from("<4s5I", d, 0)
    if magic != b"DKSH" or n < 1: return None
    t, _e, gprs, _a, _b, scratch = struct.unpack_from("<6I", d, poff)
    return TYPES.get(t, str(t)), gprs, scratch, code
rows = []
for p in sorted(glob.glob(os.path.join(sys.argv[1], "*.dksh"))):
    r = parse(open(p, "rb").read())
    if r: rows.append((os.path.basename(p), *r))
if len(sys.argv) > 2:
    d = open(sys.argv[2], "rb").read()
    magic, ver, key, count, _z = struct.unpack_from("<4sIQII", d, 0)
    at, spec = 24, 138 * 4
    for i in range(count):
        size = struct.unpack_from("<I", d, at + spec)[0]
        r = parse(d[at + spec + 4: at + spec + 4 + size])
        if r: rows.append(("pack#%02d" % i, *r))
        at += spec + 4 + ((size + 3) & ~3)
print("%-28s %-5s %5s %9s %7s" % ("name", "type", "gprs", "scratch", "code"))
for name, t, g, s, c in sorted(rows, key=lambda r: -r[3]):
    print("%-28s %-5s %5d %9d %7d" % (name, t, g, s, c))
pk = [r for r in rows if r[0].startswith("pack#")]
if pk: print("pack: %d programs, max scratch %d, max gprs %d" % (len(pk), max(r[3] for r in pk), max(r[2] for r in pk)))
