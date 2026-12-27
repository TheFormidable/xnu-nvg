#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# limite: 600
# the card nearly full, every word checked: 85 % (NVG_DURA_VRAM) alone; with the other loads, everything but what
# they used when alone (NVG_DURA_VRAM_DEJAR, MB, from dura.sh), so that none of them runs out because of this one
. "$(dirname "$0")/comun"
falta "$VKL"; falta "$ICD"; falta "$P/carga_vk"
export VK_DRIVER_FILES=/usr/local/share/vulkan/icd.d/xnu-nvg_icd.json NVPRESENT_ENABLE_SMOOTH_MOTION=0
if [ -n "${NVG_DURA_VRAM_DEJAR:-}" ]; then cuanto=(--dejar "$NVG_DURA_VRAM_DEJAR"); else cuanto=(--porcentaje "${NVG_DURA_VRAM:-85}"); fi
exec "$P/carga_vk" "$VKL" "${cuanto[@]}" --segundos 60
