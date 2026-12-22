#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# paquete.sh: turn a validated tanda (build/reinicioN-usb, as tools/tanda_final.sh installs it) into what a user downloads.
#   tools/paquete.sh DIR [VERSION]   (on the Mac, no sudo) -> build/paquete/
#     xnu-nvg-VERSION.tar.gz   tar -xzf ... && cd xnu-nvg-VERSION && sudo ./instalar.command
#     xnu-nvg-VERSION.pkg      double click (Installer.app); its postinstall runs "xnvg instalar" on the payload
#   Inside: payload/ (DIR without NVIDIA's libraries and firmware: tools/nvidia.sh puts them back at install), the install scripts of the repository at their usual paths, the Vulkan for
#   apps libraries of build/, and SHA256SUMS over everything. Nothing is installed here. set -eu
X=$(cd "$(dirname "$0")/.." && pwd)
D=$(cd "${1:?uso: tools/paquete.sh DIR [VERSION]}" && pwd)
VER=${2:-$(git -C "$X" describe --tags --always 2>/dev/null || date +%Y%m%d)}
O=$X/build/paquete; P=$O/xnu-nvg-$VER
rm -rf "$P"; mkdir -p "$P"
FILES="tools/xnvg tools/tanda_final.sh tools/vulkan-apps.sh tools/install/b2_usb.sh kernel/k1/k1_usb.sh
  kernel/k1/install_firmware.sh kernel/accel/kext/install_auxkc.sh kernel/nvgfb/mac/aux_nvgfb.sh
  metal/install/nvgmetal_install.sh metal/install/nvgmetal_bundle.sh gl/gld/nvggl/nvggl_install.sh
  tools/check_paquete.sh tools/check_kext_undef.sh tools/nvidia.sh driver_versions.py"
for f in $FILES; do mkdir -p "$P/$(dirname "$f")"; cp -p "$X/$f" "$P/$f"; done
for f in build/libnvg_vkapps.dylib build/libnvg_vkredirect.dylib build/vkloader/libvulkan.1.dylib; do
  [ -f "$X/$f" ] && { mkdir -p "$P/$(dirname "$f")"; cp -p "$X/$f" "$P/$f"; }
done
cp -Rp "$D" "$P/payload"; rm -f "$P/payload/instalar.log" "$P/payload/vuelta-atras.txt"
echo "$VER" > "$P/payload/VERSION"
# Nothing of NVIDIA's travels in the package: the user's Mac takes it from NVIDIA's .run (tools/nvidia.sh).
# XNVG_CON_NVIDIA=1 keeps it (a copy for this Mac only, never to publish).
if [ "${XNVG_CON_NVIDIA:-0}" != 1 ]; then
  bash "$X/tools/nvidia.sh" quitar "$P/payload" "$(cat "$P/payload/DRIVER" 2>/dev/null || true)"
  if [ "$(uname -s)" = Darwin ]; then
    Z=$X/vendor-local/toolchain/env; [ -f "$Z/lib/libzstd.a" ] || Z=${XNVG_ZSTD_PREFIX:?falta libzstd.a: compila con tools/compilar.sh o define XNVG_ZSTD_PREFIX}
    clang -arch x86_64 -mmacosx-version-min=15.0 -O2 -Wall -Wextra -Werror -I"$Z/include" "$X/tools/nvg_unzstd.c" "$Z/lib/libzstd.a" -o "$P/tools/nvg_unzstd"
    codesign -s - --force "$P/tools/nvg_unzstd"
    printf 'nvg_unzstd enlaza libzstd (BSD-3-Clause, Copyright (c) Meta Platforms, Inc. and affiliates): https://github.com/facebook/zstd/blob/dev/LICENSE\n' > "$P/tools/nvg_unzstd.LICENSE"
  fi
fi
printf '#!/bin/bash\n# Doble clic o: sudo ./instalar.command\ncd "$(dirname "$0")" && exec sudo tools/xnvg instalar\n' > "$P/instalar.command"
chmod +x "$P/instalar.command" "$P/tools/xnvg"
(cd "$P" && find . -type f ! -name SHA256SUMS | sort | sed 's#^\./##' | while read -r f; do shasum -a 256 "$f"; done > SHA256SUMS)
tar -czf "$O/xnu-nvg-$VER.tar.gz" -C "$O" "xnu-nvg-$VER"
echo "PAQUETE $O/xnu-nvg-$VER.tar.gz"
if command -v pkgbuild >/dev/null; then
  S=$O/pkg-scripts; rm -rf "$S"; mkdir -p "$S"
  # Installer.app runs this as root after copying the payload. Same checks and messages as the terminal install.
  printf '#!/bin/bash\nexec "/Library/Application Support/xnu-nvg/paquete/%s/tools/xnvg" instalar >> /var/log/xnu-nvg-install.log 2>&1\n' "$VER" > "$S/postinstall"
  chmod +x "$S/postinstall"
  pkgbuild --root "$P" --install-location "/Library/Application Support/xnu-nvg/paquete/$VER" --scripts "$S" \
    --identifier org.theformidable.xnu-nvg --version "$VER" "$O/xnu-nvg-$VER.pkg" >/dev/null
  echo "PAQUETE $O/xnu-nvg-$VER.pkg (registro de la instalación: /var/log/xnu-nvg-install.log)"
fi
(cd "$O" && shasum -a 256 xnu-nvg-"$VER".* > "xnu-nvg-$VER.sha256")
echo "PAQUETE PASS $VER"
