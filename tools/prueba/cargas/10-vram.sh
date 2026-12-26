#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# limite: 600
# the card nearly full (85 %, NVG_DURA_VRAM), every word checked
. "$(dirname "$0")/comun"
falta "$VKL"; falta "$ICD"; falta "$P/carga_vk"
export VK_DRIVER_FILES=/usr/local/share/vulkan/icd.d/xnu-nvg_icd.json NVPRESENT_ENABLE_SMOOTH_MOTION=0
exec "$P/carga_vk" "$VKL" --porcentaje "${NVG_DURA_VRAM:-85}" --segundos 60
