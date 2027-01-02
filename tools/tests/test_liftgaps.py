"""`ngb lift-gaps` on synthetic bytes: a handler table of structures behind an inline switch table."""
import contextlib
import io
import os
import shutil
import sys
import tempfile
import unittest

sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__))))

from ngbtool import cli, liftgaps, xbe  # noqa: E402
from tests import synthetic_xbe as sxbe  # noqa: E402

T = sxbe.TEXT_VA
RET, PAD = b"\xC3", b"\xCC"


TABLE = sxbe.RDATA_VA + 0x10


def image(patch=()):
    """A (0x00, lifted) with its inline index table, padding, B (0x10, named only by the table in .rdata)."""
    b = bytearray(PAD * 0x20)
    b[0x00:0x0D] = RET + b"\x06" * 12
    b[0x10:0x11] = RET
    b[0x18:0x19] = RET                      # after padding but not 16-aligned
    for off, byte in patch:
        b[off:off + 1] = byte
    data = bytearray(sxbe.build(text=bytes(b)))
    rows = (T + 0x10, 0, T, T + 0x18, T + 0x10, 0x00400000)
    o = sxbe.RDATA_RAW + 0x10
    data[o:o + 4 * len(rows)] = b"".join(v.to_bytes(4, "little") for v in rows)
    return bytes(data)


class LiftGaps(unittest.TestCase):
    def setUp(self):
        self.data = image()
        self.tmp = tempfile.mkdtemp(prefix="ngb-lg-")
        self.addCleanup(shutil.rmtree, self.tmp)

    def run_cli(self, starts):
        x = os.path.join(self.tmp, "default.xbe")
        with open(x, "wb") as fh:
            fh.write(self.data)
        os.makedirs(os.path.join(self.tmp, "gen-promoted"), exist_ok=True)
        with open(os.path.join(self.tmp, "gen-promoted", "recomp_dispatch.c"), "w") as fh:
            fh.write("static const recomp_entry_t g_recomp_table[] = {\n")
            fh.writelines("    { 0x%08Xu, (recomp_func_t)sub_%08X },\n" % (s, s) for s in starts)
            fh.write("};\n")
        out = io.StringIO()
        with contextlib.redirect_stdout(out), contextlib.redirect_stderr(out):
            rc = cli.main(["lift-gaps", "--xbe", x, "--build", self.tmp])
        return rc, out.getvalue()

    def test_only_the_padded_aligned_unlifted_start(self):
        gaps = liftgaps.find_gaps(self.data, xbe.parse(self.data), [T])
        self.assertEqual(gaps, {T + 0x10: [TABLE, TABLE + 16]})

    def test_a_start_after_a_code_byte_or_inside_padding_is_not_reported(self):
        for off, byte in ((0x0F, RET), (0x10, PAD)):
            data = image([(off, byte)])
            self.assertEqual(liftgaps.find_gaps(data, xbe.parse(data), [T]), {})

    def test_cli_exit_codes(self):
        rc, out = self.run_cli([T])
        self.assertEqual(rc, liftgaps.EXIT_GAPS)
        self.assertIn("1 lifted start(s), 1 missing", out)
        rc, out = self.run_cli([T, T + 0x10])
        self.assertEqual(rc, liftgaps.EXIT_OK)
        self.assertIn("0 missing", out)
        self.assertEqual(self.run_cli([])[0], liftgaps.EXIT_ERROR)   # an empty table is not a pass


if __name__ == "__main__":
    unittest.main()
