#!/bin/bash
# Con HDR (nvgfbhdr=1): pide a macOS que no cree su copia HDR10 del modo nativo (clave hdr-policy de CoreDisplay), para que
# Ajustes > Pantallas cargue; los modos HDR10 los da NVGFramebuffer. Archivo de ajuste del monitor conectado.
#   sudo nvg-hdr-override.sh install|remove
PATH=/usr/bin:/bin:/usr/sbin:/sbin
DIR=${NVGH_DIR:-/Library/Displays/Contents/Resources/Overrides}
MARK="<!-- xnu-nvg hdr-policy -->"
remove() {
  local f
  for f in "$DIR"/DisplayVendorID-*/DisplayProductID-*; do
    [ -f "$f" ] || continue
    if grep -qF -- "$MARK" "$f"; then rm -f "$f"; rmdir "${f%/*}" 2>/dev/null
    elif [ -f "$f.xnvg-hdr" ]; then plutil -remove hdr-policy "$f" && rm -f "$f.xnvg-hdr"; fi
  done
}
case "${1:-}" in
  remove) remove; echo "ajuste HDR del monitor quitado";;
  install)
    ids=$(ioreg -lw0 -r -c IODisplayConnect | awk '/"DisplayVendorID"/{v=$NF} /"DisplayProductID"/{p=$NF} v&&p{print v, p; v=p=""}' | sort -u)
    [ -n "$ids" ] || { echo "no veo ningún monitor en ioreg"; exit 1; }
    echo "$ids" | while read -r v p; do
      d=$DIR/DisplayVendorID-$(printf %x "$v"); f=$d/DisplayProductID-$(printf %x "$p")
      mkdir -p "$d" || exit 1
      if [ -f "$f" ] && ! grep -qF -- "$MARK" "$f"; then   # un ajuste ajeno: solo se añade la clave
        plutil -replace hdr-policy -data AQ== "$f" && : > "$f.xnvg-hdr" || exit 1
      else
        cat > "$f" <<PL || exit 1
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
$MARK
<plist version="1.0"><dict>
<key>DisplayVendorID</key><integer>$v</integer>
<key>DisplayProductID</key><integer>$p</integer>
<key>hdr-policy</key><data>AQ==</data>
</dict></plist>
PL
      fi
      chmod 644 "$f"; echo "ajuste HDR del monitor: $f"
    done;;
  *) echo "uso: nvg-hdr-override.sh install|remove"; exit 2;;
esac
