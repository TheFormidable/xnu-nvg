#!/bin/bash
# Build the S3 probe (test_pipeline_binary.c) for the stage-145 in-process ICD (Intel macOS): build/test_pipeline_binary.
# pb_spv.h is generated in the cloud by gen_pb_spv.sh (no glslang on the Mac).
set -euo pipefail
cd "$(dirname "$0")"
[[ $(uname -s) == Darwin && $(uname -m) == x86_64 ]] || { echo "Intel macOS required" >&2; exit 2; }
X=$(cd ../../.. && pwd)
mkdir -p "$X/build"
xcrun --sdk macosx clang -arch x86_64 -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers \
  -I"${NVG_VULKAN_INCLUDE:-$HOME/nullmoth-claude/build2/build/gpu-src/mesa/include}" -I../../../native/inproc \
  test_pipeline_binary.c ../../../native/inproc/nvg_s3_keys.c ../../../native/inproc/nvg_s3_blob.c ../../../native/inproc/nvg_s3_twin.c ../../../native/inproc/nvg_s3_pipeline.c ../../../native/inproc/nvg_s3_keycache.c ../../../native/inproc/nvg_s3_compile.c \
  -o "$X/build/test_pipeline_binary"
echo "PB_BUILD PASS $X/build/test_pipeline_binary $(shasum -a256 "$X/build/test_pipeline_binary" | cut -c1-16)"
