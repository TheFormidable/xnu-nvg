#!/bin/bash
# SPDX-License-Identifier: GPL-3.0-only
# webkit_gpu_check.sh [minutos]   (sin sudo, solo lee) - ¿puede el proceso gráfico de WebKit (Safari, Tauri) usar NVGMetal?
# Abre antes la app (Strata) y ejecuta esto: cuenta los rechazos del sandbox y dice si la copia para Safari está puesta.
set -u
m=${1:-10}
here=$(cd "$(dirname "$0")" && pwd)
sh_status=$(bash "$here/nvgmetal_safari.sh" status 2>&1)
deny=$(/usr/bin/log show --last "${m}m" --predicate 'eventMessage CONTAINS "file-map-executable" AND eventMessage CONTAINS "NVGMetal"' 2>/dev/null | grep -c 'deny(')
echo "$sh_status"
echo "rechazos del sandbox en los últimos ${m} min: $deny"
if [ "$deny" -eq 0 ]; then echo "WEBKIT_GPU PASS (sin rechazos; comprueba que abriste la app en esos minutos)"; else echo "WEBKIT_GPU FAIL (WebKit no carga NVGMetal)"; exit 1; fi
