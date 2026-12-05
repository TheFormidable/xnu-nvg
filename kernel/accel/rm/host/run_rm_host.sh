#!/bin/sh
# NVGA A3/A4/P5/A8: host tests of the RM backend (nvga_rm.c), of the copy engine and waits (nvga_ce.c), of the
# family's GPU addresses in NVGA's VA space (nvga_vamap.c) and of PerformanceStatistics' RM reads (nvga_fam_perf_rm.c),
# against NVIDIA's 620.70.06 headers, under ASan and UBSan.
# usage: run_rm_host.sh <open-gpu-kernel-modules 620.70.06 tree> [out-dir]
set -eu
A=$(cd "$(dirname "$0")/../.." && pwd)
T=$(cd "$1" && pwd)
O=${2:-${TMPDIR:-/tmp}/nvga-rm-host}; mkdir -p "$O"
CC=${CC:-cc}
NV="-I $T/src/common/sdk/nvidia/inc -I $T/src/common/inc -I $T/kernel-open/common/inc -I $T/src/nvidia/arch/nvalloc/unix/include -I $T/src/common/shared/inc -I $T/src/nvidia/interface"
FLAGS="-std=gnu11 -Wall -Wextra -Werror -Wno-unused-parameter -g -O1"
SAN="-fsanitize=address,undefined -fno-sanitize-recover=all"
SRC="$A/rm/nvga_rm.c $A/rm/nvga_ce.c $A/src/nvga_core.c"
$CC $FLAGS $SAN -I "$A/include" -I "$A/src" -I "$A/rm" $NV $SRC "$A/rm/host/test_nvga_rm.c" -o "$O/test_nvga_rm"
$CC $FLAGS $SAN -I "$A/include" -I "$A/src" -I "$A/rm" $NV $SRC "$A/rm/host/test_nvga_ce.c" -o "$O/test_nvga_ce"
$CC $FLAGS $SAN -I "$A/include" -I "$A/src" -I "$A/rm" $NV "$A/rm/nvga_vamap.c" "$A/rm/host/test_nvga_vamap.c" -o "$O/test_nvga_vamap"
# A8 (docs/NVGA-A8-sala-limpia.md §11): the telemetry's controls, with kext/nvga_fam_perf_core.c behind them
$CC $FLAGS $SAN -I "$A/include" -I "$A/src" -I "$A/rm" -I "$A/kext" $NV $SRC "$A/rm/nvga_fam_perf_rm.c" "$A/kext/nvga_fam_perf_core.c" "$A/rm/host/test_nvga_fam_perf_rm.c" -o "$O/test_nvga_fam_perf_rm"
"$O/test_nvga_rm"
"$O/test_nvga_ce"
"$O/test_nvga_vamap"
"$O/test_nvga_fam_perf_rm"
