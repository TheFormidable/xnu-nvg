#!/bin/bash
# s145/metaltest-run.sh TAG SECONDS [--metaltest DIR] [--plugin FILE] [--sparse] [MetalTest args...]
#
# Stage 145: MetalTest as an ordinary Metal process on NVIDIA's proprietary backend. Nothing is installed: the
# development NVMTLDriver (NVMTL_PLUGIN, default ~/nvg-metal/plugin-dev/NVMTLDriver) is put in a bundle of its own
# whose other files link to a round-31 installed bundle (INST: Info.plist, Resources, air-runtime, the AIR -> SPIR-V
# translator), and MetalTest loads it with --nvmtl-plugin under --require-nvidia-proprietary with xnu-nvg's in-process
# facade (build/libnvg_vulkan.dylib) as the Vulkan driver. Records WindowServer's PID and start time and NVRM's fault
# counters before and after; a changed WindowServer or a risen counter is a failed run whatever MetalTest says.
# --metaltest DIR (right after SECONDS): the MetalTest build folder to run instead of $METALTEST or
# ~/nvg-metal/metaltest/build, so a MetalTest branch built in a worktree of its own runs with no variable in front of
# the command (the Mac's allow rule). Without it nothing changes.
# --plugin FILE (same place, either order): the NVMTLDriver binary for this run's bundle instead of $NVMTL_PLUGIN or
# ~/nvg-metal/plugin-dev/NVMTLDriver (e.g. a pull request built in a folder of its own). Only this MetalTest process
# loads it (--nvmtl-plugin); /Library/GPUBundles, which WindowServer and every other app load, is never touched.
# --sparse (same place, any order): MetalTest alone runs with NVMTL_PROCESS_ENV=1 NVMTL_SPARSE_TEXTURES=1, the plugin's
# opt-in sparse heaps and textures, set by /usr/bin/env at MetalTest's own exec (no variable in front of the command).
# Results: s145/runs/TAG/{report.json,report.driver.log,run.log,env.txt}.
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
T=${1:?tag}; S=${2:?seconds}; shift 2
D=$X/s145/runs/$T
[ -e "$D" ] && { echo "metaltest-run.sh: $D exists"; exit 2; }
P=${NVMTL_PLUGIN:-$HOME/nvg-metal/plugin-dev/NVMTLDriver}
INST=${NVMTL_INST:-$X/build/independent/metal/install/NVGMetal.bundle}
MT=${METALTEST:-$HOME/nvg-metal/metaltest/build}
SPARSE=0
while :; do
  case "${1:-}" in
    --metaltest) MT=${2:?--metaltest needs a folder}; shift 2 ;;
    --metaltest=*) MT=${1#*=}; shift ;;
    --plugin) P=${2:?--plugin needs a file}; shift 2 ;;
    --plugin=*) P=${1#*=}; shift ;;
    --sparse) SPARSE=1; shift ;;
    *) break ;;
  esac
done
[ -f "$P" ] || { echo "metaltest-run.sh: no plugin $P"; exit 2; }
[ -x "$MT/MetalTest" ] || { echo "metaltest-run.sh: no MetalTest in $MT"; exit 2; }
ICD=$X/build/libnvg_vulkan.dylib
B=$D/bundle/NVMTLDriver.bundle/Contents
mkdir -p "$B/MacOS" "$D/tmp" || exit 2
cp "$P" "$B/MacOS/NVMTLDriver"
ln -s "$INST/Contents/Info.plist" "$B/Info.plist"; ln -s "$INST/Contents/Resources" "$B/Resources"
for f in "$INST"/Contents/MacOS/*; do n=$(basename "$f"); [ "$n" = NVMTLDriver ] || ln -s "$f" "$B/MacOS/$n"; done
# NVMTL_TRANSLATE: a development AIR -> SPIR-V translator for this run's bundle only (the installed one is never touched)
if [ -n "${NVMTL_TRANSLATE:-}" ]; then rm -f "$B/MacOS/libnvmtl_translate.dylib"; cp "$NVMTL_TRANSLATE" "$B/MacOS/libnvmtl_translate.dylib"; fi
# Fault counters: any rise fails the run. Every name is read; one the kext does not publish reads "absent".
FAULTS="nvrm_xid_count nvrm_chan_recovered nvrm_chan_gave_up nvrm_chan_dropped nvrm_bugchecks nvrm_rm_asserts
 nvrm_rc_refused nvrm_rc_wait_timeouts nvrm_nano_leaked nvrm_nano_bad_handle nvrm_dma_fail nvrm_dma_leaked nvrm_kmap_nomem
 nvrm_bh_stuck nvrm_wq_abandoned nvrm_wq_enq_fail nvrm_evt_post_drain_stuck nvrm_isr_skipped nvrm_fence_wait_dead
 nvrm_fence_wait_timeout nvrm_fence_wait_aborted nvrm_fence_expired_gpu nvrm_fence_end_chan_err nvrm_fence_map_fail
 nvaccel_surface_fence_dead nvaccel_surface_fence_timeouts nvaccel_surface_fence_errors nvaccel_iop_fail
 nvaccel_vm_refused nvrmfb_flip_latch_timeouts"
# Resource gauges: recorded before and after, never a verdict by themselves
GAUGES="nvrm_kmap_live nvrm_dma_live_bytes nvrmfb_vram_mapped_bytes nvrm_fence_live nvaccel_res_new nvaccel_res_free"
counters() { for n in $FAULTS; do printf '%s=%s ' "$n" "$(sysctl -n debug.$n 2>/dev/null || echo absent)"; done; }
gauges() { for n in $GAUGES; do printf '%s=%s ' "$n" "$(sysctl -n debug.$n 2>/dev/null || echo absent)"; done; }
vmfree() { vm_stat | awk '/page size of/ {ps=$8} /Pages free/ {gsub("\\.","",$3); print $3*ps}'; }
ws() { pid=$(pgrep -x WindowServer | head -1); echo "$pid $(ps -o lstart= -p "$pid" 2>/dev/null)"; }
w0=$(ws); c0=$(counters); g0=$(gauges); m0=$(vmfree)
{ echo "plugin $(shasum -a256 "$P" | cut -c1-64) $P"; echo "icd $(shasum -a256 "$ICD" | cut -c1-64) $ICD"; echo "inst $INST"; echo "translator $(shasum -a256 "$B/MacOS/libnvmtl_translate.dylib" | cut -c1-64) ${NVMTL_TRANSLATE:-installed}"
  echo "metaltest $(shasum -a256 "$MT/MetalTest" | cut -c1-64) $MT"; echo "args $*"; echo "windowserver before: $w0"; echo "counters before: $c0"; echo "gauges before: $g0"; echo "host free bytes before: $m0"; } > "$D/env.txt"
cd "$D" || exit 2
# NVG_MT_INSERT: a library for MetalTest alone (e.g. group E's SPI census). DYLD_* does not survive the SIP-protected
# shells in between, so /usr/bin/env sets it at MetalTest's own exec; nothing else in the run sees it.
# NVG_MT_AIRCACHE: a shader cache folder kept across runs (the plugin's own disk cache, as an app has it), so a second
# run measures warm compiles. Unset, each run starts with an empty cache in its own folder.
AC="$D/aircache"; [ -n "${NVG_MT_AIRCACHE:-}" ] && { AC="$NVG_MT_AIRCACHE"; mkdir -p "$AC"; echo "aircache $AC (shared)" >> "$D/env.txt"; }
envs=()
[ -n "${NVG_MT_INSERT:-}" ] && { envs+=("DYLD_INSERT_LIBRARIES=$NVG_MT_INSERT"); echo "insert $(shasum -a256 "$NVG_MT_INSERT" | cut -c1-64) $NVG_MT_INSERT" >> "$D/env.txt"; }
[ "$SPARSE" = 1 ] && { envs+=(NVMTL_PROCESS_ENV=1 NVMTL_SPARSE_TEXTURES=1); echo "sparse NVMTL_PROCESS_ENV=1 NVMTL_SPARSE_TEXTURES=1 (MetalTest only)" >> "$D/env.txt"; }
pre=(); [ -n "${envs[*]-}" ] && pre=(/usr/bin/env "${envs[@]}")
TMPDIR="$D/tmp" NVMTL_AIRCACHE="$AC" NVG_INPROC_QUIET=${NVG_INPROC_QUIET:-} \
  "$X/s145/run_to.sh" "$S" ${pre[@]+"${pre[@]}"} "$MT/MetalTest" --libs "$MT" --output "$D/report.json" --nvmtl-plugin "$B/MacOS/NVMTLDriver" \
  --require-nvidia-proprietary --icd "$ICD" "$@" > "$D/run.log" 2>&1
rc=$?
w1=$(ws); c1=$(counters); g1=$(gauges); m1=$(vmfree)
faults=$(ls "$D"/tmp/nvmtl-fault-*.txt 2>/dev/null)
{ echo "rc $rc"; echo "windowserver after: $w1"; echo "counters after: $c1"; echo "gauges after: $g1"; echo "host free bytes after: $m1"
  [ -n "$faults" ] && echo "nvmtl faults: $faults"; } >> "$D/env.txt"
echo "rc=$rc"; echo "WindowServer before: $w0"; echo "WindowServer after:  $w1"; echo "counters before: $c0"; echo "counters after:  $c1"
echo "gauges before: $g0"; echo "gauges after:  $g1"
guard=0
[ "$w0" = "$w1" ] || { echo "GUARD FAIL: WINDOWSERVER CHANGED"; guard=1; }
for n in $FAULTS; do
  a=$(echo "$c0" | tr ' ' '\n' | sed -n "s/^$n=//p"); b=$(echo "$c1" | tr ' ' '\n' | sed -n "s/^$n=//p")
  [ "$a" = "$b" ] || { echo "GUARD FAIL: $n rose $a -> $b"; guard=1; }
done
[ -n "$faults" ] && { echo "GUARD FAIL: plugin fault report(s): $faults"; guard=1; }
tail -n 3 "$D/run.log"
# exit 10 = the run disturbed the machine (WindowServer, an NVRM fault counter or a plugin fault report), whatever
# MetalTest returned; otherwise MetalTest's own code (0 pass, 1 fail, 4 unverified provenance)
[ $guard = 1 ] && { echo "guard 10" >> "$D/env.txt"; exit 10; }
exit $rc
