#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# GL1 (gl/docs/00-diseno-gl-zink.md): build Mesa's Zink on the Mac at a pinned tag, unpatched, against the Khronos
# headers and NVGGL's libvulkan.1.dylib (gl/vkloader), never MoltenVK. Mesa stays outside the repository.
#   gl/zink/build_zink.sh <work dir>
# 2026-12-10 on the Mac (24H241, Xcode clang): configure and build PASS, Zink compiled with mvk-shim, no Mesa patch.
# Needs meson, ninja, mako and PyYAML (pip3 install --user meson ninja mako pyyaml; ~/Library/Python/3.9/bin on PATH).
# Mesa 26.x needs Python >= 3.10; the Mac's Xcode Python is 3.9, so the pin is the last 25.x that accepts it.
set -euo pipefail
MESA_TAG=${MESA_TAG:-mesa-25.3.6}
here=$(cd "$(dirname "$0")" && pwd)
W=${1:?usage: build_zink.sh <work dir>}; mkdir -p "$W"; W=$(cd "$W" && pwd)
export PATH="$HOME/Library/Python/3.9/bin:$PATH"
[ -d "$W/mesa/.git" ] || git clone -q --depth 1 -b "$MESA_TAG" https://gitlab.freedesktop.org/mesa/mesa.git "$W/mesa"
[ "$(git -C "$W/mesa" describe --tags --exact-match 2>/dev/null)" = "$MESA_TAG" ] || { echo "ZINK_BUILD FAIL: $W/mesa is not $MESA_TAG"; exit 1; }
rm -rf "$W/build"
# Zink on darwin includes MoltenVK/mvk_*.h; mvk-shim brings in only <vulkan/vulkan.h> and leaves MVK_VERSION undefined.
meson setup "$W/build" "$W/mesa" -Dbuildtype=release -Dgallium-drivers=zink -Dvulkan-drivers= -Dplatforms= \
    -Dglx=disabled -Degl=disabled -Dgles1=disabled -Dgles2=disabled -Dllvm=disabled \
    -Dmoltenvk-dir="$here/mvk-shim"
ninja -C "$W/build"
# On darwin Mesa 25.3 builds no GL library without GLX (X11) or EGL, and refuses -Degl=enabled ("EGL requires DRI,
# Haiku, Windows or Android"): GL1's frontend is Mesa's state tracker driven directly, linked from these archives.
for a in src/gallium/drivers/zink/libzink.a src/mesa/glapi/shared-glapi/libglapi.a; do
    [ -s "$W/build/$a" ] || { echo "ZINK_BUILD FAIL: no $a"; exit 1; }
done
echo "ZINK_BUILD PASS $MESA_TAG $W/build (libzink.a, libglapi.a)"
