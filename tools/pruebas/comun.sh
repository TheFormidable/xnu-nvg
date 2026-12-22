# Funciones de las pruebas de reinicio17 con Isaac delante. Se cargan con "."; no se ejecutan solas.
PATH=/usr/bin:/bin:/usr/sbin:/sbin
R=$(cd "$(dirname "${BASH_SOURCE[0]}")/../.." && pwd -P)
W=$HOME/xnu-nvg-work/wt-diario   # ahí está build/reinicio17-usb
die() { echo "PARO: $*" >&2; exit 1; }
carpeta() { O=$R/k1-results/pruebas/$1-$(date +%Y%m%d-%H%M%S); mkdir -p "$O" || die "no puedo crear $O"; echo "registro: $O"; }
PRED='sender CONTAINS "NVG" OR sender CONTAINS "NMHDA" OR sender CONTAINS "HDA" OR eventMessage CONTAINS "NMHDA" OR eventMessage CONTAINS "Xid" OR eventMessage CONTAINS "HDAU"'
estado() {  # estado NOMBRE : foto de lo cargado, audio, pantalla y registro del núcleo (solo lectura)
  { date; sysctl -n kern.boottime kern.bootargs; sysctl debug.nmhda debug.nmhda_on 2>&1
    kmutil showloaded 2>/dev/null | grep -iE 'nvg|nmhda|lilu|hda' | awk '{print $6,$7,$8}'
    system_profiler SPAudioDataType SPDisplaysDataType 2>/dev/null | grep -v Serial; } > "$O/$1.txt"
  /usr/bin/log show --last "${2:-10m}" --style compact --predicate "($PRED) AND processID == 0" 2>/dev/null | tail -3000 > "$O/$1-nucleo.log"
  sync
}
