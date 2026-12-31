#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# NVGGL E4b-0 on the Mac (no root): build/NVGGL.bundle, an x86_64 OpenGL renderer bundle that forwards every symbol of
# Apple's AppleMetalOpenGLRenderer to Apple's code and logs the GLD calls (nvggl.c), plus build/gld_spy_probe, an
# accelerated NSOpenGLView app that exercises a renderer bundle end to end. Info.plist is Apple's own with our
# identifier and executable, so whatever keys GLEngine reads stay as Apple ships them.
#   gl/gld/nvggl/build_nvggl_macos.sh            then: sudo gl/gld/nvggl/nvggl_install.sh install
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd)
O=$H/build
APPLE=/System/Library/Extensions/AppleMetalOpenGLRenderer.bundle
EXPORTS=$H/../../macos-24H241/AppleMetalOpenGLRenderer.exports.txt
B=$O/NVGGL.bundle
rm -rf "$O"; mkdir -p "$B/Contents/MacOS" "$O/gen"
fail() { echo "NVGGL_BUILD FAIL $*"; exit 1; }
# 1. the renderer we forward to must export what we forward (a newer macOS would show here first)
nm -gU -arch x86_64 "$APPLE/Contents/MacOS/AppleMetalOpenGLRenderer" | awk '{print $3}' | sort > "$O/gen/apple.txt" \
  || fail "nm of $APPLE"
sort "$EXPORTS" | diff - "$O/gen/apple.txt" > "$O/gen/apple.diff" || fail "Apple's renderer exports differ from $EXPORTS (see $O/gen/apple.diff)"
# 2. stubs and the bundle (forwarders only, exports exactly Apple's list); then libnvggl_nv.dylib, the NVIDIA takeover
#    (nvggl_nvidia.c + the GL dispatch thunks from this Mac's SDK + NGI and the EGL host), which the bundle dlopens only
#    in processes NVGGL.apps names. NGI opens the Vulkan facade next to its own image: build/libnvg_vulkan.dylib links
#    to NVGMetal's, so the dylib also works from here (a dev line in NVGGL.apps; no root needed to rebuild it).
X=$(cd "$H/../../.." && pwd)
VK=""
for d in "$X/vendor-local/Vulkan-Headers/include" "$HOME/xnu-nvg/vendor-local/Vulkan-Headers/include"; do
  [ -f "$d/vulkan/vulkan.h" ] && { VK=$d; break; }
done
[ -n "$VK" ] || fail "vulkan.h not found (vendor-local/Vulkan-Headers/include here or in ~/xnu-nvg)"
python3 -I "$H/gen_forward.py" "$EXPORTS" "$O/gen"
SDK=$(xcrun --sdk macosx --show-sdk-path)
python3 -I "$H/../gen_dispatch.py" --headers "$SDK/System/Library/Frameworks/OpenGL.framework/Headers" --out "$O/gen" > /dev/null \
  || fail "gen_dispatch"
CF="-arch x86_64 -mmacosx-version-min=13.0 -std=gnu11 -Wall -Wextra -Werror -Wno-unused-function -Wno-unused-parameter -O2 -g -fvisibility=hidden"
clang $CF -bundle -I "$O/gen" -I "$H" "$H/nvggl.c" "$O/gen/nvggl_forward.S" \
  -Wl,-exported_symbols_list,"$O/gen/apple.txt" -framework CoreFoundation -o "$B/Contents/MacOS/NVGGL" || fail "NVGGL"
nm -gU "$B/Contents/MacOS/NVGGL" | awk '{print $3}' | sort | diff - "$O/gen/apple.txt" > /dev/null \
  || fail "NVGGL does not export exactly Apple's symbols"
clang $CF -dynamiclib -install_name @rpath/libnvggl_nv.dylib -I "$O/gen" -I "$H" -I "$X/include" -I "$X/gl/egl" -I "$VK" \
  -I "$X/kernel/accel/include" "-DNVG_DEFAULT_DRIVER_VERSION=\"${NVG_DRIVER_VERSION:-620.85.02}\"" \
  "$H/nvggl_nvidia.c" "$H/nvggl_extra.S" "$H/nvggl_vsync.c" "$X/gl/egl/nvg_egl.c" "$X/native/inproc/nvg_ngi.c" -framework CoreFoundation -framework OpenGL -framework IOSurface \
  -framework IOKit -framework CoreGraphics -lobjc \
  -o "$O/libnvggl_nv.dylib" || fail "libnvggl_nv.dylib"
[ "$(nm -gU "$O/libnvggl_nv.dylib" | awk '{print $3}' | grep -c '^_nvggl_nv_')" = 3 ] || fail "libnvggl_nv.dylib exports"
codesign -s - --force "$O/libnvggl_nv.dylib" > /dev/null
ln -sfn /Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/libnvg_vulkan.dylib "$O/libnvg_vulkan.dylib"
# 3. Info.plist: Apple's, renamed
plutil -convert xml1 -o "$B/Contents/Info.plist" "$APPLE/Contents/Info.plist"
for kv in CFBundleIdentifier=com.theformidable.xnu-nvg.NVGGL CFBundleExecutable=NVGGL CFBundleName=NVGGL; do
  /usr/libexec/PlistBuddy -c "Delete :${kv%%=*}" "$B/Contents/Info.plist" 2>/dev/null || true
  /usr/libexec/PlistBuddy -c "Add :${kv%%=*} string ${kv#*=}" "$B/Contents/Info.plist"
done
codesign -s - --force "$B" > /dev/null
codesign -v "$B" || fail "signature"
# 4. the probe app
clang -arch x86_64 -mmacosx-version-min=11.0 -fobjc-arc -Wall -Werror -Wno-deprecated-declarations -O1 \
  "$H/gld_spy_probe.m" -framework Cocoa -framework OpenGL -framework Metal -o "$O/gld_spy_probe"
clang -arch x86_64 -mmacosx-version-min=13.0 -fobjc-arc -Wall -Werror -Wno-deprecated-declarations -O1 \
  "$H/extra_probe.m" -framework Cocoa -framework OpenGL -o "$O/extra_probe" || fail "extra_probe"
# 5. nvggl_publish (root runs it: chooses NVGAccelerator's OpenGL bundle)
clang -arch x86_64 -mmacosx-version-min=13.0 -Wall -Werror -O1 "$H/nvggl_publish.c" -framework IOKit -framework CoreFoundation \
  -o "$O/nvggl_publish" || fail "nvggl_publish"
echo "NVGGL_BUILD PASS $B ($(nm -gU "$B/Contents/MacOS/NVGGL" | wc -l | tr -d ' ') symbols) + $O/libnvggl_nv.dylib + $O/gld_spy_probe"
