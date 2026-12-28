#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# limite: 180
. "$(dirname "$0")/comun"
falta "$P/glff"; falta "$P/gl_legacy"
"$P/glff" 4 > "$1/glff.txt" 2>&1 && grep -q "renderer NVIDIA" "$1/glff.txt" && grep -q "iosurface pixel BGRA 0 0 255 255 glError 0" "$1/glff.txt" \
  || { cp "$1/glff.txt" "$1/glff-fallo-$$.txt"   # the loader's "mapped ... base=" lines place a crash address
       echo "FAIL glff: $(grep -E "renderer|iosurface" "$1/glff.txt" | tr "\n" " ")"; exit 1; }
exec "$P/gl_legacy"
