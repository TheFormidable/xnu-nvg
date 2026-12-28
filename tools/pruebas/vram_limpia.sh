#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# VRAM left by one Metal process must not reach the next one. About a minute; uses 1 GiB of video memory.
set -eu
H=$(cd "$(dirname "$0")" && pwd); T=$(mktemp -d); L=$HOME/xnu-nvg-work/.gpu-lock
mkdir -p "$HOME/xnu-nvg-work"
mkdir "$L" 2>/dev/null || { echo "VRAM_LIMPIA: GPU ocupada: $(cat "$L/owner" 2>/dev/null)"; rm -rf "$T"; exit 2; }
echo vram_limpia.sh > "$L/owner"; trap 'rm -rf "$L" "$T"' EXIT; trap 'exit 130' INT TERM HUP
xcrun clang -arch x86_64 -O2 -Wall -fobjc-arc -framework Foundation -framework Metal -o "$T/v" "$H/vram_limpia.m"
"$T/v" escribe
"$T/v" lee
