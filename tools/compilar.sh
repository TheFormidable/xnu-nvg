#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# compilar.sh: from a fresh clone to an installable package in one command, on any Intel Mac (macOS 15, no GPU needed,
# nothing installed in the system). It assumes no particular machine: no user name, no fixed folders, no keys.
#   tools/compilar.sh [VERSIÓN]
#   XNVG_CON_NVIDIA=1 tools/compilar.sh VERSIÓN   the complete .pkg for this Mac (NVIDIA's files and DLSS inside, not to be
#        published): paquete.sh then opens it and checks it like the installer does (tools/verificar_paquete.sh)
#     0. tools/toolchain.sh: LLVM, xz, zstd, cmake and Python prebuilt in vendor-local (no Homebrew/MacPorts needed)
#     1. tools/build-independent.sh all --install-tools: Command Line Tools, Metal Toolchain, and the pinned sources (NVIDIA OGKM, Vulkan-Headers, NVIDIA's .run, checked
#        by SHA-256), then the kexts, the runtime, air2nvvm and NVGMetal
#     2. NVGGL (OpenGL), NVGVideo (VideoToolbox plugin) and the Khronos Vulkan loader for apps
#     3. build/tanda-VERSIÓN: the layout tools/tanda_final.sh and tools/xnvg install, plus NVIDIA's GSP firmware
#        (unmodified, from the same verified .run) with its SHA256SUMS
#     4. signature: with the B2 chain if this Mac has one (XNVG_FIRMA, default ~/xnu-nvg-signing, made by
#        tools/make_amfi_anchor.sh); otherwise ad hoc, and the package is marked AMFI-OFF so xnvg instalar writes
#        the AMFI boot-args the driver then needs
#     5. tools/paquete.sh: build/paquete/xnu-nvg-VERSIÓN-{lite,full}.{tar.gz,pkg,sha256}
#   Ends with "COMPILAR PASS <paquete>" or the step that failed and its log (build/compilar-logs/).
#   The same script runs in GitHub Actions (.github/workflows/compilar.yml) on GitHub's Intel macOS runner.
set -euo pipefail
X=$(cd "$(dirname "$0")/.." && pwd -P)
cd "$X"
VER=${1:-$(git describe --tags --always 2>/dev/null || date +%Y%m%d)}
# VERSION ends up in folder names that are erased and in a script that Installer runs as root: nothing but these
[[ $VER =~ ^[A-Za-z0-9][A-Za-z0-9._+-]{0,63}$ && $VER != *..* ]] || { echo "COMPILAR FAIL versión no válida: $VER" >&2; exit 1; }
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
# the userspace must load on both macOS the package installs on (15.8.3 and 26.7.5), whatever Mac builds it
export MACOSX_DEPLOYMENT_TARGET=${MACOSX_DEPLOYMENT_TARGET:-15.0}
# one accelerator for both: the 24H241 layer, which loads on 25G450 once the layout guard has compared all of it
export NVGA_IOFAM=${NVGA_IOFAM:-24H241}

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

step audio-hdmi bash kernel/audio/voodoohda/build.sh "$X/build/voodoohda"
echo "== tanda $T"
rm -rf "$T"; mkdir -p "$T"/{nvgrm,nvgdisplay,nvga,nvgfb,nvgmetal,nvggl,vtplugin,firmware,hda}
one() { find "$1" -maxdepth 3 -name "$2" -type d | head -1; }   # first DIR/**/NAME
cp -R "$OUT/kernel/nvgrm/XnuNvgRM.kext" "$OUT/kernel/nvgrm/SHA256SUMS" "$T/nvgrm/"
cp -R "$OUT/kernel/nvgdisplay/NVGDisplay.kext" "$OUT/kernel/nvgdisplay/SHA256SUMS" "$T/nvgdisplay/"
for f in NVGAccelerator.kext SHA256SUMS nvga-a3m-build.txt; do cp -R "$OUT/kernel/nvgaccelerator/$f" "$T/nvga/"; done   # what install_auxkc.sh reads; no build logs or objects
K=$(one "$OUT/kernel/nvgframebuffer" NVGFramebuffer.kext); [ -n "$K" ] || { echo "COMPILAR FAIL: sin NVGFramebuffer.kext"; exit 1; }
cp -R "$K" "$T/nvgfb/"
B=$OUT/metal/install/NVGMetal.bundle   # packed by make_bundle.sh (ELF closure inside); the bare frontal is not installable
[ -d "$B" ] || { echo "COMPILAR FAIL: sin $B (mira nvgmetal-package en $OUT/build-summary.txt)"; exit 1; }
cp -cR "$B" "$T/nvgmetal/"   # APFS clone: no second copy of the 4.7 GB on disk
G=gl/gld/nvggl/build   # where build_nvggl_macos.sh writes
cp -R "$G/NVGGL.bundle" "$T/nvggl/"; cp "$G/libnvggl_nv.dylib" "$G/nvggl_publish" "$T/nvggl/"
cp -R build/vtplugin/NVGVideoDecoder.bundle "$T/vtplugin/"
F=$X/vendor-local/$DRV/firmware; [ -f "$F/manifest.json" ] || { echo "COMPILAR FAIL: sin firmware extraído en $F"; exit 1; }
for f in gsp_tu10x.bin ucodes_tu10x.bin; do [ -f "$F/$f" ] || { echo "COMPILAR FAIL: falta $F/$f (tarjetas Turing)"; exit 1; }; done
mkdir -p "$T/firmware/$DRV"; cp "$F"/*.bin "$F/manifest.json" "$T/firmware/$DRV/"
(cd "$T/firmware/$DRV" && shasum -a 256 ./*.bin manifest.json > SHA256SUMS)
cp -R "$X/build/voodoohda/VoodooHDA.kext" "$X/build/voodoohda/LICENSE" "$X/build/voodoohda/SHA256SUMS" "$T/hda/"   # k1_usb.sh checks the sums
echo "$DRV" > "$T/DRIVER"

KD=${XNVG_FIRMA:-$HOME/xnu-nvg-signing}; KC=$KD/signing.keychain-db
if [ -f "$KC" ]; then
  [ -f "$KD/keychain.pass" ] && security unlock-keychain -p "$(cat "$KD/keychain.pass")" "$KC"
  # not -v: the leaf is CSSMERR_TP_NOT_TRUSTED (own CA), so -v lists none and NR==1 read "valid" as the identity
  H=$(security find-identity -p codesigning "$KC" | awk '/^ *[0-9]+\)/{print $2; exit}')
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
# XNVG_SIN_PAQUETE=1: only the tanda (a reinicio built on the developer's Mac does not publish anything)
if [ "${XNVG_SIN_PAQUETE:-0}" = 1 ]; then echo "COMPILAR PASS $T (sin paquete)"; exit 0; fi
step paquete bash tools/paquete.sh "$T" "$VER"
if [ "${XNVG_CON_NVIDIA:-0}" = 1 ]; then grep -h '^VERIFICAR' "$L/paquete.log"; echo "COMPILAR PASS $X/build/paquete/xnu-nvg-$VER-full.pkg (completo, con NVIDIA: solo para este Mac, no publicar)"; exit 0; fi
# the published package, completed on a copy from NVIDIA's real .run exactly as a user's Mac does it
rm -rf "$X/build/prueba-instalar"; cp -Rp "$X/build/paquete/xnu-nvg-$VER" "$X/build/prueba-instalar"
step poner-nvidia bash "$X/build/prueba-instalar/tools/nvidia.sh" poner "$X/build/prueba-instalar/payload"
grep -h 'AVISO\|dlss.sh:' "$L/poner-nvidia.log" || true   # what was left out (DLSS), in the CI log
if [ "${CI:-}" = true ] && sudo -n true 2>/dev/null; then   # CI only: signed as root with a throwaway CA, as xnvg instalar does
  step firmar sudo env XNVG_SIGNING_DIR="$(mktemp -d /tmp/xnvg-ca.XXXXXX)/ca" bash "$X/build/prueba-instalar/tools/firmar.sh" "$X/build/prueba-instalar/payload"
  sudo rm -rf "$X/build/prueba-instalar"
fi
step sin-nvidia env XNVG_SIN_NVIDIA=1 bash tools/check_paquete.sh "$X/build/paquete/xnu-nvg-$VER"
if [ "${CI:-}" = true ]; then   # what the package holds, to audit it (GPL review): the .tar.gz and the .pkg payload
  echo "::group::contenido del paquete"
  echo "== tar -tzf xnu-nvg-$VER-lite.tar.gz"; tar -tzf "$X/build/paquete/xnu-nvg-$VER-lite.tar.gz" | LC_ALL=C sort
  [ ! -f "$X/build/paquete/xnu-nvg-$VER-lite.pkg" ] || { echo "== pkgutil --payload-files xnu-nvg-$VER-lite.pkg"; pkgutil --payload-files "$X/build/paquete/xnu-nvg-$VER-lite.pkg" | LC_ALL=C sort; }
  echo "::endgroup::"
fi
echo "COMPILAR PASS $X/build/paquete/xnu-nvg-$VER-lite.tar.gz"
