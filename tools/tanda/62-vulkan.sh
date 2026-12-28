#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/tanda/62-vulkan.sh OUT: Vulkan apps (the installed libnvg_vkapps, offscreen, pixels checked), Smooth Motion through
# the Khronos loader (presented frames counted) and Vulkan Video decode of the corpus clips. No sudo, < 5 min (Smooth Motion shows one short window).
set -u
O=${1:?carpeta de resultados}; mkdir -p "$O" || exit 2
H=$(cd "$(dirname "$0")" && pwd); X=$(cd "$H/../.." && pwd)
. "$H/lib-cc.sh"
ICD=/Library/GPUBundles/libnvg_vkapps.dylib; VKL=/Library/GPUBundles/xnu-nvg-vk/libvulkan.1.dylib
S=/usr/local/share/vulkan
chk() { echo "CHECK $1 VK $2 — $3"; }
to() { local s=$1; shift; perl -e 'alarm shift; exec @ARGV' "$s" "$@"; }
if [ ! -f "$ICD" ]; then chk SKIP "Vulkan para apps" "no instalado (sudo tools/vulkan-apps.sh --install)"
elif ! tanda_cc vkapps_probe "$O/vkapps_probe" 2> "$O/vkapps.build.txt"; then chk FAIL "Vulkan para apps" "la sonda no compila"
else
  NVPRESENT_ENABLE_SMOOTH_MOTION=0 to 60 "$O/vkapps_probe" "$ICD" 12 > "$O/vkapps.txt" 2>&1; rc=$?
  l=$(grep -a '^VKAPPS_PROBE' "$O/vkapps.txt" | tail -1)
  case $l in "VKAPPS_PROBE PASS"*) chk PASS "Vulkan para apps" "$l" ;; *) chk FAIL "Vulkan para apps" "rc=$rc ${l:-$(tail -1 "$O/vkapps.txt" | cut -c1-200)}" ;; esac
fi
if [ -f "$VKL" ] && [ -f "$S/implicit_layer.d/xnu-nvg_present.json" ] && tanda_cc vkpresent_probe "$O/vkpresent_probe" 2> "$O/vkpresent.build.txt"; then
  VK_DRIVER_FILES=$S/icd.d/xnu-nvg_icd.json NVPRESENT_ENABLE_SMOOTH_MOTION=1 NVG_VKAPPS_STATS=1 \
    to 90 "$O/vkpresent_probe" "$VKL" 240 30 > "$O/vkpresent.txt" 2>&1; rc=$?
  n=$(sed -n 's/.*NVG_VKAPPS swapchain.*presented \([0-9]*\) shown.*/\1/p' "$O/vkpresent.txt" | tail -1)
  d="la app presentó 240, a la pantalla ${n:-?} (rc $rc)"
  if [ $rc = 0 ] && [ "${n:-0}" -ge 360 ]; then chk PASS "Smooth Motion" "$d"; else chk FAIL "Smooth Motion" "$d"; fi
else chk SKIP "Smooth Motion" "sin el cargador o la capa (sudo tools/vulkan-apps.sh --install)"; fi
K=$X/metal/video/gpu/corpus; V="Vídeo Vulkan (H.264, HEVC, AV1, VP9)"
g=${NVG_PRUEBA_BIN:-$O}/nvgvideo_gpu
if [ ! -d /Library/GPUBundles/NVGMetal.bundle ]; then chk SKIP "$V" "sin NVGMetal"
elif [ -z "${NVG_PRUEBA_BIN:-}" ] && ! sh "$X/metal/video/gpu/build_gpu.sh" "$O" > "$O/nvgvideo.build.txt" 2>&1; then chk FAIL "$V" "la sonda no compila (nvgvideo.build.txt)"
else
  to 240 "$g" "$K"/*.264 "$K"/*.265 "$K"/*.ivf > "$O/nvgvideo.txt" 2>&1; rc=$?
  l=$(grep -a '^nvgvideo_gpu:' "$O/nvgvideo.txt" | tail -1)
  case $l in *": PASS") chk PASS "$V" "$l" ;; *) chk FAIL "$V" "rc=$rc ${l:-}; $(grep -a 'FAIL' "$O/nvgvideo.txt" | head -3 | tr '\n' ';' | cut -c1-200)" ;; esac
fi
exit 0
