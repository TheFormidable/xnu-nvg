#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# NVGGL E4b-0 on the Mac (no root): build/NVGGL.bundle, an x86_64 OpenGL renderer bundle that forwards every symbol of
# Apple's AppleMetalOpenGLRenderer to Apple's code and logs the GLD calls (nvggl.c), plus build/gld_spy_probe, an
# accelerated NSOpenGLView app that exercises a renderer bundle end to end. Info.plist is Apple's own with our
# identifier and executable, so whatever keys GLEngine reads stay as Apple ships them.
#   bash gl/gld/nvggl/build_nvggl_macos.sh            then: sudo gl/gld/nvggl/nvggl_install.sh install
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
# 2. stubs and the bundle
python3 -I "$H/gen_forward.py" "$EXPORTS" "$O/gen"
clang -arch x86_64 -mmacosx-version-min=11.0 -std=gnu11 -Wall -Wextra -Werror -O2 -g -fvisibility=hidden -bundle \
  -I "$O/gen" "$H/nvggl.c" "$O/gen/nvggl_forward.S" -framework CoreFoundation -o "$B/Contents/MacOS/NVGGL"
nm -gU "$B/Contents/MacOS/NVGGL" | awk '{print $3}' | sort | diff - "$O/gen/apple.txt" > /dev/null \
  || fail "NVGGL does not export exactly Apple's symbols"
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
  "$H/gld_spy_probe.m" -framework Cocoa -framework OpenGL -o "$O/gld_spy_probe"
echo "NVGGL_BUILD PASS $B ($(nm -gU "$B/Contents/MacOS/NVGGL" | wc -l | tr -d ' ') symbols) + $O/gld_spy_probe"
