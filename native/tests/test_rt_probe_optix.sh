#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of phase o of rt_probe (native/inproc/rt_probe_optix.h) with stand-ins for libcuda and libnvoptix
# (native/tests/test_rt_probe_optix.c): no GPU. The phase uses OptiX twice in one process, the second time on a new
# CUDA context, and says whether the second use has more RM connections open than the first had.
# OptiX SDK headers (8.0.0, not kept in this repository): NVG_OPTIX_INCLUDE, else vendor-local/optix-dev/include
# (git clone --depth 1 --branch v8.0.0 https://github.com/NVIDIA/optix-dev.git).
# The lines of the "same" scenario are tools/tanda/testdata/70-cuda/optix-dos.txt, what tools/tanda/test_70_cuda.sh
# gives the batch's script to read: a line that changes here has to change there.
set -u
X=$(cd "$(dirname "$0")/../.." && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
I=${NVG_OPTIX_INCLUDE:-$X/vendor-local/optix-dev/include}
die() { echo "RT_PROBE_OPTIX FAIL: $*"; exit 1; }
[ -f "$I/optix_function_table.h" ] || die "no OptiX SDK headers in $I (NVG_OPTIX_INCLUDE)"
${CC:-cc} -std=c11 -O1 -g -Wall -Wextra -Werror -Wno-missing-field-initializers -DNVG_HAVE_OPTIX -I"$I" -I"$X/native/inproc/optix/hostshim" \
  -I"$X/native/inproc" "$X/native/tests/test_rt_probe_optix.c" -lm -o "$T/t" || die "the phase does not compile"
# run SCENARIO WANTED_STATUS: its lines in $T/out, OptiX's log (the phase prints it on stderr) in $T/err
run() { "$T/t" "$1" > "$T/out" 2> "$T/err"; local r=$?; [ "$r" = "$2" ] || { cat "$T/out" "$T/err"; die "$1: exit status $r, wanted $2"; }; }
callado() { [ ! -s "$T/err" ] || die "$1: wrote to stderr: $(head -2 "$T/err")"; }
linea() { grep -qxF -- "$2" "$T/out" || { grep -n -E 'RT_PROBE|^RES ' "$T/out"; die "$1: missing line: $2"; }; }
sin() { ! grep -qE -- "$2" "$T/out" || { grep -n -E -- "$2" "$T/out"; die "$1: a line that must not be there: $2"; }; }
cuenta() { [ "$(grep -cE -- "$2" "$T/out")" = "$3" ] || { grep -n -E -- "$2" "$T/out"; die "$1: wanted $3 lines of: $2"; }; }
TRAZA='TRACE PASS pixels 1024/1024 (hits 209, misses 815) launch 0.125 ms, first 0x1 centre 0x100'
NOCTX='REFUSED t.optixDeviceContextCreate((CUcontext)ctx, &dco, &oc) = 7001 (OPTIX_ERROR_INVALID_VALUE) log: '
IGUAL='rm_live 83 -> 83, fds 46 -> 46, sockets 16 -> 16, threads 7 -> 7'

# the second use has what the first had: the first use's 4 are the library's one-time state. Every line the batch
# reads, in its order: the first use only traces and releases its context, the second traces on a new one and denoises
run same 0; callado same
grep -E '^(RT_PROBE OPTIX|RES (after_optix|done))' "$T/out" > "$T/lineas"
diff -u "$X/tools/tanda/testdata/70-cuda/optix-dos.txt" "$T/lineas" > "$T/diff" || { cat "$T/diff"; die "same: not the lines of tools/tanda/testdata/70-cuda/optix-dos.txt"; }
linea same 'STANDIN cuda_contexts=2 device_contexts=3 denoisers=1'
cuenta same '^RT_PROBE OPTIX again ' 1

# 4 connections more on the new CUDA context: a leak, and the phase fails
run leak 1; callado leak
linea leak "RT_PROBE OPTIX_$TRAZA"; linea leak "RT_PROBE OPTIX2_$TRAZA"
linea leak 'RES after_optix_trace_ctx_destroy fds=46 sockets=16 rm_live=83 threads=7 rss_mb=700.0'
linea leak 'RES after_optix fds=31 sockets=7 rm_live=53 threads=4 rss_mb=700.0'
linea leak 'RES after_optix_trace_ctx_destroy_2 fds=46 sockets=16 rm_live=87 threads=7 rss_mb=700.0'
linea leak 'RT_PROBE OPTIX again LEAK rm_live 83 -> 87, fds 46 -> 46, sockets 16 -> 16, threads 7 -> 7'
linea leak 'STANDIN cuda_contexts=2 device_contexts=3 denoisers=1'

# the second use fails a step: said under its own name, never as the first use's result
run refused2 4; callado refused2
linea refused2 "RT_PROBE OPTIX_$TRAZA"
linea refused2 "RT_PROBE OPTIX2_$NOCTX"
linea refused2 'RT_PROBE OPTIX again FAIL the second time ended with 4'
sin refused2 'OPTIX_REFUSED|OPTIX again (PASS|LEAK)|DENOISE'

# the first use fails: nothing to compare, and no second use
run refused1 4; callado refused1
linea refused1 "RT_PROBE OPTIX_$NOCTX"
linea refused1 'RT_PROBE OPTIX again SKIP the first time ended with 4'
sin refused1 'OPTIX2|^RES after_optix[a-z_]*_2 fds=|DENOISE'
linea refused1 'STANDIN cuda_contexts=1 device_contexts=1 denoisers=0'

# the denoiser's weights are missing (reinicio28): refused with OptiX's reason in its log, not fatal; nobody retains the
# context, and the comparison of the two uses still holds
run noweights 0
linea noweights "RT_PROBE OPTIX2_$TRAZA"
linea noweights 'RT_PROBE OPTIX2_DENOISE REFUSED optixDenoiserCreate = 7990 (OPTIX_ERROR_INTERNAL_ERROR)'
linea noweights 'RT_PROBE OPTIX2_PRIMARY_CTX after_release active=0'
linea noweights 'RES after_optix_settle_2 fds=31 sockets=7 rm_live=53 threads=4 rss_mb=700.0'
linea noweights "RT_PROBE OPTIX again PASS $IGUAL"
cuenta noweights 'DENOISE' 1
grep -qxF 'OPTIX_LOG 2 DENOISER: Unable to load denoiser weights: Could not open optix denoiser weights file /usr/share/nvidia/nvoptix.bin' "$T/err" || die "noweights: OptiX's reason is not in its log: $(head -2 "$T/err")"

# one wrong pixel in the second use's trace: the second use fails, whatever the counts
run wrong2 1; callado wrong2
linea wrong2 "RT_PROBE OPTIX_$TRAZA"
linea wrong2 'RT_PROBE OPTIX2_TRACE FAIL pixels 1023/1024 (hits 209, misses 815) launch 0.125 ms, first 0x100 centre 0x100'
linea wrong2 'RT_PROBE OPTIX again FAIL the second time ended with 1'
sin wrong2 'OPTIX again (PASS|LEAK)'
echo "RT_PROBE_OPTIX PASS"
