"""Unresolved-stub hits reach the runtime's counters (`ngb build` stage promote-registers).

The toolkit writes `recomp_stubs_unresolved.c`: one stub per direct call/jump target that discover did not detect. A
stub returns without running anything; its RECOMP_STUB_HIT macro logs only with RECOMP_STUB_LOG=1, so a stub hit was
silent on the console and invisible to the diagnostics ICALL line and the harness report, exactly like the RC15
chapter 2 indirect-call miss (ch2 analysis, translation-coverage V2). This pass replaces the macro's definition with a
call to ngb_rt_stub_hit(va, esp) in the runtime (src/recomp_rt/rt_runtime.cpp), which counts the hit (stats
stub_hits, the ICALL line's stubs= and stub_targets=, the report's stub_hits=) and logs the first hit per target plus
a repeat at 10, 100, 1000, ... hits.

Behaviour is unchanged: the stub still consumes its caller's return address (the `g_esp += N` after the macro is not
touched); only the macro body changes. Idempotent. The output is derived from the game and stays in the local build
folder (hooksplit.py's rules).
"""
from __future__ import annotations

import os
import re
from typing import Dict, Tuple

VERSION = 1
STUB_FILE_RE = re.compile(r"^recomp_stubs_unresolved\.c$")
MARK = "ngb_rt_stub_hit"
# The toolkit's multi-line definition: "#define RECOMP_STUB_HIT(va) do { ... } while (0)" with backslash continuations.
DEFINE_RE = re.compile(r"^#define RECOMP_STUB_HIT\(va\)(?:[^\n]*\\\n)*[^\n]*\n", re.M)
REPLACEMENT = ("/* ngb (tools/ngbtool/stubcount.py): a stub hit is counted and logged by the runtime. */\n"
               "void ngb_rt_stub_hit(uint32_t, uint32_t);  /* no parameter names: the lift #defines esp */\n"
               "/* (void)recomp_stub_log_on keeps the toolkit's now unused helper referenced (-Wunused-function). */\n"
               "#define RECOMP_STUB_HIT(va) ((void)recomp_stub_log_on, ngb_rt_stub_hit((uint32_t)(va), (uint32_t)g_esp))\n")


def apply_text(text: str) -> Tuple[str, int]:
    """Return (text with the stub macro routed to the runtime, 1 if replaced else 0). A text already routed, or one
    without the toolkit's definition, is returned unchanged."""
    if MARK in text:
        return text, 0
    new, n = DEFINE_RE.subn(REPLACEMENT, text, count=1)
    return new, n


def apply_dir(out_dir: str, log=lambda m: None) -> Dict[str, int]:
    """Route the stub macro in out_dir (a folder this build stage wrote, gen-promoted) in place."""
    stubs = replaced = 0
    for name in sorted(os.listdir(out_dir)):
        if not STUB_FILE_RE.match(name):
            continue
        path = os.path.join(out_dir, name)
        with open(path, "r", encoding="utf-8", errors="surrogateescape") as fh:
            text = fh.read()
        stubs += text.count("RECOMP_STUB_HIT(0x")
        new, n = apply_text(text)
        if n:
            with open(path, "w", encoding="utf-8", errors="surrogateescape") as fh:
                fh.write(new)
        replaced += n
    log("unresolved stubs: %d routed to the runtime counter (ngb_rt_stub_hit, ICALL stubs=)" % stubs if replaced
        else "unresolved stubs: %d, already routed or no toolkit macro" % stubs)
    return {"stubs": stubs, "stub_macro_routed": replaced}
