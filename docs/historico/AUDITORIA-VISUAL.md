# Auditoría de fallos visuales frente al driver de referencia (14-dic)

Pregunta de Isaac: por qué seguimos con tantos fallos y errores visuales. Método: cada arreglo visual del CHANGELOG del
driver de referencia (rama de trabajo, 3.0.20) se buscó en nuestro código (`metal/`, `native/inproc/`), y se cruzó con
los logs K1 de `k1-results/` (ws-sample 12-dic, ab-14g, ab-14m, ws-gpu-run 13-dic). La referencia solo como guía.

## Conclusión

No hay una causa única. Los fallos vienen de **cinco clases**, y dos son propias de nuestra arquitectura (la referencia
no las tiene porque compila con su propio compilador y no usa rutas de copia por CPU):

1. **Coherencia de IOSurfaces entre procesos (ruta P3, copia por CPU).** En el log de WindowServer, 473 superficies
   BGRA usan P3 (pitch no múltiplo de 128 B que exige el driver). Contenido viejo, parpadeo y ventanas a medias salen de
   aquí.
2. **Pipelines que no se crean (S3: claves donadas, NVuc).** Objetos que no se dibujan: estrellas (sin NVuc), Spine y
   Grayscale (el driver rechaza las claves frescas con depth+stencil).
3. **Funciones de shader que no tenemos** (bibliotecas cosidas, funciones visibles/enlazadas de CoreImage): imagen gris.
4. **Formatos y descriptores** (A8 como destino, descriptores nulos de un solo tipo, ranuras liberadas sin limpiar).
5. **Sin oráculo de píxeles**: los 258 shaders de WS "pasan" en GPU porque no cuelgan, no porque den la imagen correcta.

## Hallazgos (prioridad)

| # | Prio | Hallazgo | Evidencia | La referencia | Arreglo |
|---|---|---|---|---|---|
| 1 | P0 | Un evento compartido (MTLSharedEvent de Apple) se señalaba al terminar la GPU, **antes** de que la ruta P3 copie los píxeles a la IOSurface: WindowServer despierta y lee el cuadro anterior | `NVGMTLSync.m` `bridge_fire` vía `nvg_event_notify`, independiente de `p3_done` (`nvg_present.c`); los drawables P3 ya esperaban (`nvg_present_after_out`), los eventos no | "macOS lee la ventana justo después de dibujarla; el driver termina antes, como los de Apple" (capturas borrosas/vacías) | **Hecho en este commit**: `NVGMTLBridgeCommit` mueve las señales tras las copias P3 (`nvg_present_cpu_outs`). Validar en K1 |
| 2 | P0 | P3 decide releer por la semilla de la IOSurface + "solo VRAM válida"; no hay contador de generación en NVGA. Un page-off de un tercero entre dos usos oculta una escritura | `docs/PENDIENTES.md` 0.1 (limitación anotada), `nvg_present.c` `stale_seed` | Generación de VRAM además de la semilla | Contador de generación por superficie en NVGA (sube en cada SURF_DIRTY/hold retirado/unlock de escritura) leído por P3 |
| 3 | P0 | 473 superficies de WS por P3 (CPU). Cada copia es una ventana de incoherencia y coste | ws-sample-20261212 `log-1530-nvg.txt` | Copias por GPU con imagen propia en mosaico + generación | Pasar P3 a copia por GPU (P3 directo ya existe con `NVG_P3_DIRECT`) y medir cuántas quedan en CPU **17-dic, NVGA 0.6.43:** la VRAM de NVGA de esos planos tiene filas de 128 B (las del driver) y NVGA convierte las filas en cada page-on/off (copy engine multilínea, BAR1 fila a fila): las texturas importan exacto (P1) y P3 queda solo de reserva. `nvgapitch=0` lo apaga. Comprobación K1: `tools/tanda/37-acc-pitch.sh` |
| 4 | P0 juegos | Pipelines rechazados: S3 sin NVuc (estrellas) y claves frescas rechazadas con depth+stencil (Spine, Grayscale) | ab-14g `resumen.txt` 23:34–23:35 | No aplica (NAK compila todo) | Volcar `NVG_S3_DUMP_REFUSED` en K1 y comparar con el gemelo; el id de adjuntos (`attachments_id`) ya separa depth, falta el stencil/formato exacto del gemelo |
| 5 | P0 método | `ws_gpu` solo mira si corre (205/219), no compara píxeles | `metal/shader/ws_gpu/ws_gpu.m` sin comparación | Validación del traductor (TRANSLATOR-VALIDATION) | Oráculo diferencial: mismas entradas en arranque normal (referencia) y en K1 (nuestro), comparar salidas. Es la forma de encontrar shaders que dan mal color. **Hecho (sin K1)**: `WS_GPU_DUMP=1 ws_gpu.sh run` (entradas en rampa fija, lee buffer, texturas escribibles y adjuntos) + `tools/ws_gpu_diff.py A/dump B/dump` (tolerancia por formato) |
| 6 | P1 | Bibliotecas cosidas / funciones visibles de CoreImage: Vista Previa gris | ab-14m: `_lanczosDown2 not in the library`, `stitched libraries are not supported` | Puente con el cosedor de Apple + traducción | Vista Previa ya correcta en K1 k1-14n (721f9631). `linkedFunctions`/`preloadedLibraries` siguen rechazados (`linked_refusal`): enlazar en el pipeline como la referencia | **Enlazadas: hecho (sin K1)**: `functions`/`privateFunctions` se enlazan en el AIR (`air2nvvm_link`, LLVM Linker solo lo necesario); siguen rechazadas `binaryFunctions`/`groups` (punteros a función).
| 7 | P1 | A8Unorm como destino de render o escritura: **rechazado** | `nvg_texture_fmt.c:60` | "Máscaras de texto y badges del Dock en A8 caen en el canal correcto" | Probar `VK_FORMAT_A8_UNORM_KHR` (maintenance5 está) como adjunto; si no, R8 con la salida del shader remapeada (alfa → R) en air2nvvm |
| 8 | P1 | Precisión matemática en GPU: `math_precision` FAIL | `docs/AIR2NVVM-PORCENTAJE.md` | — | Revalidar tras DSETP; bandas y degradados mal salen de aquí |
| 9 | P2 | Descriptor nulo solo 2D: un shader de array/cubo/3D sin textura lee un descriptor de otro tipo (indefinido) | `nvg_args.c` `placeholders_make`, `nvg_device.c` `args_null_writes` | Dummies por tipo: 2D, 2D array, 3D, cubo, cubo array (muestreo y almacenamiento) | Crear los 5 tipos y escribir el que declara cada binding |
| 10 | P2 | Índices del heap liberados conservan el descriptor de una vista destruida; un índice reusado solo reescribe sus bindings, los otros quedan del dueño anterior | `nvg_args.c` `heap_put`/`nvg_args_heap_release` | Relleno inicial y vuelta al dummy al liberar (`NVMTL_HEAP_PREFILL`) | Al liberar y al tomar, escribir los placeholders en 0/2/3/4 |
| 11 | P2 | Xid 69 de SecurityAgent/Centro de Control (clase ce97, método 0x26c) sin causa | `PENDIENTES.md` 0.5 | — | Capturar el pipeline activo al Xid |
| 12 | P2 | Teselación FAIL en GPU | `AIR2NVVM-PORCENTAJE.md` | — | Juegos con teselación dibujan mal |

Ya cubierto (no es causa ahora): placeholders para bindings sin recurso; vistas sRGB↔lineal (`MUTABLE_FORMAT`);
vista de plano en otro formato (14-dic); offsets de buffer (vamos por tabla de direcciones, sin alineación de Vulkan);
framebuffer fetch (copias / `NVG_FETCH_LOCAL`); vblank y refresco (NVGFB 0.1.10).

## Orden propuesto

1. Validar #1 en el próximo K1 (WS sin cuadros viejos; logs `cpu_outs`).
2. #2 + #3: generación en NVGA y P3 por GPU. Es la causa más probable de la mayoría de fallos del escritorio.
3. #5: oráculo diferencial de shaders WS (normal frente a K1), luego #8.
4. #7, #9, #10 (pequeños, generales).
5. Juegos: #4, #6, #12.
