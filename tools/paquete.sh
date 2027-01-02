#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# paquete.sh: turn a validated tanda (build/reinicioN-usb, as tools/tanda_final.sh installs it) into what a user downloads.
#   tools/paquete.sh DIR [VERSION]   (on the Mac, no sudo) -> build/paquete/
#     xnu-nvg-VERSION-lite.tar.gz   tar -xzf ... && cd xnu-nvg-VERSION && sudo ./instalar.command
#     xnu-nvg-VERSION-lite.pkg or -full.pkg (XNVG_CON_NVIDIA=1)   double click (Installer.app); its postinstall runs "xnvg instalar" on the payload
#   Inside: payload/ (DIR without NVIDIA's libraries and firmware: tools/nvidia.sh puts them back at install), the install scripts of the repository at their usual paths, the Vulkan for
#   apps libraries of build/, and SHA256SUMS over everything. Nothing is installed here.
set -eu
X=$(cd "$(dirname "$0")/.." && pwd)
D=$(cd "${1:?uso: tools/paquete.sh DIR [VERSION]}" && pwd)
VER=${2:-$(git -C "$X" describe --tags --always 2>/dev/null || date +%Y%m%d)}
# VERSION ends up in folder names that are erased and in a script that Installer runs as root: nothing but these
[[ $VER =~ ^[A-Za-z0-9][A-Za-z0-9._+-]{0,63}$ && $VER != *..* ]] || { echo "PAQUETE FAIL versión no válida: $VER" >&2; exit 1; }
O=$X/build/paquete; P=$O/xnu-nvg-$VER
TIPO=lite; [ "${XNVG_CON_NVIDIA:-0}" != 1 ] || TIPO=full   # full: everything of NVIDIA inside. lite: the user's Mac downloads it from NVIDIA
N=$O/xnu-nvg-$VER-$TIPO
if [ "${XNVG_CON_NVIDIA:-0}" = 1 ]; then   # complete package: CUDA's toolkit goes once, in cuda/, not inside NVGMetal too
  mkdir -p "$O"; T=$O/tanda-$VER; rm -rf "$T"; cp -cRp "$D" "$T" 2>/dev/null || { rm -rf "$T"; cp -Rp "$D" "$T"; }; D=$T; rm -f "$D/instalar.log" "$D/vuelta-atras.txt"
  if [ -n "$(bash "$X/tools/nvidia.sh" sin-toolkit "$D" | tee /dev/stderr)" ]; then   # the bundle changed: signed again
    if [ "$(cat "$D/FIRMA" 2>/dev/null)" = b2 ]; then bash "$X/tools/firmar.sh" "$D"
    else bash "$X/metal/install/nvgmetal_elfsign.sh" "$D/nvgmetal/NVGMetal.bundle" && bash "$X/tools/nvidia.sh" resumir "$D"; fi || { echo "PAQUETE FAIL firma" >&2; exit 1; }
  fi
fi
bash "$X/tools/check_paquete.sh" "$D" || { echo "PAQUETE FAIL $D no pasa tools/check_paquete.sh" >&2; exit 1; }
rm -rf "$P"; mkdir -p "$P"
FILES="tools/xnvg tools/macos27/siguiente.sh tools/macos27/actualizar.sh tools/macos27/probar-xnvg.sh tools/macos27/auto.sh tools/macos27/registros.sh tools/macos27/iop.sh tools/gpus-620.85.02.txt tools/cuda-sistema.sh tools/tanda_final.sh tools/vulkan-apps.sh tools/install/nvg-hdr-override.sh tools/install/b2_usb.sh tools/install/segundo_plano.sh tools/install/nvg-compartida.sh tools/install/xnvg-bootguard.sh tools/install/xnvg-bootguard-ws.sh kernel/k1/k1_usb.sh
  kernel/k1/install_firmware.sh kernel/accel/kext/install_auxkc.sh kernel/nvgfb/mac/aux_nvgfb.sh
  metal/install/nvgmetal_install.sh metal/install/nvgmetal_bundle.sh metal/install/nvgmetal_safari.sh gl/gld/nvggl/nvggl_install.sh
  tools/check_paquete.sh tools/check_kext_undef.sh tools/check_kext_export.py tools/firmas.sh kernel/accel/tools/kc_vtables.py prepare_driver.py kernel/k1/gen_firmware_profile.py tools/nvidia.sh tools/dlss.sh tools/cuda-toolkit.sh tools/firmar.sh tools/make_amfi_anchor.sh tools/install/b2_sign_extra.sh metal/install/nvgmetal_elfsign.sh driver_versions.py docs/NOTAS-v0.1.0.md"
for f in $FILES; do mkdir -p "$P/$(dirname "$f")"; cp -p "$X/$f" "$P/$f"; done
# the installer runs the package's own checker: it has to work from inside the package (a helper left out stops the install)
bash "$P/tools/check_paquete.sh" "$D" > "$O/check-$VER.log" 2>&1 || { tail -5 "$O/check-$VER.log" >&2; echo "PAQUETE FAIL el comprobador del paquete no funciona desde dentro" >&2; rm -rf "$P"; exit 1; }
for f in build/libnvg_vkapps.dylib build/libnvg_vkpresent.dylib build/nvg_vkpresent.json build/libnvg_vkredirect.dylib build/vkloader/libvulkan.1.dylib; do
  [ -f "$X/$f" ] && { mkdir -p "$P/$(dirname "$f")"; cp -p "$X/$f" "$P/$f"; }
done
# the short test "xnvg comprobar" runs (tools/prueba/corta.sh): its own script builds the probes and copies what they need
if [ -f "$X/tools/prueba/compilar.sh" ] && [ "$(uname -s)" = Darwin ]; then bash "$X/tools/prueba/compilar.sh" "$P"; fi
# CUDA compiled here (tools/xnvg-cuda setup's tree), so that the user's Mac needs no compiler to have it
ARBOL=${XNVG_CUDA_ARBOL:-$X/vendor-local/cuda-sdk}
if [ "$(uname -s)" = Darwin ] && [ -x "$ARBOL/bin/nvidia-smi" ]; then
  NVG_CUDA_CON_NVIDIA=${XNVG_CON_NVIDIA:-0} bash "$X/tools/cuda-sistema.sh" empaquetar "$ARBOL" "$P/cuda" || { echo "PAQUETE FAIL no pude empaquetar CUDA" >&2; exit 1; }
else echo "PAQUETE AVISO sin CUDA compilada ($ARBOL): el usuario necesitará las Command Line Tools"; fi
git -C "$X" rev-parse HEAD > "$P/COMMIT" 2>/dev/null || rm -f "$P/COMMIT"   # xnvg cuda fetches this same version
cp -Rp "$D" "$P/payload"; rm -f "$P/payload/instalar.log" "$P/payload/vuelta-atras.txt"
echo "$VER" > "$P/payload/VERSION"
# Nothing of NVIDIA's travels in the package: the user's Mac takes it from NVIDIA's .run (tools/nvidia.sh).
# XNVG_CON_NVIDIA=1 keeps it all, for any card: it installs with no network (never to publish).
if [ "${XNVG_CON_NVIDIA:-0}" != 1 ]; then
  bash "$X/tools/nvidia.sh" quitar "$P/payload" "$(cat "$P/payload/DRIVER" 2>/dev/null || true)"
elif [ -d "$P/cuda/vendor-local" ]; then   # CUDA's copy of what the payload already holds does not travel twice (xnvg finds it by content)
  awk 'NR == FNR { h[$1] = 1; next } $1 in h { sub(/^[^ ]+ +/, ""); print }' "$P/payload/SHA256SUMS" "$P/cuda/NVIDIA.sha256" | while IFS= read -r f; do rm -f "$P/cuda/$f"; done
fi
if [ "$(uname -s)" = Darwin ]; then
  Z=$X/vendor-local/toolchain/env; [ -f "$Z/lib/libzstd.a" ] || Z=${XNVG_ZSTD_PREFIX:?falta libzstd.a: compila con tools/compilar.sh o define XNVG_ZSTD_PREFIX}
  clang -arch x86_64 -mmacosx-version-min=15.0 -O2 -Wall -Wextra -Werror -I"$Z/include" "$X/tools/nvg_unzstd.c" "$Z/lib/libzstd.a" -o "$P/tools/nvg_unzstd"
  codesign -s - --force "$P/tools/nvg_unzstd"
  clang -arch x86_64 -mmacosx-version-min=15.0 -O2 -Wall -Wextra -Werror "$X/tools/nvg_machowrap.c" -o "$P/tools/nvg_machowrap"
  codesign -s - --force "$P/tools/nvg_machowrap"
  # AMFI stays on: AMFIAnchor (b00t0x, BSD-3-Clause) trusts the CA that tools/firmar.sh makes on the user's Mac
  A=$X/vendor-local/AMFIAnchor-0.1.2.zip
  [ -f "$A" ] || curl -fsSL -o "$A" https://github.com/b00t0x/AMFIAnchor/releases/download/0.1.2/AMFIAnchor-0.1.2-RELEASE.zip
  echo "7c4f416bf97e599cf9fe85347ad55a3c454e0eb9944a439a1b04ad16e8beb8bd  $A" | shasum -a 256 -c --quiet
  mkdir -p "$P/payload/efi-kexts"; unzip -q "$A" 'AMFIAnchor-0.1.2-Release/AMFIAnchor.kext/*' -d "$O/amfi"
  cp -R "$O/amfi/AMFIAnchor-0.1.2-Release/AMFIAnchor.kext" "$P/payload/efi-kexts/"; rm -rf "$O/amfi"
  printf 'AMFIAnchor.kext 0.1.2, BSD-3-Clause, Copyright (c) 2026 b00t0x: https://github.com/b00t0x/AMFIAnchor/blob/main/LICENSE.txt\n' > "$P/payload/efi-kexts/AMFIAnchor.LICENSE"
  printf 'nvg_unzstd enlaza libzstd (BSD-3-Clause, Copyright (c) Meta Platforms, Inc. and affiliates): https://github.com/facebook/zstd/blob/dev/LICENSE\n' > "$P/tools/nvg_unzstd.LICENSE"
fi
# every candidate serves every series NVIDIA's driver takes: both GSP firmwares (Turing; Ampere and later), and an installer that lets them all in
for f in gsp_tu10x.bin ucodes_tu10x.bin gsp_ga10x.bin ucodes_ga10x.bin; do
  ls "$P"/payload/firmware/*/$f >/dev/null 2>&1 || grep -qs "/$f\$" "$P/payload/NVIDIA.sha256" || { echo "PAQUETE FAIL falta el firmware $f" >&2; rm -rf "$P"; exit 1; }
done
bash "$X/tools/install/test_xnvg.sh" > "$O/test-xnvg-$VER.log" 2>&1 || { grep FAIL "$O/test-xnvg-$VER.log" >&2; echo "PAQUETE FAIL el instalador no pasa tools/install/test_xnvg.sh" >&2; rm -rf "$P"; exit 1; }
if [ "$(uname -s)" = Darwin ]; then   # one package for macOS 15 and 26: nothing in it may be built for a newer one only (*.nvgx: read, never loaded)
  nuevo=$(find "$P" -type f ! -name '*.nvgx' | while IFS= read -r f; do
    case "$(head -c4 "$f" | od -An -tx1 | tr -d ' \n')" in (cffaedfe|cafebabe) ;; (*) continue;; esac
    m=$(otool -arch x86_64 -l "$f" 2>/dev/null | awk '/LC_BUILD_VERSION|LC_VERSION_MIN_MACOSX/ { v = 1 } v && ($1 == "minos" || $1 == "version") { print $2; exit }')
    [ -z "$m" ] || [ "${m%%.*}" -le 15 ] || echo "  ${f#"$P"/} ($m)"; done)
  [ -z "$nuevo" ] || { printf 'PAQUETE FAIL compilado para un macOS más nuevo que 15:\n%s\n' "$nuevo" >&2; rm -rf "$P"; exit 1; }
fi
# every series the driver takes compiles every shader the RTX 50 compiles (metal/shader/test_generaciones.sh, docs/GENERACIONES.md):
# macOS 26's metallibs here; macOS 15's (not on this Mac) in docs/generaciones-24H241.txt, a PASS on a commit whose shader path is this one's
GT=$(git -C "$X" ls-tree HEAD shader metal native/inproc 2>/dev/null | shasum -a 256 | cut -c1-16)
if [ -n "${GITHUB_ACTIONS:-}" ]; then echo "nota: generaciones sin comprobar en CI (no hay libs de NVIDIA)"
elif [ "${XNVG_SIN_GENERACIONES:-0}" = 1 ]; then echo "AVISO: generaciones de macOS 26 SIN comprobar en este Mac (XNVG_SIN_GENERACIONES=1, solo con el permiso de Isaac)" >&2
else
  R15=$(sed -n 's/^commit \([0-9a-f]\{7,40\}\) .*GENERACIONES PASS.*/\1/p' "$X/docs/generaciones-24H241.txt" 2>/dev/null | tail -1)
  [ -n "$R15" ] && git -C "$X" diff --quiet "$R15" HEAD -- shader metal native/inproc ':!*.md' ':!metal/shader/ws_pipelines_build.sh' ':!metal/shader/test_generaciones.sh' ':!metal/shader/ws_pipelines.py' ':!metal/shader/ws_ops.py' 2>/dev/null \
    || { echo "PAQUETE FAIL macOS 15: docs/generaciones-24H241.txt no tiene un GENERACIONES PASS de este código de shaders (${R15:-ninguno})" >&2; rm -rf "$P"; exit 1; }
  OK=$X/build/generaciones-$GT.ok
  if [ ! -f "$OK" ]; then
    GL=${XNVG_GEN_LIBS:-$X/build}
    bash "$X/metal/shader/ws_pipelines_build.sh" "$O/ws" > "$O/ws-build-$VER.log" 2>&1 \
      || { tail -5 "$O/ws-build-$VER.log" >&2; echo "PAQUETE FAIL no compila ws_pipelines" >&2; rm -rf "$P"; exit 1; }
    GEN_OUT=$O/generaciones-$VER bash "$X/metal/shader/test_generaciones.sh" "$O/ws/ws_pipelines" "$GL" /System/Library > "$O/generaciones-$VER.log" 2>&1
    g=$?; grep -E "^GENERACIONES|^  " "$O/generaciones-$VER.log" | head -45 >&2
    [ $g = 0 ] && grep -q "^GENERACIONES PASS" "$O/generaciones-$VER.log" || { echo "PAQUETE FAIL una serie rechaza shaders que la RTX 50 acepta" >&2; rm -rf "$P"; exit 1; }
    grep "^GENERACIONES PASS" "$O/generaciones-$VER.log" > "$OK"
  fi
  echo "generaciones: macOS 26 $(cut -c1-60 "$OK"), macOS 15 de $R15"
fi
printf '#!/bin/bash\n# Doble clic o: sudo ./instalar.command\ncd "$(dirname "$0")" && exec sudo tools/xnvg instalar "$@"\n' > "$P/instalar.command"
printf '#!/bin/bash\n# Doble clic o: sudo ./desinstalar.command\ncd "$(dirname "$0")" && exec sudo tools/xnvg quitar\n' > "$P/desinstalar.command"
chmod +x "$P/instalar.command" "$P/desinstalar.command" "$P/tools/xnvg"
# the licences, when the repository has them
for f in LICENSE LICENSE.md NOTICE THIRD-PARTY.md LICENSES; do [ ! -e "$X/$f" ] || cp -Rp "$X/$f" "$P/"; done
# nothing of NVIDIA's, or no package
[ "${XNVG_CON_NVIDIA:-0}" = 1 ] || XNVG_SIN_NVIDIA=1 bash "$X/tools/check_paquete.sh" "$P" || { echo "PAQUETE FAIL lleva algo de NVIDIA o no pasa la comprobación" >&2; rm -rf "$P"; exit 1; }
(cd "$P" && find . -type f ! -name SHA256SUMS | sort | sed 's#^\./##' | while read -r f; do shasum -a 256 "$f"; done > SHA256SUMS)
export COPYFILE_DISABLE=1   # no AppleDouble "._*" files in the archive or the .pkg
if command -v xattr >/dev/null 2>&1; then
  # with NVIDIA's files in, the builder's signatures travel: those kept in attributes go into payload/FIRMAS (xnvg puts them back)
  if [ "${XNVG_CON_NVIDIA:-0}" = 1 ]; then
    bash "$X/tools/firmas.sh" guardar "$P/payload" || { echo "PAQUETE FAIL no pude guardar las firmas" >&2; rm -rf "$P"; exit 1; }
    [ ! -f "$P/payload/FIRMAS" ] || (cd "$P" && shasum -a 256 payload/FIRMAS >> SHA256SUMS)
  fi
  xattr -cr "$P" 2>/dev/null || true
fi
find "$P" -name '._*' -delete
if [ "${XNVG_CON_NVIDIA:-0}" != 1 ]; then   # the complete one is only a .pkg
  tar -czf "$N.tar.gz" -C "$O" "xnu-nvg-$VER"
  echo "PAQUETE $N.tar.gz"
fi
if command -v pkgbuild >/dev/null; then
  # pkgbuild compares versions numerically: a tag (v1.2.3) gives 1.2.3; a bare commit hash gives 0.0.0
  PV=${VER#v}; [[ $PV =~ ^[0-9]+(\.[0-9]+)*(-.*)?$ ]] && PV=${PV%%-*} || PV=0.0.0
  S=$O/pkg-scripts; rm -rf "$S"; mkdir -p "$S"
  # Installer.app runs this as root after copying the payload. Same checks and messages as the terminal install.
  cat > "$S/postinstall" <<PI
#!/bin/bash
# the licences were accepted on the Installer's licence page
L=/var/log/xnu-nvg-install.log
# macOS ends this script at 600 s: XNVG_LIMITE tells xnvg, which leaves what takes longer to launchd
XNVG_LIMITE=\$((\$(date +%s) + 570)) XNVG_ACEPTO=si "/Library/Application Support/xnu-nvg/paquete/$VER/tools/xnvg" instalar >> \$L 2>&1 && exit 0
# say why, in a window: Installer.app only says that it failed
u=\$(stat -f %Su /dev/console); m=\$(grep -E 'FALLO|AVISO|NO COMPATIBLE' \$L | tail -4 | tr -d '"\\\\' | sed \$'s/\x1b\\\\[[0-9;]*m//g')
launchctl asuser "\$(id -u "\$u")" sudo -u "\$u" osascript -e "display dialog \"xnu-nvg no se instaló. \$m (Detalle: \$L)\" buttons {\"Aceptar\"} default button 1 with icon stop" >/dev/null 2>&1
exit 1
PI
  chmod +x "$S/postinstall"
  pkgbuild --root "$P" --install-location "/Library/Application Support/xnu-nvg/paquete/$VER" --scripts "$S" \
    --identifier org.theformidable.xnu-nvg --version "$PV" "$S.componente.pkg" >/dev/null
  # a distribution package, so that Installer.app shows NVIDIA's licences and needs "Agree" before anything is installed
  Q=$O/pkg-res; rm -rf "$Q"; mkdir -p "$Q"; bash "$X/tools/xnvg" licencias > "$Q/licencias.txt"
  printf 'El driver está instalado. Reinicia para usarlo.\n\nCUDA se termina de preparar sola en segundo plano, con internet, también después de reiniciar. Una ventana te avisará cuando esté lista.\n\nVolver atrás o desinstalar: apps en /Aplicaciones/xnu-nvg.\n' > "$Q/final.txt"
  cat > "$O/distribution.xml" <<XML
<?xml version="1.0" encoding="utf-8"?>
<installer-gui-script minSpecVersion="1">
  <title>xnu-nvg $VER $TIPO</title>
  <license file="licencias.txt"/>
  <conclusion file="final.txt"/>
  <options customize="never" require-scripts="false"/>
  <!-- the driver goes into the running system: another disk can be picked, and is told why it cannot -->
  <volume-check script="arranque()"/>
  <script><![CDATA[
function arranque() {
  if (my.target.mountpoint == '/') return true;
  my.result.title = 'Elige el disco de arranque';
  my.result.message = 'El driver se instala en el macOS que está en marcha. Arranca desde ese disco y abre el instalador allí.';
  my.result.type = 'Fatal';
  return false;
}
  ]]></script>
  <choices-outline><line choice="c"/></choices-outline>
  <choice id="c" title="xnu-nvg"><pkg-ref id="org.theformidable.xnu-nvg"/></choice>
  <pkg-ref id="org.theformidable.xnu-nvg" onConclusion="RequireRestart">$(basename "$S.componente.pkg")</pkg-ref>
</installer-gui-script>
XML
  productbuild --distribution "$O/distribution.xml" --resources "$Q" --package-path "$O" "$N.pkg" >/dev/null
  rm -rf "$S.componente.pkg" "$Q" "$O/distribution.xml"
  # the two double-click apps are compiled on the user's Mac at install time: fail here if their script does not compile
  XNVG_APPS=$O/apps-prueba bash "$X/tools/xnvg" crear-apps || { echo "PAQUETE FAIL las apps de volver y desinstalar no compilan" >&2; exit 1; }
  rm -rf "$O/apps-prueba"
  echo "PAQUETE $N.pkg (registro de la instalación: /var/log/xnu-nvg-install.log)"
fi
# the complete package installs as it is: open the .pkg and check it like the installer does; a bad one is set aside
if [ "${XNVG_CON_NVIDIA:-0}" = 1 ] && [ -f "$N.pkg" ]; then
  bash "$X/tools/verificar_paquete.sh" "$N.pkg" "$D" || { mv "$N.pkg" "$N.pkg.NO-INSTALAR"; echo "PAQUETE FAIL el .pkg no pasa tools/verificar_paquete.sh" >&2; exit 1; }
fi
(cd "$O" && n=$(basename "$N") && rm -f "$n.sha256" && s=$(shasum -a 256 "$n".*) && printf '%s\n' "$s" > "$n.sha256")
echo "PAQUETE PASS $VER"
