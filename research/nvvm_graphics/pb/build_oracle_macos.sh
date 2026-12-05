#!/bin/bash
# Build pb41's layout oracle (layout_oracle.c) for the in-process ICD (Intel macOS): build/layout_oracle. It links
# NVGMetal's own device layer (metal/core nvg_device.c, nvg_queue.c, nvg_exec.c), so the pipeline layouts it measures
# are the ones NVGMetal binds. oracle/oracle_spv.h is generated in the cloud (oracle/gen_oracle_spv.sh).
set -euo pipefail
cd "$(dirname "$0")"
[[ $(uname -s) == Darwin && $(uname -m) == x86_64 ]] || { echo "Intel macOS required" >&2; exit 2; }
X=$(cd ../../.. && pwd)
mkdir -p "$X/build"
xcrun --sdk macosx clang -arch x86_64 -std=c11 -O2 -Wall -Wextra -Werror -Wno-missing-field-initializers -pthread \
  -I"${NVG_VULKAN_INCLUDE:-$HOME/nullmoth-claude/build2/build/gpu-src/mesa/include}" -I"$X/metal/core" -I"$X/native/inproc" \
  layout_oracle.c "$X/metal/core/nvg_device.c" "$X/metal/core/nvg_queue.c" "$X/metal/core/nvg_exec.c" \
  "$X/native/inproc/nvg_s3_keycache.c" "$X/native/inproc/nvg_s3_blob.c" -o "$X/build/layout_oracle"
echo "ORACLE_BUILD PASS $X/build/layout_oracle $(shasum -a256 "$X/build/layout_oracle" | cut -c1-16)"
