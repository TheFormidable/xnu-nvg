#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Measures what is seen when right-clicking real apps in the Dock (menu_visto.m). Run from Terminal; changes nothing.
set -e
D="$(cd "$(dirname "$0")" && pwd)"
O="$HOME/xnu-nvg-work/dock-menu"; mkdir -p "$O"
R="$O/visto-$(date +%Y%m%d-%H%M%S).txt"
xcrun clang -fobjc-arc -O2 -Wall "$D/menu_visto.m" -framework AppKit -framework ScreenCaptureKit \
    -framework CoreMedia -framework CoreVideo -o "$O/menu_visto"
C="${R%.txt}-capturas"
"$O/menu_visto" "$C" "$@" 2>&1 | tee "$R"
{ echo "== log nvg de Dock"; /usr/bin/log show --last 5m --info \
    --predicate '(process == "Dock" OR process == "DockHelper" OR process == "com.apple.dock.extra") AND eventMessage CONTAINS "nvg"' \
    2>/dev/null | tail -150; } >>"$R" || true
echo "Guardado en $R"
