#!/usr/bin/env bash
# One emulator run of a Switch homebrew NRO (or an installed-title NSP) on macOS, with a private emulator profile,
# a fake SD card, a hard timeout, log + SD capture, window screenshots and a summary with a verdict.
#
#   tools/macos/run-emulator.sh [options] <file.nro|file.nsp>
#     --emu eden|ryubing|banjo        emulator (default $NGB_EMU or eden); install with tools/macos/setup-emulator.sh
#     --preset empty|old-ngb-switch|new-ngb-nx|template:<dir>   fake SD preset (default empty; old/new seed a prior
#                                     install; template: copies a saved SD, e.g. one past the first-boot setup)
#     --game <sd-folder>|none         symlink $NGB_GAME_DIR_HOST (read-only) as sdmc:/switch/<sd-folder>/game
#     --place <sd path>               NRO location on the SD (default switch/ngb-switch/ngb-switch.nro)
#     --env "K=V;K=V"                 ngb-env.txt next to the NRO and in sdmc:/switch/ngb-switch
#     --seed <name>=<text>            extra file at the SD root (e.g. deko-example.txt=2 for the deko3d samples)
#     --timeout <s>                   hard timeout (default 120)
#     --until <regex>                 stop early once the emulator log or a boot-ui.log matches
#     --shots <s>                     screenshot interval (default 15; 0 = final only)
#     --gpu-log                       emulator GPU/debug logging on
#     --cpu auto|debug                debug: Eden without fastmem / Ryujinx without hypervisor (guest faults reported)
#     --macro-jit off                 Eden: disable the macro JIT (yuzu issue #8: deko_basic black under the JIT)
#     --keep-sd                       keep the current fake SD (multi-launch chains)
#     --tag <name>
#
# Configuration (environment; nothing machine-specific is committed):
#   NGB_EMU_HOME       emulator installs, keys, fake SD (default ~/ngb-local/emu; must be outside the repo)
#   NGB_EMU_KEYS_DIR   your own prod.keys/title.keys (default $NGB_EMU_HOME/keys). Eden will not start anything without
#                      prod.keys. They are copied (chmod 600) into the run's private profile and deleted when it ends.
#   NGB_GAME_DIR_HOST  your game folder for --game (symlinked read-only; never written or copied)
#   NGB_HEAVY_LOCK     optional mkdir-lock directory taken for the run (wait, never break)
#   NGB_LOCK_RESERVED  optional reservation file honoured before taking the lock (another job has priority)
#   NGB_ARTIFACTS      output root (default <repo>/test-artifacts/macos-emu, git-ignored)
# Output: <artifacts>/<ts>-<tag>/: emulator.log, sd/ (boot-ui.log, boot-stage.txt, dk-bisect*.txt, logs/, selftest/),
#         shot-*.png, sd-before/after.txt, summary.txt (verdict, guest/host backend, stop reason, crash markers).
# Exit: 0 run done (read the verdict), 3 setup problem, 4 disk floor, 5 lock wait gave up.
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
home="${NGB_EMU_HOME:-$HOME/ngb-local/emu}"
keys="${NGB_EMU_KEYS_DIR:-$home/keys}"
arts="${NGB_ARTIFACTS:-$repo/test-artifacts/macos-emu}"
floor="${NGB_DISK_FLOOR_GB:-12}"

emu="${NGB_EMU:-eden}" preset=empty game=none place=switch/ngb-switch/ngb-switch.nro envs="" seed="" timeout=120
until_re="" shots=15 gpulog=0 cpu=auto macrojit=on keepsd=0 tag=""
while [[ $# -gt 1 ]]; do
  case "$1" in
    --emu) emu="$2"; shift 2 ;; --preset) preset="$2"; shift 2 ;; --game) game="$2"; shift 2 ;;
    --place) place="$2"; shift 2 ;; --env) envs="$2"; shift 2 ;; --seed) seed="$2"; shift 2 ;;
    --timeout) timeout="$2"; shift 2 ;; --until) until_re="$2"; shift 2 ;; --shots) shots="$2"; shift 2 ;;
    --gpu-log) gpulog=1; shift ;; --cpu) cpu="$2"; shift 2 ;; --macro-jit) macrojit="$2"; shift 2 ;;
    --keep-sd) keepsd=1; shift ;; --tag) tag="$2"; shift 2 ;;
    *) echo "run-emulator: unknown option $1" >&2; exit 3 ;;
  esac
done
file="${1:?usage: run-emulator.sh [options] <file.nro|file.nsp>}"
[[ -f "$file" ]] || { echo "run-emulator: no such file $file" >&2; exit 3; }
case "$file" in *.nro) kind=nro ;; *.nsp) kind=nsp ;; *) echo "run-emulator: .nro or .nsp" >&2; exit 3 ;; esac
case "$home/" in "$repo/"*) echo "run-emulator: NGB_EMU_HOME is inside the repo" >&2; exit 3 ;; esac
case "$emu" in
  eden) bin="$home/eden.app/Contents/MacOS/eden" ;;
  ryubing) bins=("$home"/ryubing-*/Ryujinx.app/Contents/MacOS/Ryujinx); bin="${bins[${#bins[@]}-1]}" ;;
  banjo) bin="$home/banjo-nx/publish/Ryujinx"; export RYUBING_INTERACTIVE=1 ;;   # banjo-nx starts minimised otherwise
  *) echo "run-emulator: --emu eden|ryubing|banjo" >&2; exit 3 ;;
esac
[[ -n "$bin" && -x "$bin" ]] || { echo "run-emulator: $emu not installed (tools/macos/setup-emulator.sh $emu)" >&2; exit 3; }
for t in winid imgstat; do
  [[ -x "$home/bin/$t" ]] || { mkdir -p "$home/bin"; swiftc -O -o "$home/bin/$t" "$here/$t.swift" >/dev/null 2>&1; }
done
[[ -n "$tag" ]] || tag="$(basename "$file" | sed 's/\.[a-z]*$//')"
out="$arts/$(date +%Y%m%d-%H%M%S)-$emu-$tag"; mkdir -p "$out/sd"; chmod 700 "$arts" "$out"
sd="$home/sd"
exec > >(tee "$out/harness.txt") 2>&1

free=$(df -g "$HOME" | awk 'NR==2{print $4}')
(( free >= floor )) || { echo "run-emulator: disk floor: ${free} GB free < ${floor}"; exit 4; }
have_lock=0
if [[ -n "${NGB_HEAVY_LOCK:-}" ]]; then
  waited=0
  res="${NGB_LOCK_RESERVED:-}"   # optional reservation file: never take the lock while it exists and does not name "emu"
  while { [[ -n "$res" && -f "$res" ]] && ! grep -qi emu "$res"; } || ! mkdir "$NGB_HEAVY_LOCK" 2>/dev/null; do
    (( waited == 0 )) && echo "run-emulator: waiting for $NGB_HEAVY_LOCK ($(head -1 "$NGB_HEAVY_LOCK/owner" 2>/dev/null))"
    sleep 15; waited=$((waited + 15)); (( waited < ${NGB_LOCK_WAIT:-3600} )) || exit 5
  done
  printf 'emu-harness pid=%s started=%s cmd=run-emulator %s %s\n' "$$" "$(date '+%F %T')" "$emu" "$tag" > "$NGB_HEAVY_LOCK/owner"; have_lock=1
fi
epid=""
prof="$out/profile"; mkdir -p "$prof"; chmod 700 "$prof"
release() {
  [[ -n "$epid" ]] && kill -0 "$epid" 2>/dev/null && { kill "$epid"; sleep 3; kill -9 "$epid" 2>/dev/null; }
  find "$prof" -name '*.keys' -delete 2>/dev/null
  if (( have_lock )) && grep -q "emu-harness pid=$$ " "$NGB_HEAVY_LOCK/owner" 2>/dev/null; then rm -f "$NGB_HEAVY_LOCK/owner"; rmdir "$NGB_HEAVY_LOCK"; fi
  have_lock=0
}
trap release EXIT INT TERM

# Private profile: Eden = XDG dirs + a generated qt-config.ini; Ryujinx = --root-data-dir.
if [[ "$emu" == eden ]]; then
  edir="$prof/share/eden"; mkdir -p "$edir/keys" "$edir/log" "$prof/config/eden" "$prof/cache/eden" "$home/shader-cache-eden"
  ln -sfn "$home/shader-cache-eden" "$edir/shader"; kdir="$edir/keys"; elog="$edir/log/eden_log.txt"
  ca=0; [[ "$cpu" == debug ]] && ca=2
  mj=false; [[ "$macrojit" == off ]] && mj=true
  gl=false; lf='*:Info HW_GPU:Debug Service_NVDRV:Debug Debug_Emulated:Debug Loader:Debug'
  [[ "$gpulog" == 1 ]] && { gl=true; lf='*:Info HW_GPU:Debug Render:Debug Service_NVDRV:Debug Debug_Emulated:Debug Loader:Debug'; }
  fm=true; [[ "$cpu" == debug ]] && fm=false
  ini() { printf '%s\\default=false\n%s=%s\n' "$1" "$1" "$2"; }
  {
    echo '[Data%20Storage]'; ini sdmc_directory "$sd"; ini nand_directory "$edir/nand"; ini load_directory "$edir/load"; ini dump_directory "$edir/dump"
    echo '[Miscellaneous]'; ini log_filter "\"$lf\""
    echo '[Cpu]'; ini cpu_accuracy "$ca"; ini cpuopt_fastmem "$fm"; ini cpuopt_ignore_memory_aborts "$fm"
    echo '[Renderer]'; ini gpu_accuracy 1
    echo '[Debugging]'; ini gpu_logging_enabled "$gl"; ini disable_macro_jit "$mj"
    echo '[UI]'; ini firstStart false; ini check_for_updates false; ini confirmStop 0; ini enable_discord_presence false
  } > "$prof/config/eden/qt-config.ini"
else
  mkdir -p "$prof/system" "$prof/Logs"; ln -sfn "$sd" "$prof/sdcard"; kdir="$prof/system"; elog="$out/emulator-stdout.txt"
fi
nk=0; for k in prod.keys title.keys; do [[ -f "$keys/$k" ]] && { cp "$keys/$k" "$kdir/$k"; chmod 600 "$kdir/$k"; nk=$((nk + 1)); }; done
[[ "$emu" == eden && ! -f "$kdir/prod.keys" ]] && echo "run-emulator: warning: no prod.keys in $keys; Eden will show a key dialog and not start"

# Fake SD.
if (( ! keepsd )); then
  rm -rf "$sd"; mkdir -p "$sd/switch"; chmod 700 "$sd"
  case "$preset" in
    empty) ;;
    old-ngb-switch) mkdir -p "$sd/switch/ngb-switch/logs"
      printf 'LOG OK path=sdmc:/switch/ngb-switch/boot-ui.log\nSTAGE Start t=0 seed-preset old-ngb-switch\n' > "$sd/switch/ngb-switch/boot-ui.log"
      printf 'seed diag\n' > "$sd/switch/ngb-switch/logs/diag-001.txt"; printf 'seed-marker old-ngb-switch\n' > "$sd/switch/ngb-switch/SEED-MARKER.txt" ;;
    new-ngb-nx) mkdir -p "$sd/switch/ngb-nx/logs"; printf 'seed-marker new-ngb-nx\n' > "$sd/switch/ngb-nx/SEED-MARKER.txt" ;;
    template:*) rm -rf "$sd"; cp -Rc "${preset#template:}" "$sd"; chmod 700 "$sd"; find "$sd" \( -name boot-ui.log -o -name '*.renderer-active' -o -name '*.boot-active' \) -delete ;;
    *) echo "run-emulator: unknown preset $preset"; exit 3 ;;
  esac
  if [[ "$game" != none ]]; then
    [[ -d "${NGB_GAME_DIR_HOST:-}" ]] || { echo "run-emulator: --game needs NGB_GAME_DIR_HOST"; exit 3; }
    mkdir -p "$sd/switch/$game"; ln -sfn "$NGB_GAME_DIR_HOST" "$sd/switch/$game/game"
  fi
fi
launch="$file"
if [[ "$kind" == nro ]]; then
  mkdir -p "$sd/$(dirname "$place")"
  if [[ "$emu" != eden ]]; then
    # Ryujinx-family emulators abort in OpenDataStorageByCurrentProcess for an NRO without a RomFS; give the SD copy an
    # empty one (code segments byte-identical; the app then reads its game files from the SD as a plain NRO does).
    NGB_EMU_HOME="$home" python3 -I "$here/nro-add-romfs.py" "$sd/$place" < "$file" >/dev/null
  else cp -c "$file" "$sd/$place" 2>/dev/null || cp "$file" "$sd/$place"; fi
  launch="$sd/$place"
  [[ -d "$(dirname "$file")/cache" ]] && cp -Rc "$(dirname "$file")/cache" "$sd/$(dirname "$place")/" 2>/dev/null
fi
# ngb-env.txt: an NRO's root is its own folder; for an NSP only NGB_ENV_DIR (e.g. switch/ngb-nx). Never create an old
# ngb-switch folder behind the app's back: that re-triggers its migration (and, next to a non-empty ngb-nx, a delete).
envdirs="$(dirname "$place")"; [[ "$kind" == nsp ]] && envdirs="${NGB_ENV_DIR:-}"
[[ -n "$envs" ]] && for d in $envdirs; do mkdir -p "$sd/$d"; tr ';' '\n' <<<"$envs" > "$sd/$d/ngb-env.txt"; done
[[ -n "$seed" ]] && printf '%s\n' "${seed#*=}" > "$sd/${seed%%=*}"
find "$sd" -maxdepth 4 \( -type f -o -type l \) | sed "s|$sd|sdmc:|" | sort > "$out/sd-before.txt"
echo "run-emulator: emu=$emu kind=$kind file=$file preset=$preset game=$game keys_copied=$nk timeout=${timeout}s"

# Launch. boot-ui.log is append-only across launches (--keep-sd): remember each file's line count so --until and the
# verdict only look at this launch's lines (saved as sd/<root>/boot-ui.new.log).
ui0f="$out/.ui0"; : > "$ui0f"
for f in "$sd"/switch/*/boot-ui.log; do [[ -f "$f" ]] && printf '%s\t%s\n' "$(wc -l < "$f" | tr -d ' ')" "$f" >> "$ui0f"; done
ui0() { awk -F'\t' -v p="$1" '$2==p{print $1}' "$ui0f" | head -1; }
newui() { local f n; for f in "$sd"/switch/*/boot-ui.log; do [[ -f "$f" ]] || continue; n=$(ui0 "$f"); tail -n +$(( ${n:-0} + 1 )) "$f"; done; }
start=$(date +%s)
if [[ "$emu" == eden ]]; then
  ( cd "$out" && XDG_DATA_HOME="$prof/share" XDG_CONFIG_HOME="$prof/config" XDG_CACHE_HOME="$prof/cache" exec "$bin" -g "$launch" ) > "$out/emulator-stdout.txt" 2>&1 &
else
  rx=(); [[ "$gpulog" == 1 ]] && rx+=(--enable-debug-logs --graphics-debug-level All --graphics-shaders-dump-path "$out/shaders")
  [[ "$cpu" == debug ]] && rx+=(--use-hypervisor false --memory-manager-mode SoftwarePageTable)
  ( cd "$out" && exec "$bin" --root-data-dir "$prof" --no-gui --graphics-backend Vulkan --ignore-missing-services \
      --skip-user-profiles-manager --disable-ptc "${rx[@]}" "$launch" ) > "$elog" 2>&1 &
fi
epid=$!
crash_re='Unhandled exception|GuestBrokeExecution|InvalidMemoryRegionException|DataAbort|Prefetch abort|svcBreak|Break reason|Fatal error'
reason=timeout n=0 last=0
shot() { local id; id=$("$home/bin/winid" "$epid" 2>/dev/null) || return 0; n=$((n + 1)); screencapture -x -o -l"$id" "$out/shot-$(printf %02d $n)-$1.png" 2>/dev/null || true; }
while :; do
  sleep 2; el=$(( $(date +%s) - start ))
  kill -0 "$epid" 2>/dev/null || { reason="emulator-exited"; break; }
  (( shots > 0 && el - last >= shots )) && { shot "t$el"; last=$el; }
  if [[ -n "$until_re" ]] && { grep -Eaq "$until_re" "$elog" 2>/dev/null || grep -Eaq "$until_re" < <(newui); }; then reason="until-matched"; sleep 3; break; fi
  grep -Eaq "$crash_re" "$elog" 2>/dev/null && { reason="guest-crash"; sleep 3; break; }
  (( el >= timeout )) && break
done
shot final
end=$(date +%s); killed=0
kill -0 "$epid" 2>/dev/null && { kill "$epid"; sleep 3; kill -9 "$epid" 2>/dev/null; killed=1; }
wait "$epid" 2>/dev/null; rc=$?; epid=""
release

# Capture.
if [[ "$emu" == eden ]]; then cp "$elog" "$out/emulator.log" 2>/dev/null || : > "$out/emulator.log"
else cat "$elog" "$prof"/Logs/*.log > "$out/emulator.log" 2>/dev/null; fi
for d in "$sd"/switch/*/; do
  [[ -d "$d" ]] || continue; nm=$(basename "$d"); mkdir -p "$out/sd/$nm"
  for f in boot-ui.log boot-stage.txt boot.log ngb-env.txt migrated-from.txt SEED-MARKER.txt; do [[ -f "$d/$f" ]] && cp "$d/$f" "$out/sd/$nm/"; done
  for f in "$d"/dk-bisect*.txt; do [[ -f "$f" ]] && cp "$f" "$out/sd/$nm/"; done
  for f in logs selftest; do [[ -d "$d/$f" ]] && cp -R "$d/$f" "$out/sd/$nm/"; done
  if [[ -f "$d/boot-ui.log" ]]; then n0=$(ui0 "${d}boot-ui.log"); tail -n +$(( ${n0:-0} + 1 )) "$d/boot-ui.log" > "$out/sd/$nm/boot-ui.new.log"; fi
done
find "$sd" -maxdepth 4 \( -type f -o -type l \) | sed "s|$sd|sdmc:|" | sort > "$out/sd-after.txt"
chmod -R go-rwx "$out"

ui=$(cat "$out"/sd/*/boot-ui.new.log 2>/dev/null)
has() { grep -Eq "$1" <<<"$ui"; }
verdict=UNKNOWN
if has FIRST_GAME_FRAME; then verdict=REACHED_FIRST_GAME_FRAME
elif has 'DK_BISECT variant='; then verdict=ANNOUNCED_THEN_STOPPED
elif has 'STAGE Start'; then verdict=STARTED_NO_FRAME
elif [[ -z "$ui" ]]; then verdict=NO_BOOT_UI_LOG; fi
guest=$(grep -ho 'GFX_BACKEND[^ ]* requested=[^ ]* active=[^ ]*' "$out"/sd/*/boot-ui.log 2>/dev/null | tail -1)
img=""; for f in "$out"/shot-*final*.png; do [[ -f "$f" ]] && img="$f"; done
st=""; [[ -n "$img" ]] && st=$("$home/bin/imgstat" "$img" 60)
{
  echo "run=$(basename "$out") emu=$emu kind=$kind file=$file"
  echo "guest_backend=${guest:-unknown (no GFX_BACKEND line)} host_backend=$emu/vulkan-moltenvk"
  echo "elapsed=$((end - start))s stop_reason=$reason emulator_rc=$rc killed_by_harness=$killed"
  (( rc >= 128 && killed == 0 )) && echo "EMULATOR_HOST_CRASH signal=$((rc - 128))"
  echo "verdict=$verdict final_shot=${img:-none} $st"
  echo "--- boot-ui.log tail"; tail -8 <<<"$ui"
  echo "--- emulator errors (first 25)"
  grep -aE '<(Error|Critical)>|\|E\||not implemented|nimplemented|Unhandled|Break' "$out/emulator.log" \
    | grep -avE 'mvk-info|portability_enumeration|geometryShader|shaderCullDistance' | head -25
  echo "--- emulator service waits"; grep -a 'Waiting for service' "$out/emulator.log" | sed 's/.*service/service/' | sort -u
  echo "--- SD changes"; diff "$out/sd-before.txt" "$out/sd-after.txt" | grep '^[<>]' | head -30
} > "$out/summary.txt"
cat "$out/summary.txt"
ln -sfn "$out" "$arts/latest"
exit 0
