#!/bin/bash
# s148/sbx2a.sh [MODE] [TAG] : runs WITHOUT the guest SANDBOX_RUNTIME default (Isaac's authorization, 2026-12-04:
# cuInit on the framed SOCK_SEQPACKET, then CUDA, Vulkan, ray tracing and NGX/DLSS, concurrency, resource release and
# socket closing). libcuda then mounts its cuda-uvmfd server on the emulated SEQPACKET and abstract name
# (guest_events.c). Every mode goes through the same guard, s148/uvm-exp-check.sh (test boot only, WindowServer and the
# 30 NVRM counters before and after).
#   cuinit  (default, tag sbx2a)  NVG_PROBE_PHASES=4: cuInit and the NVX PTX kernel
#   full    (tag sbx2b)           NVG_PROBE_PHASES=3479, NGX 3 times (NVG_NGX_CYCLES=3): RT, CUDA, NGX, RES/RES_FD lines
#   par     (tag sbx2c)           the full mode in 2 processes at once (s148/par.sh)
# After the run it lists the abstract-name directory: a name left behind by an exited process is a socket-closing bug.
set -u
X=$(cd "$(dirname "$0")/.." && pwd)
M=${1:-cuinit}
S=/private/tmp/claude-501/s/026314797692/scratchpad/ngx
export NVG_SANDBOX_RUNTIME_DEFAULT=0
case $M in
  cuinit) T=${2:-sbx2a}; export NVG_PROBE_PHASES=4 ;;
  full|par)
    [ "$M" = full ] && T=${2:-sbx2b} || T=${2:-sbx2c}
    [ -d "$S/snippets" ] || { echo "sbx2a.sh: $S/snippets (symlink to vendor-local/620.70.06) missing"; exit 2; }
    mkdir -p "$S/app-$T"
    export NVG_PROBE_PHASES=3479 NVG_NGX_CYCLES=3 NVG_RR_FRAMES=16 NVG_FD_TRACE=1 \
           NVG_NGX_APP_DIR="$S/app-$T" NVG_NGX_SNIPPET_DIR="$S/snippets"
    [ "$M" = par ] && export NVG_RT_PROBE_WRAP="$X/s148/par.sh" NVG_PAR=2 NVG_NGX_CYCLES=1 ;;
  *) echo "usage: sbx2a.sh [cuinit|full|par] [TAG]"; exit 2 ;;
esac
A="$(getconf DARWIN_USER_TEMP_DIR)nvg-abstract"
echo "abstract names before: $(ls -A "$A" 2>/dev/null | tr '\n' ' ')"
bash "$X/s148/uvm-exp-check.sh" "$T"; rc=$?
echo "abstract names after: $(ls -A "$A" 2>/dev/null | tr '\n' ' ')"
exit $rc
