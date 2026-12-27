#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Offline asset audit: walks an extracted Ninja Gaiden Black disc tree and pushes what it can reach through the
repo's own converters (src/gfx/nv_texture.cpp, src/platform/adpcm_xbox.cpp via nvtex_shim.cpp and ctypes).

    tools/asset-audit/ngb_asset_audit.py --game DIR [--captures DIR] [--out report.json] [--md report.md]

Classes: AFS archives (table sanity), XPR0 texture packs (every resource, every mip level, cube face and volume slice
through nv_tex_decode), XWB wave banks (PCM bounds, Xbox ADPCM through xadpcm_decode), SFD (MPEG-PS sector structure)
and AIX (header), and, with --captures, the NV2A state of local *.ngbcap(.zst) frame captures: texture format census
(level 0 decoded), vertex-array formats, combiner keys. Entries nobody parses offline (KMD models, stage data) are
counted by magic only: their vertex formats are chosen by the guest at run time, hence the capture census.

Output: counts per class plus a failure list of NAMES and REASONS only. No game bytes are printed or stored. The
output files are chmod 600 and stay local (they name game files). Tests use synthetic data only.
"""
from __future__ import annotations

import argparse
import collections
import ctypes
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile

HERE = os.path.dirname(os.path.abspath(__file__))
REPO = os.path.normpath(os.path.join(HERE, "..", ".."))

COLOR_NAMES = {0x00: "SZ_Y8", 0x01: "SZ_AY8", 0x02: "SZ_A1R5G5B5", 0x03: "SZ_X1R5G5B5", 0x04: "SZ_A4R4G4B4",
               0x05: "SZ_R5G6B5", 0x06: "SZ_A8R8G8B8", 0x07: "SZ_X8R8G8B8", 0x0B: "SZ_I8_A8R8G8B8", 0x0C: "DXT1",
               0x0E: "DXT3", 0x0F: "DXT5", 0x10: "LU_A1R5G5B5", 0x11: "LU_R5G6B5", 0x12: "LU_A8R8G8B8",
               0x13: "LU_Y8", 0x19: "SZ_A8", 0x1A: "SZ_A8Y8", 0x1B: "LU_AY8", 0x1C: "LU_X1R5G5B5",
               0x1D: "LU_A4R4G4B4", 0x1E: "LU_X8R8G8B8", 0x1F: "LU_A8", 0x20: "LU_A8Y8", 0x24: "LC_YUY2",
               0x25: "LC_UYVY", 0x28: "SZ_G8B8", 0x3A: "SZ_A8B8G8R8", 0x3B: "SZ_B8G8R8A8", 0x3C: "SZ_R8G8B8A8",
               0x3F: "LU_A8B8G8R8", 0x40: "LU_B8G8R8A8", 0x41: "LU_R8G8B8A8"}


def cname(f: int) -> str:
    return COLOR_NAMES.get(f, "FMT_0x%02X" % f)


class Report:
    def __init__(self):
        self.classes = collections.OrderedDict()   # class -> Counter(files, ok, failed, unsupported)
        self.failures = []                          # (class, name, reason)
        self.census = collections.defaultdict(collections.Counter)

    def c(self, cls):
        return self.classes.setdefault(cls, collections.Counter())

    def ok(self, cls, n=1):
        self.c(cls)["ok"] += n

    def fail(self, cls, name, reason, unsupported=False):
        self.c(cls)["unsupported" if unsupported else "failed"] += 1
        self.failures.append((cls, name, reason, unsupported))


def clean_path(p: str, suffixes=None) -> str:
    """Absolute, symlink-resolved path from a command-line value. It must lie under the user's home, the temp folder,
    the working directory or /Volumes (external disks), contain no NUL and, with `suffixes`, end in one of them."""
    if not isinstance(p, str) or not p or "\0" in p:
        raise ValueError("bad path")
    r = os.path.realpath(os.path.abspath(p))
    roots = [os.path.realpath(x) for x in (os.path.expanduser("~"), tempfile.gettempdir(), os.getcwd(), "/Volumes")]
    if not any(r == x or r.startswith(x + os.sep) for x in roots):
        raise ValueError("path outside the allowed folders: %s" % os.path.basename(r))
    if suffixes and not r.endswith(tuple(suffixes)):
        raise ValueError("unexpected file type: %s" % os.path.basename(r))
    return r


def load_shim(path=None):
    """Builds (once) and loads the converter shim."""
    if path is None:
        path = os.path.join(tempfile.gettempdir(), "ngb_nvtex_shim_%d.%s" % (os.getuid(), "dylib" if sys.platform == "darwin" else "so"))
    path = clean_path(path, (".so", ".dylib"))
    srcs = [os.path.join(HERE, "nvtex_shim.cpp"), os.path.join(REPO, "src", "gfx", "nv_texture.cpp"),
            os.path.join(REPO, "src", "platform", "adpcm_xbox.cpp")]
    if not os.path.exists(path) or os.path.getmtime(path) < max(os.path.getmtime(s) for s in srcs):
        with tempfile.TemporaryDirectory() as td:
            out = os.path.join(td, "shim.lib")
            subprocess.check_call([shutil.which("c++") or "c++", "-std=c++17", "-O2", "-shared", "-fPIC", "-o", out] + srcs)
            shutil.copyfile(out, path)
    lib = ctypes.CDLL(path)
    u64, i32, u32, vp = ctypes.c_uint64, ctypes.c_int, ctypes.c_uint, ctypes.c_void_p
    lib.nvt_info.argtypes = [u32] + [ctypes.POINTER(i32)] * 4
    lib.nvt_bytes.restype = u64
    lib.nvt_bytes.argtypes = [u32, i32, i32, i32]
    lib.nvt_decode.argtypes = [u32, ctypes.c_char_p, u64, i32, i32, i32, ctypes.POINTER(u64)]
    lib.nvt_xadpcm.restype = u64
    lib.nvt_xadpcm.argtypes = [ctypes.c_char_p, u64, i32, ctypes.POINTER(i32)]
    return lib


# ---------------------------------------------------------------- textures

def tex_levels(lib, fmt_code, w, h, mips, pitch, linear):
    """[(w, h, bytes)] per mip level (linear formats have one level)."""
    lv, n = [], max(1, mips)
    for l in range(1 if linear else n):
        lw, lh = max(1, w >> l), max(1, h >> l)
        lv.append((lw, lh, lib.nvt_bytes(fmt_code, lw, lh, pitch)))
    return lv


def audit_texture(lib, rep: Report, name: str, fmt: int, size: int, data: bytes, avail: int, cls="textures"):
    """One D3D texture resource (Format/Size words as in an XPR table entry, or the NV097 equivalents) whose bytes
    start at data[0]. avail = bytes the container gives it."""
    code = (fmt >> 8) & 0xFF
    dim = (fmt >> 4) & 0xF
    cube = bool(fmt & 4)
    mips = (fmt >> 16) & 0xF
    ul, vl, pl = (fmt >> 20) & 0xF, (fmt >> 24) & 0xF, (fmt >> 28) & 0xF
    swz, lin, cmp_, bpt = (ctypes.c_int() for _ in range(4))
    known = lib.nvt_info(code, ctypes.byref(swz), ctypes.byref(lin), ctypes.byref(cmp_), ctypes.byref(bpt))
    kind = ("cube " if cube else "volume " if dim == 3 else "") + cname(code) + (" mips" if mips > 1 else "")
    rep.census["texture formats"][cname(code)] += 1
    rep.census["texture kinds"][("cube" if cube else "volume" if dim == 3 else "2D")
                                + ("+mips" if mips > 1 else "")] += 1
    if not known:
        rep.fail(cls, name, "unsupported format %s (0x%02X)" % (cname(code), code), unsupported=True)
        return
    if lin.value:
        w, h = (size & 0xFFF) + 1, ((size >> 12) & 0xFFF) + 1
        pitch = (((size >> 24) & 0xFF) + 1) * 64
        if size == 0:
            rep.fail(cls, name, "linear format %s with empty size word" % cname(code))
            return
    else:
        w, h, pitch = 1 << ul, 1 << vl, 0
    depth = (1 << pl) if dim == 3 else 1
    faces = 6 if cube else 1
    levels = tex_levels(lib, code, w, h, mips, pitch, bool(lin.value))
    off = 0
    nz = ctypes.c_uint64()
    for face in range(faces):
        face_start = off
        for li, (lw, lh, nbytes) in enumerate(levels):
            d = max(1, depth >> li)
            for s in range(d):
                if nbytes == 0 or off + nbytes > avail or off + nbytes > len(data):
                    rep.fail(cls, name, "%s level %d face %d slice %d overruns the resource (%dx%d needs %d, have %d)"
                             % (cname(code), li, face, s, lw, lh, nbytes, min(avail, len(data)) - off))
                    return
                if not lib.nvt_decode(code, data[off:off + nbytes], nbytes, lw, lh, pitch, ctypes.byref(nz)):
                    rep.fail(cls, name, "converter refused %s %dx%d level %d" % (cname(code), lw, lh, li))
                    return
                off += nbytes
        if cube:
            off = face_start + (((off - face_start) + 127) & ~127)
    rep.ok(cls)
    rep.c(cls)["levels_total"] += len(levels) * faces
    return off


def xpr_resources(b: bytes):
    """Texture records of an XPR0 image: [(common, data, lock, format, size)], the header size and the total size.
    The game's XPR0 files carry a private table in front of the stock D3D resource records (not documented; found by
    inspection), so the records are located by shape: Common = type TEXTURE with a reference count, Lock = 0, a
    2D/volume format word with sane size logs, repeated every 20 bytes. Data offsets are relative to the header size."""
    if len(b) < 12 or b[:4] != b"XPR0":
        raise ValueError("not XPR0")
    total, hs = struct.unpack_from("<II", b, 4)
    if hs < 12 or hs > len(b):
        raise ValueError("bad XPR0 header sizes")
    ents, p = [], 12
    while p + 20 <= hs:
        c, d, l, f, s = struct.unpack_from("<5I", b, p)
        if ((c & 0xFFFF0000) == 0x00040000 and (c & 0xFFFF) and l == 0 and ((f >> 4) & 0xF) in (2, 3) and f & 3
                and ((f >> 20) & 15) <= 12 and ((f >> 24) & 15) <= 12 and ((f >> 28) & 15) <= 12):
            ents.append((c, d, l, f, s))
            p += 20
        else:
            p += 4
    return ents, hs, total


def audit_xpr(lib, rep: Report, name: str, b: bytes):
    try:
        ents, hs, total = xpr_resources(b)
    except ValueError as e:
        rep.fail("XPR0 packs", name, str(e))
        return
    rep.ok("XPR0 packs")
    rep.census["XPR0 texture counts"]["%d textures" % len(ents) if len(ents) < 8 else "8+ textures"] += 1
    datas = sorted(set(e[1] for e in ents))
    for i, (c, d, l, f, s) in enumerate(ents):
        rn = "%s[tex %d]" % (name, i)
        start = hs + d
        nxt = [x for x in datas if x > d]
        end = min(len(b), hs + nxt[0]) if nxt else len(b)
        if start > len(b):
            rep.fail("textures", rn, "texture data offset outside the file")
            continue
        used = audit_texture(lib, rep, rn, f, s, b[start:end], end - start)
        if used is not None and nxt:
            gap = (end - start) - used
            rep.census["texture layout"]["span matches the decoded size" if 0 <= gap < 4096
                                         else "span differs from the decoded size by >= 4 KiB"] += 1


# ---------------------------------------------------------------- containers

def afs_entries(fh, fsize):
    h = fh.read(8)
    if len(h) < 8 or h[:4] != b"AFS\0":
        raise ValueError("bad AFS magic")
    cnt = struct.unpack("<I", h[4:])[0]
    if cnt == 0 or 8 + 8 * cnt > fsize:
        raise ValueError("bad AFS entry count %d" % cnt)
    t = fh.read(cnt * 8)
    ents = [struct.unpack_from("<II", t, i * 8) for i in range(cnt)]
    return ents


def afs_names(fh, n, fsize):
    """Entry names from the optional name table after the entry table (48-byte records: 32-byte name + metadata)."""
    fh.seek(8 + 8 * n)
    raw = fh.read(8)
    if len(raw) < 8:
        return []
    no, nl = struct.unpack("<II", raw)
    if not no or nl < 48 * n or no + nl > fsize:
        return []
    fh.seek(no)
    t = fh.read(nl)
    return [t[i * 48:i * 48 + 32].split(b"\0")[0].decode("latin1") for i in range(n)]


def audit_wva(lib, rep: Report, name: str, b: bytes):
    """Stage wave bank (.wva): u32 count, count offsets (bit 31 flags), per entry {u32 data length (low 24 bits), 20-byte
    WAVEFORMATEX+extra, 8 or 24 bytes of parameters (bit 31 of the offset), data}. Xbox ADPCM (tag 0x69) streams go through xadpcm_decode."""
    try:
        n = struct.unpack_from("<I", b, 0)[0]
        raw = [struct.unpack_from("<I", b, 4 + 4 * i)[0] for i in range(n)]
        offs = [r & 0x7FFFFFFF for r in raw]
        if not 0 < n <= 1024:
            raise ValueError("bad entry count %d" % n)
        for i, o in enumerate(offs):
            if raw[i] == 0:
                rep.census["wva formats"]["empty slot (offset 0)"] += 1
                continue
            ln = struct.unpack_from("<I", b, o)[0] & 0xFFFFFF   # top byte: flags
            tag, ch, rate, _, align, bits = struct.unpack_from("<HHIIHH", b, o + 4)
            en = "%s[%d]" % (name, i)
            rep.census["wva formats"]["tag 0x%04X %dch" % (tag, ch)] += 1
            rep.census["wva sample rates"][rate] += 1
            d = o + (0x30 if raw[i] >> 31 else 0x20)   # offsets with bit 31 carry 16 more parameter bytes
            if d + ln > len(b) or ch not in (1, 2):
                rep.fail("wva entries", en, "entry outside the bank or unsupported channel count")
            elif tag != 0x69:
                rep.fail("wva entries", en, "wave tag 0x%04X is not Xbox ADPCM" % tag, unsupported=True)
            elif align != 36 * ch or ln % align:
                rep.fail("wva entries", en, "block align %d / length %d inconsistent for Xbox ADPCM" % (align, ln))
            else:
                clipped = ctypes.c_int()
                frames = lib.nvt_xadpcm(b[d:d + ln], ln, ch, ctypes.byref(clipped))
                if frames != ln // align * 65:
                    rep.fail("wva entries", en, "decoder returned %d frames, expected %d" % (frames, ln // align * 65))
                else:
                    rep.ok("wva entries")
                    rep.c("wva entries")["adpcm_blocks"] += ln // align
    except (struct.error, ValueError) as e:
        rep.fail("wva banks", name, str(e))
        return
    rep.ok("wva banks")


def audit_adx(rep: Report, name: str, hd: bytes, size: int):
    """CRI ADX header sanity (the guest decodes it): magic 0x8000, copyright string at the offset, standard encoding."""
    if len(hd) < 16 or hd[:2] != b"\x80\x00":
        rep.fail("adx streams", name, "bad ADX magic")
        return
    co = struct.unpack(">H", hd[2:4])[0]
    enc, fsz, bits, ch = hd[4], hd[5], hd[6], hd[7]
    rate, samples = struct.unpack(">II", hd[8:16])
    rep.census["adx formats"]["enc %d, %d-bit, %dch" % (enc, bits, ch)] += 1
    if co + 4 > size or enc not in (2, 3, 4) or fsz != 18 or bits != 4 or not 1 <= ch <= 8:
        rep.fail("adx streams", name, "unexpected ADX header fields")
    else:
        rep.ok("adx streams")


def audit_afs(lib, rep: Report, path: str, name: str):
    fsize = os.path.getsize(path)
    with open(path, "rb") as fh:
        try:
            ents = afs_entries(fh, fsize)
        except ValueError as e:
            rep.fail("AFS archives", name, str(e))
            return
        bad = False
        prev_end = 0
        for i, (o, l) in enumerate(sorted(ents)):
            if o + l > fsize:
                rep.fail("AFS entries", "%s#%d" % (name, i), "entry runs past the end of the archive")
                bad = True
            elif o < prev_end:
                rep.fail("AFS entries", "%s#%d" % (name, i), "entry overlaps the previous one")
                bad = True
            else:
                rep.ok("AFS entries")
            prev_end = max(prev_end, o + l)
        rep.ok("AFS archives") if not bad else rep.c("AFS archives")  # failures counted per entry
        names = afs_names(fh, len(ents), fsize)
        for i, (o, l) in enumerate(ents):
            if l < 4 or o + l > fsize:
                continue
            fh.seek(o)
            magic = fh.read(4)
            ext = os.path.splitext(names[i])[1].lower() if i < len(names) else ""
            if ext == ".wva":
                fh.seek(o)
                audit_wva(lib, rep, "%s#%d" % (name, i), fh.read(l))
            elif ext == ".adx":
                fh.seek(o)
                audit_adx(rep, "%s#%d" % (name, i), fh.read(16), l)
            elif magic == b"XPR0":
                fh.seek(o)
                audit_xpr(lib, rep, "%s#%d" % (name, i), fh.read(l))
            elif magic == b"KMD\0":
                fh.seek(o)
                blob = fh.read(l)
                rep.census["entry magic"]["KMD (model; parsed by the guest)"] += 1
                if len(blob) < 0x40 or struct.unpack_from("<I", blob, 12)[0] > l:
                    rep.fail("KMD headers", "%s#%d" % (name, i), "payload size field exceeds the entry")
                    continue
                rep.ok("KMD headers")
                found, pos = 0, blob.find(b"XPR0", 0x800)
                while pos >= 0:
                    if pos % 0x800 == 0 and pos + 12 <= len(blob):
                        tot, hs = struct.unpack_from("<II", blob, pos + 4)
                        if 12 <= hs <= tot:
                            found += 1
                            audit_xpr(lib, rep, "%s#%d/xpr%d" % (name, i, found), blob[pos:pos + tot])
                            pos = blob.find(b"XPR0", pos + 0x800)
                            continue
                    pos = blob.find(b"XPR0", pos + 1)
                if not found:
                    rep.census["entry magic"]["KMD without embedded XPR0"] += 1
            else:
                rep.census["entry magic"]["other / %s" % (magic if magic.isascii() and magic.isalnum() else "binary")] += 1


def xwb_entries(b: bytes):
    """XACT wave bank v3 (Xbox): [(tag, channels, rate, bits, offset, length)]."""
    if b[:4] != b"WBND":
        raise ValueError("bad WBND magic")
    seg = struct.unpack_from("<8I", b, 8)       # bank data, entry meta, seek table, wave data (offset, length)
    meta_off, meta_len, wave_off, wave_len = seg[2], seg[3], seg[6], seg[7]
    n = struct.unpack_from("<I", b, seg[0] + 4)[0]
    esz = struct.unpack_from("<I", b, seg[0] + 0x18)[0] or 24
    if n * esz > meta_len or wave_off + wave_len > len(b):
        raise ValueError("wave bank segments outside the file")
    out = []
    for i in range(n):
        _, fmt, off, ln = struct.unpack_from("<4I", b, meta_off + i * esz)[:4]
        tag, ch, rate = fmt & 3, (fmt >> 2) & 7, (fmt >> 5) & 0x3FFFF
        out.append((tag, ch, rate, (fmt >> 31) & 1, wave_off + off, ln))
    return out, wave_off + wave_len


def audit_xwb(lib, rep: Report, name: str, b: bytes):
    try:
        ents, end = xwb_entries(b)
    except (ValueError, struct.error) as e:
        rep.fail("audio banks", name, str(e))
        return
    rep.ok("audio banks")
    for i, (tag, ch, rate, bits, off, ln) in enumerate(ents):
        en = "%s[%d]" % (name, i)
        rep.census["audio formats"][("PCM%d" % (16 if bits else 8), "XMA", "Xbox ADPCM", "WMA")[tag] + " %dch" % ch] += 1
        rep.census["audio sample rates"][rate] += 1
        if off + ln > len(b) or ch == 0:
            rep.fail("audio entries", en, "entry outside the bank or zero channels")
        elif tag == 0:
            rep.ok("audio entries")
        elif tag == 2:
            clipped = ctypes.c_int()
            frames = lib.nvt_xadpcm(b[off:off + ln], ln, ch, ctypes.byref(clipped)) if ch in (1, 2) else 0
            if frames == 0:
                rep.fail("audio entries", en, "Xbox ADPCM produced no frames (%d channels)" % ch)
            else:
                rep.ok("audio entries")
        else:
            rep.fail("audio entries", en, "wave format tag %d has no host decoder" % tag, unsupported=True)


def audit_sfd(rep: Report, path: str, name: str):
    """MPEG-PS structure: every 2048-byte sector starts with a pack header; sequence header + streams seen."""
    size = os.path.getsize(path)
    bad, sectors, seq = 0, 0, None
    streams = set()
    with open(path, "rb") as fh:
        head = fh.read(4 << 20)
        i = head.find(b"\x00\x00\x01\xb3")
        if i >= 0 and i + 8 <= len(head):
            w = (head[i + 4] << 4) | (head[i + 5] >> 4)
            h = ((head[i + 5] & 15) << 8) | head[i + 6]
            seq = (w, h)
        j = 0
        while True:
            j = head.find(b"\x00\x00\x01", j)
            if j < 0 or j + 4 > len(head):
                break
            if head[j + 3] >= 0xBD:
                streams.add(head[j + 3])
            j += 3
        fh.seek(0)
        while True:
            blk = fh.read(2048 * 4096)
            if not blk:
                break
            for k in range(0, len(blk), 2048):
                sectors += 1
                if blk[k:k + 4] not in (b"\x00\x00\x01\xba", b"\x00\x00\x01\xb9"):   # pack header / program end
                    bad += 1
    if size % 2048:
        rep.fail("movies", name, "size is not a multiple of the 2048-byte sector")
    elif seq is None:
        rep.fail("movies", name, "no MPEG sequence header in the first 4 MiB")
    elif bad:
        rep.fail("movies", name, "%d of %d sectors do not start with a pack header" % (bad, sectors))
    else:
        rep.ok("movies")
        rep.census["movie sizes"]["%dx%d" % seq] += 1
        rep.census["movie streams"][("audio" if any(0xC0 <= s <= 0xDF or s == 0xBD for s in streams) else "no audio") + " / video"] += 1


def audit_aix(rep: Report, path: str, name: str):
    with open(path, "rb") as fh:
        head = fh.read(0x40)
    if head[:4] != b"AIXF":
        rep.fail("movies", name, "bad AIXF magic")
    else:
        rep.ok("movies")


# ---------------------------------------------------------------- captures

NV_TEX = 0x1B00
KEYS = {"alpha_icw": (0x0260, 8), "alpha_ocw": (0x0AA0, 8), "color_icw": (0x0AC0, 8), "color_ocw": (0x1E40, 8),
        "ctrl": (0x1E60, 1), "shader": (0x1E70, 1), "sf0": (0x0288, 1), "sf1": (0x028C, 1)}


def read_capture(path: str):
    path = clean_path(path, (".ngbcap", ".zst"))
    if path.endswith(".zst"):
        with open(path, "rb") as fh:     # the file goes in on stdin: no path on the command line
            raw = subprocess.run(["zstd", "-dc"], stdin=fh, check=True, capture_output=True).stdout
    else:
        with open(path, "rb") as fh:
            raw = fh.read()
    if raw[:8] != b"NGBCAP01":
        raise ValueError("bad capture magic")
    o, secs = 8, {}
    while o + 12 <= len(raw):
        tag = raw[o:o + 4]
        sz = struct.unpack_from("<Q", raw, o + 4)[0]
        if o + 12 + sz > len(raw):
            raise ValueError("truncated capture section")
        secs[tag] = (o + 12, sz)
        o += 12 + sz
    return raw, secs


def audit_capture(lib, rep: Report, path: str, name: str):
    try:
        raw, secs = read_capture(path)
    except (ValueError, subprocess.CalledProcessError, OSError) as e:
        rep.fail("captures", name, str(e))
        return
    rep.ok("captures")
    st = {}
    if b"PRE0" in secs:
        o, sz = secs[b"PRE0"]
        for i in range(sz // 8):
            m, p = struct.unpack_from("<II", raw, o + 8 * i)
            st[m] = p
    ram_o, ram_n = secs.get(b"RAM0", (0, 0))
    o, sz = secs.get(b"MTHD", (0, 0))
    seen_tex, seen_vtx, seen_key = set(), set(), set()
    nz = ctypes.c_uint64()
    for i in range(sz // 12):
        cls, m, p = struct.unpack_from("<III", raw, o + 12 * i)
        if cls != 0x97:
            continue
        st[m] = p
        if m == 0x17FC:
            if p == 0:
                continue
            for a, v in sorted(st.items()):
                if 0x1760 <= a < 0x17A0 and (v >> 4) & 0xF:   # size 0 = array disabled
                    seen_vtx.add("%s x%d" % (("UB_D3D", "S1", "F", "UB_OGL", "S32K", "CMP")[v & 7] if v & 15 < 6 else "type%d" % (v & 15), (v >> 4) & 0xF))
            key = tuple(st.get(base + 4 * k, 0) for base, n in KEYS.values() for k in range(n))
            if key not in seen_key:
                seen_key.add(key)
            for stg in range(4):
                b = NV_TEX + 0x40 * stg
                fmt, off, ctl1, rect = st.get(b + 4, 0), st.get(b, 0), st.get(b + 0xC, 0), st.get(b + 0x1C, 0)
                if not fmt & 0xFFFFFF00 or not (fmt >> 8) & 0xFF and not fmt >> 20:
                    continue
                tk = (stg, off, fmt, ctl1, rect)
                if tk in seen_tex:
                    continue
                seen_tex.add(tk)
                code = (fmt >> 8) & 0xFF
                rep.census["capture texture formats"][cname(code)] += 1
                swz, lin, cmp_, bpt = (ctypes.c_int() for _ in range(4))
                if not lib.nvt_info(code, ctypes.byref(swz), ctypes.byref(lin), ctypes.byref(cmp_), ctypes.byref(bpt)):
                    rep.fail("capture textures", "%s stage %d" % (name, stg), "unsupported format %s" % cname(code), True)
                    continue
                if lin.value:
                    w, h, pitch = (rect >> 16) & 0xFFFF, rect & 0xFFFF, (ctl1 >> 16) & 0xFFFF
                else:
                    w, h, pitch = 1 << ((fmt >> 20) & 15), 1 << ((fmt >> 24) & 15), 0
                nbytes = lib.nvt_bytes(code, w, h, pitch)
                src = off & 0x03FFFFFF
                if nbytes == 0 or src + nbytes > ram_n:
                    rep.fail("capture textures", "%s stage %d" % (name, stg), "%s %dx%d outside the captured RAM" % (cname(code), w, h))
                    continue
                data = raw[ram_o + src: ram_o + src + nbytes]
                if lib.nvt_decode(code, data, nbytes, w, h, pitch, ctypes.byref(nz)):
                    rep.ok("capture textures")
                else:
                    rep.fail("capture textures", "%s stage %d" % (name, stg), "converter refused %s %dx%d" % (cname(code), w, h))
    for v in seen_vtx:
        rep.census["vertex array formats"][v] += 1
    rep.c("combiner keys")["ok"] += len(seen_key)
    rep.census["combiner keys per capture"][name] = len(seen_key)


# ---------------------------------------------------------------- driver

def walk(game: str, lib, rep: Report, log=print):
    for dp, dn, fn in os.walk(game):
        dn.sort()
        for f in sorted(fn):
            p = os.path.join(dp, f)
            rel = os.path.relpath(p, game)
            ext = os.path.splitext(f)[1].lower()
            rep.c("files")["files"] += 1
            if ext == ".afs":
                audit_afs(lib, rep, p, rel)
            elif ext == ".xpr":
                audit_xpr(lib, rep, rel, open(p, "rb").read())
            elif ext == ".xwb":
                audit_xwb(lib, rep, rel, open(p, "rb").read())
            elif ext == ".sfd":
                audit_sfd(rep, p, rel)
            elif ext == ".aix":
                audit_aix(rep, p, rel)
            elif ext in (".xbe", ".bin", ".def", ".ins", ".xsb", ".ttf"):
                rep.census["other files"][ext or "none"] += 1
            else:
                rep.census["other files"][ext or "none"] += 1
        log("walked %s" % os.path.relpath(dp, game))


def render_md(rep: Report) -> str:
    L = ["# Asset audit", "", "| Class | OK | Failed | Unsupported |", "|---|---|---|---|"]
    for k, c in rep.classes.items():
        if k == "files":
            continue
        L.append("| %s | %d | %d | %d |" % (k, c["ok"], c["failed"], c["unsupported"]))
    L += ["", "files walked: %d" % rep.classes.get("files", {}).get("files", 0), ""]
    for k, c in sorted(rep.census.items()):
        L.append("## " + k)
        for v, n in c.most_common(60):
            L.append("- %s: %s" % (v, n))
        L.append("")
    L.append("## Failures (%d)" % len(rep.failures))
    reasons = collections.Counter()
    for cls, name, why, uns in rep.failures:
        reasons[(cls, "unsupported" if uns else "failed", why.split(" level ")[0].split("(")[0].strip())] += 1
    L.append("Top reasons:")
    for (cls, kind, why), n in reasons.most_common(15):
        L.append("- %s / %s / %s: %d" % (cls, kind, why, n))
    L.append("")
    for cls, name, why, uns in rep.failures:
        L.append("- [%s%s] %s: %s" % (cls, " unsupported" if uns else "", name, why))
    return "\n".join(L) + "\n"


def write_private(path, text):
    path = clean_path(path)
    fd = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
    with os.fdopen(fd, "w") as f:
        f.write(text)
    os.chmod(path, 0o600)


def main(argv=None):
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--game", required=True, help="extracted disc tree (read only)")
    ap.add_argument("--captures", help="folder with *.ngbcap / *.ngbcap.zst frame captures")
    ap.add_argument("--out", help="JSON report (chmod 600)")
    ap.add_argument("--md", help="markdown report (chmod 600)")
    ap.add_argument("--lib", help="path for the built converter shim")
    a = ap.parse_args(argv)
    lib = load_shim(a.lib)
    rep = Report()
    walk(a.game, lib, rep, log=lambda s: print(s, file=sys.stderr))
    if a.captures:
        for f in sorted(os.listdir(a.captures)):
            if f.endswith(".ngbcap") or f.endswith(".ngbcap.zst"):
                audit_capture(lib, rep, os.path.join(a.captures, f), f)
    if a.out:
        write_private(a.out, json.dumps({"classes": {k: dict(v) for k, v in rep.classes.items()},
                                         "census": {k: {str(x): y for x, y in v.items()} for k, v in rep.census.items()},
                                         "failures": rep.failures}, indent=1))
    md = render_md(rep)
    if a.md:
        write_private(a.md, md)
    else:
        print(md)
    return 1 if rep.failures else 0


if __name__ == "__main__":
    sys.exit(main())
