#!/bin/bash
# Estado de pantalla tras arrancar, con Isaac delante. Solo lee. No correr con sudo.  pantalla.sh estado
# HiDPI y HDR se encienden al instalar el paquete: tools/reinicio.sh instalar N VUELTA [hidpi] [hdr]
. "$(dirname "$0")/comun.sh"
[ "${1:-}" = estado ] || die "uso: pantalla.sh estado. Para encender HiDPI o HDR usa tools/reinicio.sh (este guion ya no escribe la USB)"
carpeta pantalla; estado despues
read -r -p "¿Qué ves? " a; echo "respuesta: $a" > "$O/pasos.txt"; sync
