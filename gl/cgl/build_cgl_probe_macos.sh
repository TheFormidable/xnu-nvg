#!/bin/bash
# Build (and with --run, run) the NVGGL E3a probe: a CGL context whose dispatch table NVIDIA's GL serves.
#   gl/cgl/build_cgl_probe_macos.sh [--run]
# Generates the dispatch thunks from this Mac's SDK (gl/gld/gen_dispatch.py), then build/cgl_probe next to
# build/libnvg_ngi.dylib and build/libnvg_vulkan.dylib. As the logged-in user, no sudo, nothing installed.
set -euo pipefail
[[ $(uname -s) == Darwin && $(uname -m) == x86_64 ]] || { echo "x86_64 macOS required" >&2; exit 2; }
here=$(cd "$(dirname "$0")" && pwd); X=$(cd "$here/../.." && pwd)
[ -f "$X/build/libnvg_vulkan.dylib" ] || { echo "CGL_PROBE_BUILD NO_FACADE: build/libnvg_vulkan.dylib missing" >&2; exit 2; }
bash "$X/native/build_ngi.sh" --build-only
gen="$X/build/cgl-dispatch"; sdk=$(xcrun --sdk macosx --show-sdk-path)
python3 -I "$X/gl/gld/gen_dispatch.py" --headers "$sdk/System/Library/Frameworks/OpenGL.framework/Headers" --out "$gen" >/dev/null
xcrun --sdk macosx clang -arch x86_64 -mmacosx-version-min=15.0 -std=c11 -O1 -g -Wall -Wextra -Werror -Wno-unused-function \
    -Wno-unused-parameter -I"$X/include" -I"$X/gl/egl" -I"$gen" "$X/gl/egl/nvg_egl.c" "$here/cgl_takeover_probe.c" \
    -framework OpenGL -L"$X/build" -lnvg_ngi -Wl,-rpath,@executable_path -o "$X/build/cgl_probe"
echo "CGL_PROBE_BUILD PASS $X/build/cgl_probe"
if [ "${1:-}" = "--run" ]; then
  [[ $(id -u) != 0 ]] || { echo "refusing to run as root" >&2; exit 2; }
  perl -e 'alarm 120; exec @ARGV' "$X/build/cgl_probe"
fi
