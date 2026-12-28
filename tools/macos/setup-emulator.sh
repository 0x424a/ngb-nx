#!/usr/bin/env bash
# Install a pinned Switch emulator for the macOS test loop, verified against tools/macos/emulators.lock.
#
#   tools/macos/setup-emulator.sh [eden|ryubing|banjo|all] [--check]
#
# eden     Eden v0.2.1 dmg (yuzu lineage, host Vulkan via MoltenVK). sha256 pinned.
# ryubing  Ryubing 1.4.0 universal app (Ryujinx lineage, host Vulkan via MoltenVK). sha256 pinned.
# banjo    the banjo-nx Ryubing fork (deko3d fixes: PRMT, BGRA vertex swap) built from its pinned commit for osx-arm64.
#          It publishes Windows builds only, so it is built here with a local .NET SDK (no global install).
# --check  only report what is installed and whether it matches the pins.
#
# Everything lands in NGB_EMU_HOME (default ~/ngb-local/emu), which must be outside the repository. Nothing is
# installed system-wide. Gatekeeper: the quarantine attribute is removed from the one installed app only (both apps are
# ad-hoc signed). This script never downloads, reads or creates keys or firmware: copy your own prod.keys/title.keys
# into $NGB_EMU_HOME/keys (chmod 600) yourself; run-emulator.sh copies them into each run's private profile and
# deletes them afterwards.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
home="${NGB_EMU_HOME:-$HOME/ngb-local/emu}"
lock="$here/emulators.lock"
which_one="${1:-all}"; check=0; [[ "${2:-}" == --check || "${1:-}" == --check ]] && check=1
[[ "$which_one" == --check ]] && which_one=all

die() { echo "setup-emulator: $*" >&2; exit 1; }
[[ "$(uname -s)" == Darwin ]] || die "macOS only"
[[ "$(uname -m)" == arm64 ]] || echo "setup-emulator: warning: not arm64 ($(uname -m)); the pins are for Apple Silicon"
for t in curl shasum git hdiutil tar; do command -v "$t" >/dev/null || die "missing tool: $t"; done
case "$home/" in "$repo/"*) die "NGB_EMU_HOME ($home) is inside the repository; use a folder outside it";; esac
free_gb=$(df -g "$HOME" | awk 'NR==2{print $4}')
mkdir -p "$home/dl" "$home/keys" && chmod 700 "$home" "$home/keys"

pin() { grep -v '^#' "$lock" | awk -F'|' -v n="$1" -v f="$2" '$1==n{print $f}'; }
fetch_verify() {   # name -> verified archive path
  local name="$1" url sha out
  url=$(pin "$name" 4); sha=$(pin "$name" 5); out="$home/dl/$(basename "$url")"
  if [[ ! -f "$out" ]] || [[ "$(shasum -a 256 "$out" | cut -d' ' -f1)" != "$sha" ]]; then
    (( check )) && { echo "$name: not downloaded"; return 1; }
    curl -fsSL -m 600 -o "$out.part" "$url"; mv "$out.part" "$out"
  fi
  local got; got=$(shasum -a 256 "$out" | cut -d' ' -f1)
  [[ "$got" == "$sha" ]] || die "$name: sha256 mismatch ($got, pinned $sha); refusing"
  echo "$out"
}

setup_eden() {
  local app="$home/eden.app" dmg mp
  if [[ -x "$app/Contents/MacOS/eden" ]]; then echo "eden: installed ($(defaults read "$app/Contents/Info.plist" CFBundleShortVersionString 2>/dev/null))"; return; fi
  (( check )) && { echo "eden: not installed"; return; }
  dmg=$(fetch_verify eden); mp=$(mktemp -d)
  hdiutil attach "$dmg" -nobrowse -readonly -mountpoint "$mp" >/dev/null
  cp -R "$mp/eden.app" "$app"; hdiutil detach "$mp" >/dev/null
  xattr -dr com.apple.quarantine "$app" 2>/dev/null || true
  echo "eden: installed at $app ($(codesign -dv "$app" 2>&1 | grep -o 'Signature=.*'))"
}
setup_ryubing() {
  local dir tgz
  dir="$home/ryubing-$(pin ryubing 3)"
  if [[ -x "$dir/Ryujinx.app/Contents/MacOS/Ryujinx" ]]; then echo "ryubing: installed at $dir"; return; fi
  (( check )) && { echo "ryubing: not installed"; return; }
  tgz=$(fetch_verify ryubing)
  grep -qE '^/|(^|/)\.\./' < <(tar -tzf "$tgz") && die "ryubing: unsafe paths in archive"
  mkdir -p "$dir"; tar -xzf "$tgz" -C "$dir"
  xattr -dr com.apple.quarantine "$dir/Ryujinx.app" 2>/dev/null || true
  echo "ryubing: installed at $dir"
}
setup_banjo() {
  local repo_url commit src="$home/src/banjo-nx" out="$home/banjo-nx/publish" sdkv
  repo_url=$(pin banjo 4); commit=$(pin banjo 5); sdkv=$(pin dotnet-sdk 3)
  if [[ -x "$out/Ryujinx" ]]; then echo "banjo: installed at $out"; return; fi
  (( check )) && { echo "banjo: not built"; return; }
  (( free_gb >= 15 )) || die "banjo: needs >= 15 GB free to build (have $free_gb)"
  [[ -d "$src/.git" ]] || git clone -q "$repo_url" "$src"
  git -C "$src" fetch -q origin "$commit" 2>/dev/null || true
  git -C "$src" checkout -q "$commit"
  [[ "$(git -C "$src" rev-parse HEAD)" == "$commit" ]] || die "banjo: cannot check out $commit"
  if [[ ! -x "$home/dotnet/dotnet" ]] || [[ "$("$home/dotnet/dotnet" --version)" != "$sdkv" ]]; then
    curl -fsSL -m 120 -o "$home/dl/dotnet-install.sh" "$(pin dotnet-sdk 4)"
    DOTNET_CLI_TELEMETRY_OPTOUT=1 bash "$home/dl/dotnet-install.sh" --version "$sdkv" --install-dir "$home/dotnet" --no-path
  fi
  ( cd "$src" && DOTNET_ROOT="$home/dotnet" PATH="$home/dotnet:$PATH" DOTNET_CLI_TELEMETRY_OPTOUT=1 NUGET_PACKAGES="$home/nuget" \
      dotnet publish -c Release -r osx-arm64 --self-contained true -p:DebugType=embedded \
      -p:Version="1.3.2-$(pin banjo 3)" -p:SourceRevisionId="${commit:0:7}" -p:ExtraDefineConstants=DISABLE_UPDATER \
      -o "$out" src/Ryujinx )
  # Same entitlements as the official app bundle; without com.apple.security.hypervisor every NRO load fails ("Denied").
  codesign --force -s - --entitlements "$src/distribution/macos/entitlements.xml" "$out/Ryujinx"
  echo "banjo: built at $out from $commit"
}
helpers() {   # window id + image stats helpers for screenshots (Swift, built once)
  mkdir -p "$home/bin"
  for t in winid imgstat; do
    [[ -x "$home/bin/$t" && "$home/bin/$t" -nt "$here/$t.swift" ]] || swiftc -O -o "$home/bin/$t" "$here/$t.swift"
  done
}

case "$which_one" in
  eden) setup_eden ;; ryubing) setup_ryubing ;; banjo) setup_banjo ;;
  all) setup_eden; setup_ryubing; setup_banjo ;;
  *) die "unknown emulator $which_one (eden|ryubing|banjo|all)" ;;
esac
(( check )) || helpers
[[ -f "$home/keys/prod.keys" ]] && echo "keys: present in $home/keys" || echo "keys: none in $home/keys (Eden needs prod.keys to start anything; copy your own there, chmod 600)"
echo "firmware: not used (HLE). Never download it."
