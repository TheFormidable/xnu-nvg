NMHDA copiado sin cambios de `kexts/NMHDA` de nullmoth/nvidia-macos-driver (commit 9b26f25).
Copyright (c) 2026 NullMoth Systems. SPDX-License-Identifier: GPL-3.0-only (ver LICENSE).
Cambios: build.sh sin los dos chequeos `../../build/*.sh` de la referencia; y (21-dic-2026) nmhda.cpp no engancha el
audio NVIDIA en el arranque (con NMHDA activo, reinicio16 se quedó sin imagen; sin él, no). Activar a mano, ya con
escritorio y con Isaac delante: `sudo sysctl debug.nmhda_on=1`. Sin arranque automático hasta probarlo.
Compilar: `./build.sh <Lilu DEBUG .kext> <MacKernelSDK> <salida>`. Instalar: OpenCore, después de Lilu y AppleALC;
desactivar SimpleHDA (reinicio16). Diagnóstico: `sysctl debug.nmhda`.
