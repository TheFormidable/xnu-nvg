#!/bin/bash
# Build object_core (M11) for the in-process ICD (Intel macOS): build/object_core. Links NVGMetal's device layer and render
# encoder (metal/core), like test_pkg_render.sh does on the host. oc_spv.h is generated in the cloud (gen_oc_spv.sh).
set -euo pipefail
cd "$(dirname "$0")"
[[ $(uname -s) == Darwin && $(uname -m) == x86_64 ]] || { echo "Intel macOS required" >&2; exit 2; }
X=$(cd ../../../../.. && pwd); C=$X/metal/core
mkdir -p "$X/build"
xcrun --sdk macosx clang -arch x86_64 -std=c11 -O1 -g -Wall -Wextra -Werror -Wno-missing-field-initializers -pthread \
  -I"${NVG_VULKAN_INCLUDE:-$X/vendor-local/Vulkan-Headers/include}" -I"$C" -I"$X/native/inproc" \
  object_core.c "$C/nvg_render.c" "$C/nvg_render_fmt.c" "$C/nvg_device.c" "$C/nvg_queue.c" "$C/nvg_exec.c" "$C/nvg_rules.c" \
  "$C/nvg_sparse.c" "$C/nvg_sync.c" -Wl,-U,_nvg_texture_levels_gen -Wl,-U,_nvg_texture_levels_table -lm -o "$X/build/object_core"
echo "OBJCORE_BUILD PASS $X/build/object_core $(shasum -a256 "$X/build/object_core" | cut -c1-16)"
