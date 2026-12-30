#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Ejecutable de las apps de motores (doble clic, sin Terminal): la primera vez prepara las bibliotecas CUDA en
# /Users/Shared/xnu-nvg-motores (compartidas por todos los motores) y después abre el programa de Contents/MacOS/@APP@.
M=$(cd "$(dirname "$0")" && pwd -P); S=/Users/Shared/xnu-nvg-motores; R=$S/xnu-nvg; REF=@REF@
LOG=$HOME/Library/Logs/xnu-nvg-motores.log
di() { osascript -e "display dialog \"$1\" with title \"@APP@\" buttons {\"$2\"} default button 1" >/dev/null 2>&1; }
# Licencias de NVIDIA, una vez y antes de bajar nada: la misma marca que usa el instalador (tools/xnvg).
if [ ! -f "/Library/Application Support/xnu-nvg/licencias-aceptadas" ] && [ ! -f "$HOME/.xnvg-licencias" ]; then
  osascript >/dev/null 2>&1 <<'AS' || exit 0
display dialog "Este motor usa, sin modificar, software de NVIDIA con licencia propia. Lee las cuatro antes de seguir:

1. Driver de NVIDIA para Linux (incluye OptiX)
https://www.nvidia.com/en-us/drivers/nvidia-license/

2. CUDA Toolkit y CUPTI (EULA)
https://docs.nvidia.com/cuda/archive/12.9.0/pdf/EULA.pdf

3. cuDNN
https://docs.nvidia.com/cudnn/reference/eula

4. DLSS SDK
https://github.com/NVIDIA/DLSS/blob/main/LICENSE.txt

Si no las aceptas, no descargues ni uses ese software." with title "Licencias de NVIDIA" buttons {"No acepto", "Acepto y soy mayor de edad"} default button 1 cancel button 1
AS
  date '+%F %R' > "$HOME/.xnvg-licencias" || exit 1
fi
# /Users/Shared lets any user create the folder, and what is in it runs here: only root's or this user's
if [ -e "$S" ] || [ -L "$S" ]; then
  [ ! -L "$S" ] && [ -n "$(find "$S" -maxdepth 0 \( -user root -o -user "$(id -un)" \) ! -perm -002)" ] || {
    di "La carpeta $S la creó otro usuario o cualquiera puede cambiarla. No se usa: bórrala y vuelve a abrir la app." "Cerrar"; exit 1; }
fi
if [ ! -f "$S/listo" ]; then
  ioreg -r -c NVGAccelerator -d 1 | grep -q NVGAccelerator || { di "Falta el driver xnu-nvg, o no hay una GPU NVIDIA activa. Instala el driver y vuelve a abrir la app." "Cerrar"; exit 1; }
  xcrun --sdk macosx --show-sdk-path >/dev/null 2>&1 || { xcode-select --install; di "Instala las herramientas de Apple en la ventana que se ha abierto y vuelve a abrir la app." "Cerrar"; exit 1; }
  osascript -e 'display dialog "Solo la primera vez hay que descargar las bibliotecas CUDA de NVIDIA y LLVM (varios GB, 13 GB en disco)." with title "@APP@" buttons {"Cancelar","Descargar"} default button 2 cancel button 1' >/dev/null 2>&1 || exit 0
  mkdir -p "$S" && mkdir "$S/.preparando" 2>/dev/null || { di "Ya se está preparando. Espera a que termine (si se interrumpió, borra $S/.preparando)." "Vale"; exit 0; }
  trap 'rmdir "$S/.preparando" 2>/dev/null; kill $W 2>/dev/null' EXIT
  osascript -e 'display dialog "Preparando CUDA. Puede tardar bastante; la app se abrirá sola al terminar." with title "@APP@" buttons {"Ocultar"} giving up after 86400' >/dev/null 2>&1 & W=$!
  if ! { { [ -d "$R/.git" ] || { git init -q "$R" && git -C "$R" remote add origin https://github.com/TheFormidable/xnu-nvg; }; } &&
         git -C "$R" fetch -q --depth 1 origin "$REF" && git -C "$R" checkout -q FETCH_HEAD &&
         NVG_TOOLKIT_NO_EXTRAS=1 NVG_VENDOR_ROOT="$R/vendor-local" "$R/tools/xnvg-cuda" setup; } >"$LOG" 2>&1; then
    kill $W 2>/dev/null; di "No se pudo preparar CUDA. El detalle está en $LOG" "Cerrar"; exit 1
  fi
  touch "$S/listo"; kill $W 2>/dev/null; rmdir "$S/.preparando"; trap - EXIT
fi
exec "$M/@APP@" "$@"
