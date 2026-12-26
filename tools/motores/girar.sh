#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# girar.sh DIR_DEL_PAQUETE MOTOR: el motor arranca por un guion que acorta la espera girando de sus hilos de CPU
# (STRATA_POOL_SPIN_US=50, si no viene ya puesta). Con la CPU ocupada Strata pasaba de 36 a 5 t/s.
set -euo pipefail
b=$1/bin/$2
[ -e "$b.bin" ] && exit 0
mv "$b" "$b.bin"
printf '#!/bin/sh\n: "${STRATA_POOL_SPIN_US:=50}"\nexport STRATA_POOL_SPIN_US\nexec "$(cd "$(dirname "$0")" && pwd -P)/%s.bin" "$@"\n' "$2" > "$b"
chmod +x "$b"
