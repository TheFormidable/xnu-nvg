NMHDA copiado sin cambios de `kexts/NMHDA` de nullmoth/nvidia-macos-driver (commit 9b26f25).
Copyright (c) 2026 NullMoth Systems. SPDX-License-Identifier: GPL-3.0-only (ver LICENSE).
Cambios: build.sh sin los dos chequeos `../../build/*.sh` de la referencia; y (21-dic-2026) nmhda.cpp no engancha el
audio NVIDIA en el arranque (con NMHDA activo, reinicio16 se quedó sin imagen; sin él, no). Activar a mano, ya con escritorio y con Isaac delante, un paso cada vez: `sudo sysctl
debug.nmhda_on=1` (sonda), `=2` (arranca el controlador), `=3` (anuncia el enlace), `=4` (topología); o
`tools/pruebas/audio.sh`. Cada paso queda en NVRAM (`nvram nmhda-crumb`), que sobrevive a un cuelgue. No hay forma
de volver atrás sin reiniciar, ni un tiempo límite que salve de un cuelgue de hardware. Causa del cuelgue del 22-dic
(activación de una vez): desconocida. Sin arranque automático hasta probarlo.
Pendiente al meter NMHDA en un paquete: `git apply kernel/audio/docs/nvgfb-reintento-nmhda.patch` y recompilar
NVGFramebuffer; sin eso NVGFB deja de buscar NMHDA a los 12 s de arrancar y no publica la salida. No va aplicado
para no obligar a reconstruir NVGFramebuffer en reinicio18.
Compilar: `./build.sh <Lilu DEBUG .kext> <MacKernelSDK> <salida>`. Instalar: OpenCore, después de Lilu y AppleALC;
desactivar SimpleHDA (reinicio16). Diagnóstico: `sysctl debug.nmhda`.
