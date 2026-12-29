// SPDX-License-Identifier: GPL-3.0-or-later
// CRC-32 (the ZIP polynomial) with sixteen tables, so a 6 GB disc is not held up by the checksum.

const SLICES = 16;
const TABLES = buildTables();

function buildTables(): Uint32Array[] {
  const tables = Array.from({ length: SLICES }, () => new Uint32Array(256));
  const base = tables[0]!;
  for (let n = 0; n < 256; n++) {
    let c = n;
    for (let k = 0; k < 8; k++) c = c & 1 ? 0xedb88320 ^ (c >>> 1) : c >>> 1;
    base[n] = c >>> 0;
  }
  for (let t = 1; t < SLICES; t++) {
    const previous = tables[t - 1]!;
    for (let n = 0; n < 256; n++) {
      const c = previous[n]!;
      tables[t]![n] = (c >>> 8) ^ base[c & 0xff]!;
    }
  }
  return tables;
}

/** Continue a CRC over `bytes`. Start with 0 and pass each result back in. */
export function crc32(bytes: Uint8Array, seed = 0): number {
  const [t0, t1, t2, t3, t4, t5, t6, t7, t8, t9, t10, t11, t12, t13, t14, t15] = TABLES as [
    Uint32Array, Uint32Array, Uint32Array, Uint32Array, Uint32Array, Uint32Array, Uint32Array, Uint32Array,
    Uint32Array, Uint32Array, Uint32Array, Uint32Array, Uint32Array, Uint32Array, Uint32Array, Uint32Array,
  ];
  let crc = ~seed;
  let i = 0;
  const end = bytes.length;
  for (; i + 16 <= end; i += 16) {
    crc =
      t15[(crc ^ bytes[i]!) & 0xff]! ^
      t14[((crc >>> 8) ^ bytes[i + 1]!) & 0xff]! ^
      t13[((crc >>> 16) ^ bytes[i + 2]!) & 0xff]! ^
      t12[((crc >>> 24) ^ bytes[i + 3]!) & 0xff]! ^
      t11[bytes[i + 4]!]! ^
      t10[bytes[i + 5]!]! ^
      t9[bytes[i + 6]!]! ^
      t8[bytes[i + 7]!]! ^
      t7[bytes[i + 8]!]! ^
      t6[bytes[i + 9]!]! ^
      t5[bytes[i + 10]!]! ^
      t4[bytes[i + 11]!]! ^
      t3[bytes[i + 12]!]! ^
      t2[bytes[i + 13]!]! ^
      t1[bytes[i + 14]!]! ^
      t0[bytes[i + 15]!]!;
  }
  for (; i < end; i++) crc = (crc >>> 8) ^ t0[(crc ^ bytes[i]!) & 0xff]!;
  return ~crc >>> 0;
}
