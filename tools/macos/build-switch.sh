#!/usr/bin/env bash
# Builds for the macOS emulator loop, in the project's pinned devkitA64 image (Docker; on a Mac, colima).
#
#   tools/macos/build-switch.sh samples        the official deko3d samples (switchbrew/switch-examples, pinned commit):
#                                              deko_basic, deko_console, deko_examples (+ a harness-only patch that reads
#                                              sdmc:/deko-example.txt to pick an example instead of the console menu)
#   tools/macos/build-switch.sh dkprobe|dkreplay   our deko3d backend probe / capture replayer (make ngb-dkprobe /
#                                              ngb-dkreplay with NGB_DKSH_DIR from scripts/gen-pgraph-dksh.sh)
#   tools/macos/build-switch.sh game           the game NRO with the deko3d backend is built by the existing pipeline
#                                              (`ngb build`, stage switch-build, with NGB_DKSH_DIR); this prints how and
#                                              does not start a multi-hour build by itself.
# Outputs go under NGB_EMU_HOME (default ~/ngb-local/emu) or test-artifacts/, never into the tree.
set -euo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
home="${NGB_EMU_HOME:-$HOME/ngb-local/emu}"
image="${NGB_DEVKITA64_IMAGE:-devkitpro/devkita64:20260219@sha256:1fc388c3a0d34bd2045a6dadcb1020e069d5f876a187fd705de14b4440c00282}"
examples_repo=https://github.com/switchbrew/switch-examples.git
examples_pin=669786898205b7beb25ff1731e72982e6d0397d3
what="${1:?usage: build-switch.sh samples|dkprobe|dkreplay|game}"
need_docker() {
  if ! command -v docker >/dev/null || ! docker info >/dev/null 2>&1; then
    echo "build-switch: docker is not running (on a Mac: start colima, build, stop it)"; exit 1
  fi
}

case "$what" in
  samples)
    need_docker
    src="$home/src/switch-examples"; b="$home/src/build-examples"
    [[ -d "$src/.git" ]] || git clone -q --filter=blob:none "$examples_repo" "$src"
    git -C "$src" checkout -q "$examples_pin"
    rm -rf "$b"; mkdir -p "$b"
    for d in deko_basic deko_console deko_examples; do cp -R "$src/graphics/deko3d/$d" "$b/"; done
    patch -s -d "$b/deko_examples" -p1 < "$here/deko_examples-harness.patch"
    for d in deko_basic deko_console deko_examples; do
      docker run --rm -v "$b/$d:/w" -w /w "$image" make -j4 > "$b/$d.build.log" 2>&1 || { echo "FAIL $d ($b/$d.build.log)"; exit 1; }
      mv "$b/$d/w.nro" "$b/$d/$d.nro"; echo "OK $b/$d/$d.nro"
    done
    docker run --rm "$image" sh -c 'dkp-pacman -Q deko3d libnx uam switch-tools 2>/dev/null || pacman -Q deko3d libnx uam switch-tools' ;;
  dkprobe|dkreplay)
    need_docker
    out="$repo/test-artifacts/macos-emu/build-$what"; mkdir -p "$out/dksh"
    docker run --rm -v "$repo":/work -v "$out":/out -w /work -e DEVKITPRO=/opt/devkitpro "$image" \
      sh -c "scripts/gen-pgraph-dksh.sh /out/dksh && make ngb-$what NGB_DKSH_DIR=/out/dksh && cp ngb-$what.nro /out/"
    echo "OK $out/ngb-$what.nro" ;;
  game)
    cat <<'EOF'
The game NRO is built by the existing pipeline (docs/BUILDING.md): `ngb build` runs the lift and the switch-build stage.
For the guest deko3d renderer, pass the deko3d shader headers (scripts/gen-pgraph-dksh.sh <dir>) as NGB_DKSH_DIR to the
switch-build make (Makefile header: "The game build takes the same NGB_DKSH_DIR"). At run time select it with
NGB_GFX_BACKEND=deko3d in ngb-env.txt (tools/macos/run-emulator.sh --env). A build without NGB_DKSH_DIR has no deko3d
backend and falls back to Vulkan (NXVK): that does not validate deko3d.
EOF
    ;;
  *) echo "build-switch: samples|dkprobe|dkreplay|game"; exit 2 ;;
esac
