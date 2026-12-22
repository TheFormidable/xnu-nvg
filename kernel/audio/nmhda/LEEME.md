NMHDA copiado sin cambios de `kexts/NMHDA` de nullmoth/nvidia-macos-driver (commit 9b26f25).
Copyright (c) 2026 NullMoth Systems. SPDX-License-Identifier: GPL-3.0-only (ver LICENSE).
Único cambio: build.sh sin los dos chequeos `../../build/*.sh` de la referencia.
Compilar: `./build.sh <Lilu DEBUG .kext> <MacKernelSDK> <salida>`. Instalar: OpenCore, después de Lilu y AppleALC;
desactivar SimpleHDA (reinicio16). Diagnóstico: `sysctl debug.nmhda`.
