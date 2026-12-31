#!/bin/bash
# test_firmas.sh (macOS): a package loses extended attributes (paquete.sh); the signatures kept there must come back.
X=$(cd "$(dirname "$0")/../.." && pwd -P)
[ "$(uname -s)" = Darwin ] || { echo "TEST_FIRMAS SKIP (macOS)"; exit 0; }
t=$(mktemp -d "${TMPDIR:-/tmp}/firmas.XXXXXX") || exit 1; trap 'rm -rf "$t"' EXIT
B="$t/a b/X.bundle"; mkdir -p "$B/Contents/MacOS"
cp /usr/bin/true "$B/Contents/MacOS/X"; echo "data" > "$B/Contents/MacOS/opt.manifest"
printf '<?xml version="1.0"?><plist version="1.0"><dict><key>CFBundleExecutable</key><string>X</string><key>CFBundleIdentifier</key><string>t.x</string></dict></plist>\n' > "$B/Contents/Info.plist"
codesign -s - --force "$B/Contents/MacOS/opt.manifest" 2>/dev/null && codesign -s - --force "$B" 2>/dev/null || { echo "TEST_FIRMAS FAIL no pude firmar"; exit 1; }
fail() { echo "TEST_FIRMAS FAIL $1"; exit 1; }
bash "$X/tools/firmas.sh" guardar "$t/a b" || fail "guardar"
xattr -cr "$t/a b"
codesign --verify --strict "$B" 2>/dev/null && fail "sin atributos la firma no debía valer"
bash "$X/tools/firmas.sh" poner "$t/a b" || fail "poner"
codesign --verify --strict "$B" 2>/dev/null || fail "la firma no volvió"
echo "TEST_FIRMAS PASS"
