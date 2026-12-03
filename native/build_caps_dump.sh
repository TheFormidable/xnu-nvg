#!/bin/bash
# Build and (with --run) execute nvg_caps_dump: the read-only list of extensions and features NVIDIA's proprietary
# Vulkan driver offers through libnvg_vulkan.dylib. Makes a VkInstance only: no VkDevice, no submission.
#   bash native/build_caps_dump.sh                 build build/nvg_caps_dump
#   bash native/build_caps_dump.sh --run OUT.json  build, run against build/libnvg_vulkan.dylib, write OUT.json
# Run it like any other physical probe: as the logged-in user (never root), with WindowServer's PID and the NVRM
# counters recorded before and after.
set -euo pipefail
cd "$(dirname "$0")"
[[ $(uname -s) == Darwin && $(uname -m) == x86_64 ]] || { echo "Intel macOS required" >&2; exit 2; }
inc="${NVG_VULKAN_INCLUDE:-$HOME/nullmoth-claude/build2/build/gpu-src/mesa/include}"
[[ -f "$inc/vulkan/vulkan.h" ]] || { echo "vulkan.h not found under $inc (set NVG_VULKAN_INCLUDE)" >&2; exit 2; }
mkdir -p ../build
xcrun --sdk macosx clang -arch x86_64 -std=c11 -O2 -Wall -Wextra -Werror -I"$inc" inproc/nvg_caps_dump.c -o ../build/nvg_caps_dump
echo "CAPS_DUMP_BUILD PASS $(cd ../build && pwd)/nvg_caps_dump"
if [[ "${1:-}" == "--run" ]]; then
  out="${2:?--run needs an output path}"
  [[ $(id -u) != 0 ]] || { echo "refusing to run as root" >&2; exit 2; }
  ../build/nvg_caps_dump ../build/libnvg_vulkan.dylib > "$out"
  python3 -c 'import json,sys; d=json.load(open(sys.argv[1])); print("CAPS_DUMP PASS", len(d["device_extensions"]), "device extensions")' "$out"
fi
