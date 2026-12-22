#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# compilar.sh: from a fresh clone to an installable package in one command, on any Intel Mac (macOS 15, no GPU needed,
# nothing installed in the system). It assumes no particular machine: no user name, no fixed folders, no keys.
#   tools/compilar.sh [VERSIÓN]
#     0. tools/toolchain.sh: LLVM, xz, zstd, cmake and Python prebuilt in vendor-local (no Homebrew/MacPorts needed)
#     1. tools/build-independent.sh all --install-tools: Command Line Tools, Metal Toolchain, and the pinned sources (NVIDIA OGKM, Vulkan-Headers, NVIDIA's .run, checked
#        by SHA-256), then the kexts, the runtime, air2nvvm and NVGMetal
#     2. NVGGL (OpenGL), NVGVideo (VideoToolbox plugin) and the Khronos Vulkan loader for apps
#     3. build/tanda-VERSIÓN: the layout tools/tanda_final.sh and tools/xnvg install, plus NVIDIA's GSP firmware
#        (unmodified, from the same verified .run) with its SHA256SUMS
#     4. signature: with the B2 chain if this Mac has one (XNVG_FIRMA, default ~/xnu-nvg-signing, made by
#        tools/make_amfi_anchor.sh); otherwise ad hoc, and the package is marked AMFI-OFF so xnvg instalar writes
#        the AMFI boot-args the driver then needs
#     5. tools/paquete.sh: build/paquete/xnu-nvg-VERSIÓN.{tar.gz,pkg,sha256}
#   Ends with "COMPILAR PASS <paquete>" or the step that failed and its log (build/compilar-logs/).
#   The same script runs in GitHub Actions (.github/workflows/compilar.yml) on GitHub's Intel macOS runner.
set -euo pipefail
X=$(cd "$(dirname "$0")/.." && pwd -P)
cd "$X"
VER=${1:-$(git describe --tags --always 2>/dev/null || date +%Y%m%d)}
DRV=${NVG_DRIVER_VERSION:-$(python3 -I -c 'import sys; sys.path.insert(0, "."); import driver_versions as d; print(d.DEFAULT_VERSION)' 2>/dev/null || echo 620.85.02)}
L=$X/build/compilar-logs; mkdir -p "$L"
OUT=$X/build/independent
T=$X/build/tanda-$VER
step() {   # name command...: log to build/compilar-logs/name.log, with a line every 5 minutes so a long step shows life
  local n=$1 pid hb; shift; echo "== $n"
  "$@" > "$L/$n.log" 2>&1 & pid=$!
  ( while sleep 300; do echo "   ... $n sigue: $(tail -n 1 "$L/$n.log" | cut -c1-160)"; done ) & hb=$!
  if wait "$pid"; then kill "$hb" 2>/dev/null; wait "$hb" 2>/dev/null || true; tail -n 1 "$L/$n.log"
  else kill "$hb" 2>/dev/null; wait "$hb" 2>/dev/null || true; tail -n 25 "$L/$n.log"; echo "COMPILAR FAIL en $n (registro: $L/$n.log)"; exit 1; fi
}
have() { command -v "$1" >/dev/null 2>&1; }

[ "$(uname -s)-$(uname -m)" = Darwin-x86_64 ] || { echo "COMPILAR FAIL: hace falta un Mac Intel (o un runner macOS x86_64)"; exit 2; }
[ "$(id -u)" != 0 ] || { echo "COMPILAR FAIL: sin sudo (lo pide solo cuando instala herramientas)"; exit 2; }

if [ "${XNVG_SYSTEM_TOOLS:-0}" != 1 ]; then . "$X/tools/toolchain.sh" || { echo "COMPILAR FAIL: no pude preparar las herramientas"; exit 1; }; fi
step dependencias-y-nucleo bash tools/build-independent.sh all --install-tools
if ! have cmake; then
  if have port; then sudo port -N install cmake; elif have brew; then brew install cmake; else echo "COMPILAR FAIL: falta cmake"; exit 1; fi
fi
VKI=$X/vendor-local/Vulkan-Headers/include; [ -d "$VKI" ] || VKI=$(find "$X/vendor-local" -maxdepth 3 -type d -path '*Vulkan-Headers/include' | head -1)
step opengl bash gl/gld/nvggl/build_nvggl_macos.sh
step video sh metal/video/vtplugin/build_vtplugin.sh "$X/build/vtplugin" "$VKI"
step vulkan-loader bash tools/build_vkloader.sh

echo "== tanda $T"
rm -rf "$T"; mkdir -p "$T"/{nvgrm,nvgdisplay,nvga,nvgfb,nvgmetal,nvggl,vtplugin,firmware}
one() { find "$1" -maxdepth 3 -name "$2" -type d | head -1; }   # first DIR/**/NAME
cp -R "$OUT/kernel/nvgrm/XnuNvgRM.kext" "$OUT/kernel/nvgrm/SHA256SUMS" "$T/nvgrm/"
cp -R "$OUT/kernel/nvgdisplay/NVGDisplay.kext" "$OUT/kernel/nvgdisplay/SHA256SUMS" "$T/nvgdisplay/"
cp -R "$OUT/kernel/nvgaccelerator/." "$T/nvga/"
K=$(one "$OUT/kernel/nvgframebuffer" NVGFramebuffer.kext); [ -n "$K" ] || { echo "COMPILAR FAIL: sin NVGFramebuffer.kext"; exit 1; }
cp -R "$K" "$T/nvgfb/"
B=$OUT/metal/install/NVGMetal.bundle   # packed by make_bundle.sh (ELF closure inside); the bare frontal is not installable
[ -d "$B" ] || { echo "COMPILAR FAIL: sin $B (mira nvgmetal-package en $OUT/build-summary.txt)"; exit 1; }
cp -R "$B" "$T/nvgmetal/"
G=gl/gld/nvggl/build   # where build_nvggl_macos.sh writes
cp -R "$G/NVGGL.bundle" "$T/nvggl/"; cp "$G/libnvggl_nv.dylib" "$G/nvggl_publish" "$T/nvggl/"
cp -R build/vtplugin/NVGVideoDecoder.bundle "$T/vtplugin/"
F=$X/vendor-local/$DRV/firmware; [ -f "$F/manifest.json" ] || { echo "COMPILAR FAIL: sin firmware extraído en $F"; exit 1; }
mkdir -p "$T/firmware/$DRV"; cp "$F"/*.bin "$F/manifest.json" "$T/firmware/$DRV/"
(cd "$T/firmware/$DRV" && shasum -a 256 ./*.bin manifest.json > SHA256SUMS)
echo "$DRV" > "$T/DRIVER"
# HDMI/DP audio (NMHDA, GPL-3.0, inert until sysctl debug.nmhda_on=1): the tanda Isaac validates carries it. Lilu 1.7.2
# (BSD-3) and MacKernelSDK are only build inputs; the user's OpenCore already has its own Lilu.
fetch() { [ -f "$2" ] || curl -fsSL -o "$2" "$1"; echo "$3  $2" | shasum -a 256 -c --quiet || { rm -f "$2"; echo "COMPILAR FAIL: SHA-256 de $1"; exit 1; }; }
L=$X/vendor-local/lilu-1.7.2; mkdir -p "$L"
for v in DEBUG:e95df95d82e8b151047abf359ecd9c853755c59293e19dfcc3907da8fbd8cf89 RELEASE:53967d7dcfaab01023a33df2e969a89522f13d6654a6a56ac4711b62dabf3ab8; do
  fetch "https://github.com/acidanthera/Lilu/releases/download/1.7.2/Lilu-1.7.2-${v%:*}.zip" "$L/${v%:*}.zip" "${v#*:}"
  rm -rf "$L/${v%:*}"; unzip -q "$L/${v%:*}.zip" -d "$L/${v%:*}"
done
MKS=$X/vendor-local/MacKernelSDK; MKC=3f750085caa17ec3a7880f11c11bf4f48cd6a164
[ -d "$MKS/.git" ] || git clone -q https://github.com/acidanthera/MacKernelSDK "$MKS"
git -C "$MKS" checkout -q "$MKC"
rm -rf "$X/build/nmhda"; step audio-hdmi bash kernel/audio/nmhda/build.sh "$L/DEBUG/Lilu.kext" "$MKS" "$X/build/nmhda"
mkdir -p "$T/nmhda"; cp -R "$X/build/nmhda/NMHDA.kext" "$T/nmhda/"; cp kernel/audio/nmhda/LICENSE "$T/nmhda/"
(cd "$T/nmhda" && find NMHDA.kext -type f | sort | while read -r f; do shasum -a 256 "$f"; done > SHA256SUMS)
export NVG_EXTRA_KEXTS="$L/RELEASE:${NVG_EXTRA_KEXTS:-/Volumes/EFI/EFI/OC/Kexts}"   # check_paquete: NMHDA's Lilu

KD=${XNVG_FIRMA:-$HOME/xnu-nvg-signing}; KC=$KD/signing.keychain-db
if [ -f "$KC" ]; then
  [ -f "$KD/keychain.pass" ] && security unlock-keychain -p "$(cat "$KD/keychain.pass")" "$KC"
  H=$(security find-identity -v -p codesigning "$KC" | awk 'NR==1{print $2}')
  [ -n "$H" ] || { echo "COMPILAR FAIL: $KC no tiene identidad de firma"; exit 1; }
  step firma-metal bash metal/install/nvgmetal_elfsign.sh "$T/nvgmetal/NVGMetal.bundle" "$H" "$KC"
  step firma-resto bash tools/install/b2_sign_extra.sh "$T" "$H" "$KC"
  for k in "$KD"/*AnchorInjector*.kext "$KD"/out/*AnchorInjector*.kext; do [ -d "$k" ] && { mkdir -p "$T/efi-kexts"; cp -R "$k" "$T/efi-kexts/AnchorInjector.kext"; break; }; done
  echo b2 > "$T/FIRMA"
else
  echo adhoc > "$T/FIRMA"; : > "$T/AMFI-OFF"
  echo "   firma ad hoc: xnvg instalar pondrá AMFI apagado en boot-args (para AMFI encendido: tools/make_amfi_anchor.sh)"
fi
(cd "$T" && find . -type f ! -name SHA256SUMS ! -name AMFI-OFF ! -path './firmware/*' | sort | sed 's#^\./##' | while read -r f; do shasum -a 256 "$f"; done > SHA256SUMS)
step comprobar bash tools/check_paquete.sh "$T"   # símbolos de los kexts, +x, una sola versión de NVIDIA (reinicio15)
step paquete bash tools/paquete.sh "$T" "$VER"
# the published package, completed on a copy from NVIDIA's real .run exactly as a user's Mac does it
rm -rf "$X/build/prueba-instalar"; cp -Rp "$X/build/paquete/xnu-nvg-$VER" "$X/build/prueba-instalar"
step poner-nvidia bash "$X/build/prueba-instalar/tools/nvidia.sh" poner "$X/build/prueba-instalar/payload"
if [ "${CI:-}" = true ] && sudo -n true 2>/dev/null; then   # CI only: signed as root with a throwaway CA, as xnvg instalar does
  step firmar sudo env XNVG_SIGNING_DIR="$(mktemp -d /tmp/xnvg-ca.XXXXXX)/ca" bash "$X/build/prueba-instalar/tools/firmar.sh" "$X/build/prueba-instalar/payload"
  sudo rm -rf "$X/build/prueba-instalar"
fi
step sin-nvidia env XNVG_SIN_NVIDIA=1 bash tools/check_paquete.sh "$X/build/paquete/xnu-nvg-$VER"
echo "COMPILAR PASS $X/build/paquete/xnu-nvg-$VER.tar.gz"
