#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# OpenCL, NVENC/NVDEC y Optical Flow en la tarjeta, corto (~1 min tras compilar). No instala nada.
# Usa el NVGRM cargado (con UVM): es CUDA, así que solo con el visto bueno de Isaac para este arranque.
#   tools/video_api_gpu.sh build     compila cargador, .dylib y las dos sondas (sin GPU)
#   tools/video_api_gpu.sh run       las ejecuta con el cerrojo de GPU
set -euo pipefail
X=$(cd "$(dirname "$0")/.." && pwd -P); O=$X/build
D=${NVG_DRIVER_DIR:-$X/vendor-local/620.85.02}; H=$O/nv-codec-headers; HC=e844e5b26f46bb77479f063029595293aa8f812d
case ${1:-} in
build)
  export NVG_DRIVER_DIR=$D NVG_BUILD_ONLY=1   # sin los tests del cargador (test_nvml con ASan muere en macOS 26)
  bash "$X/native/build_inproc.sh"
  bash "$X/native/cuda/build_cuda_dylib.sh" "$O"
  [ "$(git -C "$H" rev-parse HEAD 2>/dev/null)" = $HC ] || { rm -rf "$H"; git clone -q --depth 1 -b n13.0.19.0 https://github.com/FFmpeg/nv-codec-headers "$H"; }
  [ "$(git -C "$H" rev-parse HEAD)" = $HC ] || { echo "VIDEO_API FALLO: nv-codec-headers no es $HC"; exit 1; }
  cc=(xcrun --sdk macosx clang -arch x86_64 -std=c11 -O2 -Wall -Wextra -Werror -Wno-deprecated-declarations)
  "${cc[@]}" "$X/native/cuda/opencl_dylib_gpu.c" -L"$O" -lOpenCL -Wl,-rpath,"$O" -o "$O/opencl_dylib_gpu"
  "${cc[@]}" -Wno-missing-field-initializers -isystem "$H/include" -isystem "$X/native/cuda/third_party/nvof" "$X/native/cuda/video_api_gpu.c" -L"$O" -lcuda -lnvcuvid -lnvidia-encode \
    -lnvidia-opticalflow -Wl,-rpath,"$O" -o "$O/video_api_gpu"
  echo "VIDEO_API BUILD PASS";;
run)
  L=$HOME/xnu-nvg-work/.gpu-lock; n=0   # una prueba de GPU cada vez: espera su turno (30 min como mucho)
  until mkdir "$L" 2>/dev/null; do
    [ -d "${L%/*}" ] || { echo "VIDEO_API: falta ${L%/*}"; exit 3; }
    [ $n -ne 0 ] || echo "VIDEO_API: la GPU está ocupada ($(cat "$L/owner" 2>/dev/null)); espero..."
    n=$((n + 1)); [ $n -le 360 ] || { echo "VIDEO_API: sigue ocupada tras 30 min"; exit 3; }; sleep 5
  done
  echo "funciones-linux video_api_gpu" > "$L/owner"; trap 'rm -rf "$L"' EXIT
  rc=0
  for p in opencl_dylib_gpu video_api_gpu; do perl -e 'alarm 120; exec @ARGV' "$O/$p" || { rc=1; echo "VIDEO_API FALLO $p"; }; done
  echo "Xid en los últimos 5 min: $(log show --last 5m --predicate 'sender == "NVGRM" AND eventMessage CONTAINS "Xid"' 2>/dev/null | grep -c 'Xid (' || true)"
  exit $rc;;
*) sed -n 3,6p "$0"; exit 2;;
esac
