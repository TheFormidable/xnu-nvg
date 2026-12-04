#!/bin/bash
# Host test (Linux and macOS): the S3 pipeline binary builder (inproc/nvg_s3_blob.c) and twin (inproc/nvg_s3_twin.c). No GPU.
set -euo pipefail
cd "$(dirname "$0")/inproc"
out="${TMPDIR:-/tmp}/nvg_s3_blob_tool.$$"
trap 'rm -f "$out"' EXIT
cc=(${CC:-cc})
[[ $(uname -s) == Darwin ]] && cc=(xcrun clang)
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic nvg_s3_blob.c s3_blob_tool.c -o "$out"
python3 -I test_s3_blob.py "$out"
# nvg_s3_twin (S3 graphics keys, pb24): builds and refuses as specified; spirv-val when installed
tw="${TMPDIR:-/tmp}/nvg_s3_twin.$$"; mkdir -p "$tw.d"
trap 'rm -rf "$out" "$tw" "$tw.d"' EXIT
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic nvg_s3_twin.c test_s3_twin.c -o "$tw"
"$tw" "$tw.d"
if command -v spirv-val >/dev/null; then for f in "$tw.d"/*.spv; do spirv-val --target-env vulkan1.0 "$f"; done; echo "TWIN spirv-val PASS"; fi
