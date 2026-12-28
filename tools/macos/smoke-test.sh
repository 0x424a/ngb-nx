#!/usr/bin/env bash
# Deterministic emulator smoke checks on macOS: PASS/FAIL/SKIP per check, one line each, exit 1 on any FAIL.
#
#   tools/macos/smoke-test.sh samples [--emu E] [ids...]   official deko3d samples (built by build-switch.sh samples):
#                                                          basic console ex1..ex9; PASS = no crash + rendered output
#   tools/macos/smoke-test.sh game <ngb-switch.nro|.nsp> [--emu E] [--backend deko3d|vulkan] [--elf <unstripped.elf>]
#                                                          C1 boot to FIRST_GAME_FRAME, C2 SD tree, C3 ngb-switch ->
#                                                          ngb-nx migration (SKIP before the rename), C5 self-test M1
# Guest vs host: the samples and a --backend deko3d game run use the GUEST deko3d renderer (Maxwell command streams);
# the host side is always the emulator's Vulkan on MoltenVK. A --backend vulkan run (NXVK) validates nothing about deko3d.
# Emulator evidence never proves Switch timing, Maxwell-only hangs, clocks or memory limits (docs/architecture/EMULATOR_RUNS.md).
# Every game run sets NGB_TC=0 (Eden has no "tc" service; without it the app blocks at STAGE Start).
# Inputs: NGB_EMU_HOME, NGB_EMU_KEYS_DIR, NGB_GAME_DIR_HOST (game runs), NGB_HEAVY_LOCK; output under test-artifacts/.
set -uo pipefail
here="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
repo="$(cd "$here/../.." && pwd)"
arts="${NGB_ARTIFACTS:-$repo/test-artifacts/macos-emu}"; mkdir -p "$arts"
run="$here/run-emulator.sh"
mode="${1:?usage: smoke-test.sh samples|game ...}"; shift
emu="${NGB_EMU:-eden}" backend=deko3d file="" ids=() elf=""
while [[ $# -gt 0 ]]; do case "$1" in
  --emu) emu="$2"; shift 2 ;; --backend) backend="$2"; shift 2 ;; --elf) elf="$2"; shift 2 ;;
  *.nro|*.nsp) file="$1"; shift ;; *) ids+=("$1"); shift ;; esac; done
rep="$arts/smoke-$mode-$emu-$(date +%Y%m%d-%H%M%S).txt"; fails=0
res() { printf '%-4s %-18s %s\n' "$1" "$2" "$3" | tee -a "$rep"; [[ "$1" == FAIL ]] && fails=$((fails + 1)); return 0; }
latest() { readlink "$arts/latest"; }
crashed() { grep -q '^EMULATOR_HOST_CRASH' "$1/summary.txt" || grep -q 'stop_reason=guest-crash' "$1/summary.txt"; }

if [[ "$mode" == samples ]]; then
  b="${NGB_SAMPLES_DIR:-${NGB_EMU_HOME:-$HOME/ngb-local/emu}/src/build-examples}"
  [[ ${#ids[@]} -gt 0 ]] || ids=(basic console ex1 ex2 ex3 ex4 ex5 ex6 ex7 ex8 ex9)
  for id in "${ids[@]}"; do
    case "$id" in basic|console) nro="$b/deko_$id/deko_$id.nro"; sd="" ;; ex[1-9]) nro="$b/deko_examples/deko_examples.nro"; sd="deko-example.txt=${id#ex}" ;; *) continue ;; esac
    [[ -f "$nro" ]] || { res FAIL "sample-$id" "missing $nro (tools/macos/build-switch.sh samples)"; continue; }
    "$run" --emu "$emu" --timeout "${NGB_SAMPLE_TIMEOUT:-25}" --shots 10 --gpu-log --place "switch/deko/$(basename "$nro")" \
      ${sd:+--seed "$sd"} --tag "sample-$id" "$nro" > /dev/null 2>&1
    r=$(latest); st=$(grep -o 'mean=.*' "$r/summary.txt" | head -1)
    nb=$(sed -n 's/.*nonblack=\([0-9.]*\).*/\1/p' <<<"$st"); co=$(sed -n 's/.*colors=\([0-9]*\).*/\1/p' <<<"$st"); sdv=$(sed -n 's/.*std=\([0-9.]*\).*/\1/p' <<<"$st")
    errs=$(grep -acE 'not implemented|nimplemented|<Critical>' "$r/emulator.log")
    loaded=1; grep -aqE 'Loading as Homebrew|as NRO' "$r/emulator.log" || loaded=0
    grep -aqE 'not supported by Ryujinx' "$r/emulator.log" && loaded=0
    if (( ! loaded )); then res FAIL "sample-$id" "emulator did not load the NRO (no load marker; a GUI frame is not output) $r"
    elif crashed "$r"; then res FAIL "sample-$id" "crash ($(grep -E '^EMULATOR_HOST_CRASH|stop_reason' "$r/summary.txt" | head -1)) $r"
    elif [[ -n "$nb" ]] && awk -v nb="$nb" -v co="$co" -v sd="$sdv" 'BEGIN{exit !((nb>0.05 || (co>=4 && sd>2)) && !(co<=12 && nb<0.04))}'; then
      res PASS "sample-$id" "rendered ($st) emu_errors=$errs shot=$(grep -o 'final_shot=[^ ]*' "$r/summary.txt" | cut -d= -f2)"
    else res FAIL "sample-$id" "no rendered output ($st) emu_errors=$errs $r"; fi
  done
elif [[ "$mode" == game ]]; then
  [[ -n "$file" ]] || { echo "smoke-test game needs an .nro or .nsp"; exit 2; }
  base="NGB_TC=0;NGB_GFX_BACKEND=$backend;NGB_GAME_DIR=sdmc:/switch/ngb-switch/game"
  # C0: first boot on an empty SD = first-time setup, which exits by design ("SETUP_DONE ... start again").
  "$run" --emu "$emu" --preset empty --game ngb-switch --timeout 120 --shots 0 --env "$base" --until 'SETUP_DONE|EXIT reason' --tag game-setup "$file" > /dev/null 2>&1
  r0=$(latest); tpl="$r0/sd-template"
  if grep -hq SETUP_DONE "$r0"/sd/*/boot-ui.log 2>/dev/null; then
    cp -Rc "${NGB_EMU_HOME:-$HOME/ngb-local/emu}/sd" "$tpl"
    if crashed "$r0"; then res FAIL C0-setup-exit "setup finished but the exit crashed ($r0)"; else res PASS C0-setup-exit "first-boot setup done, clean exit"; fi
  else res FAIL C0-setup-exit "no SETUP_DONE ($r0)"; tpl=""; fi
  "$run" --emu "$emu" --preset "${tpl:+template:$tpl}${tpl:-empty}" --game ngb-switch --timeout 240 --shots 30 --gpu-log --env "$base" --until FIRST_GAME_FRAME --tag game-boot "$file" > /dev/null 2>&1
  r1=$(latest)
  if grep -hq FIRST_GAME_FRAME "$r1"/sd/*/boot-ui.log 2>/dev/null && ! crashed "$r1"; then
    res PASS C1-boot "$(grep -h FIRST_GAME_FRAME "$r1"/sd/*/boot-ui.log | head -1 | cut -c1-60); $(grep -o 'guest_backend=[^ ]* [^ ]* [^ ]*' "$r1/summary.txt")"
  else res FAIL C1-boot "$(grep '^verdict' "$r1/summary.txt" | cut -c1-60); waits: $(grep -a 'Waiting for service' "$r1/emulator.log" | sed 's/.*service //' | sort -u | tr '\n' ' ') $r1"; fi
  root=""; for d in ngb-nx ngb-switch; do [[ -f "$r1/sd/$d/boot-ui.log" ]] && { root=$d; break; }; done
  if [[ -n "$root" ]] && grep -q "^sdmc:/switch/$root/boot-stage.txt$" "$r1/sd-after.txt" && grep -q "^sdmc:/switch/$root/logs/diag-" "$r1/sd-after.txt"; then
    res PASS C2-sd-tree "sdmc:/switch/$root created from an empty SD"
  else res FAIL C2-sd-tree "root=${root:-none}; see $r1/sd-after.txt"; fi
  if [[ "$root" == ngb-nx ]]; then
    "$run" --emu "$emu" --preset old-ngb-switch --game ngb-switch --timeout 150 --shots 0 --env "$base" --until 'FIRST_GAME_FRAME' --tag game-migrate "$file" > /dev/null 2>&1
    r3=$(latest)
    if grep -q '^sdmc:/switch/ngb-nx/SEED-MARKER.txt$' "$r3/sd-after.txt"; then res PASS C3-migration "old ngb-switch content now in sdmc:/switch/ngb-nx"
    else res FAIL C3-migration "seed not under sdmc:/switch/ngb-nx ($r3)"; fi
  else res SKIP C3-migration "build still uses sdmc:/switch/ngb-switch"; fi
  if grep -hq FIRST_GAME_FRAME "$r1"/sd/*/boot-ui.log 2>/dev/null; then
    "$run" --emu "$emu" --preset empty --game ngb-switch --timeout 300 --shots 30 --env "$base;NGB_SELFTEST=1;NGB_SELFTEST_MODES=M1" \
      --until 'SELFTEST mode=[^ ]+ end result|SELFTEST chain=done' --tag game-selftest "$file" > /dev/null 2>&1
    r5=$(latest); k=$(cat "$r5"/sd/*/selftest/selftest.log "$r5"/sd/*/boot-ui.log 2>/dev/null | grep -c 'SELFTEST mode=.* ahash=')
    if (( k > 0 )) && ! crashed "$r5"; then res PASS C5-selftest "$k checkpoint lines (scripted pad input)"; else res FAIL C5-selftest "no SELFTEST checkpoints ($r5)"; fi
  else res SKIP C5-selftest "C1 failed"; fi
  # C6 bisect-advance (DK-BISECT builds): a launch reaches a frame or records a hang, writes its own event=end, and the
  # next launch advances to the next variant. Shares the post-setup SD.
  if grep -hqE 'DK_BISECT_BUILD|DK_BISECT variant=' "$r1"/sd/*/boot-ui.log 2>/dev/null; then
    sdd="${NGB_EMU_HOME:-$HOME/ngb-local/emu}/sd"; ok=0
    for i in 1 2 3; do
      d="$sdd/switch/ngb-switch"; [[ -d "$sdd/switch/ngb-nx" ]] && d="$sdd/switch/ngb-nx"; n0=$(grep -c 'event=end' "$d/dk-bisect.txt" 2>/dev/null)
      "$run" --emu "$emu" --keep-sd --timeout 120 --shots 0 --until 'DK_BISECT_END|ServiceAm Exit' --tag "bisect-$i" "$file" > /dev/null 2>&1
      r=$(latest); v=$(grep -hoE 'DK_BISECT variant=[^ ]+ idx=[0-9]+' "$r"/sd/*/boot-ui.new.log | tail -1)
      a=$(grep -hm1 -oE 'FIRST_GAME_FRAME|DK_BISECT_END outcome=hang|RENDERER_FALLBACK' "$r"/sd/*/boot-ui.new.log)
      e=$(awk -v n="${n0:-0}" '/event=end/{c++; if (c>n) print}' "$d/dk-bisect.txt" 2>/dev/null | grep -v crash-prev | tail -1)
      if [[ -n "$a" && -n "$e" ]]; then
        "$run" --emu "$emu" --keep-sd --timeout 60 --shots 0 --until 'DK_BISECT variant=|ServiceAm Exit' --tag bisect-next "$file" > /dev/null 2>&1
        nv=$(grep -hoE 'DK_BISECT variant=[^ ]+ idx=[0-9]+' "$(latest)"/sd/*/boot-ui.new.log | tail -1)
        (( ${nv##*idx=} > ${v##*idx=} )) 2>/dev/null && ok=1; break
      fi
    done
    if (( ok )); then res PASS C6-bisect-adv "$v -> $a; $(cut -c1-60 <<<"$e"); next: $nv"
    else res FAIL C6-bisect-adv "no launch reached a frame/hang, wrote its own event=end and advanced"; fi
  else res SKIP C6-bisect-adv "not a DK-BISECT build"; fi
  # C7 static: no std::thread::detach call sites (pthread_detach is ENOSYS in libnx: detach() -> std::terminate).
  [[ -z "$elf" && -f "$(dirname "$file")/ngb-switch.elf" ]] && elf="$(dirname "$file")/ngb-switch.elf"
  if [[ -f "$elf" ]]; then
    da=$(xcrun llvm-nm "$elf" 2>/dev/null | awk '/ [Tt] _ZNSt6thread6detachEv$/{print $1}' | sed 's/^0*//')
    sites=""; [[ -n "$da" ]] && sites=$(xcrun llvm-objdump -d --no-show-raw-insn "$elf" 2>/dev/null | awk -v t="bl\t0x$da" '/^[0-9a-f]+ <.*>:$/{fn=$2} index($0,t){print fn}' | sort -u | head -6 | tr '\n' ' ')
    if [[ -z "$sites" ]]; then res PASS C7-no-detach "no std::thread::detach call sites"
    else res FAIL C7-no-detach "detach() called from: $sites"; fi
  else res SKIP C7-no-detach "no unstripped ELF (--elf)"; fi
else echo "smoke-test: samples|game"; exit 2; fi
echo "fails=$fails report=$rep" | tee -a "$rep"
(( fails == 0 ))
