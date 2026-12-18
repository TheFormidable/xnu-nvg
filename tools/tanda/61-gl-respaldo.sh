#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# tools/tanda/61-gl-respaldo.sh RESULTS_DIR: G3, the GL fallback (Apple's GL over NVGMetal), measured. No sudo, no window,
# about 2 min. gl_bench (tools/tanda/gl_bench.c) runs on NVIDIA's GL, then on Apple's GL (NVGGL_APPLE=1) with d6b8559's
# three switches on (default) and each off: NVG_GL_FAST_FLUSH, NVG_GL_WAIT_EVENT, NVG_TEX_RECYCLE, and all three off
# (the path before d6b8559). Each configuration runs twice and keeps its faster run. CHECK lines: the fallback draws
# right in every configuration, and the default is not slower than all three off.
set -uo pipefail
O=${1:?carpeta de resultados}; mkdir -p "$O/gl-respaldo"; O=$O/gl-respaldo
X=$(cd "$(dirname "$0")/../.." && pwd)
F=${GL_BENCH_FRAMES:-300}
check() { echo "CHECK $1 GL $2 — $3"; }
runfor() { local t=$1; shift; "$@" & local p=$!; (sleep "$t"; kill -9 $p 2>/dev/null) & local k=$!; wait $p; local rc=$?; kill $k 2>/dev/null; wait $k 2>/dev/null; return $rc; }

if ! clang -O1 -w -framework OpenGL "$X/tools/tanda/gl_bench.c" -o "$O/gl_bench" 2> "$O/build.txt"; then
  check FAIL "Respaldo GL de Apple sobre NVGMetal (G3)" "gl_bench no compila: $(head -1 "$O/build.txt")"; exit 0
fi
B=$O/gl_bench
# an NVGGL older than NVGGL_APPLE ignores it; it still leaves /usr/local programs on Apple's GL (they counted as system)
# (Apple's GL says "x.y Metal - n" in its version, NVIDIA's "x.y.z NVIDIA 620.70.06")
probe=$(runfor 30 env NVGGL_APPLE=1 "$B" 10 2>&1 | grep version=)
if ! echo "$probe" | grep -q 'Metal' && [ -w /usr/local/bin ]; then
  cp "$B" /usr/local/bin/xnvg-gl_bench-$$ && B=/usr/local/bin/xnvg-gl_bench-$$
  echo "NVGGL sin NVGGL_APPLE: uso $B" > "$O/nota.txt"
fi

bad=0
run() {   # NAME ENV...
  local name=$1; shift
  for i in 1 2; do runfor 90 env "$@" "$B" "$F" > "$O/$name-$i.txt" 2>&1; echo "rc=$?" >> "$O/$name-$i.txt"; done
  local best; best=$(for i in 1 2; do grep -o 'frame_ms=[0-9.]*' "$O/$name-$i.txt" | cut -d= -f2; done | sort -n | head -1)
  local line; line=$(for i in 1 2; do grep 'frame_ms=' "$O/$name-$i.txt"; done | grep "frame_ms=$best " | head -1)
  grep -q '^GL_BENCH PASS' "$O/$name-1.txt" && grep -q '^GL_BENCH PASS' "$O/$name-2.txt" || bad=$((bad + 1))
  printf '%-12s %s %s\n' "$name" "$(grep -o 'version="[^"]*"' "$O/$name-1.txt" | cut -c1-40)" "$line" >> "$O/resumen.txt"
  eval "ms_$name=${best:-0}"
}
: > "$O/resumen.txt"
run nvidia
run apple       NVGGL_APPLE=1
run sin_flush   NVGGL_APPLE=1 NVG_GL_FAST_FLUSH=0
run sin_evento  NVGGL_APPLE=1 NVG_GL_WAIT_EVENT=0
run sin_recicla NVGGL_APPLE=1 NVG_TEX_RECYCLE=0
run antes       NVGGL_APPLE=1 NVG_GL_FAST_FLUSH=0 NVG_GL_WAIT_EVENT=0 NVG_TEX_RECYCLE=0
case $B in /usr/local/bin/xnvg-gl_bench-*) rm -f "$B";; esac
cat "$O/resumen.txt"

ap=$(grep -c '^apple .*Metal' "$O/resumen.txt")
if [ "$ap" != 1 ]; then
  check SKIP "Respaldo GL de Apple sobre NVGMetal (G3)" "el NVGGL instalado no conoce NVGGL_APPLE (anterior a 0d58a2c7): $(grep '^apple' "$O/resumen.txt" | cut -c1-60)"
  exit 0
fi
if [ "$bad" = 0 ]; then
  check PASS "Respaldo GL de Apple sobre NVGMetal (G3)" "6 configuraciones dibujan bien; ms/cuadro NVIDIA $ms_nvidia, Apple $ms_apple, antes de d6b8559 $ms_antes"
else
  check FAIL "Respaldo GL de Apple sobre NVGMetal (G3)" "$bad configuraciones con FAIL; versión de apple: $(grep '^apple' "$O/resumen.txt" | cut -c1-80)"
fi
if awk -v a="$ms_apple" -v b="$ms_antes" 'BEGIN { exit !(a > 0 && b > 0 && a <= b * 1.05) }'; then
  check PASS "G3 no empeora frente a antes de d6b8559" "$ms_apple frente a $ms_antes ms/cuadro (flush $ms_sin_flush, evento $ms_sin_evento, reciclado $ms_sin_recicla con cada uno apagado)"
else
  check FAIL "G3 no empeora frente a antes de d6b8559" "$ms_apple frente a $ms_antes ms/cuadro (flush $ms_sin_flush, evento $ms_sin_evento, reciclado $ms_sin_recicla con cada uno apagado)"
fi
exit 0
