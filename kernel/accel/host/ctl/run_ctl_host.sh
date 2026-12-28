#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# NVGA P9: host test of nvga_ctl's paths against the real NVGA core (src/nvga_core.c) and the real page-off decision
# (kext/nvga_cache_model.h), on the fake Mac of host/ctl/fake_mac.c (fake IOKit, IOSurface, CoreFoundation and an RM
# model under struct nvga_backend). nvga_ctl's own sources are compiled unchanged. Under ASan and UBSan.
#   1. every stage passes: publish, surf, hold, cpulock, ce, flip;
#   2. the criteria catch what they must: a page-off that copies nothing, a semaphore that never moves, a refused layout
#      guard, a copy-engine wait that timed out, each makes its stage FAIL (and only those stages);
#   3. nvga_ctl all: verdicts, the summary, --log, and its stop conditions (no root, Xid, WindowServer, idle timeout
#      with SIGINT and with SIGKILL, a crash), each with its exit status.
# usage: run_ctl_host.sh <open-gpu-kernel-modules 620.70.06 tree> [out-dir]
set -eu
A=$(cd "$(dirname "$0")/../.." && pwd)
T=$(cd "$1" && pwd)
O=${2:-${TMPDIR:-/tmp}/nvga-ctl-host}; rm -rf "$O"; mkdir -p "$O"
CC=${CC:-cc}
NV="-I $T/src/common/sdk/nvidia/inc -I $T/src/common/inc -I $T/kernel-open/common/inc -I $T/src/nvidia/arch/nvalloc/unix/include -I $T/src/common/shared/inc -I $T/src/nvidia/interface"
# -Wno-maybe-uninitialized: gcc only, for nvga_ctl_flip.c's goto past an initialisation it never reads on that path
# (clang on the Mac builds it with -Wall -Werror). shift-base: NVIDIA's DRF_DEF shifts signed constants (nvmisc.h).
FLAGS="-std=gnu11 -Wall -Wextra -Werror -Wno-unused-parameter -g -O1 -pthread"
if $CC -Werror -Wno-maybe-uninitialized -x c -c /dev/null -o /dev/null 2>/dev/null; then FLAGS="$FLAGS -Wno-maybe-uninitialized"; fi
SAN="-fsanitize=address,undefined -fno-sanitize-recover=all -fno-sanitize=shift-base"
$CC $FLAGS $SAN -I "$A/host/ctl/sys" -I "$A/control" -I "$A/include" -I "$A/src" -I "$A/kext" $NV \
    "$A/control/nvga_ctl.c" "$A/control/nvga_ctl_ce.c" "$A/control/nvga_ctl_publish.c" "$A/control/nvga_ctl_all.c" \
    "$A/src/nvga_core.c" "$A/host/ctl/fake_mac.c" -o "$O/nvga_ctl"
B="$O/nvga_ctl"
export NVGA_FAKE_DIR="$O/marks"
fails=0 checks=0
ok() { checks=$((checks + 1)); }
bad() { checks=$((checks + 1)); fails=$((fails + 1)); echo "FAIL: $*"; }
# expect <rc> <fault> <label> <nvga_ctl args...>: the exit status, and the output kept in $O/<label>.txt
expect() {
    want=$1 f=$2 label=$3; shift 3
    rm -rf "$NVGA_FAKE_DIR"; mkdir -p "$NVGA_FAKE_DIR"
    set +e; NVGA_FAKE=$f "$B" "$@" > "$O/$label.txt" 2>&1; rc=$?; set -e
    if [ "$rc" = "$want" ]; then ok; else bad "$label: salida $rc, se esperaba $want"; tail -n 20 "$O/$label.txt"; fi
}
has() { if grep -qE "$2" "$O/$1.txt"; then ok; else bad "$1: falta /$2/"; fi; }
hasnt() { if grep -qE "$2" "$O/$1.txt"; then bad "$1: sobra /$2/"; else ok; fi; }

# 1
expect 0 "" publish publish; has publish '^PASS: publish, 0 fallos'
expect 0 "" surf surf;       has surf '^PASS: 0 pasos fallidos'; has surf 'tras cerrar: la IOSurface tiene el patrón B'
expect 0 "" hold hold;       has hold '^PASS  HOLD CANCEL: ready'
expect 0 "" cpulock cpulock; has cpulock 'allocPhysical \+1,.* forzadas \+0'
expect 0 "" ce ce 40;        has ce '^PASS  esperas sin timeout'
expect 0 "" flip flip 20;    has flip '^PASS  todos los fotogramas en pantalla'; has flip '^PASS  memoria de pantalla olvidada'
expect 0 "" flip-rgha flip 20 RGhA; has flip-rgha '^PASS  todos los fotogramas en pantalla'
expect 0 "" present-on present on;   has present-on '^PASS  pantalla de NVGA armada'
expect 0 "" publish-nvgl publish nvgl; has publish-nvgl '^PASS  elegir OpenGL: 0x0, nvga-gl = nvgl'; has publish-nvgl '^PASS  nvga-gl: nvgl'
expect 1 "" publish-zink publish zink; has publish-zink 'usage: nvga_ctl publish'
# 2
expect 1 copy-drop surf-copydrop surf;       has surf-copydrop '^FAIL  tras cerrar: la IOSurface tiene el patrón B'
expect 1 copy-drop cpulock-copydrop cpulock; has cpulock-copydrop '^FAIL  2\. DIRTY e IOSurfaceLock'
expect 0 copy-drop hold-copydrop hold
expect 1 sem-stuck hold-semstuck hold;       has hold-semstuck '^FAIL  SET_VALUE 5: ready'
expect 0 sem-stuck surf-semstuck surf
expect 1 layout-bad publish-layout publish;  has publish-layout '^FAIL  nvga-layout \(PCI\)'
expect 1 ce-timeout ce-timeout ce 40;        has ce-timeout '^FAIL  esperas sin timeout'
expect 1 noroot flip-noroot flip 20;         has flip-noroot 'necesita root'
# 3
expect 0 "" all all --ce 40 --frames 20 --log "$O/all-log"
has all '^PASS: 6 PASS, 0 con fallo, 0 saltadas'
for f in resumen.txt 1-publish.txt 2-surf.txt 3-hold.txt 4-cpulock.txt 5-ce-40.txt 6-flip-20.txt; do
    if [ -s "$O/all-log/$f" ]; then ok; else bad "all --log: falta $f"; fi
done
expect 3 noroot all-noroot all --skip cpulock
has all-noroot '^SKIP +ce 40 .*necesita sudo'; has all-noroot '^SKIP +flip 240 .*necesita sudo'; has all-noroot '^INCOMPLETO: 3 PASS'
expect 1 xid@surf all-xid all --only publish,surf,hold,ce --ce 40,256
has all-xid '^PASS +surf'; has all-xid '^SKIP +hold .*1 Xid nuevo'; has all-xid '^SKIP +ce 256'; hasnt all-xid '==== \[3/'
expect 1 ws@publish all-ws all --only publish,surf
has all-ws '^SKIP +surf .*WindowServer reiniciado tras publish'
expect 1 hang@hold all-hang all --only surf,hold,cpulock --idle 2
has all-hang "^TIMEOUT +hold .*sin salida: SIGINT"; has all-hang "^SKIP +cpulock"
expect 1 hang-hard@hold all-hanghard all --only hold,cpulock --idle 1
has all-hanghard "^TIMEOUT +hold .*SIGINT, SIGKILL"; has all-hanghard "^SKIP +cpulock"
expect 1 crash@surf all-crash all --only surf,hold
has all-crash '^CRASH +surf .*señal 6'
expect 1 layout-bad all-fail all --only publish,surf
has all-fail '^FAIL +publish .*salida 1'; has all-fail '^PASS +surf'
expect 2 "" all-usage all --only bogus
echo "nvga_ctl host: $checks comprobaciones, $fails fallos"
[ "$fails" = 0 ]
