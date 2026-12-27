"""tools/asset-audit/ngb_asset_audit.py on synthetic data only: an AFS holding XPR0 packs (2D swizzled, DXT with mips,
cube, volume, linear, unsupported format, truncated), an XWB with PCM and Xbox ADPCM entries, a tiny SFD. Skipped
without a host C++ compiler (the tool builds the converter shim from src/gfx/nv_texture.cpp)."""
import importlib.util
import os
import shutil
import struct
import tempfile
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
TOOL = os.path.join(HERE, "..", "asset-audit", "ngb_asset_audit.py")


def put(path, data):
    with open(path, "wb") as f:
        f.write(data)


def load():
    spec = importlib.util.spec_from_file_location("ngb_asset_audit", TOOL)
    m = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(m)
    return m


def fmt_word(code, u, v, mips=1, cube=False, dim=2, p=0):
    return 1 | (4 if cube else 0) | (dim << 4) | (code << 8) | (mips << 16) | (u << 20) | (v << 24) | (p << 28)


def xpr(entries, data_len):
    """entries: [(format, size)], each texture's data at consecutive 0x1000 slots."""
    tab = b"".join(struct.pack("<5I", 0x40001, i * 0x1000, 0, f, s) for i, (f, s) in enumerate(entries))
    hs = 12 + len(tab) + 20
    hs = (hs + 0x7FF) & ~0x7FF
    hdr = b"XPR0" + struct.pack("<II", hs + data_len, hs) + tab + struct.pack("<I", 0xFFFFFFFF)
    return hdr.ljust(hs, b"\0") + bytes(range(256)) * (data_len // 256)


def afs(entries):
    off = 0x800
    tab, body = b"", b""
    for e in entries:
        tab += struct.pack("<II", off + len(body), len(e))
        body += e.ljust((len(e) + 0x7FF) & ~0x7FF, b"\0")
    hdr = b"AFS\0" + struct.pack("<I", len(entries)) + tab
    return hdr.ljust(0x800, b"\0") + body


@unittest.skipUnless(shutil.which(os.environ.get("CXX", "c++")), "no host C++ compiler")
class AuditTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.m = load()
        cls.tmp = tempfile.mkdtemp()
        cls.lib = cls.m.load_shim(os.path.join(cls.tmp, "shim.so"))

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp)

    def run_xpr(self, entries, n=0x40000):
        rep = self.m.Report()
        self.m.audit_xpr(self.lib, rep, "syn.xpr", xpr(entries, n))
        return rep

    def test_formats_and_layouts_decode(self):
        e = [(fmt_word(0x06, 5, 5), 0),                 # SZ_A8R8G8B8 32x32
             (fmt_word(0x0C, 6, 6, mips=7), 0),         # DXT1 64x64 with a full mip chain
             (fmt_word(0x0E, 4, 4, cube=True), 0),      # DXT3 cube 16x16
             (fmt_word(0x06, 3, 3, dim=3, p=3), 0),     # volume 8x8x8
             (fmt_word(0x12, 0, 0), (31) | (31 << 12) | (1 << 24)),   # LU_A8R8G8B8 32x32, pitch 128
             (fmt_word(0x0B, 4, 4), 0),                 # palettised
             (fmt_word(0x24, 0, 0), 15 | (15 << 12) | (0 << 24))]     # LC_YUY2 16x16 pitch 64
        rep = self.run_xpr(e, 0x8000)
        self.assertEqual(rep.failures, [], rep.failures)
        self.assertEqual(rep.classes["textures"]["ok"], len(e))

    def test_unsupported_and_overrun_are_listed_by_name(self):
        rep = self.run_xpr([(fmt_word(0x2A, 4, 4), 0), (fmt_word(0x06, 9, 9), 0)], 0x2000)
        reasons = {f[1]: f[2] for f in rep.failures}
        self.assertEqual(rep.classes["textures"]["unsupported"], 1)
        self.assertEqual(rep.classes["textures"]["failed"], 1)
        self.assertIn("unsupported format", reasons["syn.xpr[tex 0]"])
        self.assertIn("overruns", reasons["syn.xpr[tex 1]"])

    def test_private_table_prefix_and_kmd_embedding(self):
        """The game's XPR0 files put a private table before the D3D records; a KMD names its embedded XPR0."""
        recs = b"".join(struct.pack("<5I", 0x40001, i * 0x1000, 0, fmt_word(0x0C, 5, 5), 0) for i in range(2))
        junk = struct.pack("<8I", 0x80000000, 0x1C, 0x3F, 2, 0x3B, 1, 0x12000, 0xCA000)
        hs = 0x800
        x = (b"XPR0" + struct.pack("<II", hs + 0x2000, hs) + junk + recs).ljust(hs, b"\0") + bytes(0x2000)
        rep = self.m.Report()
        self.m.audit_xpr(self.lib, rep, "p.xpr", x)
        self.assertEqual(rep.classes["textures"]["ok"], 2, rep.failures)
        kmd = bytearray(0x40 + 0x60).ljust(0x1000, b"\0")
        kmd[0:4] = b"KMD\0"
        struct.pack_into("<I", kmd, 12, 0x100)
        blob = bytes(kmd[:0x800]) + x
        d = os.path.join(self.tmp, "kmd")
        os.makedirs(d, exist_ok=True)
        p = os.path.join(d, "k.afs")
        put(p, afs([blob]))
        rep = self.m.Report()
        self.m.audit_afs(self.lib, rep, p, "k.afs")
        self.assertEqual(rep.classes["KMD headers"]["ok"], 1, rep.failures)
        self.assertEqual(rep.classes["textures"]["ok"], 2, rep.failures)

    def test_bad_xpr_and_afs(self):
        rep = self.m.Report()
        self.m.audit_xpr(self.lib, rep, "bad.xpr", b"XPX0" + bytes(64))
        self.assertEqual(rep.classes["XPR0 packs"]["failed"], 1)
        d = os.path.join(self.tmp, "afs")
        os.makedirs(d, exist_ok=True)
        p = os.path.join(d, "a.afs")
        a = afs([xpr([(fmt_word(0x05, 4, 4), 0)], 0x1000), b"KMD\0" + bytes(12) + bytes(0x40)])
        put(p, a)
        self.m.audit_afs(self.lib, rep, p, "a.afs")
        self.assertEqual(rep.classes["AFS archives"]["ok"], 1)
        self.assertEqual(rep.classes["textures"]["ok"], 1)
        put(p, a[:-0x900])                         # truncated archive
        rep2 = self.m.Report()
        self.m.audit_afs(self.lib, rep2, p, "a.afs")
        self.assertTrue(rep2.failures)

    def test_xwb_pcm_and_adpcm(self):
        def fmt(tag, ch, rate, bits):
            return tag | (ch << 2) | (rate << 5) | (bits << 31)
        blocks = b"\0" * 36 * 4
        pcm = b"\1\0" * 100
        meta = struct.pack("<6I", 0, fmt(0, 1, 44100, 1), 0, len(pcm), 0, 0) + \
            struct.pack("<6I", 0, fmt(2, 1, 22050, 0), 256, len(blocks), 0, 0) + \
            struct.pack("<6I", 0, fmt(3, 2, 22050, 0), 512, 8, 0, 0)
        bank = struct.pack("<II", 0, 3) + struct.pack("<I", 0) * 4 + struct.pack("<I", 24) + b"\0" * 12
        wave = (pcm.ljust(256, b"\0") + blocks).ljust(512, b"\0") + bytes(8)
        head_len = 8 + 32
        bank_off, meta_off = head_len, head_len + len(bank)
        wave_off = (meta_off + len(meta) + 15) & ~15
        hdr = b"WBND" + struct.pack("<I", 3) + struct.pack("<8I", bank_off, len(bank), meta_off, len(meta), 0, 0, wave_off, len(wave))
        blob = (hdr + bank + meta).ljust(wave_off, b"\0") + wave
        rep = self.m.Report()
        self.m.audit_xwb(self.lib, rep, "syn.xwb", blob)
        self.assertEqual(rep.classes["audio entries"]["ok"], 2, rep.failures)
        self.assertEqual(rep.classes["audio entries"]["unsupported"], 1)

    def test_wva_adpcm_and_adx_header(self):
        data = bytes(36 * 3)
        wfx = struct.pack("<HHIIHHHH", 0x69, 1, 22050, 12403, 36, 4, 2, 64)
        ent = struct.pack("<I", len(data)) + wfx + bytes(24) + data
        bank = struct.pack("<III", 2, 0x8000000C, 0x8000000C + len(ent)) + ent + ent
        rep = self.m.Report()
        self.m.audit_wva(self.lib, rep, "syn.wva", bank)
        self.assertEqual(rep.classes["wva entries"]["ok"], 2, rep.failures)
        self.assertEqual(rep.c("wva entries")["adpcm_blocks"], 6)
        ent2 = struct.pack("<I", len(data)) + wfx + bytes(8) + data    # unflagged offset: 8 parameter bytes
        bank2 = struct.pack("<II", 1, 8) + ent2
        rep = self.m.Report()
        self.m.audit_wva(self.lib, rep, "syn2.wva", bank2)
        self.assertEqual(rep.classes["wva entries"]["ok"], 1, rep.failures)
        bad = bank.replace(struct.pack("<H", 36) + struct.pack("<H", 4), struct.pack("<H", 40) + struct.pack("<H", 4), 1)
        rep = self.m.Report()
        self.m.audit_wva(self.lib, rep, "syn.wva", bad)
        self.assertEqual(rep.classes["wva entries"]["failed"], 1)
        rep = self.m.Report()
        self.m.audit_adx(rep, "a.adx", b"\x80\x00\x00\x20\x03\x12\x04\x02" + struct.pack(">II", 44100, 1000), 4096)
        self.m.audit_adx(rep, "b.adx", b"\x00" * 16, 4096)
        self.assertEqual((rep.classes["adx streams"]["ok"], rep.classes["adx streams"]["failed"]), (1, 1))

    def test_sfd_sector_structure(self):
        sec = b"\0\0\1\xba" + bytes(2044)
        seq = b"\0\0\1\xba" + bytes(96) + b"\0\0\1\xb3" + bytes([0x2D, 0x01, 0xE0]) + bytes(1941)
        p = os.path.join(self.tmp, "a.sfd")
        put(p, sec + seq + sec)
        rep = self.m.Report()
        self.m.audit_sfd(rep, p, "a.sfd")
        self.assertEqual(rep.classes["movies"]["ok"], 1, rep.failures)
        put(p, sec + seq + b"x" * 2048)
        rep = self.m.Report()
        self.m.audit_sfd(rep, p, "a.sfd")
        self.assertEqual(rep.classes["movies"]["failed"], 1)

    def test_private_outputs(self):
        p = os.path.join(self.tmp, "r.md")
        self.m.write_private(p, "x")
        self.assertEqual(os.stat(p).st_mode & 0o777, 0o600)


if __name__ == "__main__":
    unittest.main()
