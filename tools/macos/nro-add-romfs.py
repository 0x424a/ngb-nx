#!/usr/bin/env python3 -I
"""nro-add-romfs.py <in.nro> <out.nro>: copy an NRO and give it an asset section (ASET) holding an EMPTY RomFS, if it
has no asset section yet. Harness-only (emulator runs): the code segments are byte-identical; only data after the NRO
image is added.

Why: libnx romfsInit() in an NRO without hbloader falls back to fsOpenDataStorageByCurrentProcess. Ryubing 1.4.0 throws
an unhandled KeyNotFoundException there when the NRO has no RomFS, which kills the emulator. With an empty RomFS our app
reports "GAME_FILES_SOURCE sdcard (romfs has no game/)" and reads the game from the SD, as a plain NRO does on a console.
"""
import os, struct, sys

def empty_romfs():
    # RomFS header (0x50) + tables: one dir bucket -> root dir at 0, one empty file bucket, root dir entry, no files.
    hdr_size = 0x50
    dir_hash = struct.pack('<I', 0)
    root_dir = struct.pack('<IIIIII', 0, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0)
    file_hash = struct.pack('<I', 0xFFFFFFFF)
    off = hdr_size
    dh_off = off; off += len(dir_hash)
    dm_off = off; off += len(root_dir)
    fh_off = off; off += len(file_hash)
    fm_off = off; fm_size = 0
    data_off = (off + 0xF) & ~0xF
    hdr = struct.pack('<QQQQQQQQQQ', hdr_size, dh_off, len(dir_hash), dm_off, len(root_dir),
                      fh_off, len(file_hash), fm_off, fm_size, data_off)
    body = hdr + dir_hash + root_dir + file_hash
    return body + b'\0' * (data_off - len(body))

def write_out(path, blob):
    with open(path, 'wb') as f:
        f.write(blob)

def checked_paths(src_arg, dst_arg):
    # Only .nro files; the output must stay inside NGB_EMU_HOME (the emulator's fake SD lives there).
    base = os.path.realpath(os.environ.get('NGB_EMU_HOME', os.path.join(os.path.expanduser('~'), 'ngb-local', 'emu')))
    src = os.path.realpath(src_arg)
    dst = os.path.realpath(dst_arg)
    if not (src.endswith('.nro') and dst.endswith('.nro')):
        sys.exit('nro-add-romfs: .nro paths only')
    if not os.path.isfile(src):
        sys.exit('nro-add-romfs: no such file')
    if os.path.commonpath([base, dst]) != base or not dst.startswith(base + os.sep):
        sys.exit('nro-add-romfs: output must be inside NGB_EMU_HOME')
    return src, dst

def main():
    if len(sys.argv) != 3:
        sys.exit('usage: nro-add-romfs.py <in.nro> <out.nro>')
    src, dst = checked_paths(sys.argv[1], sys.argv[2])
    with open(src, 'rb') as f:
        data = f.read()
    if data[0x10:0x14] != b'NRO0':
        sys.exit('not an NRO')
    nro_size = struct.unpack_from('<I', data, 0x18)[0]
    romfs = empty_romfs()
    if len(data) > nro_size and data[nro_size:nro_size + 4] == b'ASET':
        aset = bytearray(data[nro_size:])
        ro, rs = struct.unpack_from('<QQ', aset, 0x28)
        if rs:
            write_out(dst, data); print('ASET already has a RomFS; copied unchanged'); return
        off = (len(aset) + 0xF) & ~0xF
        aset += b'\0' * (off - len(aset)) + romfs
        struct.pack_into('<QQ', aset, 0x28, off, len(romfs))
        write_out(dst, data[:nro_size] + bytes(aset))
        print(f'kept icon/NACP, added empty RomFS ({len(romfs)} bytes) at ASET+0x{off:x}'); return
    aset_hdr_size = 0x38
    aset = b'ASET' + struct.pack('<I', 0) + struct.pack('<QQ', 0, 0) + struct.pack('<QQ', 0, 0) \
        + struct.pack('<QQ', aset_hdr_size, len(romfs))
    assert len(aset) == aset_hdr_size
    write_out(dst, data[:nro_size] + aset + romfs)
    print(f'added ASET with empty RomFS ({len(romfs)} bytes) after NRO image ({nro_size} bytes)')

main()
