#!/bin/bash
# Build the NGI v1 first slice (native/inproc/nvg_ngi.c) as libnvg_ngi.dylib next to libnvg_vulkan.dylib, and its test.
#   bash native/build_ngi.sh          build build/libnvg_ngi.dylib and build/test_nvg_ngi; run the refusal checks
#   bash native/build_ngi.sh --run [FACADE]   also open the real facade: FACADE, else $NVG_RUNTIME_LIB, else
#                                            build/libnvg_vulkan.dylib of this checkout. One VkInstance, no VkDevice.
# Run it like any other physical probe: as the logged-in user (never root), WindowServer PID and NVRM counters recorded.
set -euo pipefail
cd "$(dirname "$0")"
[[ $(uname -s) == Darwin && $(uname -m) == x86_64 ]] || { echo "x86_64 macOS required" >&2; exit 2; }
inc="${NVG_VULKAN_INCLUDE:-$(cd .. && pwd)/vendor-local/Vulkan-Headers/include}"
[[ -f "$inc/vulkan/vulkan.h" ]] || { echo "vulkan.h not found under $inc (set NVG_VULKAN_INCLUDE)" >&2; exit 2; }
mkdir -p ../build
cflags=(-arch x86_64 -std=c11 -O2 -Wall -Wextra -Werror -I"$inc" -I../include "-DNVG_DEFAULT_DRIVER_VERSION=\"${NVG_DRIVER_VERSION:-620.85.02}\"")
xcrun --sdk macosx clang "${cflags[@]}" -dynamiclib -install_name @rpath/libnvg_ngi.dylib inproc/nvg_ngi.c -o ../build/libnvg_ngi.dylib
xcrun --sdk macosx clang "${cflags[@]}" inproc/test_nvg_ngi.c -L../build -lnvg_ngi -Wl,-rpath,@executable_path -o ../build/test_nvg_ngi
echo "NGI_BUILD PASS $(cd ../build && pwd)/libnvg_ngi.dylib"
if [ "$#" -gt 0 ] && [ "$1" = "--build-only" ]; then
  echo "NGI_BUILD_ONLY PASS: test executable compiled, not run"
elif [ "$#" -gt 0 ] && [ "$1" = "--run" ]; then
  [[ $(id -u) != 0 ]] || { echo "refusing to run as root" >&2; exit 2; }
  facade="${2:-${NVG_RUNTIME_LIB:-$(cd ../build && pwd)/libnvg_vulkan.dylib}}"
  [[ -f "$facade" ]] || { echo "facade not found: $facade (pass its path or set NVG_RUNTIME_LIB)" >&2; exit 2; }
  NVG_RUNTIME_LIB="$facade" ../build/test_nvg_ngi
else
  ../build/test_nvg_ngi
fi
