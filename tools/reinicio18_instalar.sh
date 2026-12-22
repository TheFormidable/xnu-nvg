#!/bin/bash
# SPDX-License-Identifier: Apache-2.0
# tools/reinicio18_instalar.sh: what Isaac runs (no sudo in front). Waits for the GPU lock, installs
# build/reinicio18-usb with 10-bit colour, and restarts only after Enter. Releases the lock on any exit.
# The stick (22-dic: a rename that said yes and did not stay): a test write must survive a remount before anything is
# installed, its EFI is copied to the disk first, and after installing every file is compared again after a remount.
set -u
[ "$(id -u)" != 0 ] || { echo "sin sudo delante: el guion lo pide"; exit 2; }
X=$(cd "$(dirname "$0")/.." && pwd -P); cd "$X" || exit 2
B=build/reinicio18-usb
die() { echo; echo "FALLÓ: $*. NO se reinicia. Pega las últimas líneas."; exit 1; }
[ -d $B/nvgrm ] && [ -d $B/nvga ] || die "falta $X/$B"
L=$HOME/xnu-nvg-work/.gpu-lock
until mkdir "$L" 2>/dev/null; do
  echo "Esperando a que termine una prueba en la GPU: $(cat "$L/owner" 2>/dev/null) (aquí Ctrl+C no rompe nada)"; sleep 20
done
echo "instalar reinicio18 (Isaac, $(date '+%H:%M'))" > "$L/owner"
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
echo "Instalando. No lo cortes."
sudo tools/tanda_final.sh instalar $B || die "tanda_final"
sudo kernel/k1/k1_usb.sh k1 $B/nvgrm --display $B/nvgdisplay --with "nvgfbbpc=10" "$V" || die "USB (k1_usb)"
sudo tools/install/b2_usb.sh "$V" || die "USB (b2_usb)"
sudo tools/vulkan-apps.sh --install || die "vulkan-apps"
echo "Comprobando que la USB guardó lo escrito..."
mnt || die "la USB ya no está montada"
sums > "$R/escrito.sha256"
remount
sums > "$R/releido.sha256"
diff "$R/escrito.sha256" "$R/releido.sha256" || die "la USB NO guardó lo escrito (copia buena en $R/EFI)"
for k in nvgrm:XnuNvgRM nvgdisplay:NVGDisplay; do
  cmp -s "$B/${k%:*}/${k#*:}.kext/Contents/MacOS/${k#*:}" "$V/EFI/OC/Kexts/${k#*:}.kext/Contents/MacOS/${k#*:}" || die "${k#*:} de la USB no es el de reinicio18"
done
plutil -lint "$V/EFI/OC/config.plist" >/dev/null || die "config.plist de la USB no se lee"
grep -q 'nvgfbbpc=10' "$V/EFI/OC/config.plist" || die "config.plist sin nvgfbbpc=10"
[ -s "$V/EFI/BOOT/BOOTx64.efi" ] && [ -s "$V/EFI/OC/OpenCore.efi" ] || die "falta el arranque de OpenCore en la USB"
echo "USB comprobada: $(wc -l < "$R/releido.sha256" | tr -d ' ') ficheros iguales tras remontar."
echo
echo "================  reinicio18 INSTALADO  ================"
echo "  AL PULSAR ENTER EL MAC SE REINICIA."
echo "  Cierra antes lo que no quieras perder. Arranca la USB (F12)."
echo "========================================================"
read -r -p "Enter para reiniciar (Ctrl+C para reiniciar más tarde) " _ || exit 0
rm -rf "$L"; trap - EXIT
sudo shutdown -r now
