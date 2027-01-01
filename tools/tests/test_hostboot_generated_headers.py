# SPDX-License-Identifier: GPL-3.0-or-later
"""The host harness (tools/host-boot/build.sh, local only: never built in CI) generates every SPIR-V header that the
sources it compiles include. RC16.3: #603 added pgraph_vp_lowmem_vert_spv.h to the stand-in's programs and the pgraph
Makefile, but not to build.sh, and the harness stopped building on main; CI could not see it. This check can."""
import os
import re
import unittest

REPO = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
# The renderer sources build.sh compiles that include generated *_spv.h headers from $gen_pg.
SOURCES = ["src/pgraph/dkshim/pgraph_programs.cpp", "src/pgraph/vk_renderer.cpp", "src/pgraph/vk_compositor.cpp",
           "src/pgraph/dkshim/dkshim.cpp"]
INCLUDE = re.compile(r'^\s*#\s*include\s*"([A-Za-z0-9_]+_spv\.h)"', re.M)


def read(rel):
    with open(os.path.join(REPO, rel), encoding="utf-8") as fh:
        return fh.read()


class HostBootGeneratedHeaders(unittest.TestCase):
    def test_every_included_spv_header_is_generated(self):
        build = read("tools/host-boot/build.sh")
        generated = set(re.findall(r'\$gen_pg/([A-Za-z0-9_]+_spv\.h)', build))
        self.assertTrue(generated, "no generated headers found in build.sh")
        missing = []
        for rel in SOURCES:
            if not os.path.exists(os.path.join(REPO, rel)):
                continue
            for h in INCLUDE.findall(read(rel)):
                if h not in generated:
                    missing.append(f"{rel}: {h}")
        self.assertEqual(missing, [], "tools/host-boot/build.sh does not generate: " + ", ".join(missing))


if __name__ == "__main__":
    unittest.main()
