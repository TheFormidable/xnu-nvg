#!/bin/bash
# Build (and with --run, run) the NVGGL GL-E1 probe on the Mac: NVIDIA's own EGL/GL from the process's ELF runtime,
# no window system. As the logged-in user, no sudo, nothing installed, WindowServer untouched.
#   gl/egl/build_egl_probe_macos.sh [--run [--iosurface]]
# Puts build/egl_probe next to build/libnvg_ngi.dylib and build/libnvg_vulkan.dylib (NGI finds the facade there).
set -euo pipefail
[[ $(uname -s) == Darwin && $(uname -m) == x86_64 ]] || { echo "x86_64 macOS required" >&2; exit 2; }
here=$(cd "$(dirname "$0")" && pwd); X=$(cd "$here/../.." && pwd)
[ -f "$X/build/libnvg_vulkan.dylib" ] || { echo "EGL_PROBE_BUILD NO_FACADE: build/libnvg_vulkan.dylib missing" >&2; exit 2; }
bash "$X/native/build_ngi.sh" --build-only
xcrun --sdk macosx clang -arch x86_64 -mmacosx-version-min=15.0 -std=c11 -O1 -g -Wall -Wextra -Werror -I"$X/include" \
    "$here/nvg_egl.c" "$here/egl_probe.c" -L"$X/build" -lnvg_ngi -framework IOSurface -framework CoreFoundation -Wl,-rpath,@executable_path -o "$X/build/egl_probe"
echo "EGL_PROBE_BUILD PASS $X/build/egl_probe"
if [ "${1:-}" = "--run" ]; then
  [[ $(id -u) != 0 ]] || { echo "refusing to run as root" >&2; exit 2; }
  "$X/build/egl_probe" "${@:2}"
fi
