#!/bin/bash
# Instala SOLO NVGMetal (nada de kexts ni reinicio) y regenera los iconos. Todo se deshace:
#   bash tools/iconos/instalar.sh            instala build/cand3-usb/nvgmetal y limpia la caché de iconos
#   bash tools/iconos/instalar.sh vuelta     vuelve al NVGMetal que había (copia del instalador) y limpia la caché
# Ejecutar como tu usuario (pide la contraseña con sudo).
X=$(cd "$(dirname "$0")/../.." && pwd)
B=$X/build/cand3-usb/nvgmetal/NVGMetal.bundle
[ "$(id -u)" != 0 ] || { echo "sin sudo delante: el guion lo pide él"; exit 1; }
if [ "${1:-}" = vuelta ]; then
  sudo "$X/metal/install/nvgmetal_install.sh" restore || exit 1
else
  [ -d "$B" ] || { echo "falta $B"; exit 1; }
  sudo "$X/metal/install/nvgmetal_install.sh" install "$B" || exit 1
fi
echo "== Limpiando la caché de iconos"
# los agentes de iconos ignoran la señal normal y seguirían con el NVGMetal viejo: -9
sudo rm -rf /Library/Caches/com.apple.iconservices.store
sudo find /private/var/folders \( -name com.apple.iconservicesagent -o -name com.apple.iconservices \
  -o -name com.apple.dock.iconcache \) -prune -exec rm -rf {} + 2>/dev/null
sudo killall -9 iconservicesagent iconservicesd 2>/dev/null
killall Dock Finder 2>/dev/null
echo "Listo. El Dock, el fondo y los widgets pueden desaparecer un momento mientras se rehacen los iconos: es normal, no deshagas todavía."
echo "Si tras un minuto no han vuelto, usa «vuelta». Si volvieron, mira Aplicaciones (Terminal, CMake, Boot Camp, TV)."
[ "${1:-}" = vuelta ] || echo "Para deshacer: bash $X/tools/iconos/instalar.sh vuelta"
