#!/bin/bash
# Host test of nvgmetal_safari.sh over a fake root (NVGMETAL_SAFARI_TEST_ROOT): the copy, the boot daemon, a boot after
# macOS restored the cryptex, a boot after a system or Safari update, and remove.
X=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
F=0; ok() { if eval "$2"; then echo "ok   $1"; else echo "FAIL $1"; F=1; fi; }
mkdir "$T/bin"
printf '#!/bin/bash\ncp -R "$1" "$2"\n' > "$T/bin/ditto"
printf '#!/bin/bash\n[ "$1" = -a ] && shift 2\nsha256sum "$@"\n' > "$T/bin/shasum"
chmod +x "$T/bin/"*
sed "s|^PATH=.*|PATH=$T/bin:/usr/bin:/bin|" "$X/nvgmetal_safari.sh" > "$T/s.sh"
R=$T/root; export NVGMETAL_SAFARI_TEST_ROOT=$R NVGMETAL_SAFARI_TEST_VERSIONS="build=24H241 extra= safari=20621"
PB=$R/System/Volumes/Preboot/Cryptexes
COPY=$PB/OS/usr/lib/xnu-nvg/NVGMetal.bundle; LINK=$PB/Incoming/OS/Library/GPUBundles/NVGMetal.bundle
PLIST=$R/Library/LaunchDaemons/com.theformidable.xnu-nvg.safari.plist; KEEP="$R/Library/Application Support/xnu-nvg/safari"
mkdir -p "$R/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS" "$PB/OS/usr/lib" "$PB/Incoming/OS"
echo v1 > "$R/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/NVGMetal"
run() { bash "$T/s.sh" "$@" > "$T/out" 2>&1; }
restored() { rm -rf "$PB/OS/usr/lib/xnu-nvg" "$PB/Incoming/OS/Library"; }   # what macOS does to the cryptex at boot

run install; ok "install: copia y enlace" '[ -L "$LINK" ] && [ "$(readlink "$LINK")" = "$COPY" ] && grep -q v1 "$COPY/Contents/MacOS/NVGMetal"'
ok "install: deja el daemon con la copia del script de root" 'grep -q "<string>$KEEP/nvgmetal_safari.sh</string><string>boot</string>" "$PLIST" && [ -x "$KEEP/nvgmetal_safari.sh" ] && ! grep -q KeepAlive "$PLIST"'
ok "install: lo dice y dice cómo quitarlo" 'grep -q "leaves a LaunchDaemon" "$T/out" && grep -q "remove" "$T/out"'
run status; ok "status on" 'grep -q "NVGMETAL_SAFARI on" "$T/out"'
restored; run status; ok "status tras restaurar el cryptex: BROKEN" 'grep -q "BROKEN copy missing" "$T/out"'
run boot; ok "boot la rehace" 'grep -q "NVGMETAL_SAFARI on" "$T/out" && [ -L "$LINK" ] && [ -f "$COPY/Contents/MacOS/NVGMetal" ]'
run boot; ok "boot sin nada que hacer" 'grep -q "already there" "$T/out"'
echo v2 > "$R/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/NVGMetal"; run boot; ok "boot copia el bundle nuevo" 'grep -q v2 "$COPY/Contents/MacOS/NVGMetal"'
restored; NVGMETAL_SAFARI_TEST_VERSIONS="build=24H250 extra= safari=20621" run boot
ok "otra versión del sistema: no hace nada y sale bien" 'grep -q "skip: system or Safari changed" "$T/out" && [ ! -e "$LINK" ] && [ ! -e "$COPY" ]'
NVGMETAL_SAFARI_TEST_VERSIONS="build=24H241 extra= safari=20700" run boot; ok "otra versión de Safari: igual" 'grep -q "skip" "$T/out" && [ ! -e "$LINK" ]'
rm -rf "$PB/OS/usr/lib"; run boot; ok "sin cryptex: lo apunta y sale 0" 'grep -q "skip: no OS cryptex" "$T/out"'
mkdir -p "$PB/OS/usr/lib"; run boot; run remove
ok "remove quita daemon, copia y enlace" '[ ! -e "$PLIST" ] && [ ! -e "$KEEP" ] && [ ! -e "$LINK" ] && [ ! -e "$COPY" ] && grep -q removed "$T/out"'
run status; ok "status off" 'grep -q "NVGMETAL_SAFARI off" "$T/out"'
restored; run install; restored; run remove; ok "remove con el cryptex ya restaurado quita el daemon" '[ ! -e "$PLIST" ] && grep -q "removed (boot daemon)" "$T/out"'
[ $F = 0 ] && echo "test_nvgmetal_safari: PASS" || { echo "test_nvgmetal_safari: FAIL"; exit 1; }
