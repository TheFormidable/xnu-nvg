#!/bin/bash
# Build build/icd_caps (capabilities of the proprietary ICD behind libnvg_vulkan.dylib, as JSON; read-only, no device
# is created). The tables are generated from the Vulkan header it is compiled against (gen_icd_caps.py).
# usage: native/inproc/build_icd_caps.sh        then: build/icd_caps build/libnvg_vulkan.dylib > caps.json
# (run it with the same environment as test_inproc_icd; libnvg_vulkan.dylib comes from native/build_inproc.sh)
set -euo pipefail
cd "$(dirname "$0")"
inc=${NVG_VULKAN_INCLUDE:-$HOME/nullmoth-claude/build2/build/gpu-src/mesa/include}
[ -f "$inc/vulkan/vulkan_core.h" ] || { echo "no vulkan/vulkan_core.h under $inc (set NVG_VULKAN_INCLUDE)" >&2; exit 2; }
mkdir -p ../../build/icd_caps_gen
python3 gen_icd_caps.py "$inc/vulkan/vulkan_core.h" ../../build/icd_caps_gen/icd_caps_tables.h
if [[ $(uname -s) == Darwin ]]; then cc=(xcrun --sdk macosx clang -arch x86_64); else cc=(cc); fi
"${cc[@]}" -std=c11 -O1 -Wall -Wextra -Werror -Wno-missing-field-initializers -I"$inc" -I../../build/icd_caps_gen icd_caps.c -o ../../build/icd_caps $([[ $(uname -s) == Darwin ]] || echo -ldl)
echo "ICD_CAPS_BUILD PASS $(cd ../../build && pwd)/icd_caps"
