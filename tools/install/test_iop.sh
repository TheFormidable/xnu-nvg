#!/bin/bash
# tools/macos27/iop.sh on a made-up macOS 27 volume: a sparse cache with the 26C62 header UUID, a 4 KiB-page ad hoc
# signature, the fix40 bytes and a CoreDisplay plist (PlistBuddy replaced by a small script). Needs python3 and xxd.
set -eu
X=$(cd "$(dirname "$0")/../.." && pwd)
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
V="$T/M27"
mkdir -p "$V/System/Library/CoreServices" "$V/System/Library/dyld" "$V/Library/Preferences"
# PlistBuddy: "Print :K FILE" and "Delete :K FILE" on a key=value text file
cat > "$T/pb" <<'EOF'
#!/bin/sh
op=${2%% *}; k=${2#*:}; f=$3
case "$op" in
  Print) v=$(grep "^$k=" "$f" | cut -d= -f2-); [ -n "$v" ] || exit 1; echo "$v" ;;
  Delete) grep -q "^$k=" "$f" || exit 1; grep -v "^$k=" "$f" > "$f.n"; mv "$f.n" "$f" ;;
esac
EOF
chmod +x "$T/pb"
echo "ProductBuildVersion=26C62" > "$V/System/Library/CoreServices/SystemVersion.plist"
printf 'useIOP=false\nuseIOP_onIG=false\nother=1\n' > "$V/Library/Preferences/com.apple.CoreDisplay.plist"
C="$V/System/Library/dyld/dyld_shared_cache_x86_64"
python3 -I - "$C" <<'EOF'
import sys, struct, hashlib
c = sys.argv[1]
AT, SIG = 127225696, 128 << 20
pages = SIG // 4096
hoff = 88
cd_len = hoff + 32 * pages
with open(c, "w+b") as f:
    f.truncate(SIG + 20 + cd_len)
    f.seek(0); f.write(b"dyld_v1  x86_64\0")
    f.seek(0x28); f.write(struct.pack("<QQ", SIG, 20 + cd_len))
    f.seek(0x58); f.write(bytes.fromhex("2faf0e8b21093e8da587e0885e369d8f"))
    f.seek(AT); f.write(bytes.fromhex("31c0c3"))
    f.seek(SIG); f.write(struct.pack(">III", 0xFADE0CC0, 20 + cd_len, 1) + struct.pack(">II", 0, 20))
    cd = struct.pack(">IIIIIIIIIBBBB", 0xFADE0C02, cd_len, 0x20400, 2, hoff, 0, 0, pages, SIG, 32, 2, 0, 12)
    f.seek(SIG + 20); f.write(cd)
    p = AT // 4096
    f.seek(p * 4096); page = f.read(4096)
    f.seek(SIG + 20 + hoff + 32 * p); f.write(hashlib.sha256(page).digest())
EOF
S="$X/tools/macos27/iop.sh"
run() { IOP_PB="$T/pb" sh "$S" "$@"; }
fail() { echo "FAIL: $*"; exit 1; }
slot_ok() { python3 -I - "$C" <<'EOF'
import sys, hashlib
c = sys.argv[1]; AT, SIG = 127225696, 128 << 20; p = AT // 4096
with open(c, "rb") as f:
    f.seek(p * 4096); h = hashlib.sha256(f.read(4096)).digest()
    f.seek(SIG + 20 + 88 + 32 * p); s = f.read(32)
sys.exit(0 if h == s else 1)
EOF
}
bytes_at() { xxd -p -s 127225696 -l 3 "$C"; }

run estado "$V" | grep -q "UseIOPresentment apagado" || fail "estado antes"
run encender "$V" | grep -q "HECHO: UseIOPresentment encendido" || fail encender
[ "$(bytes_at)" = 803d16 ] || fail "bytes tras encender: $(bytes_at)"
slot_ok || fail "firma tras encender"
grep -q '^useIOP' "$V/Library/Preferences/com.apple.CoreDisplay.plist" && fail "claves tras encender"
grep -q '^other=1' "$V/Library/Preferences/com.apple.CoreDisplay.plist" || fail "otras claves perdidas"
run encender "$V" | grep -q "encendido" || fail "encender dos veces"
run volver "$V" | grep -q "HECHO: UseIOPresentment apagado" || fail volver
[ "$(bytes_at)" = 31c0c3 ] || fail "bytes tras volver"
slot_ok || fail "firma tras volver"
grep -q '^useIOP=false' "$V/Library/Preferences/com.apple.CoreDisplay.plist" || fail "claves tras volver"
# a signature that does not match the page: nothing is written
python3 -I -c "
import sys; f=open(sys.argv[1],'r+b'); f.seek((128<<20)+20+88+32*(127225696//4096)); f.write(b'\0'*32)" "$C"
if run encender "$V" 2>/dev/null; then fail "encender con firma que no cuadra"; fi
[ "$(bytes_at)" = 31c0c3 ] || fail "escribió con la firma mal"
grep -q '^useIOP=false' "$V/Library/Preferences/com.apple.CoreDisplay.plist" || fail "tocó las preferencias con la firma mal"
# another build, and the booted system, are refused
echo "ProductBuildVersion=26C91" > "$V/System/Library/CoreServices/SystemVersion.plist"
if run estado "$V" 2>/dev/null; then fail "otra versión aceptada"; fi
echo "PASS: iop.sh"
