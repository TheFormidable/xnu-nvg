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
cerrojo() {  # cerrojo NOMBRE : toma el cerrojo de la GPU o sale sin tocar nada; se suelta al salir
  L=$HOME/xnu-nvg-work/.gpu-lock
  # uno nuestro que quedó de antes de este arranque (cuelgue a media prueba) ya no vale
  local t; t=$(sysctl -n kern.boottime | sed 's/^{ sec = \([0-9]*\).*/\1/')
  case "$(cat "$L/owner" 2>/dev/null)" in "prueba "*"con Isaac"*) [ "$(stat -f %m "$L/owner")" -lt "$t" ] && rm -rf "$L";; esac
  mkdir "$L" 2>/dev/null || die "cerrojo de la GPU ocupado por: $(cat "$L/owner" 2>/dev/null || echo 'sin dueño anotado'). No he activado nada; avisa en el hilo."
  echo "prueba $1 con Isaac" > "$L/owner"
  trap fin EXIT; trap 'exit 130' INT TERM HUP
}
usb_efi() {  # partición de OpenCore: la llamada EFI o, si la USB perdió el nombre ("NO NAME"), la externa que lleva OpenCore
  local d v
  d=$(diskutil list external physical | awk '/EFI/{print $NF; exit}'); [ -n "$d" ] && { echo "$d"; return; }
  for d in $(diskutil list external physical | awk '$NF ~ /^disk[0-9]+s[0-9]+$/{print $NF}'); do
    diskutil mount "$d" >/dev/null 2>&1 || continue
    v=$(diskutil info "$d" | sed -n 's/^ *Mount Point: *//p')
    [ -f "$v/EFI/OC/config.plist" ] && { echo "$d"; return; }
  done
}
P=""; fin() { [ -n "$P" ] && kill $P 2>/dev/null; rm -rf "$HOME/xnu-nvg-work/.gpu-lock"; sync; }
