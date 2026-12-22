#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# tools/reinicio19_instalar.sh: what Isaac runs (no sudo in front). Installs build/reinicio19-usb and restarts only
# after Enter. "reinicio19_instalar.sh vuelta" puts reinicio18 back (also from a boot of the internal disk).
# Waits for the GPU lock; the stick must keep a test write across a remount; its EFI and the installed
# NVGFramebuffer are copied first; after installing every file is compared again after a remount.
set -u
[ "$(id -u)" != 0 ] || { echo "sin sudo delante: el guion lo pide"; exit 2; }
X=$(cd "$(dirname "$0")/.." && pwd -P); cd "$X" || exit 2
case "${1:-}" in "") N=reinicio19;; vuelta) N=reinicio18;; *) echo "uso: $0 [vuelta]"; exit 2;; esac
B=build/$N-usb
ANT=$HOME/xnu-nvg-work/nvgfb-anterior   # the NVGFramebuffer reinicio19 replaced
FB=/Library/Extensions/NVGFramebuffer.kext
die() { echo; echo "FALLÓ: $*. NO se reinicia. Pega las últimas líneas."; exit 1; }
[ -d $B/nvgrm ] && [ -d $B/nvga ] || die "falta $X/$B"
if [ $N = reinicio19 ]; then
  [ -d build/reinicio18-usb/nvgrm ] || die "falta build/reinicio18-usb: sin él no hay vuelta atrás"
  [ -d $B/nvgfb/NVGFramebuffer.kext ] && [ -d $B/nmhda/NMHDA.kext ] || die "$B incompleto (nvgfb, nmhda)"
else
  [ -d "$ANT/NVGFramebuffer.kext" ] || die "no hay copia del NVGFramebuffer anterior en $ANT"
fi
(cd $B && shasum -a 256 -c SHA256SUMS >/dev/null) || die "$B no coincide con su SHA256SUMS"
L=$HOME/xnu-nvg-work/.gpu-lock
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
if [ $N = reinicio19 ] && ! cmp -s $B/nvgfb/NVGFramebuffer.kext/Contents/MacOS/NVGFramebuffer $FB/Contents/MacOS/NVGFramebuffer; then
  [ -d $FB ] || die "no hay $FB instalado que guardar"
  rm -rf "$ANT" && mkdir -p "$ANT" && cp -R $FB "$ANT/" || die "no pude guardar el NVGFramebuffer instalado"
fi
[ $N != reinicio19 ] || [ -d "$ANT/NVGFramebuffer.kext" ] || die "sin copia del NVGFramebuffer anterior en $ANT"
echo "Instalando $N. No lo cortes."
sudo tools/tanda_final.sh instalar $B || die "tanda_final"
[ $N = reinicio19 ] || sudo bash kernel/nvgfb/mac/aux_nvgfb.sh install "$ANT/NVGFramebuffer.kext" || die "NVGFramebuffer anterior"
AU=(); [ -d $B/nmhda ] && AU=(--nmhda "$B/nmhda")
sudo kernel/k1/k1_usb.sh k1 $B/nvgrm --display $B/nvgdisplay "${AU[@]+"${AU[@]}"}" --with "nvgfbbpc=10" "$V" || die "USB (k1_usb)"
sudo tools/install/b2_usb.sh "$V" || die "USB (b2_usb)"
sudo tools/vulkan-apps.sh --install || die "vulkan-apps"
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
W=$B/nvgfb/NVGFramebuffer.kext; [ $N = reinicio19 ] || W=$ANT/NVGFramebuffer.kext
cmp -s "$W/Contents/MacOS/NVGFramebuffer" $FB/Contents/MacOS/NVGFramebuffer || die "el NVGFramebuffer instalado no es el de $N"
plutil -lint "$V/EFI/OC/config.plist" >/dev/null || die "config.plist de la USB no se lee"
grep -q 'nvgfbbpc=10' "$V/EFI/OC/config.plist" || die "config.plist sin nvgfbbpc=10"
! grep -qE 'nvgfbhidpi=1|nvgfbhdr=1' "$V/EFI/OC/config.plist" || die "config.plist lleva HiDPI o HDR encendidos"
[ -s "$V/EFI/BOOT/BOOTx64.efi" ] && [ -s "$V/EFI/OC/OpenCore.efi" ] || die "falta el arranque de OpenCore en la USB"
echo "USB comprobada: $(wc -l < "$R/releido.sha256" | tr -d ' ') ficheros iguales tras remontar."
echo
echo "================  $N INSTALADO  ================"
echo "  AL PULSAR ENTER EL MAC SE REINICIA."
echo "  Cierra antes lo que no quieras perder. Arranca la USB (F12)."
if [ $N = reinicio19 ]; then
  echo "  Si no hay imagen: arranca el disco, abre Terminal y pega:"
  echo "    $X/tools/reinicio19_instalar.sh vuelta"
fi
echo "========================================================"
read -r -p "Enter para reiniciar (Ctrl+C para reiniciar más tarde) " _ || exit 0
rm -rf "$L"; trap - EXIT
sudo shutdown -r now
