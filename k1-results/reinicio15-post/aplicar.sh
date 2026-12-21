#!/bin/bash
# reinicio15b: solo cambia NVGDisplay en la USB (620.85.02 con nvkms_lock/unlock_pm_from_kapi) y reinicia.
# uso: sudo sh ~/xnu-nvg-work/wt-diario/build/reinicio15b/aplicar.sh        (--seco: solo comprueba, sin sudo)
# Si algo falla no reinicia. Vuelta atrás: sudo sh <carpeta de copia>/restaurar.sh (la ruta queda en aplicar.log).
[ "${NVG_RE:-}" = 1 ] || NVG_RE=1 exec /bin/bash "$0" "$@"   # sh (modo POSIX) no tiene >( )
set -u
X=/Users/ike/xnu-nvg-work/wt-diario; H=$X/build/reinicio15b; LOG=$H/aplicar.log
NEW=34a7acba05e54ae250bffc9fe6433477056054c7938d3cf447a8ddf17e7c51e1
RM=8819679d3a82a12ae1fc6dc319e8c944ebef605b93b661fa81b78d87584416c6
SECO=0; [ "${1:-}" = --seco ] && SECO=1
exec > >(tee -a "$LOG") 2>&1
echo "== reinicio15b $(date '+%F %T') seco=$SECO"
falla() { echo "FALLO: $*  (no se reinicia)"; exit 1; }
sha() { shasum -a 256 "$1" | cut -d' ' -f1; }
[ "$(sha "$H/nvgdisplay/NVGDisplay.kext/Contents/MacOS/NVGDisplay")" = "$NEW" ] || falla "NVGDisplay nuevo con otro sha"
[ "$(sha "$H/nvgrm/XnuNvgRM.kext/Contents/MacOS/XnuNvgRM")" = "$RM" ] || falla "XnuNvgRM con otro sha"
bash "$X/tools/check_kext_undef.sh" "$H/nvgdisplay/NVGDisplay.kext" "$H/nvgrm/XnuNvgRM.kext" || falla "símbolos"
D=$(diskutil list external physical | awk '/EFI/{print $NF; exit}'); [ -n "$D" ] || falla "no hay USB con EFI"
V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p')
if [ "$SECO" = 1 ]; then echo "SECO PASS: sha nuevo $NEW, RM $RM, USB $D montada en '${V:-sin montar}'"; exit 0; fi
[ "$(id -u)" = 0 ] || falla "hace falta sudo"
[ -n "$V" ] || { diskutil mount "$D" >/dev/null || falla "no monta $D"; V=$(diskutil info "$D" | sed -n 's/^ *Mount Point: *//p'); }
OC=$V/EFI/OC; [ -f "$OC/config.plist" ] || falla "no hay $OC/config.plist"
C="/Library/Application Support/xnu-nvg/usb-backup-$(date +%Y%m%d-%H%M%S)"; mkdir -p "$C" || falla "copia"
cp -p "$OC/config.plist" "$C/" && cp -R "$OC/Kexts/NVGDisplay.kext" "$C/" || falla "copia"
cat > "$C/restaurar.sh" <<R
#!/bin/sh
D=\$(diskutil list external physical | awk '/EFI/{print \$NF; exit}'); diskutil mount "\$D"
V=\$(diskutil info "\$D" | sed -n 's/^ *Mount Point: *//p')
rm -rf "\$V/EFI/OC/Kexts/NVGDisplay.kext" && cp -R "$C/NVGDisplay.kext" "\$V/EFI/OC/Kexts/" && cp -p "$C/config.plist" "\$V/EFI/OC/config.plist" && echo "RESTAURADO desde $C"
R
echo "copia: $C  (vuelta atrás: sudo sh \"$C/restaurar.sh\")"
bash "$X/kernel/k1/k1_usb.sh" k1 "$H/nvgrm" --display "$H/nvgdisplay" "$V" || falla "k1_usb"
bash "$X/tools/install/b2_usb.sh" "$V" || falla "b2_usb"
[ "$(sha "$OC/Kexts/NVGDisplay.kext/Contents/MacOS/NVGDisplay")" = "$NEW" ] || falla "la USB no tiene el NVGDisplay nuevo"
st=$(bash "$X/kernel/k1/k1_usb.sh" status "$V"); echo "$st" | grep -q 'NVGDisplay.kext enabled=true' || falla "NVGDisplay no está enabled=true"
echo "$st" | grep -q 'XnuNvgRM.kext enabled=true' || falla "XnuNvgRM no está enabled=true"
echo "$st" | grep -q 'amfi_get_out_of_my_way' && falla "boot-args con amfi (B2 no aplicado)"
echo "APLICAR PASS: NVGDisplay $NEW en la USB; reinicio en 5 s"; sync; sleep 5; shutdown -r now
