#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# macOS 27 con Anathema: IOPresentment encendido o apagado en el disco de macOS 27, desde Tahoe o Sequoia.
#
# La imagen normal de Anathema apaga IOPresentment con dos cambios (su tools/m27/r273/PORT-26C62.md):
#   fix39  /Library/Preferences/com.apple.CoreDisplay.plist: useIOP y useIOP_onIG = NO
#   fix40  CoreDisplay::UseIOPresentment() devuelve NO: 3 bytes en dyld_shared_cache_x86_64 (26C62, offset 127225696,
#          80 3d 16 de Apple -> 31 c0 c3), con la caché firmada de nuevo ad hoc en páginas de 4 KiB.
# Su opción `build --gpu` deja los dos fuera. NVGA presenta por IOPresentment (los display pipes, como en Tahoe y
# Sequoia); sin él WindowServer compone en superficies antiguas. Este script hace lo mismo que --gpu sobre un disco ya
# instalado: devuelve los 3 bytes de Apple, pone el hash de esa única página en la firma y quita las dos claves. Guarda
# lo que cambia y `volver` lo deja como estaba. No toca el sistema arrancado (el de 27 está en uso y protegido por SIP).
#
#   sudo sh iop.sh [encender] [VOLUMEN]   VOLUMEN: el de macOS 27 (p. ej. /Volumes/M27); sin él, lo busca. Con /
#                                         (en el propio 27) solo quita las dos claves; la caché, desde Tahoe
#   sudo sh iop.sh volver [VOLUMEN]       deja los dos cambios de Anathema como estaban
#   sh iop.sh estado [VOLUMEN]            solo lee (vale también en 27: sh iop.sh estado /)
set -eu
PATH=/usr/bin:/bin:/usr/sbin:/sbin
BUILD=26C62
UUID=2faf0e8b21093e8da587e0885e369d8f   # la caché de 26C62 (cabecera +0x58)
AT=127225696
APPLE=803d16
ANATHEMA=31c0c3
PB=${IOP_PB:-/usr/libexec/PlistBuddy}   # IOP_PB: solo para la prueba (tools/install/test_iop.sh)

die() { echo "IOP: ALTO: $*" >&2; exit 1; }
hexat() { xxd -p -s "$2" -l "$3" "$1" | tr -d '\n'; }        # FILE OFF LEN -> hex
le64() { h=$(hexat "$1" "$2" 8); r=""; i=15; while [ $i -ge 1 ]; do r="$r$(echo "$h" | cut -c$i-$((i+1)))"; i=$((i-2)); done; printf '%d' "0x$r"; }
be32() { printf '%d' "0x$(hexat "$1" "$2" 4)"; }
page_hash() { dd if="$1" bs=4096 skip="$2" count=1 2>/dev/null | openssl dgst -sha256 | awk '{print $NF}'; }
put() { echo "$3" | xxd -r -p | dd of="$1" bs=1 seek="$2" conv=notrunc 2>/dev/null; }   # FILE OFF HEX

cmd=encender
case "${1:-}" in encender|volver|estado) cmd=$1; shift ;; esac
V="${1:-}"
if [ -z "$V" ]; then
  for d in /Volumes/*; do
    [ -f "$d/System/Library/CoreServices/SystemVersion.plist" ] || continue
    b=$($PB -c 'Print :ProductBuildVersion' "$d/System/Library/CoreServices/SystemVersion.plist" 2>/dev/null || true)
    [ "$b" = "$BUILD" ] && { [ -z "$V" ] || die "hay más de un volumen con macOS 27 ($V y $d): dime cuál"; V=$d; }
  done
  [ -n "$V" ] || die "no encuentro montado el volumen de macOS 27 ($BUILD). Dime su ruta: sudo sh iop.sh $cmd /Volumes/NOMBRE"
fi
V=${V%/}; [ -n "$V" ] || V=/
C="$V/System/Library/dyld/dyld_shared_cache_x86_64"
[ -f "$C" ] || die "no está $C"
b=$($PB -c 'Print :ProductBuildVersion' "$V/System/Library/CoreServices/SystemVersion.plist" 2>/dev/null || true)
[ "$b" = "$BUILD" ] || die "$V es $b, no $BUILD: los bytes de este script son de $BUILD"
[ "$(hexat "$C" 88 16)" = "$UUID" ] || die "la caché de $V no es la de $BUILD que conoce este script"

# la firma: superblob en +0x28, su CodeDirectory (slot 0), hashes de 32 bytes por página de 4 KiB
SIG=$(le64 "$C" 40)
[ "$(hexat "$C" "$SIG" 4)" = "fade0cc0" ] || die "la caché no tiene la firma que espero"
N=$(be32 "$C" $((SIG + 8))); CD=""; i=0
while [ $i -lt "$N" ]; do
  [ "$(be32 "$C" $((SIG + 12 + 8 * i)))" = 0 ] && CD=$((SIG + $(be32 "$C" $((SIG + 16 + 8 * i)))))
  i=$((i + 1))
done
[ -n "$CD" ] && [ "$(hexat "$C" "$CD" 4)" = "fade0c02" ] || die "no encuentro el CodeDirectory"
[ "$(hexat "$C" $((CD + 36)) 2)" = "2002" ] && [ "$(hexat "$C" $((CD + 39)) 1)" = "0c" ] \
  || die "el CodeDirectory no es sha256 en páginas de 4 KiB (¿no es una caché de Anathema?)"
PAGE=$((AT / 4096))
SLOT=$((CD + $(be32 "$C" $((CD + 16))) + 32 * PAGE))
[ $((AT % 4096 + 3)) -le 4096 ] || die "los 3 bytes cruzan dos páginas"

have=$(hexat "$C" "$AT" 3)
case "$have" in "$APPLE") now=encendido ;; "$ANATHEMA") now=apagado ;; *) die "en $AT hay $have, ni el de Apple ni el de Anathema" ;; esac
P=""
for f in "$V/Library/Preferences/com.apple.CoreDisplay.plist" "$V/System/Volumes/Data/Library/Preferences/com.apple.CoreDisplay.plist" \
         "$V - Data/Library/Preferences/com.apple.CoreDisplay.plist" "$V - Datos/Library/Preferences/com.apple.CoreDisplay.plist"; do
  [ -f "$f" ] && { P=$f; break; }
done
keys() { [ -n "$P" ] || { echo "sin archivo"; return; }; for k in useIOP useIOP_onIG; do printf '%s=%s ' "$k" "$($PB -c "Print :$k" "$P" 2>/dev/null || echo '-')"; done; echo; }
if [ "$(hexat "$C" "$SLOT" 32)" = "$(page_hash "$C" "$PAGE")" ]; then sig=cuadra; else sig="NO cuadra"; fi
echo "IOP: $V ($BUILD): UseIOPresentment $now; firma de la página $PAGE: $sig; CoreDisplay: $(keys)"
[ "$cmd" = estado ] && exit 0

[ "$(id -u)" = 0 ] || [ -n "${IOP_PB:-}" ] || die "hace falta sudo: sudo sh $0 $cmd $V"
want=$APPLE; [ "$cmd" = encender ] || want=$ANATHEMA
# antes de escribir nada: el hash guardado de la página debe ser el de la página tal como está
[ "$V" = / ] || [ "$have" = "$want" ] || [ "$sig" = cuadra ] || die "la firma no cuadra con la página $PAGE: no toco nada"
if [ "$V" != / ] && [ "$have" != "$want" ]; then
  [ -w "$C" ] || mount -uw "$V" 2>/dev/null || true
  [ -w "$C" ] || die "$V está montado solo lectura"
fi
R="$V/Library/Application Support/xnu-nvg/iop"
mkdir -p "$R" || die "no puedo escribir en $V"

# Las preferencias: en el sistema arrancado por defaults (cfprefsd las guarda en memoria), en otro disco en el archivo.
# En 27, /Library está en el volumen de datos: desde Tahoe puede no verse; entonces se quitan desde 27 con este script.
if [ "$V" = / ]; then
  if [ "$cmd" = encender ]; then
    [ -f "$R/com.apple.CoreDisplay.plist" ] || { [ -z "$P" ] || cp -p "$P" "$R/com.apple.CoreDisplay.plist"; }
    for k in useIOP useIOP_onIG; do defaults delete /Library/Preferences/com.apple.CoreDisplay "$k" 2>/dev/null || true; done
  else
    for k in useIOP useIOP_onIG; do defaults write /Library/Preferences/com.apple.CoreDisplay "$k" -bool false; done
  fi
elif [ -n "$P" ]; then
  if [ "$cmd" = encender ]; then
    [ -f "$R/com.apple.CoreDisplay.plist" ] || cp -p "$P" "$R/com.apple.CoreDisplay.plist"
    for k in useIOP useIOP_onIG; do $PB -c "Delete :$k" "$P" 2>/dev/null || true; done
  elif [ -f "$R/com.apple.CoreDisplay.plist" ]; then
    cp -p "$R/com.apple.CoreDisplay.plist" "$P"
  fi
fi

# La caché: nunca la del sistema arrancado (está en uso y SIP la protege).
if [ "$have" != "$want" ]; then
  if [ "$V" = / ]; then
    echo "IOP: preferencias hechas; falta la caché: arranca Tahoe o Sequoia y corre allí sudo sh iop.sh $cmd (busca solo el disco de 27)"
    exit 0
  fi
  [ -f "$R/respaldo.txt" ] || printf 'at=%s bytes=%s slot=%s hash=%s\n' "$AT" "$have" "$SLOT" "$(hexat "$C" "$SLOT" 32)" > "$R/respaldo.txt"
  put "$C" "$AT" "$want"
  put "$C" "$SLOT" "$(page_hash "$C" "$PAGE")"
  sync
  [ "$(hexat "$C" "$SLOT" 32)" = "$(page_hash "$C" "$PAGE")" ] || die "la firma no quedó bien: corre sudo sh $0 volver $V"
fi
have=$(hexat "$C" "$AT" 3)
if [ "$have" = "$APPLE" ]; then now=encendido; else now=apagado; fi
echo "IOP: HECHO: UseIOPresentment $now; CoreDisplay: $(keys)"
[ -n "$P" ] || [ "$cmd" = volver ] || echo "IOP: no vi las preferencias de CoreDisplay en $V: en macOS 27 corre también sudo sh iop.sh encender /"
echo "IOP: reinicia en macOS 27. Vuelta atrás: sudo sh $0 volver $V"
