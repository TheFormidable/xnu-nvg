#!/bin/bash
# vulkan-apps.sh: the proprietary NVIDIA Vulkan driver for every third-party Vulkan app (auditoría G5 + G5b).
# It never touches NVGMetal or WindowServer.
#   sudo tools/vulkan-apps.sh --install     the G5 library + loader manifest, the Khronos loader, and the MoltenVK redirect
#   sudo tools/vulkan-apps.sh --remove
#        tools/vulkan-apps.sh --status
# Pieces (all built by native/build_inproc.sh and tools/build_vkloader.sh into build/):
#   G5   /Library/GPUBundles/libnvg_vkapps.dylib + /usr/local/share/vulkan/icd.d/xnu-nvg_icd.json: apps that open the
#        Khronos loader find NVIDIA's ICD.
#   G5b  /Library/GPUBundles/xnu-nvg-vk/{libvulkan.1.dylib,libnvg_vkredirect.dylib} + a LaunchAgent that sets
#        DYLD_INSERT_LIBRARIES for the session: apps that dlopen the MoltenVK they ship (LWJGL/Minecraft, SDL, ports) get
#        the loader with only NVIDIA's ICD. Apps launched after --install; SIP and hardened apps without
#        allow-dyld-environment-variables ignore it. Switches: touch .../xnu-nvg-vk/OFF (all apps), process names in
#        .../xnu-nvg-vk/EXCLUDE (one per line).
set -euo pipefail
X=$(cd "$(dirname "$0")/.." && pwd)
LIB=/Library/GPUBundles/libnvg_vkapps.dylib
FAC=/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/libnvg_vulkan.dylib
DIR=/usr/local/share/vulkan/icd.d
MAN=$DIR/xnu-nvg_icd.json
# NVIDIA's VK_LAYER_NV_present (Smooth Motion): the loader opens it only with NVPRESENT_ENABLE_SMOOTH_MOTION=1
PLIB=/Library/GPUBundles/libnvg_vkpresent.dylib
PDIR=/usr/local/share/vulkan/implicit_layer.d
PMAN=$PDIR/xnu-nvg_present.json
VK=/Library/GPUBundles/xnu-nvg-vk
RED=$VK/libnvg_vkredirect.dylib
LABEL=com.theformidable.xnu-nvg.vkredirect
AGENT=/Library/LaunchAgents/$LABEL.plist
die() { echo "vulkan-apps: $*" >&2; exit 1; }
root() { [ "$(id -u)" = 0 ] || die "ejecutar con sudo"; }
nolinks() { for d in /usr/local /usr/local/share /usr/local/share/vulkan "$DIR" "$PDIR"; do [ ! -L "$d" ] || die "$d es un enlace"; done; }
gui_uid() { stat -f %u /dev/console 2>/dev/null || true; }
put() { # put SRC DEST MODE: copy through a root-only temp dir, then rename into place
    cp -L "$1" "$T/f"; chown root:wheel "$T/f"; chmod "$3" "$T/f"; mv -f "$T/f" "$2"; }
case "${1:-}" in
  --install)
    root
    SRC=$X/build/libnvg_vkapps.dylib; SRED=$X/build/libnvg_vkredirect.dylib; SLDR=$X/build/vkloader/libvulkan.1.dylib
    for f in "$SRC" "$SRED"; do [ -f "$f" ] || die "falta $f (native/build_inproc.sh)"; done
    [ -f "$SLDR" ] || die "falta $SLDR (tools/build_vkloader.sh)"
    [ -f "$FAC" ] || die "falta $FAC (instalar NVGMetal primero)"
    [ ! -L "$VK" ] || die "$VK es un enlace"
    T=$(mktemp -d /private/var/root/nvgvk.XXXXXX)
    put "$SRC" "$LIB" 755
    mkdir -p "$VK"; chown root:wheel "$VK"; chmod 755 "$VK"
    put "$SLDR" "$VK/libvulkan.1.dylib" 755
    put "$SRED" "$RED" 755
    nolinks; mkdir -p "$DIR"; nolinks
    printf '{\n  "file_format_version": "1.0.0",\n  "ICD": {\n    "library_path": "%s",\n    "api_version": "1.3.0"\n  }\n}\n' "$LIB" > "$T/m.json"
    chmod 644 "$T/m.json"; mv -f "$T/m.json" "$MAN"
    if [ -f "$X/build/libnvg_vkpresent.dylib" ]; then
        put "$X/build/libnvg_vkpresent.dylib" "$PLIB" 755
        nolinks; mkdir -p "$PDIR"; nolinks
        sed "s|\./libnvg_vkpresent.dylib|$PLIB|" "$X/build/nvg_vkpresent.json" > "$T/p.json"
        chmod 644 "$T/p.json"; mv -f "$T/p.json" "$PMAN"
    fi
    cat > "$T/a.plist" <<EOF
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0">
<dict>
  <key>Label</key><string>$LABEL</string>
  <key>ProgramArguments</key>
  <array><string>/bin/launchctl</string><string>setenv</string><string>DYLD_INSERT_LIBRARIES</string><string>$RED</string></array>
  <key>RunAtLoad</key><true/>
</dict>
</plist>
EOF
    chown root:wheel "$T/a.plist"; chmod 644 "$T/a.plist"; mv -f "$T/a.plist" "$AGENT"; rm -rf "$T"
    U=$(gui_uid)
    if [ -n "$U" ] && [ "$U" != 0 ]; then
        old=$(launchctl asuser "$U" launchctl getenv DYLD_INSERT_LIBRARIES 2>/dev/null || true)
        [ -z "$old" ] || [ "$old" = "$RED" ] || echo "vulkan-apps: aviso: DYLD_INSERT_LIBRARIES era '$old'; se sustituye" >&2
        launchctl asuser "$U" launchctl setenv DYLD_INSERT_LIBRARIES "$RED"
    fi
    echo "VKAPPS_INSTALL OK $MAN -> $LIB; redirect $RED (apps abiertas desde ahora)" ;;
  --remove)
    root
    U=$(gui_uid)
    [ -z "$U" ] || [ "$U" = 0 ] || launchctl asuser "$U" launchctl unsetenv DYLD_INSERT_LIBRARIES || true
    rm -f "$AGENT" "$MAN" "$PMAN" "$LIB" "$PLIB" "$RED" "$VK/libvulkan.1.dylib"; rmdir "$VK" 2>/dev/null || true
    echo "VKAPPS_REMOVE OK (las apps ya abiertas siguen con lo que cargaron)" ;;
  --status)
    for f in "$MAN" "$LIB" "$PMAN" "$PLIB" "$VK/libvulkan.1.dylib" "$RED" "$AGENT"; do [ -f "$f" ] && echo "sí: $f" || echo "no: $f"; done
    [ ! -f "$VK/OFF" ] || echo "redirección APAGADA ($VK/OFF)"
    echo "DYLD_INSERT_LIBRARIES de la sesión: $(launchctl getenv DYLD_INSERT_LIBRARIES 2>/dev/null || true)" ;;
  *) die "uso: vulkan-apps.sh --install | --remove | --status" ;;
esac
