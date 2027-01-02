#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# hacer-app-strata.sh DIR_SALIDA [strata-macos-x86_64.tar.gz]: crea «Strata CUDA.app» (arranque + instalar-strata.sh) y
# su .zip. En un Mac. Con el paquete del motor, la app lo lleva dentro (Resources/motor) en vez de bajar el de la Release.
set -euo pipefail
OUT=$1 P=${2:-}; X=$(cd "$(dirname "$0")/../.." && pwd -P); A="$OUT/Strata CUDA.app"
rm -rf "$A"; mkdir -p "$A/Contents/MacOS"
if [ -n "$P" ]; then mkdir -p "$A/Contents/Resources/motor"; cp "$P" "$A/Contents/Resources/motor/strata-macos-x86_64.tar.gz"
  (cd "$A/Contents/Resources/motor" && shasum -a 256 strata-macos-x86_64.tar.gz > SHA256SUMS); fi
cp "$X/tools/app-motores/instalar-strata.sh" "$A/Contents/MacOS/strata"
sed "s/@APP@/strata/g; s/@REF@/$(git -C "$X" rev-parse HEAD)/; s/title \"strata\"/title \"Strata CUDA\"/g" "$X/tools/app-motores/arranque.sh" > "$A/Contents/MacOS/arranque"
chmod +x "$A/Contents/MacOS/arranque" "$A/Contents/MacOS/strata"
printf '<?xml version="1.0" encoding="UTF-8"?>\n<plist version="1.0"><dict><key>CFBundleExecutable</key><string>arranque</string><key>CFBundleIdentifier</key><string>local.xnu-nvg.strata</string><key>CFBundleName</key><string>Strata CUDA</string><key>CFBundlePackageType</key><string>APPL</string><key>LSUIElement</key><true/></dict></plist>\n' > "$A/Contents/Info.plist"
codesign -f -s - --deep "$A"; codesign --verify --deep --strict "$A"
(cd "$OUT" && rm -f Strata-CUDA-app.zip && ditto -c -k --keepParent "Strata CUDA.app" Strata-CUDA-app.zip && shasum -a 256 Strata-CUDA-app.zip > SHA256SUMS)
echo "APP OK $A"
