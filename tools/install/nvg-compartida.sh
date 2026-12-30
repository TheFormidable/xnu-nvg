#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# tools/install/nvg-compartida.sh [DIR]: /Users/Shared/xnu-nvg as the installers leave it (as root). /Users/Shared lets
# any user create things, and env.txt there reaches WindowServer: what neither root nor the person installing made is set
# aside; the folders belong to that person (live switches without sudo); env.txt is root's (changed with sudo).
set -u
D=${1:-/Users/Shared/xnu-nvg}
who=${SUDO_USER:-$(stat -f %Su /dev/console 2>/dev/null)}; who=${who:-root}
CHOWN=${NVG_CHOWN:-chown}
for p in "$D" "$D/live" "$D/env.txt"; do
  [ -e "$p" ] || [ -L "$p" ] || continue
  if [ -L "$p" ] || [ -z "$(find "$p" -maxdepth 0 \( -user root -o -user "$who" \) 2>/dev/null)" ]; then
    mv "$p" "$p.ajeno-$(date +%Y%m%d-%H%M%S)" || { echo "no pude apartar $p (no es de root ni de $who)" >&2; exit 1; }
    echo "AVISO: $p no era de root ni de $who: apartado"
  fi
done
mkdir -p "$D/live" || exit 1
$CHOWN "$who" "$D" "$D/live" && chmod 755 "$D" "$D/live" || exit 1
[ ! -f "$D/env.txt" ] || { $CHOWN 0:0 "$D/env.txt" && chmod 644 "$D/env.txt" || exit 1; }
