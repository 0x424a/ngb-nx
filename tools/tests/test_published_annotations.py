"""The annotation sets in the repository: they lint, they belong to a known release, and our code uses what they name."""
from __future__ import annotations

import json
import os
import re
import unittest

from ngbtool import annotations, known_hashes, paths

ROOT = annotations.default_root()


def _sources() -> str:
    text = []
    for top, _, names in os.walk(os.path.join(paths.REPO_ROOT, "src", "recomp_rt")):
        for n in names:
            if n.endswith((".c", ".cpp", ".h", ".hpp")):
                with open(os.path.join(top, n), encoding="utf-8") as fh:
                    text.append(fh.read())
    return "\n".join(text)


class PublishedSets(unittest.TestCase):
    def setUp(self):
        self.sets = sorted(d for d in os.listdir(ROOT) if os.path.isdir(os.path.join(ROOT, d)))

    def _load(self, name, file):
        p = os.path.join(ROOT, name, file)
        if not os.path.exists(p):
            return []
        with open(p, encoding="utf-8") as fh:
            return json.load(fh)

    def test_the_supported_release_has_a_set(self):
        self.assertIn("ntsc-u-5", self.sets)

    def test_every_set_lints(self):
        n, _, problems = annotations.lint([ROOT])
        self.assertEqual(n, len(self.sets))
        self.assertEqual([str(p) for p in problems], [])

    def test_every_set_names_its_known_release(self):
        rows = {("%s-%s" % (r.region, r.version)).lower().replace(" ", "-"): r for r in known_hashes.load(os.path.join(paths.REPO_ROOT, "docs", "known-hashes.md"))}
        for s in self.sets:
            self.assertIn(s, rows)
            self.assertEqual(self._load(s, "target.json")["sha256_row"], rows[s].sha256)

    def test_our_code_defines_every_hook_and_reads_every_data_name(self):
        src = _sources()
        words = set(re.findall(r"[A-Za-z_][A-Za-z0-9_]*", src))
        for s in self.sets:
            for e in self._load(s, "hooks.json"):
                self.assertIn(e["hook"], words)
            for e in self._load(s, "data.json"):
                self.assertIn('"%s"' % e["name"], src)


if __name__ == "__main__":
    unittest.main()
