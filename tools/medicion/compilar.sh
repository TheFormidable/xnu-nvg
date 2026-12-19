#!/bin/bash
# tools/medicion/compilar.sh [SALIDA]: compila las herramientas de medición (por defecto en ~/xnu-nvg-work/medicion/bin).
# Solo compila: ni sudo, ni GPU, ni instala nada. Si una falla, sigue con las demás y dice dónde está el error.
# nvg-gpu enlaza el libnvidia-ml.dylib que deja native/cuda/build_cuda_dylib.sh (NVML de NVIDIA); NVG_NVML_DIR lo fija.
set -u
H=$(cd "$(dirname "$0")" && pwd); X=$(cd "$H/../.." && pwd); B=${1:-$HOME/xnu-nvg-work/medicion/bin}; mkdir -p "$B"
L=$B/logs; mkdir -p "$L"; ok=(); bad=()
cc_() { local o=$1; shift; if xcrun clang -arch x86_64 -O2 -Wall -o "$B/$o" "$@" > "$L/$o.log" 2>&1; then ok+=("$o"); else bad+=("$o"); fi; }
N=${NVG_NVML_DIR:-}
if [ -z "$N" ]; then
  for d in "$X/build" "$HOME/xnu-nvg/build" "$HOME/xnu-nvg-work/cuda/build" "$HOME"/xnu-nvg-work/*/build; do
    [ -r "$d/libnvidia-ml.dylib" ] && { N=$d; break; }
  done
fi
if [ -n "$N" ]; then cc_ nvg-gpu -std=c11 "$H/nvg_gpu.c" -L"$N" -lnvidia-ml -Wl,-rpath,"$N"
else echo "AVISO: no encuentro libnvidia-ml.dylib (native/cuda/build_cuda_dylib.sh lo crea); nvg-gpu no se compila"; bad+=(nvg-gpu); fi
M=(-fobjc-arc -framework Foundation -framework Metal)
cc_ bench_pipelines "$H/bench_pipelines.m" "${M[@]}"
cc_ bench_eventos "$H/bench_eventos.m" "${M[@]}"
cc_ bench_vt "$H/bench_vt.m" "${M[@]}" -framework VideoToolbox -framework CoreVideo
cc_ glbench -std=c11 "$H/glbench.c" -framework OpenGL
for t in "${ok[@]}"; do codesign -f -s - "$B/$t" >/dev/null 2>&1 || true; done
echo "compiladas (${#ok[@]}) en $B: ${ok[*]}"
[ ${#bad[@]} -eq 0 ] || echo "fallaron (${#bad[@]}): ${bad[*]} (errores en $L/<nombre>.log)"
