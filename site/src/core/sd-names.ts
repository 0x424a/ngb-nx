// SPDX-License-Identifier: GPL-3.0-or-later
// FAT32 and exFAT name rules, as in tools/ngbtool/package.py (check_sd_name, check_tree).

const FORBIDDEN = /[<>:"|?*\\\u0000-\u001f]/;

export function isSafeSdName(name: string): boolean {
  return name !== '' && name !== '.' && name !== '..' && name.length <= 255 && !FORBIDDEN.test(name) && !/[. ]$/.test(name);
}

/** The first path the card could not hold, or null when all of them are fine. */
export function firstBadPath(paths: Iterable<string>): string | null {
  const seen = new Map<string, string>();
  for (const path of paths) {
    let prefix = '';
    for (const part of path.split('/')) {
      if (!isSafeSdName(part)) return path;
      prefix = prefix ? `${prefix}/${part}` : part;
      const known = seen.get(prefix.toLowerCase());
      if (known !== undefined && known !== prefix) return path; // two names that differ only by case
      seen.set(prefix.toLowerCase(), prefix);
    }
  }
  return null;
}
