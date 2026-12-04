#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
#
# kernel/k1/k1-run.sh : the K1 physical session on the Mac, as the logged-in user (never root, never sudo).
# kernel/docs/K1-primer-arranque.md §5.
#
#   kernel/k1/k1-run.sh prepare            normal boot: build build/k1ladder and build/libnvg_abi.dylib (no GPU access)
#   kernel/k1/k1-run.sh k1 TAG [RUNG]      K1 boot (xnvg=1 -nvoff from the stick): the ladder up to RUNG
#   kernel/k1/k1-run.sh after TAG          the normal boot after K1: recovery check, records only
#
# Rungs, in order, each only after the previous one passed (Isaac's order: RM, GSP, RMT, VRAM, DMA, Vulkan offscreen,
# then AIR->NVVM and CUDA in later sessions):
#   L1 RM     L2 GSP     L3 RMT     L4 VRAM     L5 DMA (CPU side)       k1ladder, NVIDIA's structures, no runtime
#   R6 runtime          the runtime's RM probes through vfd and the xnvg-v1 adapter (no GPU execution)
#   R7 gpu              GPFIFO channels, then one GPU copy (system memory) and one GPU copy into VRAM: DMA by the GPU
#   R8 vulkan           NVIDIA's Vulkan ICD over our kernel: device, coherent memory, one bounded 4 KiB fill
# Default RUNG is R8. Every step is journaled to RUN/steps.log and fsynced (sync) before it starts, so a hang or a
# panic leaves the step on disk; the kernel keeps its own last step in NVRAM (xnvg-crumb, with xnvgcrumb=1).
#
# Results: kernel/k1/runs/TAG/ (summary.txt, env-*.txt, ladder.log, r6-*.log, r7-*.log, r8-*.log, kernel.log).
# Nothing here loads or unloads a kext, writes NVRAM, restarts anything or touches WindowServer.
set -u
X=$(cd "$(dirname "$0")/../.." && pwd)
K=$X/kernel/k1
MODE=${1:?"usage: k1-run.sh prepare | k1 TAG [L1..L5|R6|R7|R8] | after TAG"}
[ "$(id -u)" = 0 ] && { echo "k1-run.sh: run as the logged-in user, not root"; exit 2; }
[ "$(uname -s)" = Darwin ] || { echo "k1-run.sh: macOS only"; exit 2; }
OGKM=${OGKM:-$HOME/nullmoth-claude/deps/ogkm620}
FW="/Library/Application Support/xnu-nvg/firmware/620.70.06"

bootargs() { sysctl -n kern.bootargs 2>/dev/null; }
has_arg() { case " $(bootargs) " in *" $1 "*) return 0;; esac; return 1; }

if [ "$MODE" = prepare ]; then
  [ -d "$OGKM/src/common/sdk/nvidia/inc" ] || { echo "prepare: NVIDIA's open-gpu-kernel-modules 620.70.06 not at $OGKM"; exit 2; }
  mkdir -p "$X/build" || exit 2
  bash "$X/native/build_abi_runtime.sh" || { echo "prepare: libnvg_abi.dylib FAILED"; exit 1; }
  bash "$X/native/build_tls_runtime.sh" || { echo "prepare: libnvg_tls.dylib FAILED (R8)"; exit 1; }
  xcrun --sdk macosx clang -arch x86_64 -std=c11 -O2 -Wall -Wextra -Werror \
    -I "$OGKM/src/common/sdk/nvidia/inc" -I "$OGKM/kernel-open/common/inc" \
    -I "$OGKM/src/nvidia/arch/nvalloc/unix/include" -I "$X/include" \
    "$K/k1ladder.c" "$X/native/rmt_xnvg.c" "$X/native/rmt_fable.c" "$X/native/rmt_table.c" \
    -framework IOKit -framework CoreFoundation -o "$X/build/k1ladder" || { echo "prepare: k1ladder FAILED"; exit 1; }
  xcrun --sdk macosx clang -arch x86_64 -std=c11 -O2 -Wall -Wextra -Werror \
    -I "$OGKM/src/common/sdk/nvidia/inc" -I "$OGKM/kernel-open/common/inc" \
    -I "$OGKM/src/nvidia/arch/nvalloc/unix/include" -I "$X/include" \
    "$K/k1perf.c" "$X/native/rmt_xnvg.c" "$X/native/rmt_fable.c" "$X/native/rmt_table.c" \
    -framework IOKit -framework CoreFoundation -o "$X/build/k1perf" || { echo "prepare: k1perf FAILED"; exit 1; }
  xcrun --sdk macosx clang -arch x86_64 -std=c11 -O2 -Wall -Wextra -Werror \
    -I "$OGKM/src/common/sdk/nvidia/inc" -I "$OGKM/kernel-open/common/inc" \
    -I "$OGKM/src/nvidia/arch/nvalloc/unix/include" -I "$X/include" \
    "$K/k1alloc.c" "$X/native/rmt_xnvg.c" "$X/native/rmt_fable.c" "$X/native/rmt_table.c" \
    -framework IOKit -framework CoreFoundation -o "$X/build/k1alloc" || { echo "prepare: k1alloc FAILED"; exit 1; }
  shasum -a 256 "$X/build/k1ladder" "$X/build/k1perf" "$X/build/k1alloc" "$X/build/libnvg_abi.dylib" "$X/build/libnvg_tls.dylib"
  ls -l "$FW" 2>/dev/null || echo "prepare: WARNING firmware not installed yet (sudo kernel/k1/install_firmware.sh ...)"
  echo "K1 PREPARE PASS"
  exit 0
fi

T=${2:?tag}
D=$K/runs/$T
[ -e "$D" ] && { echo "k1-run.sh: $D exists"; exit 2; }
mkdir -p "$D" || exit 2
S=$D/steps.log
step() { echo "$(date -u +%H:%M:%S) $*" >> "$S"; sync; }
sum() { echo "$*" | tee -a "$D/summary.txt"; }

record() {  # record NAME : what the machine looks like now, no side effects
  { echo "date $(date -u +%Y-%m-%dT%H:%M:%SZ)"
    echo "boot-args $(bootargs)"
    echo "macos $(sw_vers -productVersion) $(sw_vers -buildVersion) kernel $(uname -r)"
    echo "boot-uuid $(sysctl -n kern.bootsessionuuid 2>/dev/null)"
    echo "booted-from $(diskutil info / 2>/dev/null | sed -n 's/^ *Device Node: *//p')"
    echo "commit $(git -C "$X" rev-parse HEAD 2>/dev/null) $(git -C "$X" status --short 2>/dev/null | wc -l | tr -d ' ') dirty"
    echo "--- nvram (only the K1 and NullMoth keys)"
    for v in xnvg-crumb nullmoth-nv-starts nullmoth-nv-ok nullmoth-remove; do
      printf '%s=%s\n' "$v" "$(nvram "$v" 2>/dev/null | cut -f2- || echo absent)"; done
    echo "--- loaded kexts (NVIDIA side)"
    kmutil showloaded --list-only 2>/dev/null | grep -iE 'xnu-nvg|nvrm|nvaccel|nvgfb|nvguvm|nmdrm|nvidia|nvg' || echo none
    echo "--- services"
    for c in XnuNvgRM XnuNvgRMT NVRM NVAccel NVRMFBClaim NVRMBootFB NVGFramebuffer; do
      printf '%s %s\n' "$c" "$(ioreg -r -c "$c" -d 1 2>/dev/null | grep -c '+-o')"; done
    ioreg -r -c XnuNvgRM -l -w0 2>/dev/null | grep -E '"xnvg-(crumb|level)"|IOProbeScore|"pci-|IOPCIExpress' | head -20
    echo "--- GPU on PCI"
    ioreg -l -w0 -c IOPCIDevice 2>/dev/null | grep -B2 -A12 '"vendor-id" = <de100000>' | grep -E '\+-o|"device-id"|IOName|"class-code"' | head -12
    echo "--- firmware"
    (cd "$FW" 2>/dev/null && shasum -a 1 ./*.bin) || echo "firmware dir absent"
    echo "--- WindowServer $(pgrep -x WindowServer | head -1) $(ps -o lstart= -p "$(pgrep -x WindowServer | head -1)" 2>/dev/null)"
    echo "--- displays"; system_profiler SPDisplaysDataType 2>/dev/null | head -40
    echo "--- panics"; ls -lt /Library/Logs/DiagnosticReports/ 2>/dev/null | grep -iE 'panic|kernel' | head -5
  } > "$D/env-$1.txt" 2>&1
}

kernel_log() {
  log show --last boot --style compact --predicate \
    'eventMessage CONTAINS "XnuNvgRM" OR eventMessage CONTAINS "NVRM:" OR eventMessage CONTAINS "XnuNvgRMT" OR eventMessage CONTAINS "xnvg"' \
    > "$D/kernel.log" 2>&1
  grep -E 'K1 crumb|gate|probe|firmware|GSP|Xid|assert|fail' "$D/kernel.log" | grep -v 'run noninteractively' | tail -40 \
    > "$D/kernel-tail.txt"
}
# The log command records its own invocation ("log run noninteractively, args: show ... Xid ..."): a `log show` whose
# predicate names Xid would otherwise count as a kernel Xid line (K1 boot 12).
kernel_xids() { grep -E 'Xid|assert' "$D/kernel.log" | grep -vc 'run noninteractively'; }

if [ "$MODE" = after ]; then
  step "after: recording the normal boot"
  record after
  kernel_log
  sum "K1 AFTER $T"
  sum "boot-args: $(bootargs)"
  if has_arg xnvg=1; then sum "AFTER FAIL: this is still the K1 boot (xnvg=1); boot without the stick"; exit 1; fi
  n=$(ioreg -r -c XnuNvgRM -d 1 2>/dev/null | grep -c '+-o'); r=$(ioreg -r -c NVRM -d 1 2>/dev/null | grep -c '+-o')
  sum "XnuNvgRM services: $n (expected 0)   NVRM services: $r (the normal driver)"
  sum "nvram xnvg-crumb (last K1 step the kernel kept): $(nvram xnvg-crumb 2>/dev/null | cut -f2- || echo absent)"
  sum "nullmoth guard: starts=$(nvram nullmoth-nv-starts 2>/dev/null | cut -f2- || echo absent) remove=$(nvram nullmoth-remove 2>/dev/null | cut -f2- || echo absent)"
  sum "WindowServer: $(pgrep -x WindowServer | head -1)"
  sum "recent panic reports:"; ls -lt /Library/Logs/DiagnosticReports/ 2>/dev/null | grep -iE 'panic|kernel' | head -3 | tee -a "$D/summary.txt"
  [ "$n" = 0 ] && sum "K1 AFTER PASS (normal boot without our kernel)" || { sum "K1 AFTER FAIL"; exit 1; }
  exit 0
fi

[ "$MODE" = k1 ] || { echo "k1-run.sh: unknown mode $MODE"; exit 2; }
UPTO=${3:-R8}
case "$UPTO" in L1|L2|L3|L4|L5|R6|R7|R8) ;; *) echo "k1-run.sh: rung $UPTO?"; exit 2;; esac
order="L1 L2 L3 L4 L5 R6 R7 R8"
upto_n=$(echo "$order" | tr ' ' '\n' | grep -n "^$UPTO\$" | cut -d: -f1)
want() { [ "$(echo "$order" | tr ' ' '\n' | grep -n "^$1\$" | cut -d: -f1)" -le "$upto_n" ]; }

step "k1 $T upto $UPTO"
record before
sum "K1 RUN $T upto $UPTO"
sum "boot-args: $(bootargs)"
has_arg xnvg=1 && has_arg -nvoff || { sum "K1 REFUSED: not the K1 boot (needs xnvg=1 and -nvoff)"; exit 3; }
n=$(ioreg -r -c XnuNvgRM -d 1 2>/dev/null | grep -c '+-o')
sum "XnuNvgRM services: $n   level: $(ioreg -r -c XnuNvgRM -l -w0 2>/dev/null | sed -n 's/.*"xnvg-level" = //p' | head -1)"
sum "kernel crumb: $(ioreg -r -c XnuNvgRM -l -w0 2>/dev/null | sed -n 's/.*"xnvg-crumb" = //p' | head -1)"
if [ "$n" != 1 ]; then
  kernel_log
  sum "K1 STOP: XnuNvgRM is not registered once (probe refused, PCI busy or the kext did not load); see kernel-tail.txt"
  cat "$D/kernel-tail.txt"; exit 4
fi
[ -x "$X/build/k1ladder" ] && [ -f "$X/build/libnvg_abi.dylib" ] || { sum "K1 STOP: run 'k1-run.sh prepare' in the normal boot first"; exit 2; }

RO=$X/s145/run_to.sh
fail=0
rung() {  # rung NAME SECONDS LOG CMD... ; passes when the command exits 0
  local name=$1 secs=$2 log=$3; shift 3
  [ $fail = 0 ] || return 1
  step "BEGIN $name: $*"
  (cd "$X" && "$RO" "$secs" "$@") > "$D/$log" 2>&1; local rc=$?
  step "END $name rc=$rc"
  if [ $rc = 0 ]; then sum "PASS $name"; else sum "FAIL $name rc=$rc (see $log)"; fail=1; tail -15 "$D/$log" | sed 's/^/    /' | tee -a "$D/summary.txt"; fi
  return $rc
}

# L1-L5: k1ladder (it journals each step itself in RUN/ladder.log)
L=L1; for l in L2 L3 L4 L5; do want $l && L=$l; done
rung "ladder $L" 300 ladder.out "$X/build/k1ladder" "$D" --upto "$L"
grep -E '^(END|K1 LADDER|STOP|  )' "$D/ladder.out" 2>/dev/null | cut -c1-200 | tee -a "$D/summary.txt"

if want R6; then
  for p in nvrm_runtime_probe nvrm_root_probe nvrm_hierarchy_probe nvrm_capability_probe nvrm_memory_probe \
           nvrm_mapping_probe nvrm_dma_probe; do
    rung "R6 $p" 120 "r6-$p.log" python3 "$X/$p.py"
  done
fi
if want R7; then
  rung "R7 gpfifo" 120 r7-gpfifo.log python3 "$X/nvrm_gpfifo_probe.py"
  rung "R7 channel prep" 120 r7-prep.log python3 "$X/nvrm_channel_prep_probe.py"
  rung "R7 one submission" 120 r7-one.log python3 "$X/nvrm_channel_control_probe.py" --execute-one
  rung "R7 GPU copy (system memory)" 120 r7-copy.log python3 "$X/nvrm_channel_control_probe.py" --execute-copy
  rung "R7 GPU copy into VRAM" 120 r7-vram.log python3 "$X/nvrm_channel_control_probe.py" --execute-vram
fi
if want R8; then
  # elf_first_exec.py refuses --device-probe outside strict five-module instance mode with RM roots (K1 boot 11:
  # "--device-probe requires strict five-module instance mode and RM roots"). Its inputs are local, not in git:
  # NVIDIA's ELF driver (vendor-local/), the inventories (*.json) and the TLS runtime.
  miss=""
  for f in vendor-local/620.70.06 icd-report.json eglcore-report.json glvkspirv-report.json build/libnvg_tls.dylib; do
    [ -e "$X/$f" ] || miss="$miss $f"; done
  if [ -n "$miss" ] && [ $fail = 0 ]; then
    sum "FAIL R8 Vulkan offscreen fill: missing in $X:$miss (link them from the checkout that runs MetalTest; prepare builds the TLS runtime)"
    fail=1
  fi
  rung "R8 Vulkan offscreen fill" 300 r8-vulkan.log python3 "$X/elf_first_exec.py" --mode egl-instance --with-spirv \
       --full-closure --rm-query --rm-roots --device-probe --fill-probe --output "$D/r8-vulkan.json"
fi

record end
kernel_log
sum "kernel crumb at the end: $(ioreg -r -c XnuNvgRM -l -w0 2>/dev/null | sed -n 's/.*"xnvg-crumb" = //p' | head -1)"
kernel_xids | sed 's/^/kernel Xid or assert lines: /' | tee -a "$D/summary.txt"
[ $fail = 0 ] && { sum "K1 RUN PASS up to $UPTO"; exit 0; }
sum "K1 RUN FAIL (first failed rung above)"; exit 1
