#!/bin/bash
# Pruebas de pantalla sobre el paquete instalado (reinicio18; otro: NVG_PAQUETE=build/... en wt-diario), una cada vez, con Isaac delante. No correr con sudo.
#   pantalla.sh hidpi | hdr | color ["nvgfbbpc=10 nvgfbvib=120"] : escribe la USB, pide Enter y reinicia
#   pantalla.sh estado  : tras arrancar, guarda lo que se ve y tu respuesta
#   pantalla.sh apagar  : quita lo anterior de la USB, pide Enter y reinicia
. "$(dirname "$0")/comun.sh"
case "${1:-}" in
  hidpi) A="nvgfbhidpi=1"; VER="Ajustes > Pantallas: deben salir resoluciones «parece»";;
  hdr)   A="nvgfbhdr=1"; VER="Ajustes > Pantallas: debe salir el interruptor HDR";;
  color) A=${2:-nvgfbbpc=10}; VER="que la imagen se vea bien (colores, sin bandas ni negro)";;
  apagar) A=""; VER="imagen normal";;
  estado) carpeta pantalla; estado despues
          read -r -p "¿Qué ves? " a; echo "respuesta: $a" > "$O/pasos.txt"; sync; exit 0;;
  *) die "uso: pantalla.sh hidpi | hdr | color [\"nvgfbbpc=10 ...\"] | estado | apagar";;
esac
for f in $A; do case "$f" in nvgfbhidpi=1|nvgfbhdr=1|nvgfbbpc=6|nvgfbbpc=8|nvgfbbpc=10|nvgfbbpc=12|nvgfbformat=[012]|nvgfbvib=[0-9]*) ;; *) die "boot-arg no admitido: $f";; esac; done
cerrojo "pantalla $1"
cd "$W" || die "falta $W"
B=${NVG_PAQUETE:-build/reinicio18-usb}
for d in nvgrm nvgdisplay; do [ -d $B/$d ] || die "falta $W/$B/$d"; done
sudo -v || die "sin sudo"
D=$(diskutil list external physical | awk '/EFI/{print $NF; exit}'); [ -n "$D" ] || die "no veo la EFI de la USB"
diskutil mount "$D" >/dev/null || die "no monta $D"
V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p')
carpeta "pantalla-${1}"; estado antes
W_ARGS=(); [ -n "$A" ] && W_ARGS=(--with "$A")
{ sudo kernel/k1/k1_usb.sh k1 $B/nvgrm --display $B/nvgdisplay "${W_ARGS[@]+"${W_ARGS[@]}"}" "$V" \
  && sudo tools/install/b2_usb.sh "$V"; } 2>&1 | tee "$O/usb.txt"
[ "${PIPESTATUS[0]}" = 0 ] || die "falló al escribir la USB; NO reinicies sin avisar (registro en $O/usb.txt)"
sync
echo; echo "Tras reiniciar arranca la USB (F12) y mira: $VER."
[ -n "$A" ] && echo "Luego: $0 estado   y para quitarlo: $0 apagar"
echo "Si queda negra: el primer bloque de $W/k1-results/reinicio18-prep/LEEME.md (desde el disco)."
read -r -p "Enter para reiniciar (Ctrl+C si prefieres hacerlo luego). " _ || die "cancelado"
sudo shutdown -r now
