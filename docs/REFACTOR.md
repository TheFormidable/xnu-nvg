# Refactorización del driver (desde 23-dic-2026)

Base: reinicio22 (9714abd3), último arranque con imagen buena. reinicio23 retirado (900448ba, revertido en d15e6321).

## Reglas
- Cada paso compila, pasa las pruebas de host y se puede revertir solo.
- Limpieza (sin cambio de conducta) y cambios de conducta, en commits separados.
- Todo cambio de kext lleva prueba de host de la decisión en C puro (`kernel/accel/src`): las sondas previas a un
  reinicio corren con el kext antiguo y no lo prueban.

## Reparto (23-dic)
| Ruta | Hilo |
|---|---|
| `kernel/accel`, coherencia CPU/GPU, `metal/core/nvg_present*` | Quitar cuadrados negros en Strata |
| resto de `metal/` (política única de VRAM) | Validar MetalFX y DLSS con No Man's Sky |
| scripts de la raíz, `tools/`, instalador | Hacer el driver fácil de instalar y usar |
| `shader/`, `metal/video` | Refactorizar el traductor de shaders y vídeo |
| `kernel/nvgfb`, `kernel/display`, `kernel/uvm`, `kernel/k1`, `kernel/xnu`, `native/`, `gl/`, este documento | Auditar y refactorizar todo el driver (integra) |

Cada hilo audita línea por línea su ruta. Commits pequeños en `claude/nvga-24H241` con `git pull --rebase`; no tocar rutas
de otro hilo sin avisarle; pruebas de host en verde; ningún interruptor nuevo permanente (la ruta vieja se borra al
validar la nueva: `nvgaseedorder` es temporal).

## Fases
0. Red de pruebas.
1. Limpieza: registros antiguos fuera de la punta (siguen en el historial), scripts de etapas, carpetas `s14x`.
2. Coherencia CPU/GPU de IOSurface con una sola regla (abajo).
3. Trocear `air2nvvm.cpp`, `nvg_render.c`, `nvg_device.c`, `nvga_present.cpp`, `NVGFramebuffer.cpp`; una sola política
   de VRAM; retirar `getenv` y boot-args ya validados.
4. Rendimiento y validación en GPU.

## Fase 2: diseño
Problema: `valid` (bits SYS/VRAM) no dice quién escribió después. Una marca DIRTY sobre un plano que la GPU no cambió
bloquea para siempre las escrituras de CPU (franja negra); re-subir a ciegas pisa lo que pintó la GPU (reinicio23).

Regla: cada escritura tiene orden. El kext guarda el seed del IOSurface **en el momento del DIRTY** (`dirty_seed`).
- Escritura de CPU con seed distinto de `dirty_seed`: la CPU es posterior, se sube.
- Seed igual: la GPU es posterior, no se toca la VRAM.
Espacio de usuario y kext usan esa misma regla (la referencia GPL usa seed + generación por plano).

Antes de cambiar el kext: confirmar que toda escritura de CPU pasa por un page-off (si no, una escritura parcial
podría subir páginas viejas) y cubrir ambos casos en `host/test_nvga_core.c`.

Estado 23-dic: regla hecha en el kext (`nvga_cpu_seed`, `nvga_seed_note`), con prueba de host, **apagada** salvo
`nvgaseedorder=1`; sin validar en GPU. Riesgo abierto: una escritura parcial de CPU sin page-off subiría páginas viejas.

Revisión 23-dic 22Z: la regla registraba el seed en el DIRTY **antes** de `IOSurfaceDeviceCache::setCurrent`, que mueve
el propio seed: el grant siguiente lo tomaba por escritura de CPU y subía páginas viejas sobre lo pintado por la GPU
(probable causa de reinicio23, donde 900448ba hacía lo mismo). Corregido con `nvga_seed_absorb` (prueba de host).
Sin confirmar en el Mac que `getUnlockSeed` sea ese contador. Sigue abierto el riesgo de escritura parcial sin
page-off; `nvgaseedorder` se queda apagado. Los dos rastreadores del kext (`nv.seen` de la caché y `plane->seed`)
deben quedar en uno.

## Traductor y vídeo (hecho 23-dic, sin cambio de salida)
- `air2nvvm.cpp` -> `air2nvvm/src/` (fases en `translation.h`, orden en `translate.cpp`): 1388 traducciones idénticas;
  compila en macOS (CI «Compilar paquete», módulo air2nvvm PASS).
- `metal/video`: `nvg_vdec*.c` y `nvg_venc*.c`; `test_video.sh` PASS. Sin validar en GPU ni compilar el plugin VT en macOS.

## NVGMetal (hecho 23-dic, sin GPU)
- nvg_device.c y nvg_render.c partidos en `.inc` (preprocesado idéntico). Una sola cadena de colocación de memoria
  (`nvg_place.h` + `nvg_dev_place`, prueba `test_place`) para imágenes y buffers. Un solo pool de temporales de render.
  Los volcados de diagnóstico pasan a `NVGMTLDiagDump.m`.
- Interruptores quitados. Regla: ninguna prueba, tanda ni script los usaba.
  - Borrados (diagnóstico de No Man's Sky ya cerrado): `NVG_ZOMBIES`, `NVG_TLV_GUARD`, `NVG_TEX_UPLOAD_SYNC`.
  - Fijos como ya eran por defecto: `NVG_PIPELINE_PLACEHOLDER` (siempre en WindowServer),
    `NVG_SPI_STRICT` (siempre la red de reenvío), `NVG_ICB_INDEX_CAP` (65536) y `NVG_A8_NATIVE`
    (A8 nativo con VK_KHR_maintenance5).
