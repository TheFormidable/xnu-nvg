#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/rescate.sh: the Mac hangs with the driver and there is no way to use it. From macOS Recovery (Terminal) or from
# another disk, set the driver on the broken disk ASIDE (nothing is deleted); the disk then starts on the firmware's
# framebuffer and "tools/reinicio.sh instalar N VUELTA vuelta" can put the previous package back.
#   curl -L github.com/theformidable/xnu-nvg/raw/claude/nvga-24H241/tools/rescate.sh | bash      (sudo bash outside Recovery)
# Undo: the deshacer.sh it names. NVG_RESCATE_DIR=DIR (test only): DIR stands for /Volumes.
# The Vulkan library for apps stays: its launch agent points every app at it, and a missing file would stop them all.
set -u
V=${NVG_RESCATE_DIR:-/Volumes}
if [ -z "${NVG_RESCATE_DIR:-}" ]; then
  [ "$(id -u)" = 0 ] || { echo "Falta sudo delante de bash."; exit 2; }
  for d in $(diskutil list 2>/dev/null | awk '/APFS Volume/{print $NF}'); do diskutil mount "$d" >/dev/null 2>&1; done
fi
T=rescate-$(date +%Y%m%d-%H%M%S); hechos=0; fallos=0
for D in "$V"/* ""; do
  [ -z "$D" ] && { [ $hechos = 0 ] && [ -z "${NVG_RESCATE_DIR:-}" ] || continue; }   # the running system only as a last resort
  [ -z "$D" ] || { [ -d "$D" ] && [ ! -L "$D" ]; } || continue
  lista=()
  for f in "$D"/Library/Extensions/NVG*.kext "$D"/Library/Extensions/XnuNvgRM.kext "$D"/Library/GPUBundles/NVGMetal.bundle \
           "$D"/Library/GPUBundles/NVGGL.bundle "$D"/Library/Video/Plug-Ins/NVGVideoDecoder.bundle; do
    [ -e "$f" ] && lista[${#lista[@]}]=$f
  done
  [ ${#lista[@]} -gt 0 ] || continue
  kc="$D/Library/KernelCollections/AuxiliaryKernelExtensions.kc"
  [ -e "$kc" ] && lista[${#lista[@]}]=$kc
  R="$D/Users/Shared/xnu-nvg/$T"; mkdir -p "$R" || { echo "No puedo escribir en ${D:-/}"; fallos=1; continue; }
  printf '#!/bin/bash\n# puts back what tools/rescate.sh set aside; run from the same place (sudo)\nB=$(cd "$(dirname "$0")" && pwd); D=${B%%/Users/Shared/xnu-nvg/*}\n' > "$R/deshacer.sh"
  for f in "${lista[@]}"; do
    rel=${f#"$D"}
    if mkdir -p "$R$(dirname "$rel")" && mv "$f" "$R$rel"; then
      printf 'mv "$B%s" "$D%s"\n' "$rel" "$rel" >> "$R/deshacer.sh"; echo "  apartado: $rel"; hechos=$((hechos + 1))
    else echo "  NO pude apartar: $f"; fallos=1; fi
  done
  cp -R "$D/Library/Logs/DiagnosticReports" "$R/informes" 2>/dev/null
  echo "Copia e informes en: $R   (deshacer: sudo bash \"$R/deshacer.sh\")"
done
[ $hechos -gt 0 ] || { echo "RESCATE: no encontré el driver en ningún disco. No se cambió nada."; exit 1; }
[ $fallos = 0 ] || { echo "RESCATE INCOMPLETO: mira los NO de arriba."; exit 1; }
echo "RESCATE HECHO ($hechos). Reinicia sin la USB y arranca el disco normal."
