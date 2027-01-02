#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# hacer-app-servidor.sh Basalt|PolyStrata DIR_SALIDA [PAQUETE.tar.gz]: crea la app de doble clic y su .zip. En un Mac.
# Con el paquete del motor (basalt- o strata-poly-macos-x86_64.tar.gz), la app lo lleva dentro en vez de bajarlo.
set -euo pipefail
N=$1 OUT=$2 P=${3:-}; X=$(cd "$(dirname "$0")/../.." && pwd -P); A="$OUT/$N.app"
rm -rf "$A"; mkdir -p "$A/Contents/MacOS" "$A/Contents/Resources/web"
sed "s/@MOTOR@/$N/g" "$X/tools/app-motores/servidor.sh" > "$A/Contents/MacOS/motor"
sed "s/@APP@/motor/g; s/@REF@/$(git -C "$X" rev-parse HEAD)/; s/title \"motor\"/title \"$N\"/g" "$X/tools/app-motores/arranque.sh" > "$A/Contents/MacOS/arranque"
cp "$X/tools/app-motores/chat.html" "$A/Contents/Resources/web/"
if [ -n "$P" ]; then mkdir -p "$A/Contents/Resources/motor"; cp "$P" "$A/Contents/Resources/motor/"
  (cd "$A/Contents/Resources/motor" && shasum -a 256 "${P##*/}" > SHA256SUMS); fi
chmod +x "$A/Contents/MacOS/arranque" "$A/Contents/MacOS/motor"
printf '<?xml version="1.0" encoding="UTF-8"?>\n<plist version="1.0"><dict><key>CFBundleExecutable</key><string>arranque</string><key>CFBundleIdentifier</key><string>local.xnu-nvg.%s</string><key>CFBundleName</key><string>%s</string><key>CFBundlePackageType</key><string>APPL</string><key>LSUIElement</key><true/></dict></plist>\n' "$N" "$N" > "$A/Contents/Info.plist"
codesign -f -s - --deep "$A"; codesign --verify --deep --strict "$A"
(cd "$OUT" && rm -f "$N-xnu-nvg-app.zip" SHA256SUMS && ditto -c -k --keepParent "$N.app" "$N-xnu-nvg-app.zip" && shasum -a 256 "$N-xnu-nvg-app.zip" > SHA256SUMS)
echo "APP OK $A"
