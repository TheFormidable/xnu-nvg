#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/prueba/compilar.sh [PAQUETE]: builds every program of the tests into tools/prueba/bin (Intel Mac, CPU only, after
# NVGMetal has been built: its GPU probes come from there). With PAQUETE (tools/paquete.sh), also copies there what
# corta.sh and dura.sh need, so that the user's Mac compiles nothing.
#   tools/prueba/compilar.sh --uno NAME OUT   only the program NAME (tools/tanda uses it)
set -eu
X=$(cd "$(dirname "$0")/../.." && pwd)
export MACOSX_DEPLOYMENT_TARGET=15.0   # they run on Sequoia, whatever Mac builds them
VKI=${NVG_VULKAN_INCLUDE:-$X/vendor-local/Vulkan-Headers/include}
# a second checkout of the developer's Mac has no headers of its own
[ -d "$VKI/vulkan" ] || for d in "$HOME"/xnu-nvg-work/*/vendor-local/Vulkan-Headers/include; do [ -d "$d/vulkan" ] && { VKI=$d; break; }; done
export NVG_VULKAN_INCLUDE=$VKI
SONDAS="lanczos mpslanczos bc3 tgmem fcx buftex binst mfxrun yuv422 upasync pretrans fpslimit cigris bgra"
FW="-framework Foundation -framework Metal -framework IOKit -framework IOSurface -framework CoreImage -framework CoreGraphics
    -framework MetalFX -framework MetalPerformanceShaders -framework AVFoundation -framework VideoToolbox -framework CoreMedia -framework CoreVideo"
PROGRAMAS="$SONDAS vtref vtenc airpipes parallel_ds dontcare_keep ab_ring gamma_probe glff gl_legacy gl_bench vkapps_probe vkpresent_probe carga_vk modos hdr"
uno() {   # NAME OUT
  local n=$1 o=$2
  case " $SONDAS " in *" $n "*) xcrun clang -fobjc-arc -O1 -w -I"$X/metal/video/gpu" $FW "$X/tools/tanda/sondas/$n.m" -o "$o"; return ;; esac
  case $n in
    vtref|vtenc) xcrun clang -fobjc-arc -O1 -w -I"$X/metal/video/gpu" $FW "$X/metal/video/gpu/$n.m" -o "$o" ;;
    airpipes) xcrun clang -fobjc-arc -O1 -w -framework Foundation -framework Metal -framework IOKit "$X/tools/tanda/sondas/airpipes.m" -o "$o" ;;
    parallel_ds|dontcare_keep|ab_ring) xcrun clang -fobjc-arc -O1 -Wall -Werror -framework Metal -framework Foundation "$X/tools/pixeles/$n.m" -o "$o" ;;
    gamma_probe) clang -O1 -framework ApplicationServices "$X/tools/tanda/gamma_probe.c" -o "$o" ;;
    glff) clang -O1 -w -framework OpenGL -framework IOSurface -framework CoreFoundation "$X/research/webgl/gl/glff.c" -o "$o" ;;
    gl_legacy|gl_bench) clang -O1 -w -framework OpenGL "$X/tools/tanda/$n.c" -o "$o" ;;
    vkapps_probe) xcrun clang -fno-objc-arc -O1 -w -I"$VKI" "$X/native/wsi/vkapps_probe.m" -framework Foundation -framework QuartzCore -framework IOSurface -o "$o" ;;
    vkpresent_probe) xcrun clang -fobjc-arc -O1 -w -I"$VKI" "$X/native/wsi/vkpresent_probe.m" -framework Cocoa -framework QuartzCore -o "$o" ;;
    modos) clang -O1 -w -framework ApplicationServices "$X/tools/pruebas/modos.c" -o "$o" ;;
    hdr) clang -O1 -w -framework CoreGraphics "$X/tools/pruebas/hdr.c" -o "$o" ;;
    carga_vk) clang -O2 -Wall -Wextra -Werror -I"$VKI" "$X/tools/prueba/carga_vk.c" -o "$o" ;;
    *) echo "compilar.sh: no conozco $n" >&2; return 2 ;;
  esac
}
[ "${1:-}" != --uno ] || { uno "$2" "$3"; exit; }

[ "$(uname -s)" = Darwin ] || { echo "PRUEBA FAIL: hace falta un Mac Intel"; exit 2; }
B=$X/tools/prueba/bin; mkdir -p "$B"
. "$X/tools/pjobs.sh"
for n in $PROGRAMAS; do par uno "$n" "$B/$n"; done
par_wait || { echo "PRUEBA FAIL: no compilan las sondas"; exit 1; }
# NVGMetal's GPU probes, built with the bundle by metal/frontal/build_macos.sh
P=${NVG_TANDA_PROBES:-}
[ -n "$P" ] || for f in "$X"/build/independent/metal/nvgmetal_render "$X"/build/*/nvgmetal_render "$X"/build/*/*/nvgmetal_render; do [ -x "$f" ] && { P=$(dirname "$f"); break; }; done
[ -n "$P" ] && [ -x "$P/nvgmetal_render" ] || { echo "PRUEBA FAIL: faltan las sondas nvgmetal_* (compila NVGMetal antes: tools/compilar.sh)"; exit 1; }
[ "$P" -ef "$B" ] || for f in "$P"/nvgmetal_*; do [ -f "$f" ] && cp "$f" "$B/"; done
sh "$X/metal/video/gpu/build_gpu.sh" "$B" "$VKI" > "$B/build_gpu.log" 2>&1 || { cat "$B/build_gpu.log"; exit 1; }
echo "PRUEBA sondas en $B"
[ -n "${1:-}" ] || exit 0
D=$(cd "$1" && pwd)
# what the two tests read, at the same paths as in the repository
for f in tools/prueba tools/tanda tools/nvg-smi tools/pjobs.sh metal/video/gpu/corpus \
         shader/nvvm_graphics/air2nvvm/fixtures/audit-src; do
  mkdir -p "$D/$(dirname "$f")"
  if [ -d "$X/$f" ]; then mkdir -p "$D/$f"; cp -Rp "$X/$f/." "$D/$f/"; else cp -p "$X/$f" "$D/$f"; fi
done
echo "PRUEBA copiada en $D"
