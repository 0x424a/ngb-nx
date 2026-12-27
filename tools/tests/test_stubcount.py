"""Unresolved-stub macro routing (tools/ngbtool/stubcount.py) on a synthetic stub file only (no game data)."""
from __future__ import annotations

import os
import tempfile
import unittest

from ngbtool import stubcount as sc

SRC = """/* stubs */
#define RECOMP_GENERATED_CODE
#include "recomp_funcs.h"
#include <stdio.h>
static int recomp_stub_log_on(void) { return 0; }

#define RECOMP_STUB_HIT(va) do { static int _seen; \\
    if (!_seen && recomp_stub_log_on()) { _seen = 1; \\
        fprintf(stderr, "[STUB] unresolved 0x%08X reached\\n", \\
                (unsigned)(va)); \\
        fflush(stderr); } } while (0)

void sub_00010010(void) { RECOMP_STUB_HIT(0x00010010u); g_esp += 4; /* 0x00010010: not detected */ }
void sub_00010020(void) { RECOMP_STUB_HIT(0x00010020u); g_esp += 12; /* 0x00010020: not detected */ }
"""


class StubCount(unittest.TestCase):
    def test_routes_macro_and_keeps_stubs(self):
        new, n = sc.apply_text(SRC)
        self.assertEqual(n, 1)
        self.assertIn("ngb_rt_stub_hit((uint32_t)(va), (uint32_t)g_esp)", new)
        self.assertNotIn("_seen", new)
        # The stubs themselves (and their esp adjustment, the stub's behaviour) are untouched.
        for line in SRC.splitlines():
            if line.startswith("void sub_"):
                self.assertIn(line, new)
        self.assertEqual(new.count("#define RECOMP_STUB_HIT"), 1)

    def test_idempotent_and_no_macro(self):
        once, _ = sc.apply_text(SRC)
        twice, n = sc.apply_text(once)
        self.assertEqual((twice, n), (once, 0))
        other = "void f(void) {}\n"
        self.assertEqual(sc.apply_text(other), (other, 0))

    def test_apply_dir(self):
        with tempfile.TemporaryDirectory() as d:
            p = os.path.join(d, "recomp_stubs_unresolved.c")
            with open(p, "w") as fh:
                fh.write(SRC)
            with open(os.path.join(d, "recomp_0000.c"), "w") as fh:
                fh.write(SRC)  # only the stub file is edited
            r = sc.apply_dir(d)
            self.assertEqual(r, {"stubs": 2, "stub_macro_routed": 1})
            with open(os.path.join(d, "recomp_0000.c")) as fh:
                self.assertEqual(fh.read(), SRC)
            with open(p) as fh:
                self.assertIn("ngb_rt_stub_hit", fh.read())


if __name__ == "__main__":
    unittest.main()
