#!/bin/bash
# Build the S3 probe (test_pipeline_binary.c) for the stage-145 in-process ICD (Intel macOS): build/test_pipeline_binary.
# pb_spv.h is generated in the cloud by gen_pb_spv.sh (no glslang on the Mac).
set -euo pipefail
cd "$(dirname "$0")"
[[ $(uname -s) == Darwin && $(uname -m) == x86_64 ]] || { echo "Intel macOS required" >&2; exit 2; }
X=$(cd ../../.. && pwd)
mkdir -p "$X/build"
xcrun --sdk macosx clang -arch x86_64 -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers \
  -I"${NVG_VULKAN_INCLUDE:-$X/vendor-local/Vulkan-Headers/include}" -I../../../native/inproc \
  test_pipeline_binary.c ../../../native/inproc/nvg_s3_keys.c ../../../native/inproc/nvg_s3_blob.c ../../../native/inproc/nvg_s3_twin.c ../../../native/inproc/nvg_s3_tess.c ../../../native/inproc/nvg_s3_pipeline.c ../../../native/inproc/nvg_s3_keycache.c ../../../native/inproc/nvg_s3_compile.c \
  -o "$X/build/test_pipeline_binary"
# pb39 (NVG_PB_SHADER=1): the same probe with P18, NVGMetal's shader compiler from AIR (metal/shader/nvg_shader.c, nvg-core,
# libair2nvvm built by air2nvvm/build_macos.sh, which also writes the LLVM link flags)
if [ "${NVG_PB_SHADER:-0}" = 1 ]; then
  [ -f "$X/build/libair2nvvm.a" ] && [ -f "$X/build/libair2nvvm.link" ] || { echo "PB_BUILD FAIL: no build/libair2nvvm.a (air2nvvm/build_macos.sh)"; exit 2; }
  o=$(mktemp -d); objs=
  for f in test_pipeline_binary.c ../../../native/inproc/nvg_s3_keys.c ../../../native/inproc/nvg_s3_blob.c ../../../native/inproc/nvg_s3_twin.c ../../../native/inproc/nvg_s3_tess.c \
           ../../../native/inproc/nvg_s3_pipeline.c ../../../native/inproc/nvg_s3_keycache.c ../../../native/inproc/nvg_s3_compile.c \
           ../../../metal/shader/nvg_shader.c ../../../metal/shader/nvg_shader_cache.c ../../../metal/core/nvg_glvc_state.c ../../../metal/core/nvg_rules.c ../../../metal/core/nvg_sparse.c; do
    xcrun --sdk macosx clang -arch x86_64 -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -DNVG_PB_SHADER \
      -I"${NVG_VULKAN_INCLUDE:-$X/vendor-local/Vulkan-Headers/include}" -I../../../native/inproc -I../../../metal/core \
      -I../../../metal/shader -I../air2nvvm -c "$f" -o "$o/$(basename "$f" .c).o"
    objs="$objs $o/$(basename "$f" .c).o"
  done
  xcrun --sdk macosx clang++ -arch x86_64 $objs "$X/build/libair2nvvm.a" $(cat "$X/build/libair2nvvm.link") -o "$X/build/test_pipeline_binary"
  rm -rf "$o"
fi
echo "PB_BUILD PASS $X/build/test_pipeline_binary $(shasum -a256 "$X/build/test_pipeline_binary" | cut -c1-16)"
