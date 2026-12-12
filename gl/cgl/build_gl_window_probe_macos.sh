#!/bin/bash
# Build (and with --run, run) the NVGGL E4a probe: NVIDIA's GL in an ordinary window through an IOSurface.
#   gl/cgl/build_gl_window_probe_macos.sh [--run]
# As the logged-in user (a window opens for ~5 s), no sudo, nothing installed, WindowServer untouched.
set -euo pipefail
[[ $(uname -s) == Darwin && $(uname -m) == x86_64 ]] || { echo "x86_64 macOS required" >&2; exit 2; }
here=$(cd "$(dirname "$0")" && pwd); X=$(cd "$here/../.." && pwd)
[ -f "$X/build/libnvg_vulkan.dylib" ] || { echo "GLWIN_BUILD NO_FACADE: build/libnvg_vulkan.dylib missing" >&2; exit 2; }
bash "$X/native/build_ngi.sh" --build-only
xcrun --sdk macosx clang -arch x86_64 -mmacosx-version-min=15.0 -std=c11 -O1 -g -Wall -Wextra -Werror -c "$X/gl/egl/nvg_egl.c" \
    -o "$X/build/nvg_egl_win.o"
xcrun --sdk macosx clang -arch x86_64 -mmacosx-version-min=15.0 -fobjc-arc -O1 -g -Wall -Wextra -Werror -Wno-four-char-constants \
    -I"$X/include" -I"$X/gl/egl" "$X/build/nvg_egl_win.o" "$here/gl_window_probe.m" \
    -framework AppKit -framework QuartzCore -framework IOSurface -L"$X/build" -lnvg_ngi -Wl,-rpath,@executable_path -o "$X/build/gl_window_probe"
echo "GLWIN_BUILD PASS $X/build/gl_window_probe"
if [ "${1:-}" = "--run" ]; then
  [[ $(id -u) != 0 ]] || { echo "refusing to run as root" >&2; exit 2; }
  perl -e 'alarm 120; exec @ARGV' "$X/build/gl_window_probe"
fi
