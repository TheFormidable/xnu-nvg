#!/bin/bash
# tools/reposo/reposo.sh: does the card drop at idle with a CUDA process alive, and does it lose speed under load?
# Three cases: no CUDA; NVIDIA's default (boost held); reposo (CUDA_DISABLE_PERF_BOOST=1). About 2 minutes.
# Needs libcuda.dylib (xnvg cuda; NVG_CUDA_BUILD picks the folder) and nvg-gpu (tools/medicion/compilar.sh). Writes only
# in ~/xnu-nvg-work/reposo. NVG_LECTURAS=FILE reads the output of a running tools/ventiladores.sh instead of opening NVML.
set -u
H=$(cd "$(dirname "$0")" && pwd); X=$(cd "$H/../.." && pwd); W=$HOME/xnu-nvg-work/reposo; mkdir -p "$W"
G=${NVG_GPU:-$HOME/xnu-nvg-work/medicion/bin/nvg-gpu}; R=${NVG_LECTURAS:-}
if [ -z "$R" ]; then [ -x "$G" ] || "$X/tools/medicion/compilar.sh" >/dev/null; [ -x "$G" ] || { echo "REPOSO: falta nvg-gpu"; exit 2; }; fi
C=; for d in ${NVG_CUDA_BUILD:+"$NVG_CUDA_BUILD"} "$X/build" "$HOME/xnu-nvg-motores/xnu-nvg/build" "$HOME/xnu-nvg-work/cuda/build" "$HOME/xnu-nvg/build"; do [ -r "$d/libcuda.dylib" ] && { C=$d; break; }; done
[ -n "$C" ] || { echo "REPOSO: falta libcuda.dylib (xnvg cuda)"; exit 2; }
xcrun clang -arch x86_64 -O2 -Wall -o "$W/reposo" "$H/reposo.c" -L"$C" -lcuda -Wl,-rpath,"$C" || exit 2
L=$HOME/xnu-nvg-work/.gpu-lock
mkdir "$L" 2>/dev/null || { echo "REPOSO: GPU ocupada: $(cat "$L/owner" 2>/dev/null)"; exit 2; }
echo "reposo.sh" > "$L/owner"; P=; M=
trap '[ -n "$P" ] && kill "$P" 2>/dev/null; [ -n "$M" ] && kill "$M" 2>/dev/null; rm -rf "$L"' EXIT
# one NVML client for the whole run: opening it for each sample can read inflated values (P0) and keep the card up
[ -n "$R" ] || { "$G" -l 2 > "$W/nvml.log" 2>&1 & M=$!; }
sample() {   # sample <case>: P-state, watts, clocks, temperature and fan from the last NVML line
    if [ -n "$R" ]; then
      local l; l=$(grep ' temp=[0-9]' "$R" | tail -1 |
        sed -nE 's/.* temp=([0-9]+)C ventilador=([^%]*)% P([^ ]*) gr=([^M]*)MHz mem=([^M]*)MHz ([0-9]+)[^W]*W .*/P\3 \6W gr=\4 mem=\5 temp=\1 fan=\2/p')
      [ -n "$l" ] || { echo "REPOSO: no hay lecturas en $R" >&2; exit 2; }
      echo "$1 $l"; return
    fi
    set -- "$1" $(grep -v '^#' "$W/nvml.log" | tail -1)
    [ $# -ge 9 ] || { echo "REPOSO: nvg-gpu no da lecturas: $(tail -1 "$W/nvml.log")" >&2; exit 2; }
    echo "$1 P$8 ${4%.*}W gr=$6 mem=$7 temp=$3 fan=${!#}"
}
idle_of() { for i in 1 2 3; do sleep 8; sample "$1"; done; }
run() {      # run <case> <value of CUDA_DISABLE_PERF_BOOST; empty: unset, our loader's default>
  if [ -n "$2" ]; then env CUDA_DISABLE_PERF_BOOST="$2" "$W/reposo" 8 45 > "$W/$1.log" 2>&1 & P=$!
  else env -u CUDA_DISABLE_PERF_BOOST "$W/reposo" 8 45 > "$W/$1.log" 2>&1 & P=$!; fi
  for i in $(seq 60); do grep -q "^REPOSO idle" "$W/$1.log" && break; kill -0 "$P" 2>/dev/null || break; sleep 1; done
  grep -q "^REPOSO idle" "$W/$1.log" || { cat "$W/$1.log"; exit 1; }
  grep "^REPOSO rate" "$W/$1.log" | sed "s/^REPOSO/$1/"; idle_of "$1"; wait "$P"; P=
}
{ date; idle_of sin-cuda; run boost 0; run reposo ""; } | tee "$W/resultado.txt"
rate() { sed -n "s/^$1 rate \([0-9]*\).*/\1/p" "$W/resultado.txt"; }
watts() { grep "^$1 P" "$W/resultado.txt" | tail -1 | sed 's/.* \([0-9]*\)W .*/\1/'; }
a=$(rate boost); b=$(rate reposo)
ok=PASS; [ $(( b * 100 )) -ge $(( a * 95 )) ] || ok=FAIL; [ "$(watts reposo)" -le $(( $(watts sin-cuda) + 5 )) ] || ok=FAIL
echo "REPOSO $ok: en reposo con CUDA $(watts reposo) W (sin CUDA $(watts sin-cuda) W, con boost $(watts boost) W); trabajo $b frente a $a" | tee -a "$W/resultado.txt"
