# CUDA en reinicio32 (25-dic-2026, 620.85.02)

Corridas en la RTX 5050 sobre el paquete reinicio32 (compilado desde `8a2176fa`), cada una una sola vez y con el cerrojo de la GPU. Isaac dio su visto bueno a la tanda a las 23:45 UTC y a las dos pruebas cortas de después a las 00:24 UTC. La copia que las corrió es el commit del paquete más solo los archivos de prueba, de modo que el runtime probado es el del paquete. Ninguna añadió líneas de Xid ni de `assert` al registro del kernel, no hubo `hash_mismatch` ni pánico, y WindowServer siguió siendo el mismo proceso.

## 1. La tanda entera

`tools/tanda/70-cuda.sh DIR api,dylib,vk,optix,managed,img`, una corrida, 162 s (23:49 a 23:52 UTC), con los archivos de prueba de `d8666efa`.

- 58 PASS, 1 FAIL, 7 SKIP, 1 INFO ([checks.txt](checks.txt), tal como salieron). Es la primera con OptiX usado dos veces en el mismo proceso y con la parte `img` (lo que usa de CUDA la capa de Smooth Motion de NVIDIA).
- Registro del kernel: 20 líneas de Xid o `assert` antes y 20 después, ninguna nueva. Contador de Xid del RM: 0 antes y después.
- Memoria de la tarjeta según NVML (total 8151 MiB): 1680 MiB usados antes y 1377 después.

**OptiX: las 4 conexiones no crecen con el uso.**

```
CHECK PASS CUDA vk-again - rm_live 49 -> 49, fds 29 -> 29, threads 4 -> 4
CHECK PASS CUDA optix-again - rm_live 83 -> 83, fds 46 -> 46, sockets 16 -> 16, threads 7 -> 7
CHECK PASS CUDA optix-denoiser - PASS mean 0.4988 variance 0.013300 -> 0.000065 (state 11721056, scratch 11721056 bytes) in 29.1 ms
```

El probe usa OptiX dos veces: la primera traza y suelta su contexto de CUDA; la segunda traza con un contexto nuevo y pasa el denoiser. Con el contexto de trazado destruido hay 83 conexiones con el driver del kernel la primera vez y 83 la segunda. Las 4 que quedaban sin explicar en [reinicio28](../cuda-20261225-r28/RESUMEN.md) son, por tanto, estado que la librería de OptiX de NVIDIA crea una vez por proceso y conserva, no una fuga por uso. Al final de la corrida quedan 83 = 49 + 4 + las 30 del contexto de CUDA que la librería retiene con el denoiser, y «recursos» sale INFO con todo explicado. Qué son exactamente las 4 no se sabe: el runtime solo cuenta conexiones.

**El único FAIL: el driver de Vulkan de NVIDIA no ofrece la cola compartida.**

```
CHECK PASS CUDA img-again - rm_live 48 -> 48, fds 30 -> 30, sockets 5 -> 5, threads 4 -> 4
CHECK FAIL CUDA cig-context - context REFUSED the driver has no VK_NV_external_compute_queue: queue data 0 bytes, 0 queues
```

La parte `img` llama a las 51 funciones de libcuda que importa la capa de Smooth Motion (`libnvidia-present.so`). En el contexto primario pasó entera, dos veces en el mismo proceso y con las mismas conexiones (48 y 48). El segundo modo pedía un contexto sobre una cola del dispositivo de Vulkan (`VK_NV_external_compute_queue`, *CUDA in Graphics*) y acabó en su primer paso: el driver no da ninguna cola. Las 7 SKIP son las demás comprobaciones de ese modo.

Por qué es decisión de NVIDIA y no un fallo nuestro (mirando solo las cadenas de texto de las librerías, sin desensamblar nada):

- El nombre `VK_NV_external_compute_queue` no aparece en la librería de Vulkan del driver (`libnvidia-glcore.so.620.85.02`, ni en `libnvidia-eglcore.so.620.85.02`). Sí aparecen en ella, sin faltar ninguno, los 293 nombres de extensiones de dispositivo que la tarjeta anunció con el driver 620.70.06 ([la lista](../../metal/caps/features-620.70.06.txt), que tampoco tiene esa extensión).
- Solo lo nombra la propia capa, en la lista de extensiones que mira.
- Nuestro runtime no filtra la lista de extensiones: el programa ve la que da el driver.

No se simula. Queda como «no disponible en este driver».

Con ese final quedaron sin llamar en la tarjeta 6 de las 51 funciones, que la fase solo llamaba en el segundo modo. Cinco ya las llama otra fase de la tanda, que pasó. La sexta es `cuCtxCreate_v4`, la única de las 51 que crea contextos, y por tanto la que usa la capa para el suyo. Desde `d743215d` la fase crea ese contexto propio con `cuCtxCreate_v4` aunque el driver no ofrezca la cola, y la comprobación de la cola (`cig`) sale SKIP, «no disponible en este driver», en vez de FAIL.

## 2. Borrado de la memoria de vídeo entre procesos

`build/cuda_dylib_scrub` (`native/cuda/cuda_dylib_scrub.c`, `e6505e1d`), una corrida, 7 s (00:27 UTC del 26-dic), resultado 0. No es parte de la tanda.

```
CUDA_SCRUB fill PASS free 6007 MiB of 7759 MiB, 67 blocks of 64 MiB = 4288 MiB written, pattern in 35127296/35127296 sampled words; a block freed and reserved again here: pattern in 0, not zero 0 of 16777216 words; frees it and leaves
CUDA_SCRUB check PASS free 5997 MiB of 7759 MiB, 67 blocks of 64 MiB = 4288 MiB reserved and read without writing in 1.0 s: words with the pattern 0, not zero 0, of 1124073472; at least 817 MiB of it the process before wrote (it wrote 4288 MiB)
CUDA_SCRUB fill-keep PASS free 6000 MiB of 7759 MiB, 67 blocks of 64 MiB = 4288 MiB written, pattern in 35127296/35127296 sampled words; a block freed and reserved again here: pattern in 0, not zero 0 of 16777216 words; leaves with it reserved
CUDA_SCRUB check PASS free 5998 MiB of 7759 MiB, 67 blocks of 64 MiB = 4288 MiB reserved and read without writing in 1.0 s: words with the pattern 0, not zero 0, of 1124073472; at least 817 MiB of it the process before wrote (it wrote 4288 MiB)
CUDA_SCRUB PASS no word of a process's memory in the next one's, after one that freed it and after one that left with it reserved
```

Cuatro procesos, uno tras otro. El primero reserva 67 bloques de 64 MiB, los llena con un patrón, los libera y sale; el segundo reserva lo mismo sin escribir y lo lee entero. El tercero vuelve a llenarlos y sale sin liberar nada, como un proceso que muere; el cuarto vuelve a leer. Cada uno reserva más de media tarjeta (4288 de 7759 MiB), así que dos seguidos comparten por fuerza al menos 4288 + 4288 - 7759 = 817 MiB, sin suponer dónde pone el driver cada bloque. Las dos lecturas: ninguna palabra con el patrón y ninguna distinta de cero entre 1 124 073 472. Un bloque liberado y vuelto a reservar por el mismo proceso también vuelve a cero.

- Registro del kernel y contador de Xid: sin cambios. Memoria usada según NVML: 1662 MiB antes y 1671 después.
- No cubre la memoria gestionada (UVM) ni la de Vulkan o Metal.

## 3. La fase de lo que usa Smooth Motion, sola, con el contexto propio

`tools/cuinit/cuinit.sh TAG i cudaboost,cubin`, una corrida, 73 s (00:39 UTC del 26-dic), resultado 0, con la fase de `d743215d`. Las 133 líneas que la fase escribió están, tal como salieron, en [`tools/tanda/testdata/70-cuda/img-r32.txt`](../../tools/tanda/testdata/70-cuda/img-r32.txt), y lo que el guion de la tanda dice de ellas en [`img-r32.checks.txt`](../../tools/tanda/testdata/70-cuda/img-r32.checks.txt): 19 PASS y un SKIP.

```
RT_PROBE CUDA_IMG again PASS rm_live 48 -> 48, fds 29 -> 29, sockets 5 -> 5, threads 4 -> 4
RT_PROBE CUDA_OWN cig SKIP the driver does not offer VK_NV_external_compute_queue (293 device extensions; CUDA says CIG with Vulkan 0)
RT_PROBE CUDA_OWN context PASS cuCtxCreate_v4 without a queue, popped ours, then none, pushed back ours
RES own_before_events fds=47 sockets=14 rm_live=120 threads=11 rss_mb=429.4
RES own_ctx_destroyed fds=32 sockets=5 rm_live=90 threads=8 rss_mb=371.1
RT_PROBE CUDA_OWN again PASS rm_live 48 -> 48, fds 29 -> 29, sockets 5 -> 5, threads 4 -> 4
RT_PROBE DONE rc=0
```

- Los dos modos pasan enteros, cada uno dos veces en el mismo proceso y con las mismas conexiones al acabar (48 y 48): el contexto primario (7 pasos) y un contexto propio creado con `cuCtxCreate_v4` (su creación y 6 pasos). Con eso las 51 funciones de libcuda que importa la capa han corrido en la tarjeta.
- El contexto propio cuesta lo mismo que uno primario, 30 conexiones (de 90 a 120), y al destruirlo se devuelven todas.
- La cola compartida: el driver anuncia 293 extensiones de dispositivo, tantas como con 620.70.06, y `VK_NV_external_compute_queue` no está. CUDA mismo, preguntado por su atributo de *CUDA in Graphics* con Vulkan, contesta 0.
- Registro del kernel: 20 líneas antes y 20 después. WindowServer, el mismo proceso. Memoria usada según NVML: 1580 MiB antes y 1609 después.

Los registros en crudo no se han subido. Explicado en [docs/CUDA-UVM.md](../../docs/CUDA-UVM.md#la-tanda-de-cuda).
