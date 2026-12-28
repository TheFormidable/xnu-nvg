#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tras_reinicio.sh: the short check after booting a new package. Read only, no sudo, no GPU test: it prints what loaded,
# what the layout guard decided, Metal, audio and the errors seen on macOS 26.7.5, then plays one system sound.
L=$(mktemp); trap 'rm -f "$L"' EXIT
echo "== macOS $(sw_vers -productVersion) ($(sw_vers -buildVersion)), arranque $(date -r "$(sysctl -n kern.boottime | sed 's/^{ sec = \([0-9]*\).*/\1/')" '+%H:%M')"
echo "== kexts"; kmutil showloaded 2>/dev/null | grep -iE 'nvg|voodoo|nmhda|simplehda' | awk '{print "  " $6, $7}'
/usr/bin/log show --last boot --style compact --info --predicate 'eventMessage CONTAINS "NVGA" OR eventMessage CONTAINS "NVGMetal" OR eventMessage CONTAINS "air2nvvm"' 2>/dev/null > "$L"
echo "== puerta"; grep -oE 'NVGA: (layout de la familia|desplazamientos|ranuras de la familia|no se adjunta|macOS ).*' "$L" | sort -u | cut -c1-200 | sed 's/^/  /'
echo "== pantalla"; system_profiler SPDisplaysDataType 2>/dev/null | grep -E 'Chipset|Metal|Resolution|UI Looks' | sed 's/^ */  /'
echo "== audio"; system_profiler SPAudioDataType 2>/dev/null | grep -E '^        [^ ].*:$|Default Output|Transport|Manufacturer' | sed 's/^ */  /'
echo "== errores"
echo "  pipelines sin crear: $(grep -c 'pipeline state creation failed' "$L")"
echo "  sin entrada AIR (nombre cortado): $(grep -c 'no AIR entry' "$L")"
echo "  texturas rechazadas: $(grep -c 'tiled backing: alias refused\|tiled backing: the other' "$L")"
echo "  WindowServer: $(ps -axo etime,comm | awk '/WindowServer$/{print "en marcha " $1; exit}')"
echo "  informes de caída desde el arranque:"
find "$HOME/Library/Logs/DiagnosticReports" /Library/Logs/DiagnosticReports \( -name '*.ips' -o -name '*.panic' \) -newer /var/run 2>/dev/null |
  sed -E 's#.*/##; s#[-_.]20[0-9]{2}-.*##' | sort | uniq -c | sed 's/^/   /'
echo "== sonido de prueba por la salida por defecto (¿lo oyes por el monitor?)"; afplay /System/Library/Sounds/Glass.aiff && echo "  reproducido"
