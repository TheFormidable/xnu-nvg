#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# Host test of nvg-compartida.sh (no root: the ownership changes are stubbed, the files are this user's).
set -u
X=$(cd "$(dirname "$0")/../.." && pwd -P); T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
D=$T/xnu-nvg; f=0; ok() { if eval "$2"; then echo "ok   $1"; else f=1; echo "FAIL $1"; fi; }
run() { SUDO_USER=$(id -un) NVG_CHOWN=true bash "$X/tools/install/nvg-compartida.sh" "$D" > "$T/out" 2>&1; }
run; ok "crea la carpeta y live/" '[ -d "$D/live" ] && [ -n "$(find "$D/live" -maxdepth 0 -perm 755)" ]'
echo NVG_X=1 > "$D/env.txt"; chmod 666 "$D/env.txt"; chmod 777 "$D/live"; run
ok "cierra permisos" '[ -n "$(find "$D/env.txt" -maxdepth 0 -perm 644)" ] && [ -n "$(find "$D/live" -maxdepth 0 -perm 755)" ]'
rm "$D/env.txt"; ln -s /etc/hosts "$D/env.txt"; run
ok "aparta un enlace" '[ ! -e "$D/env.txt" ] && grep -q apartado "$T/out"'
[ $f = 0 ] && echo "test_nvg_compartida PASS" || echo "test_nvg_compartida FAIL"
exit $f
