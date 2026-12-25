#!/bin/bash
# Prueba de host de nvg-hdr-override.sh con ioreg y plutil simulados.
X=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
F=0; ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; F=1; fi; }
mkdir "$T/bin"
printf '#!/bin/bash\nprintf %s\n' "'    \"DisplayProductID\" = 12501\n    \"DisplayVendorID\" = 13929\n'" > "$T/bin/ioreg"
printf '#!/bin/bash\necho "$*" >> "%s/plutil"\n' "$T" > "$T/bin/plutil"
chmod +x "$T/bin/"*
sed "s|^PATH=.*|PATH=$T/bin:/usr/bin:/bin|" "$X/nvg-hdr-override.sh" > "$T/a.sh"
export NVGH_DIR="$T/o"; f=$T/o/DisplayVendorID-3669/DisplayProductID-30d5
bash "$T/a.sh" install >/dev/null; ok "crea el ajuste" 'grep -q "<data>AQ==</data>" "$f" && grep -q "<integer>12501</integer>" "$f"'
bash "$T/a.sh" remove >/dev/null; ok "lo quita" '[ ! -e "$f" ] && [ ! -e "${f%/*}" ]'
mkdir -p "${f%/*}"; echo ajeno > "$f"
bash "$T/a.sh" install >/dev/null; ok "ajeno: solo añade la clave" '[ "$(cat "$f")" = ajeno ] && grep -q "replace hdr-policy" "$T/plutil"'
bash "$T/a.sh" remove >/dev/null; ok "ajeno: solo quita la clave" '[ -f "$f" ] && grep -q "remove hdr-policy" "$T/plutil" && [ ! -e "$f.xnvg-hdr" ]'
exit $F
