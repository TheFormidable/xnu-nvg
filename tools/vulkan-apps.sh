#!/bin/bash
# vulkan-apps.sh: the proprietary NVIDIA Vulkan driver for third-party apps that use the Khronos Vulkan loader
# (auditoría G5). Off by default; this script is the switch. It never touches NVGMetal or WindowServer.
#   sudo tools/vulkan-apps.sh --install [build/libnvg_vkapps.dylib]   copy the library, write the loader manifest
#   sudo tools/vulkan-apps.sh --remove
#        tools/vulkan-apps.sh --status
# Library: /Library/GPUBundles/libnvg_vkapps.dylib (it opens the facade of the installed NVGMetal bundle).
# Manifest: /usr/local/share/vulkan/icd.d/xnu-nvg_icd.json (on the loader's default search path).
set -euo pipefail
LIB=/Library/GPUBundles/libnvg_vkapps.dylib
FAC=/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/libnvg_vulkan.dylib
DIR=/usr/local/share/vulkan/icd.d
MAN=$DIR/xnu-nvg_icd.json
die() { echo "vulkan-apps: $*" >&2; exit 1; }
root() { [ "$(id -u)" = 0 ] || die "ejecutar con sudo"; }
nolinks() { for d in /usr/local /usr/local/share /usr/local/share/vulkan "$DIR"; do [ ! -L "$d" ] || die "$d es un enlace"; done; }
case "${1:-}" in
  --install)
    root
    SRC=${2:-$(cd "$(dirname "$0")/.." && pwd)/build/libnvg_vkapps.dylib}
    [ -f "$SRC" ] || die "falta $SRC (native/build_inproc.sh)"
    [ -f "$FAC" ] || die "falta $FAC (instalar NVGMetal primero)"
    T=$(mktemp -d /private/var/root/nvgvk.XXXXXX)
    cp "$SRC" "$T/l.dylib"; chown root:wheel "$T/l.dylib"; chmod 755 "$T/l.dylib"; mv -f "$T/l.dylib" "$LIB"
    nolinks; mkdir -p "$DIR"; nolinks
    printf '{\n  "file_format_version": "1.0.0",\n  "ICD": {\n    "library_path": "%s",\n    "api_version": "1.3.0"\n  }\n}\n' "$LIB" > "$T/m.json"
    chmod 644 "$T/m.json"; mv -f "$T/m.json" "$MAN"; rm -rf "$T"
    echo "VKAPPS_INSTALL OK $MAN -> $LIB" ;;
  --remove) root; rm -f "$MAN" "$LIB"; echo "VKAPPS_REMOVE OK" ;;
  --status)
    [ -f "$MAN" ] && echo "manifiesto: $MAN" || echo "manifiesto: no"
    [ -f "$LIB" ] && echo "biblioteca: $LIB" || echo "biblioteca: no" ;;
  *) die "uso: vulkan-apps.sh --install [lib] | --remove | --status" ;;
esac
