#!/bin/bash
# tools/cuinit/cuinit.sh TAG [PHASES] [OPTS] : cuInit over NVGRM on a K1 boot (kernel/docs/K-UVM-nvgrm.md §5). No sudo, nothing loaded.
#
# NVGRM has no UVM yet (U2), so the expected result is cuInit failing with its real error after the guest's open of
# /dev/nvidia-uvm gets ENODEV (native/uvm_fd.c: XnuNvgRM is registered, XnuNvgUVM is not). What this run checks:
#   - libcuda's RM traffic reaches NVGRM through xnvg-v1 and fails cleanly, never with a faked /dev/nvidia-uvm;
#   - no Xid, no RM assert, WindowServer unchanged, and the process's RM clients released (RES lines, rm_live 0).
# PHASES (second argument, else NVG_PROBE_PHASES, else 4 = cuInit only) selects more of rt_probe once cuInit passes,
# e.g. `tools/cuinit/cuinit.sh k1rt1 3479` for RT, NVX and NGX.
# Needs build/ from this checkout's stage149-nvgrm (bash native/build_inproc.sh). The probe has 100 s.
# Results: tools/cuinit/runs/TAG/{boot.txt,kernel-before.log,kernel-after.log,run.txt,summary.txt}.
set -u
export NVG_STDERR=1   # the runtime's own lines too, which it keeps out of a program's output (native/nvg_stderr.h)
X=$(cd "$(dirname "$0")/../.." && pwd)
. "$X/tools/cuinit/avisos.sh"
T=${1:?tag}; PH=${2:-${NVG_PROBE_PHASES:-4}}; D=$X/tools/cuinit/runs/$T
# OPTS (third argument, comma-separated, no environment needed in front of the command):
#   cycles=N  NGX init/shutdown N times in one process (NVG_NGX_CYCLES, 1..20): RES/RES_FD lines compare the cycles
#   par=N     N probe processes at once (tools/cuinit/par.sh, 2..4)
#   sbx=0|1   force SANDBOX_RUNTIME off or on for libcuda (the loader's default: off over NVGRM, on over the stick)
#   fdtrace   NVG_FD_TRACE=1
#   rtpipe    phase 5 (VK_KHR_ray_tracing_pipeline) with the SPIR-V in tools/cuinit/rtpipe (NVG_PROBE_RTPIPE)
#   evtrace   NVG_EVENT_TRACE=1: one NVG_EVENT_POLL line per guest poll on RM event files (caller, timeout, ready, wait)
#   nvxrep=N  NVG_NVX_REPEAT=N (1..1000): phase 4's NVX kernel resubmitted N times, each submit -> fence timed
#   curep=N   NVG_CUDA_REPEAT=N (1..1000): phase c (CUDA driver API, needs 'c' in PHASES) launches per scheduling mode
#   cumanaged NVG_CUDA_MANAGED=1: phase m (CUDA memory API) also runs the unified-memory subtest (cuMemAllocManaged)
#   cubin     NVG_CUDA_CUBIN=1: phase c loads the sm_120 cubin (native/inproc/cubin/nvg_store_sm120.cubin) instead of the PTX
#   cudaboost NVG_CUDA_PERF_BOOST=1: forward libcuda's PERF_BOOST (flags 0x12, until cleared) and its CLEAR; the runtime
#             CLEARs a boost still held before the subdevice is freed (2508c38b:docs/historico/cuda-perf-boost.md). Off by default.
#   sustain=N NVG_NGX_SUSTAIN=N (1..1000): after the checked NGX evaluations, N more per feature back to back with no CPU
#             comparison between them (labels "... sustain #i"), so the GPU stays busy and its clocks up
#   reuse     NVG_NGX_REUSE=1 (with sustain): the sustained evaluations reuse the previous one's images, memory and inputs
#             and record only the evaluation and the readback (libnvg_ngx_probe.so with nvg_ngx_probe_set_reuse)
#   profile   NVG_NGX_PROFILE=1: one "[nvg_ngx_probe] PROFILE" line per NGX evaluation, CPU microseconds per step and
#             the eval's vkAllocateMemory/vkFreeMemory/map/unmap counts and times
#   slow=N    NVG_SLOW_US=N (1..10000000): every guest ioctl, device mmap or GPU munmap taking N microseconds or more
#             prints one "NVG_SLOW kind=..." line (request, first argument words, us); diagnostics only
# Phase 6 also prints NVML_PSTATE (P-state, graphics and memory clocks), read-only.
# Phase c: cuLaunchKernel -> cuStreamSynchronize with CU_CTX_SCHED_AUTO and BLOCKING_SYNC (2508c38b:docs/historico/fence-latency.md).
# Phase i: CUDA as NVIDIA's Smooth Motion layer uses it (images, graphs, semaphores, a context on a queue of the VkDevice);
# alone (`cuinit.sh TAG i cudaboost,cubin`) it needs neither phase c's approval nor its one run per boot.
for o in $(echo "${3:-}" | tr ',' ' '); do
  case $o in
    cycles=[0-9]*) export NVG_NGX_CYCLES=${o#cycles=} ;;
    par=[2-4]) export NVG_RT_PROBE_WRAP="$X/tools/cuinit/par.sh" NVG_PAR=${o#par=} ;;
    sbx=[01]) export NVG_SANDBOX_RUNTIME_DEFAULT=${o#sbx=} ;;
    fdtrace) export NVG_FD_TRACE=1 ;;
    rtpipe) export NVG_PROBE_RTPIPE="$X/tools/cuinit/rtpipe" ;;
    evtrace) export NVG_EVENT_TRACE=1 ;;
    nvxrep=[0-9]*) export NVG_NVX_REPEAT=${o#nvxrep=} ;;
    curep=[0-9]*) export NVG_CUDA_REPEAT=${o#curep=} ;;
    cubin) export NVG_CUDA_CUBIN=1 ;;
    cumanaged) export NVG_CUDA_MANAGED=1 ;;
    cudaboost) export NVG_CUDA_PERF_BOOST=1 ;;
    sustain=[0-9]*) export NVG_NGX_SUSTAIN=${o#sustain=} ;;
    reuse) export NVG_NGX_REUSE=1 ;;
    profile) export NVG_NGX_PROFILE=1 ;;
    slow=[0-9]*) export NVG_SLOW_US=${o#slow=} ;;
    *) echo "cuinit.sh: unknown option $o"; exit 2 ;;
  esac
done
case $PH in *c*)  # pánico cuc9/cuc11 en UVM FREE: la fase c solo con el OK de Isaac para el NVGRM cargado (tools/tanda/70-cuda.sh)
  u=$(kextstat -l 2>/dev/null | sed -n 's/.*com\.theformidable\.xnu-nvg\.NVGRM ([^)]*) \([0-9A-F-]*\).*/\1/p' | head -1)
  [ -n "$u" ] && [ "$u" = "$(cat /Users/Shared/xnu-nvg/cuda-gpu-ok 2>/dev/null)" ] || { echo "STOP: fase c solo con el OK de Isaac; NVGRM ${u:-?} sin OK en /Users/Shared/xnu-nvg/cuda-gpu-ok"; exit 4; }
  # cuc9 y cuc11 cayeron en un proceso CUDA que no era el primero del arranque; cuc10 (el primero) no: uno por arranque
  bt=$(sysctl -n kern.boottime | sed 's/.*sec = \([0-9]*\).*/\1/'); S=/Users/Shared/xnu-nvg/cuda-boot
  [ "$(cat "$S" 2>/dev/null)" = "$bt" ] && { echo "STOP: ya hubo un proceso CUDA en este arranque ($bt): el segundo es el que da el pánico"; exit 4; }
  mkdir -p /Users/Shared/xnu-nvg && echo "$bt" > "$S" ;;
esac
[ -e "$D" ] && { echo "cuinit.sh: $D exists"; exit 2; }
mkdir -p "$D" || exit 2

klog() {  # klog FILE HOW...: the driver's lines in the kernel's log, --last boot or --start DATE
  local f=$1; shift
  log show "$@" --style compact --predicate \
    'eventMessage CONTAINS "XnuNvgRM" OR eventMessage CONTAINS "NVRM:" OR eventMessage CONTAINS "XnuNvgRMT" OR eventMessage CONTAINS "xnvg"' \
    > "$f" 2>&1
}
# klog_tras BEFORE AFTER DATE: the log after the run. Reading the whole boot again takes longer the longer the Mac has
# been on (macOS 26: 37 s at 33 minutes, 93 s at 95), so only what was written since DATE is read, and its lines that
# BEFORE does not have are added to BEFORE's. If that reading fails, the whole boot again.
klog_tras() {
  if klog "$2.nuevo" --start "$3" && grep -q '^Timestamp' "$2.nuevo"; then
    { cat "$1"; awk 'p == 1 { linea[$0]++; next } linea[$0] > 0 { linea[$0]--; next } 1' p=1 "$1" p=2 "$2.nuevo"; } > "$2"
  else klog "$2" --last boot; fi
  rm -f "$2.nuevo"
}

rm_state=$(ioreg -r -c XnuNvgRM -d 1 -w0 2>/dev/null | sed -n 's/.*"xnvg-state" = "\(.*\)"/\1/p' | head -1)
uvm_svc=$(ioreg -r -c XnuNvgUVM -d 1 -w0 2>/dev/null | grep -c '<class XnuNvgUVM,')
{ echo "date $(date)"; echo "boottime $(sysctl -n kern.boottime)"; echo "bootargs $(sysctl -n kern.bootargs)"
  echo "commit $(git -C "$X" rev-parse HEAD) branch $(git -C "$X" branch --show-current)"
  echo "phases $PH options ${3:-none}"; echo "xnvg-state ${rm_state:-absent}"; echo "XnuNvgUVM services $uvm_svc"
  ioreg -r -c XnuNvgRM -d 1 -w0 2>/dev/null | grep -E '"xnvg-' ; } > "$D/boot.txt"
cat "$D/boot.txt"
[ "$rm_state" = ready ] || { echo "STOP: XnuNvgRM is ${rm_state:-absent}, not ready: this is not a working K1 boot"; exit 3; }
[ "$uvm_svc" = 0 ] || echo "NOTE: an XnuNvgUVM service exists: /dev/nvidia-uvm is served by NVGRM in this boot"

case $PH in *7*|*8*|*9*)  # NGX (phase 7 runs it, 8 and 9 run inside it): the snippets are the pinned driver's vendor files; the app data directory is this run's own
  V=$X/vendor-local/${NVG_DRIVER_VERSION:-620.85.02}; [ -d "$V" ] || { echo "STOP: $V missing (NGX snippets)"; exit 2; }
  mkdir -p "$D/ngx-app"
  export NVG_NGX_APP_DIR="$D/ngx-app" NVG_NGX_SNIPPET_DIR="$V" NVG_RR_FRAMES=16 ;;
esac
# a minute of margin: a line reaches the log some seconds after its date
s=$(( $(date +%s) - 60 )); DESDE=$(date -r "$s" '+%Y-%m-%d %H:%M:%S' 2>/dev/null || date -d "@$s" '+%Y-%m-%d %H:%M:%S')  # the Mac's date; GNU's for the host test
klog "$D/kernel-before.log" --last boot
LIM=100; [ -n "${NVG_PAR:-}" ] && LIM=130  # par.sh gives each copy 100 s itself
case $PH in *o*|*a*|*v*|*i*) LIM=240 ;; esac  # OptiX compiles its module and pipeline on first use; phase i makes four devices
case $PH in *o*) mkdir -p "$D/optix-cache"; export NVG_OPTIX_CACHE_DIR="$D/optix-cache" ;; esac  # OptiX's disk cache stays inside the run
NVG_PROBE_PHASES=$PH NVG_OPTIONAL_TRACE=1 bash "$X/tools/cuinit/rt-probe-run.sh" "s148-$T" "$LIM" > "$D/run.txt" 2>&1
rc=$?
sleep 5  # RM lines reach the unified log a few seconds late (cuc3: ~3 s)
klog_tras "$D/kernel-before.log" "$D/kernel-after.log" "$DESDE"
avisos "$D/kernel-before.log" "$D/kernel-after.log"; x0=$AV_ANTES; x1=$((AV_ANTES + AV_MAS))
P=$X/tools/cuinit/runs/s148-$T/probe.log
{ echo "rc $rc"; echo "kernel Xid/assert lines before $x0 after $x1"
  echo "--- UVM traffic"; grep -E 'nvidia-uvm|NVG_UVM|NVG_MMAP_FD_REFUSED' "$P" 2>/dev/null | cut -c1-300
  echo "--- cuInit"; grep -E 'cuInit|OPTIONAL|RT_PROBE' "$P" 2>/dev/null | cut -c1-300
  echo "--- resources"; grep -E '^(\[[0-9]\] )?RES' "$P" 2>/dev/null | cut -c1-300
  echo "--- fork-for-exec (NGX updater)"; grep -E "NVG_FORK_EXEC|fork-for-exec" "$P" 2>/dev/null | cut -c1-300
  echo "--- CUDA (phase c)"; grep -E 'RT_PROBE CUDA|cuInit\(0\) in|^cuda api: |^cuda vk: |^cuda img: |^cuda own: ' "$P" 2>/dev/null | cut -c1-300
  echo "--- OptiX (phase o)"; grep -E 'RT_PROBE OPTIX|^optix |OPTIX_LOG' "$P" 2>/dev/null | cut -c1-400 | head -60
  echo "--- PERF_BOOST and P-state"; grep -E 'NVG_PERF_BOOST|NVML_PSTATE|NVG_MEMLOCAL|NVG_ALLOC64_REFUSED|NVG_CONTROL_REFUSED' "$P" 2>/dev/null | cut -c1-300
  echo "--- submit -> fence (tools/cuinit/fence_latency.py)"; python3 -I "$X/tools/cuinit/fence_latency.py" "$P" 2>&1
  echo "--- new kernel lines"; diff <(cut -c1-400 "$D/kernel-before.log") <(cut -c1-400 "$D/kernel-after.log") | grep '^>' | tail -40
} > "$D/summary.txt"
cat "$D/run.txt" "$D/summary.txt"
[ "$AV_MAS" = "$AV_NUEVOS" ] || echo "NOTE: $((AV_MAS - AV_NUEVOS)) assert lines more of a kind that was in the log before the run ($x0 then): $AV_SABIDO"
[ "$AV_NUEVOS" = 0 ] || { echo "GUARD FAIL: kernel Xid/assert lines $x0 -> $x1: $AV_NUEVO"; exit 10; }
exit $rc
