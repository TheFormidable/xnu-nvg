#!/bin/bash
# test_verificar_paquete.sh (macOS): tools/verificar_paquete.sh on small real .pkg files.
X=$(cd "$(dirname "$0")/../.." && pwd -P)
[ "$(uname -s)" = Darwin ] || { echo "TEST_VERIFICAR SKIP (macOS)"; exit 0; }
t=$(mktemp -d "${TMPDIR:-/tmp}/tver.XXXXXX") || exit 1; trap 'rm -rf "$t"' EXIT
export COPYFILE_DISABLE=1
B=$t/tanda/x/A.bundle; mkdir -p "$B/Contents/MacOS"
cp /usr/bin/true "$B/Contents/MacOS/A"; echo data > "$B/Contents/MacOS/opt.manifest"
printf '<?xml version="1.0"?><plist version="1.0"><dict><key>CFBundleExecutable</key><string>A</string><key>CFBundleIdentifier</key><string>t.a</string></dict></plist>\n' > "$B/Contents/Info.plist"
codesign -s - --force "$B/Contents/MacOS/opt.manifest" 2>/dev/null && codesign -s - --force "$B" 2>/dev/null || { echo "TEST_VERIFICAR FAIL no pude firmar"; exit 1; }
pk() { # NAME [guardar|nada] [extra unsigned kext]
  local d=$t/$1; mkdir -p "$d/tools"; cp -Rp "$t/tanda" "$d/payload"; cp "$X/tools/firmas.sh" "$d/tools/"; printf 'exit 0\n' > "$d/tools/check_paquete.sh"
  [ -z "${3:-}" ] || { mkdir -p "$d/payload/$3/Contents/MacOS"; cp "$B/Contents/Info.plist" "$d/payload/$3/Contents/"; echo x > "$d/payload/$3/Contents/MacOS/A"; }
  [ "$2" != guardar ] || bash "$d/tools/firmas.sh" guardar "$d/payload"
  xattr -cr "$d"; pkgbuild --quiet --root "$d" --identifier t.v --version 1 --install-location /tmp/tver "$t/$1.pkg" >/dev/null 2>&1
}
expect() { # RC NAME
  bash "$X/tools/verificar_paquete.sh" "$t/$2.pkg" "$t/tanda" > "$t/$2.log" 2>&1; local rc=$?
  [ $rc = "$1" ] || { cat "$t/$2.log"; echo "TEST_VERIFICAR FAIL $2: rc $rc, esperaba $1"; exit 1; }
}
pk bueno guardar;                    expect 0 bueno
pk sinfirmas nada;                   expect 1 sinfirmas; grep -q "firma de x/A.bundle" "$t/sinfirmas.log" || { echo "TEST_VERIFICAR FAIL otro motivo"; exit 1; }
pk nuevo-sin-firma guardar y/B.kext; expect 1 nuevo-sin-firma; grep -q "firma de y/B.kext" "$t/nuevo-sin-firma.log" || { echo "TEST_VERIFICAR FAIL otro motivo"; exit 1; }
echo "TEST_VERIFICAR PASS 3/3"
