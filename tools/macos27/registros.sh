#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# registros.sh: everything about the GPU and the acceleration that a macOS 27 booted by Anathema can tell, read only,
# in one .tgz on the Desktop (and a copy in /Users/Shared). Nothing is installed, loaded or changed; sudo is only asked
# to read the kernel's messages, the logs of the boot and the Anathema partition's boot log.
#   sh registros.sh
# Serial numbers, UUIDs, MAC addresses and the user's name are replaced before the archive is made: it may go to a
# public repository (k1-results). Apple's and NVIDIA's binaries are never copied, only their names and SHA-256.
set -u
# sh registros.sh anterior: the logs of the last 3 hours (the trial start too, not only this one)
export LB='--last boot'; [ "${1:-}" = anterior ] && export LB='--last 3h'
D=$(date -u +%Y%m%dT%H%MZ)
N=macos27-registros-$D
O=${TMPDIR:-/tmp}/$N
mkdir -p "$O" || exit 1
echo "registros en $O"
t() {   # t FILE COMMAND...: one source to one file; a failure is noted, never the end of the run
  f=$1; shift
  printf '$ %s\n' "$*" > "$O/$f"
  "$@" >> "$O/$f" 2>&1 || echo "(salida $?)" >> "$O/$f"
  printf '  %s\n' "$f"
}
[ "$(id -u)" = 0 ] || sudo -v || echo "sin sudo: faltarán el registro del núcleo y el de arranque"
t version.txt sh -c 'sw_vers; uname -a; sysctl kern.version kern.osversion kern.bootargs hw.model machdep.cpu.brand_string hw.memsize 2>&1; csrutil status; nvram -p 2>&1 | grep -v -i -E "serial|uuid|mlb|rom|wifi|bluetooth|bt" | head -60'
t anathema.txt sh -c 'ls -la /Library/Anathema /Library/Anathema/Drivers /Library/Anathema/Vulkan /Library/Logs/Anathema 2>&1; for f in /Library/Anathema/features /Library/Anathema/drivers-version /Library/Anathema/app-version /Library/Anathema/boot-partition /Library/Anathema/drivers-highwater; do echo "== $f"; cat "$f" 2>&1; done; for f in /Library/Logs/Anathema/*; do echo "== $f"; tail -n 400 "$f" 2>&1; done; for v in /Volumes/*; do ls "$v/anathema" >/dev/null 2>&1 && { echo "== $v/anathema"; ls -la "$v/anathema"; cat "$v/anathema/xargs.txt" "$v/anathema/xargs-try.txt" 2>&1; }; done'
t bootlog.txt sh -c 'b=$(command -v anathema-bootlog || ls /usr/local/sbin/anathema-bootlog /usr/local/bin/anathema-bootlog /Library/Anathema/anathema-bootlog 2>/dev/null | head -1); echo "bootlog: ${b:-no está}"; diskutil list; p=$(diskutil list | awk "/anathema|Anathema|bootlog/ {print \$NF}" | head -1); echo "partición: ${p:-ninguna con ese nombre}"; if [ -n "$b" ] && [ -n "$p" ]; then sudo -n "$b" recover-disk "/dev/r$p" | tail -c 400000; fi'
t kexts.txt sh -c 'kmutil showloaded --list-only 2>&1 || kextstat'
t kexts-sistema.txt sh -c 'ls -la /System/Library/Extensions /Library/Extensions 2>&1'
t pci.txt sh -c 'ioreg -l -w0 -r -c IOPCIDevice | grep -E "\"(name|IOName|vendor-id|device-id|subsystem-id|subsystem-vendor-id|class-code|reg|assigned-addresses|IOPCIResourced|IOPCIExpressLinkStatus|IOPCIExpressLinkCapabilities|pcidebug|acpi-path|IOReportLegend)\"|\+-o"'
t ioreg-completo.txt ioreg -l -w0
t nvidia-ioreg.txt sh -c 'ioreg -l -w0 -p IOService | awk "/\\+-o /{if (keep) print blk; blk=\$0; keep=0; next} {blk=blk \"\\n\" \$0; if (\$0 ~ /<de100000>|<de10/) keep=1} END{if (keep) print blk}"'
t accel.txt sh -c 'for c in IOAccelerator IOAcceleratorES IOAccelDevice2 IOGraphicsAccelerator2 IOFramebuffer IODisplay IODisplayConnect AppleGraphicsDeviceControl IOMobileFramebuffer IOPresentment IOSurfaceRoot IOGPU; do echo "===== $c"; ioreg -l -w0 -r -c $c 2>&1 | head -1500; done'
t nvga.txt sh -c 'ioreg -l -w0 -r -c IOPCIDevice | grep -E "\"(nvga-|IOName\" = \"display)" ; echo "== instancias"; ioreg -l -w0 -r -c IOKitDiagnostics 2>/dev/null | tr "," "\n" | grep -E "NVG|XnuNvg" ; echo "== clases"; ioreg -w0 -c NVGAccelerator; ioreg -w0 -c IOAccelerator | head -20; ioreg -l -w0 -r -c AppleGPUWrangler 2>/dev/null | grep -i -E "accel|agdc" | head'
t anathema-ioreg.txt sh -c 'ioreg -l -w0 | grep -n -i -E "anathema|nvclean|summyt" | head -400'
t metal.txt sh -c 'system_profiler SPDisplaysDataType SPHardwareDataType SPPCIDataType 2>&1 | grep -v -i -E "serial|uuid|provisioning"; system_profiler -json SPDisplaysDataType 2>&1'
t metal-bundles.txt sh -c 'ls -la /System/Library/Extensions/*.bundle /Library/GPUBundles 2>&1 | head -300; ioreg -l -w0 | grep -E "MetalPluginName|MetalPluginClassName|IOGLBundleName|IOGVACodec|MetalStatisticsName" | sort | uniq -c'
t dyld.txt sh -c 'for d in /System/Volumes/Preboot/Cryptexes/OS/System/Library/dyld /System/Cryptexes/OS/System/Library/dyld /System/Library/dyld /System/Volumes/Preboot/Cryptexes/Rosetta/System/Library/dyld /usr/libexec/rosetta; do echo "== $d"; ls -la "$d" 2>&1 | head -40; done; file /System/Library/Frameworks/Metal.framework/Versions/A/Metal /System/Library/CoreServices/WindowServer.app/Contents/MacOS/WindowServer /System/Library/PrivateFrameworks/SkyLight.framework/Versions/A/Resources/WindowServer 2>&1'
t metallibs.txt sh -c 'for f in /System/Library/Frameworks/QuartzCore.framework/Versions/A/Resources/default.metallib /System/Library/PrivateFrameworks/SkyLight.framework/Versions/A/Resources/*.metallib /System/Library/Frameworks/CoreImage.framework/Versions/A/Resources/default.metallib /System/Library/Frameworks/CoreImage.framework/Versions/A/CoreImage.metallib /System/Library/PrivateFrameworks/RenderBox.framework/Versions/A/Resources/default.metallib /System/Library/PrivateFrameworks/CoreUI.framework/Versions/A/Resources/default.metallib; do [ -f "$f" ] && shasum -a 256 "$f"; done'
t procesos.txt sh -c 'ps axo pid,ppid,%cpu,%mem,rss,etime,comm | grep -v -E "^ *[0-9]+ +[0-9]+ +0.0 +0.0 .*(cfprefs|mdworker)"'
t nucleo-dmesg.txt sudo -n dmesg
t nucleo.txt sh -c 'log show $LB --predicate "process == \"kernel\"" --style compact 2>&1 | grep -v -E "Sandbox: .*deny|AppleKeyStore" | tail -n 60000'
t nucleo-gpu.txt sh -c 'log show $LB --predicate "process == \"kernel\"" --style compact 2>&1 | grep -i -E "nv|gpu|accel|framebuffer|IOFB|display|metal|pci|bar|anathema|agdc|presentment|iosurface|panic|assert" | tail -n 30000'
t windowserver.txt sh -c 'log show $LB --predicate "process == \"WindowServer\"" --style compact 2>&1 | tail -n 40000'
t metal-log.txt sh -c 'log show $LB --predicate "subsystem BEGINSWITH \"com.apple.Metal\" OR subsystem BEGINSWITH \"com.apple.SkyLight\" OR subsystem BEGINSWITH \"com.apple.coreanimation\" OR subsystem == \"com.apple.iokit.IOAccelerator\"" --style compact 2>&1 | tail -n 30000'
t anathema-driver.txt sh -c 'a=$(command -v anathema-driver || ls /usr/local/bin/anathema-driver /Library/Anathema/anathema-driver 2>/dev/null | head -1); [ -n "$a" ] && { "$a" list; "$a" report /tmp/xnvg-driver-report.txt && cat /tmp/xnvg-driver-report.txt; }; cat /Library/Anathema/Drivers/state.json /Library/Anathema/Drivers/builtin.json'
t fallos.txt sh -c 'ls -lat /Library/Logs/DiagnosticReports ~/Library/Logs/DiagnosticReports 2>&1 | head -60; for f in $(ls -t /Library/Logs/DiagnosticReports/*.panic /Library/Logs/DiagnosticReports/WindowServer* /Library/Logs/DiagnosticReports/*GPU* ~/Library/Logs/DiagnosticReports/*.ips 2>/dev/null | head -12); do echo "===== $f"; head -c 60000 "$f"; echo; done'
t pantallas.txt sh -c 'system_profiler SPDisplaysDataType -detailLevel full 2>&1 | grep -v -i serial; ioreg -l -w0 -r -c IODisplayConnect | grep -E "IODisplayEDID|DisplayProductName|IODisplayPrefsKey" | head -40'
# the archive must not name the user or the machine: serials, UUIDs and MAC addresses out
u=${XNVG_USER:-$(id -un)}; h=$(scutil --get ComputerName 2>/dev/null || hostname)
for f in "$O"/*.txt; do
  sed -E -e 's/("(IOPlatformSerialNumber|IOPlatformUUID|serial-number|SerialNumber|kUSBSerialNumberString|USB Serial Number|IOMACAddress|board-serial|system-id|platform-uuid|IOPlatformUUID|Hardware UUID|Provisioning UDID|Serial Number[^"]*)" = )[^ ]+/\1"<quitado>"/g' \
         -e 's/(Serial Number[^:]*: ).*/\1<quitado>/' -e 's/(Hardware UUID: |Provisioning UDID: ).*/\1<quitado>/' \
         -e 's/([0-9a-fA-F]{2}:){5}[0-9a-fA-F]{2}/<mac>/g' \
         -e 's/[0-9A-F]{8}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{4}-[0-9A-F]{12}/<uuid>/g' \
         -e "s#/Users/$u#/Users/USUARIO#g" -e "s/[[:<:]]${u}[[:>:]]/USUARIO/g" -e "s/$h/MAC/g" "$f" > "$f.tmp" && mv "$f.tmp" "$f"
done
ls -la "$O" > "$O/indice.txt"
(cd "${O%/*}" && tar czf "$N.tgz" "$N") || exit 1
E="${HOME:-/var/root}/Desktop"; [ "$(id -u)" = 0 ] && [ -n "${XNVG_USER:-}" ] && E="/Users/$XNVG_USER/Desktop"
cp "${O%/*}/$N.tgz" "$E/" 2>/dev/null; mkdir -p /Users/Shared/xnvg-registros 2>/dev/null; cp "${O%/*}/$N.tgz" /Users/Shared/xnvg-registros/ 2>/dev/null; chmod 644 /Users/Shared/xnvg-registros/"$N.tgz" 2>/dev/null
ls -la "$E/$N.tgz" /Users/Shared/xnvg-registros/"$N.tgz" 2>/dev/null
echo "LISTO: $N.tgz en el Escritorio. Arrástralo al chat de Claude."
