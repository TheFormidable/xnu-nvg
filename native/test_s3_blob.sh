#!/bin/bash
# Host test (Linux and macOS): the S3 pipeline binary builder (inproc/nvg_s3_blob.c). No GPU.
set -euo pipefail
cd "$(dirname "$0")/inproc"
out="${TMPDIR:-/tmp}/nvg_s3_blob_tool.$$"
trap 'rm -f "$out"' EXIT
cc=(${CC:-cc})
[[ $(uname -s) == Darwin ]] && cc=(xcrun clang)
"${cc[@]}" -std=c11 -O2 -Wall -Wextra -Werror -Wpedantic nvg_s3_blob.c s3_blob_tool.c -o "$out"
python3 -I test_s3_blob.py "$out"
