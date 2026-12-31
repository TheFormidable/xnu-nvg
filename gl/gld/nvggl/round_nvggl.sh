#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# One NVGGL E4b-1 round without root (after dev_setup.sh this boot): rebuilds libnvggl_nv.dylib and gld_spy_probe,
# runs the probe (60 s at most) on NVIDIA's GL and condenses the unified log. Results in
# ~/xnu-nvg-work/nvggl-r-<UTC time>/resumen.txt.
#   --abi   also builds this checkout's native/ runtime (libnvg_abi.dylib) and loads it in the probe only (dyld library
#           path), in place of the installed NVGMetal bundle's: native/ changes are tried without installing anything.
set -uo pipefail
export NVG_STDERR=1   # the runtime's own lines too, which it keeps out of a program's output (native/nvg_stderr.h)
H=$(cd "$(dirname "$0")" && pwd)
B=$H/build
O=$HOME/xnu-nvg-work/nvggl-r-$(date -u +%Y%m%dT%H%M%SZ); mkdir -p "$O"
say() { echo "$*" | tee -a "$O/resumen.txt"; }
ioreg -r -c NVGAccelerator -d 1 -w 0 2>/dev/null | grep IOGLBundleName | grep -q NVGGL \
  || { say "NVGGL_ROUND FAIL nvgl not published (run dev_setup.sh once this boot)"; exit 1; }
grep -q "gld_spy_probe present $B/libnvggl_nv.dylib" /Library/GPUBundles/Library/GPUBundles/NVGGL.apps 2>/dev/null \
  || { say "NVGGL_ROUND FAIL NVGGL.apps does not name this checkout's dylib (run dev_setup.sh)"; exit 1; }
"$H/build_nvggl_macos.sh" > "$O/1-build.txt" 2>&1
grep -q '^NVGGL_BUILD PASS' "$O/1-build.txt" || { grep -E 'error|FAIL' "$O/1-build.txt" | head -8 | tee -a "$O/resumen.txt"; exit 1; }
ABI=""
if [ "${1:-}" = --abi ]; then
  X=$(cd "$H/../../.." && pwd)
  bash "$X/native/build_abi_runtime.sh" > "$O/1-abi.txt" 2>&1 && [ -f "$X/build/libnvg_abi.dylib" ] \
    || { grep -E 'error' "$O/1-abi.txt" | head -8 | tee -a "$O/resumen.txt"; say "NVGGL_ROUND FAIL abi build"; exit 1; }
  mkdir -p "$B/abi-dev"; cp "$X/build/libnvg_abi.dylib" "$B/abi-dev/"; codesign -s - --force "$B/abi-dev/libnvg_abi.dylib" > /dev/null
  ABI=$B/abi-dev
fi
start=$(date '+%Y-%m-%d %H:%M:%S')
if [ -n "$ABI" ]; then
  # straight from bash: SIP drops DYLD_* when a protected binary (perl, env) is executed in between
  DYLD_LIBRARY_PATH=$ABI "$B/gld_spy_probe" > "$O/4-probe.txt" 2>&1 &
  pid=$!; (sleep 60; kill -ALRM "$pid" 2>/dev/null) & killer=$!
  wait "$pid"; rc=$?; kill "$killer" 2>/dev/null
else
  perl -e 'alarm 60; exec @ARGV' "$B/gld_spy_probe" > "$O/4-probe.txt" 2>&1; rc=$?
fi
sleep 2
log show --start "$start" --style compact --predicate 'subsystem == "com.theformidable.xnu-nvg.gl"' > "$O/5-nvggl.log" 2>&1
say "probe rc=$rc $(grep -E '^GLD_SPY_PROBE' "$O/4-probe.txt" | grep -vE ' (image|renderer\[)' | head -12 | tr '\n' ' ')"
say "log $(grep -E 'NVGGL (NVIDIA|takeover|FAIL)' "$O/5-nvggl.log" | sed 's/^.*nvggl\] //' | head -40 | cut -c1-400 | tr '\n' ';')"
say "gld calls $(grep -E 'NVGGL calls:' "$O/5-nvggl.log" | sed 's/^.*NVGGL calls://' | tail -3 | cut -c1-600 | tr '\n' ';')"
say "abi ${ABI:-installed} refusals $(grep -cE 'NVG_HEAP(32|_EXTRA)?_REFUSED' "$O/4-probe.txt"): $(grep -E 'NVG_HEAP(32|_EXTRA)?_REFUSED' "$O/4-probe.txt" | head -3 | cut -c1-200 | tr '\n' ';') nvg: $(grep -c '^nvg:' "$O/4-probe.txt")"
say "stderr $(grep -vE '^GLD_SPY_PROBE|deferred until|NVG_INPROC mapped' "$O/4-probe.txt" | grep -iE 'fail|error|assert|abort|fault|NVG_' | head -8 | cut -c1-300 | tr '\n' ';')"
if grep -q '^GLD_SPY_PROBE PASS' "$O/4-probe.txt" && grep -q 'version="[^"]*NVIDIA' "$O/4-probe.txt"; then
  say "NVGGL_ROUND PASS: NVIDIA's GL drew in an NSOpenGLView app $O"
else
  say "NVGGL_ROUND FAIL $O"
fi
