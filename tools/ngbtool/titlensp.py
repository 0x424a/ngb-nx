"""`ngb nsp`: the game itself as an installable title (ADR 0044), optionally with the game files in its RomFS.

Unlike the forwarder (forwarder.py) the ExeFS holds the game: main = the NSO built from the game ELF (devkitPro
elf2nso), main.npdm from the pinned forwarder's hbl.json (application type, every service, address space 39 bit).
hacBrewPack (pinned, built from source by forwarder.py) wraps ExeFS + control + RomFS into fake-signed NCAs, ticketless.
With --game-dir the folder is placed under romfs:/game, which the game reads first (platform::game_dir), and the package's
cache/ files next to it go to romfs:/ngb/ (shader-recipes.bin, pipeline-seed.bin, combiner-pack-dk.bin: the game reads
each from sdmc:/switch/ngb-nx/cache first, then romfs:/ngb). With --test-dir a local test-input folder goes to
romfs:/ngb/test/ (TEST_LAYOUT), so a test build installs as one NSP with nothing copied to the SD card.
With --diag-map FILE your own load map for the logs goes to romfs:/ngb/diagmap.toml (the same rules as --cheats).
With --cheats FILE your own cheat table goes to romfs:/ngb/cheats.toml (private NSP only; never picked up by default).

Keys: YOUR prod.keys, read in place by hacBrewPack; never copied, logged, committed or put in the output. Output stays
outside the repository. The whole thing needs docker (devkitPro image) for elf2nso and npdmtool.
"""
from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import shutil
import subprocess
from typing import Optional

from . import dkpack
from . import forwarder as fw
from . import paths
from . import recipes as recipes_mod
from . import version as version_mod

# v2 from rc10: a new title ID so HOME shows the new icon (rc7.1-rc9 used aio:v1 = 0x015F6E3AB03DF000 and HOME kept
# a cached icon). Saves, settings and caches live on sdmc:/switch/ngb-nx, so they carry over.
TITLE_SEED = "ngb-switch-title:aio:v2"
NSP_NAME = "ngb-switch-%s.nsp"
STACK = "0x800000"      # main thread stack (the hbloader value is 1 MiB; the game wants room)
INSTALL_NAME = "INSTALL-NSP.txt"
TEMPLATE = os.path.join(os.path.dirname(os.path.abspath(__file__)), "templates", INSTALL_NAME)


def title_id(seed: str = TITLE_SEED) -> str:
    return fw.title_id(seed)


def npdm_json(hbl_json: str, tid: str) -> str:
    """The hbloader NPDM (application type, all services, 39-bit address space) for our title ID and a bigger stack."""
    j = json.loads(fw.patch_npdm_json(hbl_json))
    j["name"] = "ngb-switch"
    for k in ("program_id", "program_id_range_min", "program_id_range_max"):
        j[k] = "0x" + tid
    j["main_thread_stack_size"] = STACK
    # hbloader's own NPDM says application_type 2 (Applet: the hbmenu loader, which then maps the target's memory). The
    # game is a real title: type 1 (Application) puts it in the application pool, with the full application memory.
    for c in j["kernel_capabilities"]:
        if c.get("type") == "application_type":
            c["value"] = 1
    j["pool_partition"] = 0
    return json.dumps(j, indent=2)


def _docker(image: str, mount: str, cmd: str) -> None:
    from . import switchbuild
    try:   # --platform: the image is amd64 only, and an arm64 host that has not pulled it yet would look for arm64
        r = subprocess.run(["docker", "run", "--rm", "--platform", switchbuild.DOCKER_PLATFORM, "-v", mount + ":/w", image,  # NOSONAR mount is a folder validated by checked_path
                            "sh", "-c", "cd /w && " + cmd], capture_output=True, text=True)
    except OSError as e:
        raise fw.ForwarderError("docker is needed for elf2nso and npdmtool: %s" % e)
    if r.returncode != 0:
        raise fw.ForwarderError("docker step failed (%s): %s" % (cmd.split()[0], (r.stdout + r.stderr)[-400:]))


def split_parts(size: int, part: int = 0xFFFF0000):
    """Sizes of the parts of a split NSP (FAT32 holds files up to 4 GiB - 1; installers read a folder with 00, 01...)."""
    out = []
    while size > 0:
        out.append(min(part, size))
        size -= out[-1]
    return out


# romfs:/ngb/test/ (--test-dir): test inputs for a test build. Captures and the route are game-derived: the folder is
# local, never in the repository; the tool copies it as it is and lists it. route.txt is required (the self-test route,
# platform/input_script.hpp); captures/ (<name>.ngbcap with <name>.ngbcap.ref.pam) and defaults.txt (ngb-env.txt lines
# the test build starts with) are optional. The game side reads it from romfs:/ngb/test/.
TEST_ROMFS = "test"
TEST_LAYOUT = ("route.txt", "captures/", "defaults.txt")


def test_files(test_dir: str):
    """The files of a --test-dir folder as sorted romfs-relative paths; ForwarderError when it is not a test folder
    (no route.txt, a capture without its .ref.pam, a symlink, or anything outside TEST_LAYOUT)."""
    out = []
    for root, dirs, files in os.walk(test_dir):
        dirs.sort()
        for f in sorted(files) + [d for d in dirs if os.path.islink(os.path.join(root, d))]:
            p = os.path.join(root, f)
            rel = os.path.relpath(p, test_dir).replace(os.sep, "/")
            if os.path.islink(p):
                raise fw.ForwarderError("--test-dir: %s is a symlink (copy the file in)" % rel)
            if not (rel in ("route.txt", "defaults.txt") or (rel.startswith("captures/") and rel.count("/") == 1)):
                raise fw.ForwarderError("--test-dir: %s is not part of the test layout (%s)" % (rel, ", ".join(TEST_LAYOUT)))
            out.append(rel)
    if "route.txt" not in out:
        raise fw.ForwarderError("--test-dir: no route.txt in %s" % test_dir)
    caps = [r for r in out if r.endswith(".ngbcap")]
    for c in caps:
        if c + ".ref.pam" not in out:
            raise fw.ForwarderError("--test-dir: %s has no %s.ref.pam" % (c, os.path.basename(c)))
    return sorted(out)


def package_cache(game_dir: str, recipes: Optional[str]):
    """{romfs:/ngb name: source} for the package's cache files beside the game folder: the recipe list (--recipes or
    cache/shader-recipes.bin), the pipeline seed (beside the recipe list, else cache/pipeline-seed.bin) and the deko3d
    combiner pack (cache/combiner-pack-dk.bin, only with at least one program). Each is checked; missing ones are
    left out."""
    cache_dir = os.path.join(os.path.dirname(os.path.normpath(game_dir)), "cache")
    out = {}
    recipes = shipped_recipes(game_dir, recipes)
    if recipes:
        out[recipes_mod.SHIPPED_NAME] = recipes
    for seed in ([os.path.join(os.path.dirname(recipes), recipes_mod.SEED_NAME)] if recipes else []) + \
            [os.path.join(cache_dir, recipes_mod.SEED_NAME)]:
        if os.path.isfile(seed):
            recipes_mod.check_seed(seed)
            out[recipes_mod.SEED_NAME] = seed
            break
    pack = os.path.join(cache_dir, dkpack.PACK_NAME)
    if os.path.isfile(pack):
        if dkpack.pack_programs(pack) <= 0:
            raise fw.ForwarderError("bad combiner pack: %s" % pack)
        out[dkpack.PACK_NAME] = pack
    return out


CHEATS_ROMFS = "cheats.toml"
CHEATS_MAX_ROWS, CHEATS_MAX_PATCHES = 12, 16   # kMaxRows, kMaxPatches (src/settings/cheats.hpp)
_CHEAT_HEADER = re.compile(r"\[\s*(cheat_[0-9A-Fa-f]+_[A-Za-z0-9_-]+)\s*\]\s*(?:#.*)?$")
_CHEAT_ENTRY = re.compile(r"""([A-Za-z0-9_-]+)\s*=\s*("(?:[^"\\]|\\["\\nt])*"|'[^']*'|true|false|[+-]?\d+)\s*(?:\#.*)?$""")
_CHEAT_PATCH = re.compile(r"\s*(?:0[xX])?[0-9A-Fa-f]{1,8}\s*=\s*(?:[0-9A-Fa-f]\s*[0-9A-Fa-f]\s*){1,64}$")


def check_cheats(path: str) -> bytes:
    """The bytes of a cheat table that passes the rules of the game's loader (src/settings/cheats.cpp, no warning).

    Errors name the line, never what is on it: the table is the player's own game data."""
    def bad(line, why):
        return fw.ForwarderError("--cheats: line %d: %s" % (line, why))
    try:
        with open(fw.checked_path(path, "file"), "rb") as fh:  # NOSONAR validated path
            data = fh.read()
    except (OSError, fw.ForwarderError):
        raise fw.ForwarderError("--cheats: no readable file at %s" % path) from None
    try:
        text = data.decode("utf-8-sig")
    except UnicodeDecodeError:
        raise fw.ForwarderError("--cheats: not a UTF-8 text file") from None
    rows, cur = {}, None
    for n, raw in enumerate(text.split("\n"), 1):
        line = raw.strip(" \t\r")
        if not line or line.startswith("#"):
            continue
        if line.startswith("["):
            m = _CHEAT_HEADER.match(line)
            if not m or m.group(1) in rows:
                raise bad(n, "expected a new [cheat_<disc hash>_<row id>]")
            cur = rows[m.group(1)] = {"": n}
            continue
        m = _CHEAT_ENTRY.match(line)
        if not m or cur is None or m.group(1) in cur:
            raise bad(n, "expected one new key = value inside a row")
        key, val = m.groups()
        quoted = val[0] in "\"'"
        if re.match(r"(patch|expect)\d+$", key) and not (quoted and _CHEAT_PATCH.match(val[1:-1])):
            raise bad(n, "expected \"ADDRESS=bytes\"")
        if key == "hold" and val not in ("true", "false"):
            raise bad(n, "hold must be true or false")
        limit = {"label": 40, "help": 70}.get(key)
        if limit and not (quoted and len(val) - 2 <= limit):
            raise bad(n, "expected a text of at most %d characters" % limit)
        cur[key] = val
    for row in rows.values():
        if len(row.get("label", "")) <= 2 or "patch0" not in row:
            raise bad(row[""], "the row needs a label and a patch0")
        for kind in ("patch", "expect"):   # the loader stops at the first gap, so a later guard or patch would be lost
            have = {k for k in row if re.match(kind + r"\d+$", k)}
            if have != {"%s%d" % (kind, i) for i in range(len(have))} or len(have) > CHEATS_MAX_PATCHES:
                raise bad(row[""], "%s keys must run from %s0 without a gap, at most %d" % (kind, kind, CHEATS_MAX_PATCHES))
    if not 0 < len(rows) <= CHEATS_MAX_ROWS:
        raise fw.ForwarderError("--cheats: expected 1 to %d cheat rows, found %d" % (CHEATS_MAX_ROWS, len(rows)))
    return data


DIAG_MAP_ROMFS = "diagmap.toml"
_MAP_LINE = re.compile(r'([A-Za-z0-9_]+)\s*=\s*"([^"]*)"\s*(?:#.*)?$')
_MAP_WORD = re.compile(r"(?:[a-z0-9_]+=(?:0[xX][0-9A-Fa-f]{1,8}|\d+)|unsure)$")


def check_diag_map(path: str) -> bytes:
    """The bytes of a load map the game's reader accepts (src/platform/load_map.cpp). Errors name the line, never what is on it."""
    try:
        with open(fw.checked_path(path, "file"), "rb") as fh:  # NOSONAR validated path
            data = fh.read()
        text = data.decode("utf-8")
    except (OSError, UnicodeDecodeError, fw.ForwarderError):
        raise fw.ForwarderError("--diag-map: no readable text file at %s" % path) from None
    names = set()
    for n, raw in enumerate(text.split("\n"), 1):
        line = raw.strip(" \t\r")
        if not line or line.startswith("#"):
            continue
        m = _MAP_LINE.match(line)
        ok = bool(m) and m.group(1) not in names
        if ok:
            name, val = m.groups()
            names.add(name)
            ok = bool(re.match(r"[0-9A-Fa-f]{40}$", val)) if name == "title" else all(_MAP_WORD.match(w) for w in val.split())
        if not ok:
            raise fw.ForwarderError("--diag-map: line %d: expected one new name = \"word=number ...\"" % n)
    if "title" not in names or len(names) < 2 or len(data) > 65536:
        raise fw.ForwarderError("--diag-map: needs a title and at least one entry, in at most 64 KiB")
    return data


def build(elf: str, out_dir: str, keys: Optional[str], icon_arg: Optional[str], game_dir: Optional[str],
          version: str, cache: Optional[str] = None, work: Optional[str] = None, log=print,
          recipes: Optional[str] = None, test_dir: Optional[str] = None, cheats: Optional[str] = None,
          diag_map: Optional[str] = None) -> str:
    from . import switchbuild
    env = dict(os.environ)
    cache = fw.checked_path(cache or paths.default_cache_dir(env), "cache")
    out_dir = fw.checked_path(out_dir, "outdir")
    work = fw.checked_path(work or os.path.join(out_dir, "work-title"), "outdir")
    try:
        elf = fw.checked_path(elf, "file")
    except fw.ForwarderError:
        raise fw.ForwarderError("no game ELF at %s" % elf)
    if game_dir:
        game_dir = fw.checked_path(game_dir, "dir")
    if test_dir and not game_dir:
        raise fw.ForwarderError("--test-dir needs --game-dir (test inputs are game-derived: private NSP only)")
    if test_dir:
        test_dir = fw.checked_path(test_dir, "dir")
        tests = test_files(test_dir)
    if cheats is not None and not game_dir:
        raise fw.ForwarderError("--cheats needs --game-dir (your own table: private NSP only)")
    cheat_data = check_cheats(cheats) if cheats is not None else None
    if diag_map is not None and not game_dir:
        raise fw.ForwarderError("--diag-map needs --game-dir (your own file: private NSP only)")
    map_data = check_diag_map(diag_map) if diag_map is not None else None
    ngb_files = package_cache(game_dir, recipes) if game_dir else {}
    keyf = fw.find_keys(keys, env)
    if not keyf:
        raise fw.ForwarderError("no prod.keys (--prod-keys, NGB_PROD_KEYS or ~/.switch/prod.keys)")
    lock = fw.read_lock()
    tid = title_id()
    icon, _ = fw.pick_icon(icon_arg, env)
    image = env.get("NGB_DEVKIT_DOCKER_IMAGE") or switchbuild.DOCKER_IMAGE
    shutil.rmtree(work, ignore_errors=True)  # NOSONAR path built under a folder validated by checked_path
    inputs = os.path.join(work, "inputs")
    for d in ("exefs", "control", "romfs"):
        os.makedirs(os.path.join(inputs, d))  # NOSONAR path built under a folder validated by checked_path
    tmp = os.path.join(cache, "forwarder", "title-t")   # docker shares the home folder, not every volume
    shutil.rmtree(tmp, ignore_errors=True)  # NOSONAR path built under a folder validated by checked_path
    os.makedirs(tmp)  # NOSONAR path built under a folder validated by checked_path
    shutil.copyfile(elf, os.path.join(tmp, "game.elf"))  # NOSONAR path built under a folder validated by checked_path
    src = os.path.join(work, "fw")
    fw.extract(fw.fetch_pinned(lock["forwarder"], os.path.join(cache, "forwarder", "dl"), False), src, ("hbl.json",))
    with open(os.path.join(src, "hbl.json"), encoding="utf-8") as fh:  # NOSONAR path built under a folder validated by checked_path
        with open(os.path.join(tmp, "ngb.json"), "w", encoding="utf-8") as o:  # NOSONAR path built under a folder validated by checked_path
            o.write(npdm_json(fh.read(), tid))
    log("title: elf2nso + npdmtool in %s" % image)
    _docker(image, tmp, "elf2nso game.elf main && npdmtool ngb.json main.npdm")
    shutil.copyfile(os.path.join(tmp, "main"), os.path.join(inputs, "exefs", "main"))  # NOSONAR path built under a folder validated by checked_path
    shutil.copyfile(os.path.join(tmp, "main.npdm"), os.path.join(inputs, "exefs", "main.npdm"))  # NOSONAR path built under a folder validated by checked_path
    with open(os.path.join(inputs, "control", "control.nacp"), "wb") as fh:  # NOSONAR path built under a folder validated by checked_path
        fh.write(fw.make_nacp(version=version))
    for rel, data in fw.icon_files(icon).items():
        with open(os.path.join(inputs, *rel.split("/")), "wb") as fh:  # NOSONAR path built under a folder validated by checked_path
            fh.write(data)
    if game_dir:
        dst = os.path.join(inputs, "romfs", "game")
        r = subprocess.run(["cp", "-Rc", "--", game_dir, dst], capture_output=True)  # NOSONAR absolute validated paths, "--" ends options; APFS clone
        if r.returncode != 0:
            shutil.copytree(game_dir, dst)  # NOSONAR path built under a folder validated by checked_path
        ngb = os.path.join(inputs, "romfs", "ngb")
        # rc10: the recipe list the game prewarms at first launch; rc10.1: the pipeline-cache seed; RC13: the deko3d
        # combiner pack. The game reads each from the SD card's cache/ first, then from romfs:/ngb/ (switch/boot).
        for name, srcf in sorted(ngb_files.items()):
            os.makedirs(ngb, exist_ok=True)  # NOSONAR path built under a folder validated by checked_path
            shutil.copyfile(srcf, os.path.join(ngb, name))  # NOSONAR validated paths
            log("title: romfs:/ngb/%s from %s" % (name, srcf))
        if cheat_data is not None:
            os.makedirs(ngb, exist_ok=True)  # NOSONAR path built under a folder validated by checked_path
            with open(os.path.join(ngb, CHEATS_ROMFS), "wb") as fh:  # NOSONAR path built under a folder validated by checked_path
                fh.write(cheat_data)
            log("cheats: bundled, sha256 %s" % hashlib.sha256(cheat_data).hexdigest())
        if map_data is not None:
            os.makedirs(ngb, exist_ok=True)  # NOSONAR path built under a folder validated by checked_path
            with open(os.path.join(ngb, DIAG_MAP_ROMFS), "wb") as fh:  # NOSONAR path built under a folder validated by checked_path
                fh.write(map_data)
            log("diag map: bundled, sha256 %s" % hashlib.sha256(map_data).hexdigest())
        if test_dir:   # RC13: test inputs, so a test build is one NSP (TEST_LAYOUT)
            for rel in tests:
                dst = os.path.join(ngb, TEST_ROMFS, *rel.split("/"))
                os.makedirs(os.path.dirname(dst), exist_ok=True)  # NOSONAR path built under a folder validated by checked_path
                shutil.copyfile(os.path.join(test_dir, *rel.split("/")), dst)  # NOSONAR validated paths
            log("title: romfs:/ngb/%s/ %d files: %s" % (TEST_ROMFS, len(tests), " ".join(tests)))
    else:
        with open(os.path.join(inputs, "romfs", "NO-GAME-DATA.txt"), "w") as fh:  # NOSONAR path built under a folder validated by checked_path
            fh.write("ngb-switch launcher: the game files are read from sdmc:/switch/ngb-nx/game\n")
    exe = fw.build_packer(lock, cache, False, log)
    log("title: hacBrewPack (title id 0x%s)" % tid)
    nsp = fw.pack(exe, inputs, keyf, tid, os.path.join(work, "pack"))
    os.makedirs(out_dir, exist_ok=True)  # NOSONAR path built under a folder validated by checked_path
    final = os.path.join(out_dir, NSP_NAME % version)
    shutil.move(nsp, final)  # NOSONAR path built under a folder validated by checked_path
    shutil.rmtree(tmp, ignore_errors=True)  # NOSONAR path built under a folder validated by checked_path
    shutil.rmtree(work, ignore_errors=True)  # NOSONAR path built under a folder validated by checked_path
    return final


def render_install(nsp_name: str, size: int, sha: str, version: str, tid: str, build_id: Optional[str] = None) -> str:
    """INSTALL-NSP.txt (tools/ngbtool/templates/, placeholders @NAME@) for the all-in-one NSP.

    @BUILD_ID@ is the program's build id ("ngb-switch 0.9.0-rc11 (<git short hash>)", version.build_id()), the same
    text package.render_texts puts in INSTALL.txt and the NRO shows in its menu footer."""
    with open(TEMPLATE, encoding="utf-8") as fh:
        t = fh.read()
    bid = build_id if build_id is not None else version_mod.build_id()
    for k, v in (("@VERSION@", version), ("@NSP_NAME@", nsp_name), ("@NSP_BYTES@", str(size)),
                 ("@NSP_SHA@", sha), ("@TITLE_ID@", tid.upper()), ("@BUILD_ID@", bid)):
        t = t.replace(k, v)
    if re.search(r"@[A-Z_]+@", t):
        raise fw.ForwarderError("unfilled placeholder in template %s" % INSTALL_NAME)
    return t


def write_install(nsp: str, sha: str, version: str) -> str:
    """Writes INSTALL-NSP.txt next to the NSP (CRLF, readable in Notepad) and returns its path."""
    p = os.path.join(os.path.dirname(nsp), INSTALL_NAME)
    with open(p, "w", encoding="utf-8", newline="\r\n") as fh:  # NOSONAR next to the NSP, folder validated by checked_path
        fh.write(render_install(os.path.basename(nsp), os.path.getsize(nsp), sha, version, title_id()))
    from . import package   # the licences travel with the NSP as with the folder package
    package.write_legal_files(os.path.join(os.path.dirname(nsp), package.LEGAL_DIR))
    return p


def sha256_file(p: str) -> str:
    h = hashlib.sha256()
    with open(p, "rb") as fh:  # NOSONAR path built under a folder validated by checked_path
        for b in iter(lambda: fh.read(1 << 24), b""):
            h.update(b)
    return h.hexdigest()


def shipped_recipes(game_dir: Optional[str], recipes: Optional[str]) -> Optional[str]:
    """The recipe list for the all-in-one NSP's RomFS: --recipes, else the package's cache/shader-recipes.bin next to the
    game folder. Only with game data (the public launcher never carries one). Checked: a bad list is an error."""
    if not game_dir:
        if recipes:
            raise fw.ForwarderError("--recipes needs --game-dir (recipe lists are game-derived: private NSP only)")
        return None
    if not recipes:
        cand = os.path.join(os.path.dirname(os.path.normpath(game_dir)), "cache", recipes_mod.SHIPPED_NAME)
        if not os.path.isfile(cand):
            return None
        recipes = cand
    recipes = fw.checked_path(recipes, "file")
    try:
        recipes_mod.check(recipes)
    except (OSError, recipes_mod.RecipeError) as e:
        raise fw.ForwarderError("bad recipe list: %s" % e)
    return recipes


# ---- `ngb nsp`: the same from a build folder and its console package -----------------------------------------------

def package_inputs(out: str, package_dir: str):
    """(ELF, game folder) of a console package (`ngb install`) and the build folder it was made from. ForwarderError when
    one is missing, or when the package holds another build's NRO (the ELF would then not be the packaged program)."""
    from . import package, switchbuild
    build_dir = os.path.join(out, "build")
    elf = os.path.join(build_dir, "tree", switchbuild.APP + ".elf")
    app = os.path.join(package_dir, package.CONSOLE_SD, *package.APP_DIR)
    game = os.path.join(app, "game")
    nros = (os.path.join(build_dir, package.NRO_NAME), os.path.join(app, package.NRO_NAME))
    for p, why in ((elf, "run `ngb install` first, --out names its build folder"),
                   (nros[0], "run `ngb install` first, --out names its build folder"),
                   (nros[1], "--package-dir must be a folder `ngb install` wrote"),
                   (os.path.join(game, "default.xbe"), "--package-dir must be a folder `ngb install` wrote")):
        if not os.path.isfile(p):
            raise fw.ForwarderError("no %s (%s)" % (p, why))
    if sha256_file(nros[0]) != sha256_file(nros[1]):
        raise fw.ForwarderError("the package was made from another build than %s: run `ngb install` again" % build_dir)
    return elf, game


def cmd_nsp(a) -> int:
    out = a.out or os.path.join(paths.ngb_local(), "build")
    try:
        elf, game = package_inputs(out, a.package_dir)
        dest = a.nsp_dir or os.path.join(out, "nsp")
        if a.dry_run:
            keys = fw.find_keys(a.prod_keys)
            size = sum(os.path.getsize(os.path.join(r, f)) for r, _, fs in os.walk(game) for f in fs)
            print("program   %s" % elf)
            print("game      %s (%.1f GB; the work folder needs about 4x that)" % (game, size / 1e9))
            print("cache     %s" % (", ".join(sorted(package_cache(game, None))) or "none (shaders are prepared on the console)"))
            print("keys      %s" % ("found" if keys else "NOT FOUND (--prod-keys, NGB_PROD_KEYS or ~/.switch/prod.keys)"))
            print("would write %s" % os.path.join(dest, NSP_NAME % fw.read_version()))
            return 0 if keys else 1
    except fw.ForwarderError as e:
        print("error: %s" % e)
        return 1
    argv = ["--elf", elf, "--game-dir", game, "--out", dest]
    for opt, v in (("--prod-keys", a.prod_keys), ("--icon", a.nsp_icon), ("--cache", a.cache), ("--work", a.work),
                   ("--cheats", a.cheats), ("--diag-map", a.diag_map)):
        if v is not None:
            argv += [opt, v]
    return main(argv)


def register(sub) -> None:
    s = sub.add_parser(
        "nsp", help="make the one-file install (NSP) from a console package, with your own prod.keys",
        description="Takes the program from the build folder and the game files from the console package `ngb install` "
                    "wrote, and makes one installable file with both. It needs Docker, a C compiler, and the prod.keys of "
                    "your own console (read in place, never copied or printed). The file holds your game: keep it to "
                    "yourself. Exit codes: 0 done, 1 error.")
    s.add_argument("--package-dir", required=True, help="the console package (`ngb install --package-dir`)")
    s.add_argument("--out", help="the build folder the package was made from (default: $NGB_LOCAL/build)")
    s.add_argument("--nsp-dir", help="where the NSP goes, outside any repository (default: <out>/nsp)")
    s.add_argument("--prod-keys", help="your prod.keys (default: $NGB_PROD_KEYS, then ~/.switch/prod.keys)")
    s.add_argument("--nsp-icon", help="256x256 baseline JPEG without EXIF (default: $NGB_NSP_ICON, then the repository's icon)")
    s.add_argument("--work", help="scratch folder, about 4x the game data (default: <nsp dir>/work-title)")
    s.add_argument("--cache", help="download and tool cache (default: $NGB_CACHE or $NGB_LOCAL/cache)")
    s.add_argument("--cheats", metavar="FILE", help="your own cheat table (docs/architecture/CHEATS.md)")
    s.add_argument("--diag-map", metavar="FILE", help="your own load map for the logs (docs/architecture/DIAG_LOGS.md)")
    s.add_argument("--dry-run", action="store_true", help="check the inputs and say what would be used; write nothing")
    s.set_defaults(func=cmd_nsp)


def main(argv=None) -> int:
    ap = argparse.ArgumentParser(prog="make-title-nsp")
    ap.add_argument("--elf", required=True)
    ap.add_argument("--out", required=True)
    ap.add_argument("--version", default=fw.read_version())
    ap.add_argument("--game-dir", help="the game folder (D:\\ contents); omit for the public launcher (no game data)")
    ap.add_argument("--prod-keys")
    ap.add_argument("--icon")
    ap.add_argument("--cache")
    ap.add_argument("--work", help="scratch folder (needs about 4x the game data; default: <out>/work-title)")
    ap.add_argument("--recipes", help="shader recipe list for romfs:/ngb/ (default: <game-dir>/../cache/shader-recipes.bin "
                                      "when present; needs --game-dir)")
    ap.add_argument("--test-dir", help="local test inputs for romfs:/ngb/test/ (route.txt, captures/, defaults.txt; "
                                       "game-derived: never in the repository; needs --game-dir)")
    ap.add_argument("--diag-map", metavar="FILE", help="your own load map for the logs, romfs:/ngb/diagmap.toml (never in the repository or a "
                                                       "public build; an SD card diagmap.toml overrides it; needs --game-dir)")
    ap.add_argument("--cheats", metavar="FILE", help="your own cheat table for romfs:/ngb/cheats.toml (never in the repository or a "
                                                     "public build; an SD card cheats.toml overrides it; needs --game-dir)")
    a = ap.parse_args(argv)
    try:
        p = build(a.elf, a.out, a.prod_keys, a.icon, a.game_dir, a.version, cache=a.cache, work=a.work, recipes=a.recipes,
                  test_dir=a.test_dir, cheats=a.cheats, diag_map=a.diag_map)
    except fw.ForwarderError as e:
        print("error: %s" % e)
        return 1
    sha = sha256_file(p)
    print("nsp: %s size %d sha256 %s title_id 0x%s" % (p, os.path.getsize(p), sha, title_id()))
    if a.game_dir:   # the all-in-one NSP gets its install steps; the launcher (no game data) has none
        print("install text: %s" % write_install(p, sha, a.version))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
