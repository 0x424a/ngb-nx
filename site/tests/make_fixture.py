#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Writes synthetic test inputs with this repository's own builders (tools/tests), plus what the Python reader makes of
them, so the page's reader can be held to the same answers. Every byte is invented; nothing comes from a game.

    python3 -I tests/make_fixture.py <empty folder>
"""
import hashlib
import json
import os
import struct
import sys

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(REPO, "tools"))
from ngbtool import package, xbe, xiso  # noqa: E402
from tests import synthetic_xbe, synthetic_xiso  # noqa: E402

out = sys.argv[1]
os.makedirs(out, exist_ok=True)


def write(name, data, at=0):
    path = os.path.join(out, name)
    with open(path, "wb") as fh:
        fh.seek(at)      # a hole, not zeros on the disk
        fh.write(data)
    return path


program = synthetic_xbe.build(title_id=0x5443000D, title_name="SYNTHETIC GAME", version=5)
tree = synthetic_xiso.sample_tree(program)
tree["media"]["big.dat"] = bytes((i * 7 + (i >> 9)) & 0xFF for i in range(9 << 20))   # more than two read chunks
image = synthetic_xiso.build(tree)
trimmed = write("trimmed.iso", image)
write("full.iso", image, at=0x18300000)
write("truncated.iso", image[: len(image) // 2])
write("not-a-disc.iso", b"\x00" * (1 << 20))
xiso.extract(trimmed, os.path.join(out, "extracted"))

nro = bytearray(0x4000)
nro[0x10:0x14] = b"NRO0"
struct.pack_into("<I", nro, 0x18, len(nro))
write("test-program.nro", bytes(nro))
nro[0x2000:0x2000 + len(package.ZPACK_MARKER)] = package.ZPACK_MARKER
write("ngb-switch.nro", bytes(nro))

files = {}
for folder, _, names in os.walk(os.path.join(out, "extracted")):
    for name in names:
        path = os.path.join(folder, name)
        with open(path, "rb") as fh:
            files[os.path.relpath(path, os.path.join(out, "extracted")).replace(os.sep, "/")] = hashlib.sha256(fh.read()).hexdigest()
with xiso.Image(trimmed) as img:
    folders = sorted(e.path for e in img.walk() if e.is_dir)
with open(os.path.join(out, "expected.json"), "w", encoding="utf-8") as fh:
    json.dump({"files": files, "folders": folders, "xbe_sha256": hashlib.sha256(program).hexdigest(),
               "sections_sha256": xbe.sections_sha256(xbe.parse(program), program)}, fh, indent=1)
