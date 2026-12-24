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

Comprobado en el Mac (23-dic, IOSurface.kext 24H241): `getUnlockSeed` lee +0x10 y `processorDataUpdated` incrementa
+0xc. El contador que mueve `setCurrent` es +0xc, así que no explica reinicio23 (la corrección 8e43011c se revirtió).
La causa de reinicio23 sigue sin confirmar. Los dos rastreadores del kext miran contadores distintos (`nv.seen`: +0xc;
`plane->seed`: +0x10). `nvgaseedorder` se queda apagado.

Interruptor en caliente: `sudo sysctl debug.nvga_seedorder=1` (0 lo apaga), se lee en cada grant; apagado = reinicio22.
No se porta literal el seed+gen de la referencia: allí cada proceso copia a su propia textura y etiqueta la IOSurface;
aquí la copia de VRAM es un plano del kext compartido por todos, así que la etiqueta equivalente es `plane->seed`,
anotada en el DIRTY y en la subida (esta regla). Portar la etiqueta añadiría un tercer rastreador.

Temporal: el sysctl y el boot-arg `nvgaseedorder` se quitan al validar en la tarjeta, junto con la ruta que pierda.

## NVGMetal: memoria agotada (24-dic, en la nube, no validado físicamente)

- **Error a la app.** Si ni la VRAM ni la memoria del sistema admiten un recurso, `newTexture…` y `newBuffer…` devuelven
  nil y dejan una línea en el registro (`nvg: … refused (…) after N room(s)`). Es lo que hacen Metal de Apple y la
  referencia. La referencia solo devuelve un objeto «GPU quitada» cuando el dispositivo se ha perdido.
- **Objetos de más.** Los recursos de hasta 4 MiB comparten bloques de 64 MiB y solo los mayores tienen asignación propia.
  En la prueba `objects` de `test_pkg_textures.sh`, 2000 texturas y 2000 búferes caben en 1 asignación nueva del driver.
  La referencia agrupa los búferes, pero cada imagen lleva su propia asignación (`NVMTL_IMAGE_POOL` viene apagado), así
  que pide más objetos que nosotros. Agrupar más no sirve.
- **Por qué No Man's Sky llega a 16384.** La tabla de vfd guarda los objetos RM que crea el ICD de NVIDIA, que hace los
  suyos por imagen, por búfer y por bind, además de los del paginador cuando la VRAM está llena (30079 altas en un
  minuto). Esos objetos no salen de nuestras asignaciones. La referencia no tiene una tabla así entre el ICD y el RM, y
  por eso el arreglo correcto es quitar el tope (19dd6615, 7e66b14b).
- **Desalojo de texturas frías.** La referencia mueve texturas poco usadas a la memoria del sistema (res2). Nosotros
  dejamos que pagine el propio driver de NVIDIA (`VK_EXT_pageable_device_local_memory` y prioridades), como manda la
  norma. Solo haría falta algo así si el paginador no da abasto, y eso hay que medirlo antes con 19dd6615 instalado.

### NVGMetal: el SYNC-HAZARD de test_pkg_textures (sección ws), 24-dic

La capa de validación (sincronización) marca un READ_AFTER_WRITE: un `vkCmdCopyImageToBuffer` de una lectura escribe un
rango de memoria; la lectura termina, se espera en el host y su buffer se libera; un buffer nuevo de subida recibe ese mismo
rango del asignador y su `vkCmdCopyBufferToImage` lo lee sin barrera. El rastreador de la cola solo conoce recursos vivos,
y un recurso nuevo empieza sin historia; la espera en el host no es dependencia de memoria entre dos envíos.

Comprobado: si la cola arranca cada recurso nuevo como «escrito por todos los comandos» (barrera global en su primer uso),
el aviso desaparece (0 hazards). No se aplica: esa barrera haría que cada command buffer que estrena un recurso espere a todo
el trabajo anterior de la cola, y una app que crea buffers en cada cuadro (No Man's Sky, 396 newBuffer) perdería el
solapamiento entre cuadros. En NVIDIA la escritura ya terminó y se vació al señalar la valla antes de liberar el rango.
Arreglo correcto, si hace falta: que el asignador recuerde en qué cola y hasta qué serial se escribió un rango liberado y
que solo esos estrenos lleven la barrera. Sin validar en GPU; la CI no carga la capa de validación.
