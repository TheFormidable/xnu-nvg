#!/bin/bash
# Host test (Linux and macOS): the S3 pipeline binary builder (inproc/nvg_s3_blob.c) and twin (inproc/nvg_s3_twin.c). No GPU.
set -euo pipefail
cd "$(dirname "$0")/../inproc"
out="${TMPDIR:-/tmp}/nvg_s3_blob_tool.$$"
trap 'rm -f "$out"' EXIT
cc=(${CC:-cc})
[[ $(uname -s) == Darwin ]] && cc=(xcrun clang)
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic nvg_s3_blob.c s3_blob_tool.c -o "$out"
python3 -I test_s3_blob.py "$out"
# section 60 (shared memory the NVuc declares itself, pb52): accepted, its size read (inproc/test_s3_shared.c)
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic nvg_s3_blob.c test_s3_shared.c -o "$out.sh" && "$out.sh"; rm -f "$out.sh"
# nvg_s3_twin (S3 graphics keys, pb24): builds and refuses as specified; spirv-val when installed
tw="${TMPDIR:-/tmp}/nvg_s3_twin.$$"; mkdir -p "$tw.d"
trap 'rm -rf "$out" "$tw" "$tw.d"' EXIT
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic nvg_s3_twin.c test_s3_twin.c -o "$tw"
"$tw" "$tw.d"
if command -v spirv-val >/dev/null; then for f in "$tw.d"/*.spv; do spirv-val --target-env vulkan1.0 "$f"; done; echo "TWIN spirv-val PASS"; fi
# nvg_s3_tess (the vertex, control and evaluation-twin SPIR-V of a tessellated pipeline): builds, refuses, validates as Vulkan 1.2
ts="${TMPDIR:-/tmp}/nvg_s3_tess.$$"; mkdir -p "$ts.d"
trap 'rm -rf "$out" "$tw" "$tw.d" "$ts" "$ts.d"' EXIT
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic nvg_s3_tess.c nvg_s3_twin.c test_s3_tess.c -o "$ts"
"$ts" "$ts.d"
if command -v spirv-val >/dev/null; then for f in "$ts.d"/*.spv; do spirv-val --target-env vulkan1.2 "$f"; done; echo "TESS spirv-val PASS"; fi
# nvg_s3_keycache (S3's persistent key cache): needs Vulkan headers with VK_KHR_pipeline_binary (1.3.296+);
# VULKAN_INCLUDE names their include dir (the CI clones Khronos' Vulkan-Headers), else the system's
kc="${TMPDIR:-/tmp}/nvg_s3_kc.$$"; mkdir -p "$kc.d"
trap 'rm -rf "$out" "$tw" "$tw.d" "$kc" "$kc.d"' EXIT
inc_opt=; [[ -n "${VULKAN_INCLUDE:-}" ]] && inc_opt="-I${VULKAN_INCLUDE}"
if ! printf '#include <vulkan/vulkan.h>\n#ifndef VK_KHR_pipeline_binary\n#error no VK_KHR_pipeline_binary\n#endif\n' |
     "${cc[@]}" ${inc_opt:+"$inc_opt"} -x c -fsyntax-only - 2>/dev/null; then
  echo "test_s3_blob: FAIL: the Vulkan headers ${VULKAN_INCLUDE:-of the system} lack VK_KHR_pipeline_binary (1.3.296+);" \
       "set VULKAN_INCLUDE to the include dir of Khronos' Vulkan-Headers" >&2
  exit 1
fi
san_flag=-fsanitize=address,undefined; [[ $(uname -s) == Darwin ]] && san_flag=
"${cc[@]}" -std=c11 -O1 -g -Wall -Wextra -Werror -Wpedantic -Wno-missing-field-initializers ${san_flag:+"$san_flag"} ${inc_opt:+"$inc_opt"} -I. nvg_s3_keycache.c nvg_s3_keys.c nvg_s3_blob.c test_s3_keycache.c -o "$kc"
"$kc" "$kc.d"
if command -v spirv-val >/dev/null; then for f in "$kc.d"/salted-*.spv; do spirv-val --target-env vulkan1.3 "$f"; done; echo "SALTED DONORS spirv-val PASS"; fi
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic ${inc_opt:+"$inc_opt"} -I. -c nvg_s3_pipeline.c -o "$kc.d/p.o" && echo "S3 PIPELINE compiles"
# nvg_s3_pipeline's graphics create info against a fake driver: dynamic rendering (VkPipelineRenderingCreateInfo)
# reaches the donation and the creation from binaries; any other pNext is refused, named (14th K1 msaa-N, rw-fragment)
"${cc[@]}" -std=c11 -O1 -g -Wall -Wextra -Werror -Wpedantic -Wno-missing-field-initializers ${san_flag:+"$san_flag"} ${inc_opt:+"$inc_opt"} -I. \
  nvg_s3_pipeline.c nvg_s3_keycache.c nvg_s3_keys.c nvg_s3_blob.c nvg_s3_twin.c nvg_s3_tess.c test_s3_pipeline.c -o "$kc.d/tp"
"$kc.d/tp" ../../shader/nvvm_graphics/pb/payload/blobs/z1.nvuc
# the S3 state words that follow what a pipeline uses, against the 45 driver exports of NVGMetal's layouts (pb41, pb42),
# and the memory-class scan of an NVuc's code (nvg_s3_opclass.h)
st="${TMPDIR:-/tmp}/nvg_s3_state.$$"
trap 'rm -rf "$out" "$tw" "$tw.d" "$kc" "$kc.d" "$st"' EXIT
"${cc[@]}" -std=c11 -O1 -g -Wall -Wextra -Werror -Wpedantic ${san_flag:+"$san_flag"} -I. nvg_s3_blob.c test_s3_state.c -o "$st"
"$st"
