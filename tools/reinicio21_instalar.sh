#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# tools/reinicio21_instalar.sh [safari] [sinpantalla] [base] | vuelta : what Isaac runs (no sudo in front).
# Installs build/reinicio21-usb with HiDPI and HDR10 on (one reboot for both) and restarts only after Enter.
#   sinpantalla  the same without HiDPI and HDR10
#   base         build/reinicio21-base-usb: without a3de20ec (NVGA IOSurface seed at registration, for the black
#                WebKit tile; NOT validated, the default package carries it)
#   safari       also metal/install/nvgmetal_safari.sh install (experimental, writes to Preboot, needs SIP's file
#                protection off; WebKit apps may load NVGMetal then). If it fails the rest stays installed.
#   vuelta       puts reinicio20 back (no HiDPI, no HDR) and removes the Safari copy
# Works from a boot of the internal disk with the OpenCore stick plugged in. Waits for the GPU lock (a lock left from
# before this boot is dropped); the stick must keep a test write across a remount; its EFI is copied first; after
# installing every file is compared again.
set -u
[ "$(id -u)" != 0 ] || { echo "sin sudo delante: el guion lo pide"; exit 2; }
X=$(cd "$(dirname "$0")/.." && pwd -P); cd "$X" || exit 2
N=reinicio21; PAN="nvgfbhidpi=1 nvgfbhdr=1"; SAF=; SAFMSG=; BASEPKG=
for a in "$@"; do case "$a" in safari) SAF=1;; base) BASEPKG=1;; sinpantalla) PAN=;; vuelta) N=reinicio20; PAN=;; *) echo "uso: $0 [safari] [sinpantalla] [base] | vuelta"; exit 2;; esac; done
[ $N = reinicio21 ] || { SAF=; BASEPKG=; }
B=build/$N-usb
[ -z "$BASEPKG" ] || B=build/reinicio21-base-usb
FB=/Library/Extensions/NVGFramebuffer.kext
die() { echo; echo "FALLÓ: $*. NO se reinicia. Pega las últimas líneas."; exit 1; }
[ -d $B/nvga ] && [ -d $B/nvgrm ] && [ -d $B/nvgfb/NVGFramebuffer.kext ] && [ -d $B/nmhda/NMHDA.kext ] || die "falta $X/$B o está incompleto"
for n in reinicio20 reinicio21; do   # the package and the one "vuelta" needs
  [ $n = $N ] || [ $N = reinicio21 ] || continue
  P=build/$n-usb
  [ -d $P/nvgrm ] && [ -d $P/nvga ] && [ -d $P/nvgfb/NVGFramebuffer.kext ] && [ -d $P/nmhda/NMHDA.kext ] || die "falta $X/$P o está incompleto"
done
(cd $B && shasum -a 256 -c SHA256SUMS >/dev/null) || die "$B no coincide con su SHA256SUMS"
L=$HOME/xnu-nvg-work/.gpu-lock
BOOT=$(sysctl -n kern.boottime | sed 's/^{ sec = \([0-9]*\).*/\1/')
[ -d "$L" ] && [ "$(stat -f %m "$L")" -lt "$BOOT" ] && { echo "Cerrojo de antes de este arranque: $(cat "$L/owner" 2>/dev/null). Lo quito."; rm -rf "$L"; }
until mkdir "$L" 2>/dev/null; do
  echo "Esperando a que termine una prueba en la GPU: $(cat "$L/owner" 2>/dev/null) (aquí Ctrl+C no rompe nada)"; sleep 20
done
echo "instalar $N (Isaac, $(date '+%H:%M'))" > "$L/owner"
trap 'rm -rf "$L"' EXIT
sudo -v || die "sin sudo"
D=$(diskutil list external physical | awk '/EFI|NO NAME/{print $NF; exit}'); [ -n "$D" ] || die "no veo la USB"
diskutil mount "$D" >/dev/null || die "no monta la USB"
mnt() { V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p'); [ -f "$V/EFI/OC/config.plist" ]; }
remount() {   # what the stick holds, not what the cache holds
  sync; diskutil unmount "$D" >/dev/null 2>&1 || diskutil unmount force "$D" >/dev/null || die "no desmonta la USB"
  diskutil mount "$D" >/dev/null || die "no vuelve a montar la USB"
  mnt || die "tras remontar, en '$V' no está OpenCore"
}
sums() { (cd "$V/EFI" && find . -type f ! -name '._*' -exec shasum -a 256 {} + | LC_ALL=C sort -k 2); }
mnt || die "en '$V' no está OpenCore"
T="$V/EFI/prueba-escritura.$$"; M="prueba $$ $(date +%s)"
echo "$M" > "$T" || die "la USB no deja escribir"
remount; T="$V/EFI/prueba-escritura.$$"
[ "$(cat "$T" 2>/dev/null)" = "$M" ] || die "la USB NO guarda lo que se escribe; no se instaló nada"
rm -f "$T"
R=$HOME/xnu-nvg-work/efi-respaldo/$(date +%Y%m%d-%H%M%S); mkdir -p "$R" && cp -R "$V/EFI" "$R/" || die "no pude copiar la EFI al disco"
diff <(sums) <(cd "$R/EFI" && find . -type f ! -name '._*' -exec shasum -a 256 {} + | LC_ALL=C sort -k 2) >/dev/null || die "la copia de la EFI no coincide"
echo "Copia de la EFI de la USB en $R/EFI"
echo "Instalando $N. No lo cortes."
sudo tools/tanda_final.sh instalar $B || die "tanda_final"
AU=(); [ -d $B/nmhda ] && AU=(--nmhda "$B/nmhda")
sudo kernel/k1/k1_usb.sh k1 $B/nvgrm --display $B/nvgdisplay "${AU[@]+"${AU[@]}"}" --with "nvgfbbpc=10${PAN:+ $PAN}" "$V" || die "USB (k1_usb)"
sudo tools/install/b2_usb.sh "$V" || die "USB (b2_usb)"
sudo tools/vulkan-apps.sh --install || die "vulkan-apps"
# Safari/WebKit copy of the bundle: optional, never fatal. "vuelta" removes it; a copy already there is refreshed.
S=metal/install/nvgmetal_safari.sh
if [ $N != reinicio21 ]; then sudo bash $S remove || SAFMSG="OJO: la copia para Safari no se pudo quitar (sudo $X/$S remove)"
elif [ -n "$SAF" ] || ! bash $S status | grep -q 'NVGMETAL_SAFARI off'; then
  sudo bash $S install || SAFMSG="OJO: el paso de Safari FALLÓ (mira arriba); lo demás sí quedó instalado"
fi
# the WindowServer recovery switch stays off at boot
E=/Users/Shared/xnu-nvg/env.txt
if grep -q '^NVG_RECOVER=1' $E 2>/dev/null; then sudo sed -i '' -e '/^NVG_RECOVER=1/d' $E || die "env.txt"; echo "env.txt: quitado NVG_RECOVER=1"; fi
echo "Comprobando lo instalado..."
mnt || die "la USB ya no está montada"
sums > "$R/escrito.sha256"
remount
sums > "$R/releido.sha256"
diff "$R/escrito.sha256" "$R/releido.sha256" || die "la USB NO guardó lo escrito (copia buena en $R/EFI)"
KX="nvgrm:XnuNvgRM nvgdisplay:NVGDisplay"; [ -d $B/nmhda ] && KX="$KX nmhda:NMHDA"
for k in $KX; do
  cmp -s "$B/${k%:*}/${k#*:}.kext/Contents/MacOS/${k#*:}" "$V/EFI/OC/Kexts/${k#*:}.kext/Contents/MacOS/${k#*:}" || die "${k#*:} de la USB no es el de $N"
done
cmp -s "$B/nvgfb/NVGFramebuffer.kext/Contents/MacOS/NVGFramebuffer" $FB/Contents/MacOS/NVGFramebuffer || die "el NVGFramebuffer instalado no es el de $N"
plutil -lint "$V/EFI/OC/config.plist" >/dev/null || die "config.plist de la USB no se lee"
grep -q 'nvgfbbpc=10' "$V/EFI/OC/config.plist" || die "config.plist sin nvgfbbpc=10"
if [ -n "$PAN" ]; then grep -q 'nvgfbhidpi=1' "$V/EFI/OC/config.plist" && grep -q 'nvgfbhdr=1' "$V/EFI/OC/config.plist" || die "config.plist sin HiDPI y HDR"
else ! grep -qE 'nvgfbhidpi=1|nvgfbhdr=1' "$V/EFI/OC/config.plist" || die "config.plist lleva HiDPI o HDR encendidos"; fi
[ -s "$V/EFI/BOOT/BOOTx64.efi" ] && [ -s "$V/EFI/OC/OpenCore.efi" ] || die "falta el arranque de OpenCore en la USB"
echo "USB comprobada: $(wc -l < "$R/releido.sha256" | tr -d ' ') ficheros iguales tras remontar."
echo
echo "================  $N INSTALADO  ================"
echo "  AL PULSAR ENTER EL MAC SE REINICIA."
echo "  Cierra antes lo que no quieras perder. Arranca la USB (F12)."
[ -z "$SAFMSG" ] || echo "  $SAFMSG"
if [ $N = reinicio21 ]; then
  echo "  Si no hay imagen: arranca el disco, abre Terminal y pega:"
  echo "    $X/tools/reinicio21_instalar.sh vuelta"
  [ -z "$PAN" ] || echo "  (para quitar solo HiDPI y HDR: el mismo guion con sinpantalla en vez de vuelta)"
fi
echo "========================================================"
read -r -p "Enter para reiniciar (Ctrl+C para reiniciar más tarde) " _ || exit 0
rm -rf "$L"; trap - EXIT
sudo shutdown -r now
