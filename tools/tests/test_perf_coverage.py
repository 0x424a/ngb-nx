# SPDX-License-Identifier: GPL-3.0-or-later
"""tools/perf/coverage on a synthetic lift, analysis graph and coverage file."""
import json
import os
import shutil
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
TOOL = os.path.join(ROOT, "tools", "perf", "coverage")

# Lifted: A B C D E F (H is hooked). Covered: A. A calls B (uncovered) -> B calls C; A pushes D as a callback;
# E shares a vtable with A; F is unreachable.
A, B, C, D, E, F, H = 0x1000, 0x1100, 0x1200, 0x1300, 0x1400, 0x1500, 0x1600
SIZES = {A: 0x40, B: 0x80, C: 0x200, D: 0x20, E: 0x10, F: 0x400, H: 0x30}


def entry(va):
    return "void sub_%08X(void)\n{\n    RECOMP_ENTRY(0x%08Xu);\n}\n" % (va, va)


class CoverageTool(unittest.TestCase):
    def setUp(self):
        self.d = tempfile.mkdtemp()
        gen = os.path.join(self.d, "gen")
        os.makedirs(gen)
        with open(os.path.join(gen, "recomp_0000.c"), "w") as fh:
            fh.write("".join(entry(v) for v in (A, B, C, D, E, F)))
        with open(os.path.join(gen, "hooks_orig.c"), "w") as fh:
            fh.write(entry(H).replace("sub_", "ngb_orig_"))
        with open(os.path.join(gen, "hooks_table.c"), "w") as fh:
            fh.write("void sub_%08X(void)  /* SomeHook */\n{\n}\n" % H)
        an = os.path.join(self.d, "analysis")
        os.makedirs(os.path.join(an, "disasm"))
        os.makedirs(os.path.join(an, "func_id"))
        calls = {A: [B], B: [C]}
        funcs = [{"start": "0x%08X" % v, "size": s, "section": ".text",
                  "calls_to": ["0x%08X" % c for c in calls.get(v, [])]} for v, s in SIZES.items()]
        json.dump(funcs, open(os.path.join(an, "disasm", "functions.json"), "w"))
        json.dump([{"from": "0x%08X" % (A + 4), "to": "0x%08X" % D, "type": "data_imm"},
                   {"from": "0x%08X" % (F + 4), "to": "0x%08X" % E, "type": "data_imm"}],
                  open(os.path.join(an, "disasm", "xrefs.json"), "w"))
        json.dump([{"start": "0x%08X" % A, "category": "game_vtable", "vtable_addr": "0x00900000"},
                   {"start": "0x%08X" % E, "category": "game_vtable", "vtable_addr": "0x00900000"},
                   {"start": "0x%08X" % C, "category": "game_render"}],
                  open(os.path.join(an, "func_id", "identified_functions.json"), "w"))
        self.cov = os.path.join(self.d, "cov.txt")
        with open(self.cov, "w") as fh:
            fh.write("# ngb-coverage 1\n# x\n%08x\n" % A)
        self.gen, self.an = gen, an

    def tearDown(self):
        shutil.rmtree(self.d)

    def run_tool(self, *args):
        return subprocess.run([sys.executable, "-I", TOOL, "--lift", self.gen] + list(args),
                              capture_output=True, text=True)

    def test_counts_and_regions(self):
        js = os.path.join(self.d, "out.json")
        p = self.run_tool("--analysis", self.an, "--json", js, "r=" + self.cov)
        self.assertEqual(p.returncode, 0, p.stderr)
        r = json.load(open(js))[0]
        self.assertEqual((r["covered"], r["lifted"]), (1, 7))
        regs = {g["root"]: g for g in r["regions"]}
        self.assertEqual(set(regs), {B, D, E})  # F unreachable, C inside B's region
        self.assertEqual(regs[B]["functions"], 2)
        self.assertEqual(regs[B]["bytes"], SIZES[B] + SIZES[C])
        self.assertEqual(regs[B]["edges"], ["call"])
        self.assertEqual(regs[D]["edges"], ["ptr"])
        self.assertEqual(regs[E]["edges"], ["vt"])
        self.assertEqual(r["regions"][0]["root"], B)  # largest first
        self.assertIn("| r | 1 / 7 |", p.stdout)
        self.assertEqual(os.stat(js).st_mode & 0o777, 0o600)

    def test_union_and_no_graph(self):
        cov2 = os.path.join(self.d, "cov2.txt")
        with open(cov2, "w") as fh:
            fh.write("# ngb-coverage 1\n%08x\n%08x\n" % (B, H))
        p = self.run_tool("a=" + self.cov, "b=" + cov2)
        self.assertEqual(p.returncode, 0, p.stderr)
        self.assertIn("| union | 3 / 7 |", p.stdout)

    def test_bad_file(self):
        bad = os.path.join(self.d, "bad.txt")
        with open(bad, "w") as fh:
            fh.write("hello\n")
        self.assertEqual(self.run_tool("x=" + bad).returncode, 2)

    def test_refuses_git_worktree(self):
        os.makedirs(os.path.join(self.d, "repo", ".git"))
        p = self.run_tool("--md", os.path.join(self.d, "repo", "r.md"), "r=" + self.cov)
        self.assertEqual(p.returncode, 2)


if __name__ == "__main__":
    unittest.main()
