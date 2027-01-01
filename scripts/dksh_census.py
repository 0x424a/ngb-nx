#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""DKSH census: name, type, GPRs, per-warp scratch and code size of every DKSH in a folder (gen-pgraph-dksh.sh output)
and, optionally, of every program in a combiner pack.  Usage: dksh_census.py <dksh-dir> [combiner-pack-dk.bin]"""
import glob, os, struct, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from glsl_vk_to_dk import checked_path  # noqa: E402  (validated command-line paths, SonarCloud S8707)
TYPES = {0: "vert", 1: "frag", 2: "geom", 3: "tcs", 4: "tes", 5: "comp"}
def parse(d):
    magic, hsz, csz, code, poff, n = struct.unpack_from("<4s5I", d, 0)
    if magic != b"DKSH" or n < 1: return None
    t, _e, gprs, _a, _b, scratch = struct.unpack_from("<6I", d, poff)
    return TYPES.get(t, str(t)), gprs, scratch, code
rows = []
if len(sys.argv) < 2:
    raise SystemExit(__doc__)
folder = checked_path(sys.argv[1], "dir")
for p in sorted(glob.glob(os.path.join(folder, "*.dksh"))):  # NOSONAR folder validated by checked_path
    with open(p, "rb") as f:  # NOSONAR a *.dksh under a folder validated by checked_path
        r = parse(f.read())
    if r: rows.append((os.path.basename(p), *r))
if len(sys.argv) > 2:
    with open(checked_path(sys.argv[2], "file"), "rb") as f:  # NOSONAR validated by checked_path
        d = f.read()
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
