"""`ngb lift-gaps`: functions that a static pointer names but the lift has no body for.

A handler that the game calls only through a table of function pointers has no direct call. When the compiler put a
switch's jump and index tables between two functions, disasm can decode those bytes as code and run over the next
start, or stop before it; the handler is then missing from the dispatch table and every call through its slot is an
icall miss (skipped, eax = 0). The discover stage's own seeds cover vtables and `call [reg*4 + table]`; a table of
structures (`call [reg + field]`, any row size) is covered by neither. This check needs no table shape at all: it takes
every aligned dword of the image that points right after int3 padding, at a 16-byte boundary of an executable section,
and compares it with the starts the lift can dispatch to.

It changes nothing in the lift. Review each hit and add it to your local annotations/<id>/icall_targets.json. Calls
through pointers computed at run time, and starts the compiler did not pad or align, are out of its reach. The
output names your game's code addresses: keep it local.
"""
from __future__ import annotations

import os
import re
import sys
from typing import Dict, Iterable, List, Set

from . import toolkit, xbe

EXIT_OK, EXIT_GAPS, EXIT_ERROR = 0, 1, 2
FUNCTION_ALIGN = 16
DISPATCH_ROW_RE = re.compile(r"^\s*\{\s*0x([0-9A-Fa-f]{8})u?\s*,\s*\(recomp_func_t\)", re.M)


def lifted_starts(dispatch_text: str) -> Set[int]:
    """Guest addresses in the generated dispatch table (recomp_dispatch.c): what an indirect call can reach."""
    return {int(m, 16) for m in DISPATCH_ROW_RE.findall(dispatch_text)}


def find_gaps(data: bytes, image: xbe.Xbe, lifted: Iterable[int]) -> Dict[int, List[int]]:
    """{missing start: [addresses of the dwords that name it]}, both sorted."""
    known = set(lifted)
    spans = [(s.virtual_addr, data[s.raw_addr:s.raw_addr + min(s.raw_size, s.virtual_size)], s.executable)
             for s in image.sections]
    code = [(va, b) for va, b, executable in spans if executable]
    verdict: Dict[int, bool] = {}

    def is_start(va: int) -> bool:
        for base, b in code:
            o = va - base
            if 0 < o < len(b):
                return b[o - 1] == toolkit.PAD_BYTE and b[o] != toolkit.PAD_BYTE
        return False

    out: Dict[int, List[int]] = {}
    for base, b, _ in spans:
        for o in range(-base % 4, len(b) - 3, 4):
            v = int.from_bytes(b[o:o + 4], "little")
            if v % FUNCTION_ALIGN or v in known:
                continue
            if v not in verdict:
                verdict[v] = is_start(v)
            if verdict[v]:
                out.setdefault(v, []).append(base + o)
    return {k: sorted(out[k]) for k in sorted(out)}


def cmd_lift_gaps(a) -> int:
    path = os.path.join(a.build, "gen-promoted", "recomp_dispatch.c")
    try:
        with open(a.xbe, "rb") as fh:
            data = fh.read()
        image = xbe.parse(data)
        with open(path, "r", encoding="utf-8", errors="replace") as fh:
            lifted = lifted_starts(fh.read())
    except (OSError, xbe.XbeError) as e:
        print("ngb lift-gaps: %s" % e, file=sys.stderr)
        return EXIT_ERROR
    if not lifted:
        print("ngb lift-gaps: no dispatch rows in %s" % path, file=sys.stderr)
        return EXIT_ERROR
    gaps = find_gaps(data, image, lifted)
    for va, refs in gaps.items():
        print("  0x%08X named by %d pointer(s), first at 0x%08X" % (va, len(refs), refs[0]))
    print("lift-gaps: %d lifted start(s), %d missing" % (len(lifted), len(gaps)))
    return EXIT_GAPS if gaps else EXIT_OK


def register(sub) -> None:
    s = sub.add_parser(
        "lift-gaps", help="list functions that a static pointer names but the lift has no body for",
        description="Compares every function pointer stored in your default.xbe with the lift's dispatch table. "
                    "Exit codes: 0 none missing, 1 some missing, 2 error. The output names your game's code "
                    "addresses: keep it local.")
    s.add_argument("--xbe", required=True, help="your default.xbe")
    s.add_argument("--build", required=True, help="the `ngb build` work folder (reads gen-promoted/)")
    s.set_defaults(func=cmd_lift_gaps)
