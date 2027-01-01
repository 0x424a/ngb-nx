// SPDX-License-Identifier: GPL-3.0-or-later
// The SD card data folder (RC16.1 founder decision): ONE name, every fixed path derives from it. An installed title (the
// all-in-one NSP) has no argv[0] and uses kSdRoot; an NRO keeps its own folder (root_from_argv0), whatever it is called.
// Until RC16 the folder was sdmc:/switch/ngb-switch: migrate_sd_root() moves it once (rename, never a copy or a delete).
// Only the data folder changed: the title, title id, program name, NACP name and the NRO/ELF name stay ngb-switch.
#pragma once
#include <string>

#define NGB_SD_ROOT_NAME "ngb-nx"

namespace ngb::platform {

constexpr const char kSdRootName[] = NGB_SD_ROOT_NAME;
constexpr const char kSdRoot[] = "sdmc:/switch/" NGB_SD_ROOT_NAME;    // the installed title's fixed root
constexpr const char kLegacySdRoot[] = "sdmc:/switch/ngb-switch";     // RC16 and before: the migration source only

enum class Migrate { NotNeeded, Renamed, BothExist, Failed };
// Moves `from` to `to` when only `from` exists (one rename: atomic on the card's FAT, no copy); an EMPTY `to` (left by an
// earlier failed start) is removed first (rmdir: empty folders only). Both exist with `to` not empty: nothing is touched
// (`to` wins; the front end says once where the old saves are). Neither, or only `to`: nothing to do. Never deletes or overwrites. *line: the boot-log text
// ("MIGRATE ngb-switch -> ngb-nx", "MIGRATE skipped: both exist", "MIGRATE failed: <errno text>"), empty when nothing to say.
// A `to` that already exists but holds no user data (no settings.toml, no regular file anywhere under saves/) is a
// skeleton (a failed migration's prepare_root, or the logs of a test build or another NRO): it is renamed aside to
// <to>.pre-migrate (or -2, -3, ...: a free name), never deleted, and the old folder moves in. BothExist only when `to`
// holds settings or saves.
Migrate migrate_sd_root(const std::string& from, const std::string& to, std::string* line);
bool sd_root_has_user_data(const std::string& root);
// True only when `dir` can be read to the end and holds no entry: a failed open or read counts as not empty.
bool sd_dir_is_empty(const std::string& dir);

}  // namespace ngb::platform
