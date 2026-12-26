#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Prepara las bibliotecas CUDA de este Mac (una vez, sin sudo) y las enlaza en ./cuda.
set -euo pipefail
H=$(cd "$(dirname "$0")" && pwd -P); R=$HOME/xnu-nvg-motores/xnu-nvg
[ "$(uname -s)-$(uname -m)" = Darwin-x86_64 ] || { echo "Hace falta un Mac Intel"; exit 1; }
xcrun --sdk macosx --show-sdk-path >/dev/null 2>&1 || { xcode-select --install; echo "Instala las Command Line Tools y vuelve a ejecutar esto."; exit 1; }
xattr -dr com.apple.quarantine "$H" 2>/dev/null || true
if [ ! -d "$R/.git" ]; then git init -q "$R"; git -C "$R" remote add origin https://github.com/TheFormidable/xnu-nvg; fi
git -C "$R" fetch -q --depth 1 origin @REF@; git -C "$R" checkout -q FETCH_HEAD
NVG_TOOLKIT_NO_EXTRAS=1 NVG_VENDOR_ROOT="$R/vendor-local" "$R/tools/xnvg-cuda" setup
ln -sfn "$R/build" "$H/cuda"
echo "LISTO. Los programas están en $H/bin"
