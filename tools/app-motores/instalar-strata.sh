#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Programa de la app «Strata CUDA»: la primera vez instala la app Strata con su motor desde las Releases del fork
# (tools/install_app.sh, sin compilar ni Terminal); después solo la abre. CUDA ya lo dejó listo arranque.
S=/Users/Shared/xnu-nvg-motores; R=$S/xnu-nvg; MOT=$(cd "$(dirname "$0")/../Resources/motor" 2>/dev/null && pwd -P)
D="$HOME/Library/Application Support/Strata-CUDA"; APP=$D/Strata.app; LOG=$HOME/Library/Logs/xnu-nvg-strata.log
[ -f "$D/listo" ] && [ -d "$APP" ] && exec open "$APP"
di() { osascript -e "display dialog \"$1\" with title \"Strata CUDA\" buttons {\"$2\"} default button 1" >/dev/null 2>&1; }
osascript -e 'display dialog "Solo la primera vez se instala Strata (descarga Python, la app y su motor, unos 300 MB). Los modelos se eligen y descargan después dentro de Strata." with title "Strata CUDA" buttons {"Cancelar","Instalar"} default button 2 cancel button 1' >/dev/null 2>&1 || exit 0
osascript -e 'display dialog "Instalando Strata. Se abrirá sola al terminar." with title "Strata CUDA" buttons {"Ocultar"} giving up after 86400' >/dev/null 2>&1 & W=$!
trap 'kill $W 2>/dev/null' EXIT
instalar() {
  mkdir -p "$D" || return 1
  if ! python3 -c 'import sys; sys.exit(sys.version_info < (3, 10))' 2>/dev/null; then
    curl -fL --retry 3 -o "$D/python.tar.gz" "https://github.com/astral-sh/python-build-standalone/releases/download/20261009/cpython-3.12.15%2B20261009-x86_64-apple-darwin-install_only.tar.gz" || return 1
    [ "$(shasum -a 256 "$D/python.tar.gz" | cut -d' ' -f1)" = 4c84ef5abe4bc145646175fce9b881936d60126b9a3f9a24c6308e2d035ca5c6 ] || { echo "SHA-256 de Python no coincide"; return 1; }
    rm -rf "$D/python"; tar -xzf "$D/python.tar.gz" -C "$D" && rm "$D/python.tar.gz" || return 1
    export PATH="$D/python/bin:$PATH"
  fi
  rm -rf "$D/src"; git clone -q --depth 1 -b mac-intel-cuda-64056e7d https://github.com/TheFormidable/Strata "$D/src" || return 1
    # el motor que lleva la app (para todas las series de tarjeta), si lo lleva; si no, el de la Release
  [ -z "$MOT" ] || export ENGINES=file://${MOT// /%20}   # curl: no spaces in a URL
  XNU_NVG=$R XNU_NVG_VENDOR_ROOT=$R/vendor-local DEST=$D \
    PREBUILT=https://github.com/TheFormidable/Strata/releases/download/mac-intel-0.1/intel-app.tar.gz bash "$D/src/tools/install_app.sh"
}
instalar >"$LOG" 2>&1 && [ -d "$APP" ] || { kill $W 2>/dev/null; di "No se pudo instalar Strata. El detalle está en $LOG" "Cerrar"; exit 1; }
touch "$D/listo"; kill $W 2>/dev/null; trap - EXIT
open "$APP"
