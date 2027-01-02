#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# hacer-app-llama.sh LLAMA_CPP_SRC CHAT_HTML DIR_SALIDA: compila llama-server (toolkit ya montado, el de XNU_NVG_VENDOR_ROOT)
# y crea llama.cpp.app y su .zip. JOBS=2 por defecto. ARCHS: las arquitecturas de la tarjeta; por defecto todas las series
# que el driver de NVIDIA sirve (sm_75 GTX 16/RTX 20, sm_80 RTX 30/40, y PTX de sm_90 que el driver compila para las RTX 50).
set -euo pipefail
L=$1 WEB=$2 OUT=$3; X=$(cd "$(dirname "$0")/../.." && pwd -P); C=/Users/Shared/xnu-nvg-motores/xnu-nvg/build
"$X/tools/xnvg-cuda" cmake -S "$L" -B "$L/build-app" -DCMAKE_BUILD_TYPE=Release -DGGML_CUDA=ON -DGGML_METAL=OFF -DGGML_OPENMP=OFF \
  -DGGML_NATIVE=OFF -DGGML_AVX=ON -DGGML_AVX2=ON -DGGML_FMA=ON -DGGML_F16C=ON -DGGML_BMI2=ON -DLLAMA_CURL=OFF -DLLAMA_OPENSSL=OFF \
  "-DCMAKE_CUDA_ARCHITECTURES=${ARCHS:-75;80;90}" -DBUILD_SHARED_LIBS=OFF -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0 -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON "-DCMAKE_INSTALL_RPATH=$C"
"$X/tools/xnvg-cuda" cmake --build "$L/build-app" --target llama-server -j "${JOBS:-2}"
A="$OUT/llama.cpp.app"; rm -rf "$A"; mkdir -p "$A/Contents/MacOS" "$A/Contents/Resources/web"
cp "$L/build-app/bin/llama-server" "$A/Contents/MacOS/"; cp "$WEB" "$A/Contents/Resources/web/chat.html"; cp "$L/LICENSE" "$A/Contents/Resources/"
cp "$X/tools/app-motores/chat-llama.sh" "$A/Contents/MacOS/chat"
sed "s/@APP@/chat/g; s/@REF@/$(git -C "$X" rev-parse HEAD)/; s/title \"chat\"/title \"llama.cpp\"/g" "$X/tools/app-motores/arranque.sh" > "$A/Contents/MacOS/arranque"
chmod +x "$A/Contents/MacOS/arranque" "$A/Contents/MacOS/chat"
printf '<?xml version="1.0" encoding="UTF-8"?>\n<plist version="1.0"><dict><key>CFBundleExecutable</key><string>arranque</string><key>CFBundleIdentifier</key><string>local.xnu-nvg.llama</string><key>CFBundleName</key><string>llama.cpp</string><key>CFBundlePackageType</key><string>APPL</string><key>LSUIElement</key><true/></dict></plist>\n' > "$A/Contents/Info.plist"
codesign -f -s - --deep "$A"; codesign --verify --deep --strict "$A"
(cd "$OUT" && rm -f llama.cpp-xnu-nvg-app.zip && ditto -c -k --keepParent llama.cpp.app llama.cpp-xnu-nvg-app.zip && shasum -a 256 llama.cpp-xnu-nvg-app.zip > SHA256SUMS)
echo "APP OK $A"
