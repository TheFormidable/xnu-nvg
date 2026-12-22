#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# tools/tanda/61-gl-respaldo.sh RESULTS_DIR: G3, the GL fallback (Apple's GL over NVGMetal), measured. No sudo, no window.
# gl_bench (tools/tanda/gl_bench.c) runs once on NVIDIA's GL, on Apple's GL (NVGGL_APPLE=1) and on Apple's with
# d6b8559's three switches off; a second run of the last two only if the comparison would fail. NVG_TANDA_LARGA=1: two runs
# each and each switch off on its own. CHECK lines: the fallback draws right, and the default is not slower than all off.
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
one() {   # NAME I ENV...: run I of a configuration
  local name=$1 i=$2; shift 2
  runfor 90 env "$@" "$B" "$F" > "$O/$name-$i.txt" 2>&1; echo "rc=$?" >> "$O/$name-$i.txt"
}
summary() {   # NAME: the fastest of its runs into ms_NAME and resumen.txt; a run without PASS counts as bad
  local name=$1 f best line
  best=$(cat "$O/$name"-[0-9].txt | grep -o 'frame_ms=[0-9.]*' | cut -d= -f2 | sort -n | head -1)
  line=$(cat "$O/$name"-[0-9].txt | grep "frame_ms=$best " | head -1)
  for f in "$O/$name"-[0-9].txt; do grep -q '^GL_BENCH PASS' "$f" || bad=$((bad + 1)); done
  printf '%-12s %s %s\n' "$name" "$(grep -o 'version="[^"]*"' "$O/$name-1.txt" | cut -c1-40)" "$line" >> "$O/resumen.txt"
  eval "ms_$name=${best:-0}"
}
ms() { grep -o 'frame_ms=[0-9.]*' "$O/$1-1.txt" | cut -d= -f2 | head -1; }
slower() { awk -v a="$1" -v b="$2" 'BEGIN { exit !(!(a > 0 && b > 0) || a > b * 1.05) }'; }
: > "$O/resumen.txt"
ANTES="NVG_GL_FAST_FLUSH=0 NVG_GL_WAIT_EVENT=0 NVG_TEX_RECYCLE=0"
one nvidia 1; one apple 1 NVGGL_APPLE=1; one antes 1 NVGGL_APPLE=1 $ANTES
# a second run only when the comparison would fail on one (noise), or in the long run
if [ "${NVG_TANDA_LARGA:-0}" = 1 ] || slower "$(ms apple)" "$(ms antes)"; then
  one apple 2 NVGGL_APPLE=1; one antes 2 NVGGL_APPLE=1 $ANTES
fi
summary nvidia; summary apple; summary antes
ms_sin_flush=-; ms_sin_evento=-; ms_sin_recicla=-; n=3
if [ "${NVG_TANDA_LARGA:-0}" = 1 ]; then   # each switch off on its own: only the long run
  one sin_flush 1 NVGGL_APPLE=1 NVG_GL_FAST_FLUSH=0; summary sin_flush
  one sin_evento 1 NVGGL_APPLE=1 NVG_GL_WAIT_EVENT=0; summary sin_evento
  one sin_recicla 1 NVGGL_APPLE=1 NVG_TEX_RECYCLE=0; summary sin_recicla
  n=6
fi
case $B in /usr/local/bin/xnvg-gl_bench-*) rm -f "$B";; esac
cat "$O/resumen.txt"

ap=$(grep -c '^apple .*Metal' "$O/resumen.txt")
if [ "$ap" != 1 ]; then
  check SKIP "Respaldo GL de Apple sobre NVGMetal (G3)" "el NVGGL instalado no conoce NVGGL_APPLE (anterior a 0d58a2c7): $(grep '^apple' "$O/resumen.txt" | cut -c1-60)"
  exit 0
fi
if [ "$bad" = 0 ]; then
  check PASS "Respaldo GL de Apple sobre NVGMetal (G3)" "$n configuraciones dibujan bien; ms/cuadro NVIDIA $ms_nvidia, Apple $ms_apple, antes de d6b8559 $ms_antes"
else
  check FAIL "Respaldo GL de Apple sobre NVGMetal (G3)" "$bad configuraciones con FAIL; versión de apple: $(grep '^apple' "$O/resumen.txt" | cut -c1-80)"
fi
if awk -v a="$ms_apple" -v b="$ms_antes" 'BEGIN { exit !(a > 0 && b > 0 && a <= b * 1.05) }'; then
  check PASS "G3 no empeora frente a antes de d6b8559" "$ms_apple frente a $ms_antes ms/cuadro (cada interruptor apagado, solo en larga: flush $ms_sin_flush, evento $ms_sin_evento, reciclado $ms_sin_recicla)"
else
  check FAIL "G3 no empeora frente a antes de d6b8559" "$ms_apple frente a $ms_antes ms/cuadro (cada interruptor apagado, solo en larga: flush $ms_sin_flush, evento $ms_sin_evento, reciclado $ms_sin_recicla)"
fi
exit 0
