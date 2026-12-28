# CUDA y la memoria unificada (UVM)

Estado de CUDA en xnu-nvg y cómo está hecho `/dev/nvidia-uvm`, el dispositivo que las librerías de CUDA de NVIDIA abren al arrancar. Para compilar y ejecutar un motor de inferencia, la guía es [OTROS-MOTORES.md](OTROS-MOTORES.md).

## Estado (28-dic-2026)

CUDA pasa de punta a punta en la RTX 5050, en macOS 15 (Sequoia) y, desde el 28-dic, en macOS 26.7.5 ([qué se pasó allí](#la-tanda-de-cuda)). Necesita XnuNvgRM (NVGRM) compilado con `--uvm`: `ioreg -r -c XnuNvgRM -d 1 | grep xnvg-uvm` tiene que decir `ready`. Con él va `XnuNvgUVMFault`, que atiende los fallos de página de la memoria gestionada.

**Validado en la tarjeta con el driver actual, 620.85.02:**

- El contexto primario, `cuMemAlloc`, un cubin sm_120 y sus núcleos, y el resto de la API del driver: atributos, PTX compilado al cargar, el enlazador, varios contextos, *streams*, hilos, memoria del programa registrada, asignación por *stream*, grafos, un bloque de 1 GiB y los errores.
- La memoria gestionada (`cuMemAllocManaged`, con fallos de página de CPU y de tarjeta a través de UVM).
- IPC: un proceso lee la memoria de tarjeta de otro.
- La interoperación con Vulkan: la misma memoria y el mismo semáforo en los dos.
- cudart, NVRTC, cuBLAS y NVML a través de nuestras `.dylib`, y un programa CUDA compilado en el Mac.
- cuFFT, cuRAND, cuSPARSE, cuSOLVER, NPP, nvJPEG y cuDNN 9 (ids 51-81 del cargador, con libstdc++, libgcc_s y zlib de conda-forge): una prueba básica de cada una, comprobada por CPU (`tools/cuda-libs-prueba.sh` y, desde el 25-dic, también la tanda).
- CUPTI (id 82): **funciona en la RTX 5050 con la versión 13.0.85**, la que deja `setup` desde el 25-dic (activa la traza y llegan los registros de las copias de memoria). La 12.9.79 no admite esa tarjeta ([CUPTI y la RTX 5050](#cupti-y-la-rtx-5050)). Solo se probó el trazado de copias de memoria: el resto de CUPTI, no validado físicamente. Las librerías `nvperf` (métricas de hardware) no están conectadas.
- OptiX, trazado y denoiser: pasan en la tanda entera de reinicio32 (25-dic). El denoiser necesita sus pesos, `nvoptix.bin`, junto a las librerías del driver: el paquete instalado los lleva y `prepare_driver.py` los saca desde `fd94d9f2`. Tras usar OptiX quedan 4 conexiones con el driver del kernel, y no crecen con el uso: el probe usa OptiX dos veces en el mismo proceso y la segunda no añade ninguna ([abajo](#la-tanda-de-cuda)).
- Un proceso no lee en la memoria de la tarjeta lo que escribió el anterior, ni si aquel la liberó ni si salió sin liberarla (25-dic, reinicio32; [abajo](#la-tanda-de-cuda)).
- Lo que usa de CUDA la capa de Smooth Motion de NVIDIA: las 51 funciones de libcuda que importa, en el contexto primario y en un contexto propio creado como lo crea ella (25-dic, reinicio32; [abajo](#la-tanda-de-cuda)). Compartir con CUDA una cola de Vulkan (*CUDA in Graphics*) **no está disponible**: el driver de Vulkan 620.85.02 no ofrece esa extensión.
- El proyecto de ejemplo, llama.cpp entero (`test-backend-ops`, 24 832 de 24 832, en siete arranques) y cinco motores generando texto: [OTROS-MOTORES.md](OTROS-MOTORES.md#qué-está-validado-en-la-tarjeta). Esa tabla recoge también llama.cpp con su memoria unificada (las 33 capas de Qwen3.5-9B, unos 54 t/s).

### La tanda de CUDA

Todo lo de esa lista menos su última línea lo lanza `tools/tanda/70-cuda.sh DIR api,dylib,vk,optix,managed`, con el cerrojo de la GPU. Solo lanza procesos CUDA si Isaac ha dado su visto bueno al NVGRM cargado (`/Users/Shared/xnu-nvg/cuda-gpu-ok`; viene de un pánico de UVM ya arreglado), y `tools/cuinit/cuinit.sh` admite una sola corrida por arranque. Por eso en la tanda de cada arranque sale omitida (SKIP). Sus pasadas completas con el resultado apuntado:

| Fecha | Arranque | Driver | Resultado |
|---|---|---|---|
| 19-dic | reinicio11 | 620.70.06 | 37 PASS, 0 FAIL, 1 INFO; sin Xid. NGX arrancó (`Init` 0x1, MetalFX PASS) |
| 21-dic | reinicio15 | 620.85.02 | 37 PASS, 0 FAIL, 1 INFO, con OptiX; sin Xid ([sus líneas](../k1-results/cuda85/checks.txt)) |
| 25-dic | reinicio26 | 620.85.02 | 42 PASS, 3 FAIL, 1 SKIP; ya con cuFFT, cuRAND, cuSPARSE, cuSOLVER, NPP, nvJPEG, cuDNN y CUPTI, y sin OptiX; sin Xid nuevos ni pánico ([sus líneas](../k1-results/cuda-20261225/checks.txt)) |
| 25-dic | reinicio28 | 620.85.02 | 45 PASS, 2 FAIL, 0 SKIP; la primera con todo a la vez: las librerías del toolkit, CUPTI, la fase de Vulkan repetida y OptiX; sin Xid ni `assert` nuevos, ni pánico ([sus líneas](../k1-results/cuda-20261225-r28/checks.txt)) |
| 25-dic | reinicio32 | 620.85.02 | 58 PASS, 1 FAIL, 7 SKIP, 1 INFO; la primera con OptiX usado dos veces y con la parte `img`; sin Xid ni `assert` nuevos, ni pánico ([sus líneas](../k1-results/cuda-20261225-r32/checks.txt)) |
| 28-dic | `cand2`, **macOS 26.7.5** | 620.85.02 | 47 PASS, 0 FAIL, 0 SKIP, 1 INFO; la primera en macOS 26, sin la parte `img`; sin Xid ni `assert` nuevos, ni pánico ([sus líneas](../k1-results/cuda-20261228-macos26/checks.txt)) |

Los tres FAIL y el SKIP de reinicio26, uno por uno:

- **cuDNN: pasó; falló la lectura.** Su línea `CUDA_LIBS cudnn PASS` quedó en mitad de una línea de traza. La salida del programa y la traza del runtime van al mismo fichero, el runtime escribe cada línea de traza a trozos, y otro hilo escribió en medio. El guion buscaba el resultado al principio de línea; desde `4f097504` lo lee esté donde esté, y lo mismo las demás líneas.
- **OptiX: no se ejecutó.** El probe de la copia que corrió la tanda se compiló sin las cabeceras del SDK de OptiX (`NVG_OPTIX_INCLUDE` o `vendor-local/optix-dev`; `native/build_inproc.sh` no las baja) y lo dice con `OPTIX_SKIP`. El FAIL era la línea del denoiser, que el guion daba aparte; ya solo sale el SKIP. Para repetir OptiX hay que correr la tanda desde un clon que las tenga.
- **recursos: las 3 conexiones que quedan tras la fase de Vulkan son de la librería de NVIDIA y no crecen con el uso.** El probe cuenta las conexiones que el proceso tiene abiertas con el driver del kernel (`rm_live`) al acabar cada fase. Tras `cuInit` hay 45 y al final 49. Una es del asignador por *stream* de libcuda, que la librería conserva (lleva su prueba). Las otras 3 aparecen en la fase de Vulkan, y son las mismas desde el 18-dic, con 620.70.06 y con 620.85.02. No se habían visto porque, con OptiX en la corrida, la regla daba por explicada cualquier diferencia con la prueba del denoiser (es el INFO de las dos primeras filas); desde `4f097504` la tanda cuenta fase por fase y pide a cada parte su prueba. El registro de la corrida dice qué son: la librería de Vulkan de NVIDIA pide 2 MiB y 512 KiB de memoria dentro de `vkCreateDevice` y 512 KiB más en el primer envío, mapea los tres bloques en la CPU y no pide liberarlos, ni en `vkDestroyDevice` ni en `vkDestroyInstance`. Cada mapeo de CPU va por una conexión propia, que vive hasta que el mapeo acaba, como en Linux el archivo de un `mmap`. El runtime hizo todo lo que la librería pidió: no hay ninguna liberación rechazada ni pendiente. Faltaba distinguir un estado que la librería guarda una vez de una fuga por uso. Desde `74bfd6e0` el probe repite la fase entera en el mismo proceso, con otro dispositivo de Vulkan y otro contexto de CUDA, y la tanda solo da las 3 por explicadas si la segunda vez acaba con la misma cuenta (comprobación `vk-again`); una más por uso sale como FAIL. En la tarjeta, esa fase sola (25-dic, una corrida en reinicio26 y otra en reinicio27, con los mismos números): 48 conexiones tras la primera vez y 48 tras la segunda; la segunda vez la librería pide memoria al RM 139 veces y todo queda liberado, de modo que lo único sin liberar al final es lo de la primera vez ([sus líneas](../k1-results/cuda-20261225/RESUMEN.md)). Por nuestra parte no hay nada que cerrar: es estado de la librería, que se suelta cuando el programa acaba. El driver de referencia no carga esta librería (su Vulkan es otro) y su propio cliente del RM sigue la misma regla: una conexión por mapeo, cerrada al desmapear. En la tanda entera (reinicio28) la comprobación pasó igual, 49 tras la primera vez y 49 tras la segunda, y «recursos» dio las 3 por explicadas. Sin verificar: si la memoria residente del proceso crece por uso (entre las dos veces subió 6 y 19 MB en las corridas de la fase sola y 12 MB en la tanda; no son conexiones ni memoria pedida al RM, y con dos veces por corrida no se sabe si sigue subiendo).

Los dos FAIL de reinicio28, los dos de OptiX ([las líneas y las cuentas](../k1-results/cuda-20261225-r28/RESUMEN.md)):

- **denoiser: a la copia que corrió la tanda le faltaba `nvoptix.bin`.** `optixDenoiserCreate` devolvió 7990 (error interno) y OptiX dijo por qué en su registro: no pudo abrir `/usr/share/nvidia/nvoptix.bin`, el archivo con los pesos del denoiser. El runtime sirve esa ruta desde el directorio de las librerías del driver, y `prepare_driver.py` solo sacaba del instalador de NVIDIA las librerías y el firmware. El paquete instalado sí lo lleva, porque el 21-dic se añadió a mano al directorio del que se empaqueta. Desde `fd94d9f2` `prepare_driver.py` lo saca también (comprobado con el instalador oficial 620.85.02: sale el mismo archivo que lleva el paquete) y la tanda pone el motivo de OptiX junto al FAIL. A un directorio preparado antes le falta: `python3 prepare_driver.py --download --dest /tmp/nv-620.85.02 && cp /tmp/nv-620.85.02/nvoptix.bin vendor-local/620.85.02/`. Con el archivo en su sitio, la fase de OptiX sola pasó en la tarjeta en ese mismo arranque: el trazado (1024 de 1024 píxeles) y el denoiser (media 0,4988, varianza de 0,0133 a 0,000065), sin Xid ni `assert` nuevos. **La tanda entera con el denoiser no se ha repetido** (`cuinit.sh` admite una corrida por arranque).
- **recursos: tras usar OptiX quedan 4 conexiones, sin explicar.** Tras la fase de Vulkan hay 49 y al final 53. Se vieron porque el denoiser no llegó a crearse: cuando se crea, la librería retiene el contexto primario de CUDA (30 conexiones), y la regla daba por explicado con él todo lo que quedaba al final, también estas 4 (el 21-dic, 83 = 49 + 30 + 4; es el INFO de aquella fila). Esta vez el contexto se soltó y quedaron 53 = 49 + 4, con 2 *sockets* más que antes de la fase. Lo que se sabe: ninguna petición de memoria al RM hecha durante la fase quedó sin liberar, y un segundo contexto de OptiX en el mismo proceso (el del denoiser) no añadió ninguna conexión (83 antes de crearlo y 83 después de destruirlo). Lo que no se sabe: qué son las 4, y si cada uso de OptiX deja otras 4. Para saber lo segundo, desde `44f04a25` el probe usa OptiX dos veces en el mismo proceso, como se hizo con la fase de Vulkan. La primera vez solo traza y suelta su contexto de CUDA. La segunda traza con un contexto nuevo y después pasa el denoiser, que va ahí porque una vez creado la librería retiene el contexto y ya no se puede destruir. Con el contexto de trazado destruido, la segunda vez tiene que haber las mismas conexiones que la primera (comprobación `optix-again`); 4 más sería una fuga por uso. La tanda da las 4 por explicadas solo con ese veredicto y esas dos marcas, y lo que queda al final por el contexto retenido solo si es lo que costó un contexto vivo en el primer uso (30). Con un probe anterior, de un solo uso, ya no da por explicado nada de lo que deja OptiX: el INFO del 21-dic sería hoy un FAIL. Corrió en reinicio32, y la segunda vez no suma (lo siguiente).

Reinicio32 (25-dic, la tanda entera con la parte `img`, 162 s; [las líneas y las cuentas](../k1-results/cuda-20261225-r32/RESUMEN.md)):

- **OptiX: las 4 conexiones no crecen con el uso.** `optix-again` pasa: con el contexto de trazado destruido hay 83 conexiones la primera vez y 83 la segunda, que usa un contexto de CUDA nuevo (y los mismos descriptores, *sockets* e hilos). Las 4 son estado que la librería de OptiX de NVIDIA crea una vez por proceso y conserva; no es una fuga por uso. El denoiser pasa dentro de la tanda (media 0,4988, varianza de 0,013300 a 0,000065), y al final quedan 83 = 49 + 4 + las 30 del contexto que la librería retiene con el denoiser: «recursos» sale INFO, con todo explicado. Qué son exactamente las 4 no se sabe: el runtime solo cuenta conexiones.
- **El único FAIL, `cig-context`: el driver de Vulkan de NVIDIA no ofrece la cola compartida.** Es lo del párrafo siguiente. Las 7 SKIP son las demás comprobaciones de ese modo, que no llegaron a correr. Con el guion de ahora (`d743215d`) esa línea es un SKIP, «no disponible en este driver», y la fase repetida sola ese mismo día pasa entera.

macOS 26.7.5 (28-dic, `cand2`, 135 s; [las líneas y las cuentas](../k1-results/cuda-20261228-macos26/RESUMEN.md)):

- **Pasa todo lo que se pidió, igual que en Sequoia:** la API, Vulkan, OptiX con su denoiser, la memoria gestionada, IPC y las librerías del toolkit. Las 83 conexiones del final son las mismas que en reinicio32. La parte `img` no se pidió: en macOS 26 está sin pasar.
- **llama.cpp, con las 33 capas de Qwen3.5-9B en la tarjeta, va a 53,2 t/s** (53,7 en Sequoia) y escribe el mismo texto ([cómo](OTROS-MOTORES.md#macos-26)).
- **Sin explicar:** la comprobación corta de memoria gestionada da bien sus palabras pero tardó 442 ms, frente a 3 a 23 ms en Sequoia. llama.cpp con la memoria unificada no lo nota (53,5 t/s). Una sola medida.

**Qué dice la línea `kernel`.** La tanda compara el registro del kernel de antes y de después, y falla con cualquier Xid nuevo y con cualquier `assert` de un tipo que no estuviera antes. Los `assert` que el driver ya escribía antes de la corrida salen aparte, contados y con su texto, en `kernel-previos` (INFO). Hace falta porque en macOS 26 el RM de NVIDIA escribe a menudo uno con el uso normal del escritorio (`vaHi <= pMemBlock->end`, `gpu_vaspace.c:1801`: 455 líneas en 130 minutos, sin ningún Xid; en Sequoia salían unas pocas), y contarlos sin más daría por fallo de CUDA lo que no lo es. Lo hace `tools/cuinit/avisos.sh` desde `f4670770`, que además lee el registro entero una sola vez: esa lectura tarda más cuanto más tiempo lleva encendido el Mac (37 s a la media hora). **No validado físicamente:** la tanda con este cambio no se ha repetido en la tarjeta.

**CUDA como lo usa Smooth Motion (parte `img` de la tanda).** Smooth Motion es la capa de Vulkan de NVIDIA que genera fotogramas intermedios (`libnvidia-present.so`, en el paquete desde reinicio32). Arranca CUDA dentro del propio programa de Vulkan: importa 51 funciones de libcuda ([la lista](../tools/tanda/testdata/70-cuda/present-cuda.txt)) y crea un contexto propio con `cuCtxCreate_v4`, la única de las 51 que crea contextos. Donde el driver de Vulkan ofrece la extensión `VK_NV_external_compute_queue`, ese contexto comparte una cola del dispositivo de Vulkan del programa (*CUDA in Graphics*). **El driver 620.85.02 de NVIDIA no la ofrece, así que ese modo no está disponible**: el nombre de la extensión no aparece en su librería de Vulkan, donde sí están los 293 nombres que la tarjeta anunció con 620.70.06 ([la lista](../metal/caps/features-620.70.06.txt), que tampoco la tiene); solo lo nombra la capa, en la lista de extensiones que mira. Es decisión de NVIDIA: no se simula. La capa genera fotogramas sin ella (240 enviados y 480 presentados en la prueba de su hilo, con un programa propio). De las 51, la tanda ya usaba 34; las otras 17 (texturas y superficies, copias en 2D, eventos, grafos grabados de un *stream*, memoria de Vulkan vista como textura, ese contexto) no las había llamado ninguna prueba. Desde el 25-dic la fase `i` del probe (`native/inproc/rt_probe_cuda_img.h`) llama a las 51, comprobando cada resultado por CPU, primero en el contexto primario (lo que hace cualquier programa de CUDA) y después en un contexto propio creado con `cuCtxCreate_v4` como el de la capa (sobre una cola de Vulkan si el driver la ofrece, y sin cola si no), y cada modo dos veces en el mismo proceso para ver si la segunda deja más conexiones con el driver del kernel que la primera. `70-cuda.sh` la lanza si se le pide `img`, al final y en un proceso aparte, para que nada de lo anterior dependa de ella, y no la lanza si la corrida dejó un Xid o un `assert` nuevo, saltó una guarda o se acabó el tiempo. Añade 20 comprobaciones: `img-…` (8, contexto primario), `own-…` (8, contexto propio), `cig` (si ese contexto comparte la cola de Vulkan: con un driver que no ofrece la extensión sale SKIP, «no disponible en este driver», y no es un fallo), `img-proceso`, `img-guardas` e `img-kernel`. Si CUDA rechaza el contexto propio, falla esa comprobación y las demás `own-…` salen omitidas. **En la tarjeta pasa entera** (25-dic, reinicio32, la fase sola, 73 s): los dos modos, cada uno dos veces con las mismas conexiones (48 y 48), con lo que las 51 funciones han corrido en la RTX 5050. El contexto propio se creó sin cola: el driver anuncia 293 extensiones de dispositivo y esa no está, y CUDA mismo contesta que no admite *CUDA in Graphics* con Vulkan en este driver (`CUDA says CIG with Vulkan 0`). Sus líneas, tal como salieron, son una de las corridas que lee la prueba del guion (`tools/tanda/testdata/70-cuda/img-r32.txt`). Antes, en la tanda entera de ese día, había corrido su primera versión, que exigía la cola compartida: el contexto primario pasó y el segundo modo acabó en su primer paso (el FAIL de esa fila). Frame Generation (NGX) no usa CUDA. Lo que esto no cubre: Smooth Motion entero en un juego (lo prueba su propio hilo con un programa de Vulkan).

**Aparte de la tanda: el borrado de la memoria de vídeo entre procesos.** `native/cuda/cuda_dylib_scrub.c` (lo compila `native/cuda/build_cuda_dylib.sh`) comprueba que un proceso no encuentra en memoria de tarjeta recién reservada lo que escribió el anterior. Lanza cuatro procesos, uno tras otro: el primero reserva más de media tarjeta en bloques de 64 MiB, la llena con un patrón, la libera y sale; el segundo reserva lo mismo sin escribir y lo lee entero; el tercero vuelve a llenarla y sale sin liberar nada, como un proceso que muere; el cuarto vuelve a leer. Como cada uno reserva más de media tarjeta, dos seguidos comparten por fuerza al menos lo que suman menos el total, sin suponer dónde pone el driver cada bloque. No reserva nada si no deja 1 GiB libre para el escritorio, y si no hay memoria libre para probar algo lo dice (SKIP) en vez de pasar. En la RTX 5050 con reinicio32 (25-dic, una corrida de 7 s): **PASS**. Cada proceso reservó 4288 de los 7759 MiB; las dos lecturas dieron 0 palabras con el patrón y 0 distintas de cero entre 1 124 073 472, con al menos 817 MiB que con seguridad había escrito el proceso anterior; un bloque liberado y vuelto a reservar por el mismo proceso también vuelve a cero. Sin Xid ni `assert` nuevos ([sus líneas](../k1-results/cuda-20261225-r32/RESUMEN.md)). No cubre la memoria gestionada (UVM) ni la de Vulkan o Metal.

La lectura del guion tiene prueba sin tarjeta, `tools/tanda/test_70_cuda.sh`: ejecuta el guion mismo sobre las líneas de tres corridas reales, la del 21-dic y las dos del 25-dic, y sobre las de la fase de Smooth Motion tal como corrió en la tarjeta (`tools/tanda/testdata/70-cuda`). La fase repetida del probe tiene la suya, `native/tests/test_rt_probe_cuda_vk.sh`: compila la cabecera real de la fase con dobles de Vulkan y de libcuda y comprueba los cuatro desenlaces (misma cuenta, una más por dispositivo, segunda vez rechazada y primera vez rechazada). Los dos usos de OptiX tienen la suya, `native/tests/test_rt_probe_optix.sh`: compila la cabecera real de la fase con las cabeceras del SDK de OptiX y dobles de libcuda y de libnvoptix, y comprueba seis desenlaces (misma cuenta, 4 más con el contexto nuevo, segundo uso rechazado, primer uso rechazado, denoiser sin pesos y un píxel mal en el segundo trazado). Las líneas de su primer desenlace son las que lee la prueba del guion (`tools/tanda/testdata/70-cuda/optix-dos.txt`), y el Mac de GitHub compila desde entonces la fase de OptiX del probe.

NVML: el de NVIDIA es el predeterminado (`native/inproc/nvg_loader.c`); `NVG_NVML=own` deja el de xnu-nvg.

Programas nativos de macOS: `native/cuda/build_cuda_dylib.sh` crea `libcuda.dylib` y las de cudart, NVRTC y cuBLAS, detrás de las cuales están las bibliotecas ELF de NVIDIA, y `tools/cuda-toolkit.sh` baja de PyPI las del toolkit 12.9, con su SHA-256.

### Compilar programas CUDA en macOS

NVIDIA no publica `nvcc` para macOS. Como hace el driver de referencia, el código CUDA se compila con clang `-x cuda` (LLVM 19.1.7 oficial, con NVPTX) contra un árbol de toolkit propio (`vendor-local/cuda-sdk`, montado por `native/cuda/build_cuda_dylib.sh`):

- cabeceras y libdevice de CUDA 12.9 (wheels de PyPI, `tools/cuda-toolkit.sh DIR sdk`);
- `bin/ptxas` y `bin/fatbinary`: programas nuestros que llaman al compilador de PTX (libnvidia-ptxjitcompiler) y a libnvfatbin de NVIDIA a través de sus dylib;
- `lib/`: las dylib de trampolines (libcuda, libcudart, libcublas, libcublasLt, libnvrtc, libnvidia-ml, libnvfatbin).

Por defecto el programa lleva un cubin sm_90 y su PTX, y libcuda compila ese PTX para sm_120 la primera vez (en llama.cpp, unos 3,5 min; después va a la caché). Con clang 20.1.7 o 23.1.7 se puede llevar código sm_120 propio.

La forma de usarlo es `tools/xnvg-cuda`, que pone todos los ajustes que clang necesita, sin parchear nada de NVIDIA ni de LLVM. Cuáles son y por qué cada uno: [OTROS-MOTORES.md](OTROS-MOTORES.md#qué-hace-por-dentro). `tools/cuda-llama.sh deps|build|run|ops` es la ruta manual anterior, solo para llama.cpp: pone esos ajustes a mano y sigue traduciendo `-use_fast_math` como `-ffast-math`; su `ops [OP]` ejecuta `test-backend-ops`, que compara cada operación en la tarjeta con la CPU. `native/cuda/sdk_feat_gpu.cu` prueba en la tarjeta, una por proceso, las funciones de dispositivo que usa un programa real.

### CUPTI y la RTX 5050

CUPTI es la librería de NVIDIA con la que un perfilador recibe la actividad de CUDA (copias, núcleos, llamadas). `tools/cuda-toolkit.sh` baja la 13.0.85. Hasta el 25-dic bajaba la 12.9.79, la del toolkit 12.9, que en la RTX 5050 contesta `CUPTI_ERROR_INVALID_DEVICE` y no entrega ningún registro.

**Causa, confirmada en la tarjeta el 25-dic: la 12.9.79 es anterior a la RTX 5050 y no conoce su chip.** No es un fallo de nuestro cargador:

- En la tarjeta, con `tools/cupti-prueba.sh` (driver 620.85.02; las dos pasadas con el mismo cargador, recién compilado de las mismas fuentes, así que entre una y otra solo cambia CUPTI):

  | CUPTI | ¿Admite esta tarjeta? (`cuptiDeviceSupported`) | Error que guarda | Registros de las 2 copias de memoria |
  |---|---|---|---|
  | 12.9.79 | no (`this card supported 0`) | `CUPTI_ERROR_INVALID_DEVICE` | 0 |
  | 13.0.85 | sí (`this card supported 1`) | ninguno (`CUPTI_SUCCESS`) | 2 |

  A la pregunta por la arquitectura (`cuptiComputeCapabilitySupported(12, 0)`) las dos contestan que sí: el rechazo es por el chip.

- Cada versión de CUPTI trae la lista de chips que conoce (se ve con `strings` en la librería), y la lista crece con cada lanzamiento de tarjetas:

  | CUPTI | Publicada | Chips Blackwell que nombra |
  |---|---|---|
  | 12.6.80 | nov-2024 | ninguno |
  | 12.8.57 y 12.8.90 | ene y mar-2025 | GB100, GB202, GB203, GB205 |
  | 12.9.19 y 12.9.79 | may y jun-2025 | los anteriores, GB102 y GB206 |
  | 13.0.48 en adelante | desde ago-2025 | los anteriores, GB110 y **GB207** |

  La RTX 5050 es GB207 y salió en julio de 2025. La 12.9.79 es la última CUPTI de la línea CUDA 12.
- En Linux pasa lo mismo en el caso equivalente: una RTX 5060 de portátil (GB206) con CUPTI 12.8.90, que no nombra GB206, da `CUPTI_ERROR_INVALID_DEVICE (2)`, y se arregla pasando a CUDA 13 ([foro de PyTorch](https://discuss.pytorch.org/t/can-torch-profiler-support-gb20x-nvidia-gpu-architectures/224487)).
- La cabecera de NVIDIA lo avisa: «This version of CUPTI might not support all GPUs sharing the same compute capability», y remite a `cuptiDeviceSupported`.
- En la traza de la tarjeta del 22-dic ningún archivo ni llamada al RM falla justo antes del error.

Descartado con el código abierto de NVIDIA (620.85.02) y su documentación, porque en Linux pasa igual con esta tarjeta: `SET_GR_TICK_FREQ` contesta «no soportado» (solo existe de Turing a Ada), los archivos de capacidad del perfilador solo los abre root, `libnvcuextend` no viene en el driver, y un CUPTI más antiguo que el driver es una combinación que NVIDIA documenta como válida. El driver de referencia no usa el CUDA de NVIDIA, así que no tiene CUPTI que comparar. Las librerías de NVIDIA no se desensamblaron.

**El arreglo: CUPTI 13.0.85.** `tools/xnvg-cuda setup` la deja en el árbol, librería y cabeceras. Un árbol tiene una de las dos versiones: con `NVG_TOOLKIT_CUPTI=12` delante, `setup` deja la 12.9.79, para una tarjeta que esa versión sí conozca. Un árbol montado antes del 25-dic tiene la 12.9.79, y otro `setup` la cambia por la 13.0.85 (baja 13 MB y compila de nuevo nuestro cargador). De la 13.0.85:

- Es la más nueva que importa exactamente lo mismo que la 12.9.79. El cargador acepta sin cambios hasta la 13.3.75; la 13.4 y la 13.5 piden funciones que todavía no ofrece.
- El driver 620.85.02 es CUDA 13.5 (`cuDriverGetVersion` = 13050). NVIDIA documenta que un CUPTI más antiguo funciona con un driver más nuevo.
- Sus cabeceras describen CUDA 13 y nombran cinco tipos que CUDA 12.9 no tiene. Un programa incluye `<nvg_cupti_cuda12.h>` en vez de `<cupti.h>`; esa cabecera los declara (solo aparecen en funciones que CUDA 12.9 no llama).
- En el Mac de GitHub, sin tarjeta, se compila en cada cambio con las dos versiones: la descarga, el manifiesto del cargador, la librería de enlace y la sonda.

**Para repetir la comprobación en otra tarjeta**, una sola orden: `tools/cupti-prueba.sh`. Primero corre la sonda con la 12.9.79, que pregunta al propio CUPTI si admite la tarjeta («this card supported 0» es la causa). Luego prepara la 13.0.85 y repite. Las dos pasadas compilan de nuevo nuestro cargador con las fuentes del clon, para que entre una y otra solo cambie la versión de CUPTI. Deja el árbol con la que funcione y un resumen sin rutas en `k1-results/cupti13/resumen.txt`.

**Qué se validó y qué no (25-dic, RTX 5050).** Validado: con la 13.0.85, CUPTI admite la tarjeta, activa el trazado y entrega los registros de dos copias de memoria (`CUDA_LIBS cupti PASS`), y el ejemplo de CUDA (`tools/xnvg-cuda test gpu`) pasa sobre el cargador compilado con ella; sin errores de tarjeta (Xid) ni de memoria nuevos. No validado físicamente: los demás tipos de actividad (núcleos, llamadas al runtime y al driver), los avisos por llamada (`cuptiSubscribe`), el muestreo, un perfilador real como el de PyTorch, y otras tarjetas. Las métricas de hardware (`nvperf`) siguen sin conectar.

## Cómo está hecho

La libcuda de NVIDIA, la de Linux y sin modificar, corre dentro del proceso, en nuestro cargador. Al arrancar (`cuInit`) habla con el RM, lee `/sys/module/nvidia_uvm` y `/proc/devices` y abre `/dev/nvidia-uvm`: sin ese dispositivo CUDA no arranca.

```
libcuda.so (en el proceso) ── ioctl(/dev/nvidia-uvm) ──▶ guest_entry.c ─▶ uvm_fd.c ── IOKit ──▶ XnuNvgUVM, dentro de NVGRM
                                                                                                    │
                                            nvidia-uvm de NVIDIA (sin modificar), sobre ukc ◀───────┘
```

**En el kernel.** NVGRM, compilado con `kernel/k1/build_kext.sh ... --uvm`, lleva dentro el `nvidia-uvm` de NVIDIA (`kernel-open/nvidia-uvm` y `nv_uvm_interface.c`, licencia MIT, sin modificar) sobre `kernel/uvm/ukc`, una capa de compatibilidad con Linux escrita aquí desde cero ([su README](../kernel/uvm/ukc/README.md)). `kernel/uvm/glue/nvxnu_uvm_glue.c` los une; sin `--uvm` ocupa su sitio `kernel/xnu/src/nvxnu_uvm_absent.c`.

**La conexión** (`kernel/xnu/src/nvxnu_uvm_conn.c`) tiene cuatro llamadas propias: `SET_FD` (el número del descriptor en el proceso), `MMAP` y `MUNMAP` (el `mmap` del dispositivo, que contesta `nvidia-uvm`) y `FAULT` (el fallo de página de un mapeo gestionado). Cualquier otra es el ioctl tal cual, que valida y contesta `nvidia-uvm`: no se rechaza nada que el `/dev/nvidia-uvm` de Linux aceptaría, ni se contesta nada en su lugar.

**En el proceso** (`native/uvm_fd.c`, `guest_fd.c` y `guest_entry.c`):

- El descriptor de tipo UVM se abre por la ruta `/dev/nvidia-uvm`. Un `dup` comparte la conexión, que se cierra con su último descriptor.
- Un descriptor de UVM no se hereda ni pasa por `fork`. Al limpiar, los de UVM se cierran antes que los del RM de los que dependen.
- Cada apertura ata su conexión a un número del kernel (`0x10000 + ranura`, con `SET_FD`).
- Cada ioctl pasa con la dirección de parámetros del propio programa, que corre en la misma tarea, y el programa ve lo que devolvió `nvidia-uvm`. Aquí no se guarda estado de la tarjeta ni se contesta nada.
- La única traducción es la de números de descriptor: un `uvmFd` dentro de un ioctl (`UVM_MM_INITIALIZE`, los rastreadores de eventos de las herramientas) se reescribe, en una copia, al número del kernel de esa conexión, o a -1 si no es un descriptor de UVM, que `nvidia-uvm` rechaza él mismo.
- Los identificadores del RM dentro de ioctls de UVM (`UVM_REGISTER_GPU`, `REGISTER_GPU_VASPACE`, `REGISTER_CHANNEL`, `UNREGISTER_CHANNEL`, `MAP_EXTERNAL_ALLOCATION`, `ALLOC_DEVICE_P2P`) son los nombres del programa. El cliente tiene que ser una raíz viva de este proceso, con su dispositivo y subdispositivo; un espacio de direcciones, un canal o una memoria física se traducen solo por la propiedad que lleva `vfd.c`; `hSmcPartRef` tiene que ser 0 (sin MIG). Lo demás se rechaza aquí con EINVAL y `NVG_UVM_HANDLE_REFUSED`, sin enviarse.
- El espacio de direcciones que posee `nvidia-uvm` (`FERMI_VASPACE_A` con `IS_EXTERNALLY_OWNED | ENABLE_PAGE_FAULTING`, 0x48, base 0x1000: lo que pide libcuda) solo se reserva mientras el proceso tenga una conexión de UVM en la que `UVM_INITIALIZE` devolvió `NV_OK`. Un TSG, canal o subcontexto sobre él se rechaza (`NVG_UVM_VA_NOT_REGISTERED`) hasta que `UVM_REGISTER_GPU_VASPACE` haya salido bien en una conexión que siga abierta: nada corre ahí antes de que `nvidia-uvm` atienda sus fallos.

El primer diseño (3-dic) era un kext aparte, `NVGUVM.kext`, sobre el RM del driver de referencia, y vivía en el repositorio de aquel. El de ahora es el de arriba; `native/uvm_fd.c` conserva la forma de hablar con aquel kext.

## Reglas

- Nunca se finge una respuesta de UVM, un registro de tarjeta ni un mapeo: al programa solo le llega lo que contestó `nvidia-uvm`.
- Las librerías de NVIDIA y su `nvidia-uvm` van sin modificar.
- WindowServer no se toca.
- Antes y después de cada prueba en la tarjeta se cuentan sus errores (Xid); con uno nuevo, se para. `tools/xnvg-cuda gpu` lo hace solo.

## Comprobaciones sin tarjeta

- `tools/tanda/test_70_cuda.sh`: la lectura de resultados de la tanda de CUDA, sobre las líneas de tres corridas reales y de la fase de Smooth Motion en la tarjeta; también con el bash y el grep de macOS, en el Mac de GitHub.
- `tools/cuinit/test_cuinit.sh`: `cuinit.sh` entero, con dobles de `log`, `ioreg` y `sysctl` y del lanzador del probe: qué avisos del kernel son de la corrida y cuáles ya estaban, y que el registro completo se lee una sola vez. También en el Mac de GitHub, con su bash, su awk y su date.
- `native/tests/test_rt_probe_cuda_vk.sh` y `native/tests/test_rt_probe_optix.sh`: las dos fases del probe que se repiten en el mismo proceso (Vulkan con CUDA, y OptiX), con dobles en lugar de la tarjeta.
- `native/tests/test_rt_probe_cuda_img.sh`: la fase de lo que usa Smooth Motion, con dobles de Vulkan y de libcuda que comprueban cada copia, cada lanzamiento y el orden de cada llamada; once desenlaces (todo bien con la cola compartida, todo bien en un driver sin la extensión, una conexión más la segunda vez, extensión sin colas, contexto rechazado con cola y sin ella, un paso rechazado, y cuatro con resultados mal). `native/tests/test_cuda_img_layout.sh`: las estructuras y constantes de CUDA que esa fase escribe a mano, contra el `cuda.h` de NVIDIA (que no está en el repositorio). `native/tests/test_present_cuda.sh`: la lista de las 51 funciones es la que importa la capa del driver, la fase las llama todas y libcuda las exporta.
- `native/tests/test_cuda_scrub.sh`: la prueba de borrado de la memoria de vídeo entre procesos, con un doble de libcuda que hace de tarjeta de 100 MiB con nueve comportamientos (borra, no borra, borra solo lo liberado, sucia de fábrica, rechaza la reserva, no escribe, lenta en liberar, nunca libre y demasiado pequeña).
- `native/tests/test_nvml_run.sh`: el paso de la preparación que compila y corre la prueba del módulo de NVML (`native/nvml/run_test.sh`), con el compilador de la máquina y con dobles de uno cuyo ASan muere al arrancar, se cuelga o no enlaza, como el de Xcode 26.2 en macOS 26.7.5.
- `native/tests/test_uvm_fd.c` (dentro de `native/tests/test_abi_runtime.sh`), con un transporte que graba las llamadas: `ENODEV` cuando no hay kext; cada apertura atada a su conexión; el ioctl pasa con la dirección del programa y vuelve con el valor de `nvidia-uvm`; el `uvmFd` se reescribe en una copia, y pasa como -1 si no es de UVM; `dup`, `dup2` y `close` comparten y sueltan una conexión; `fork` se rechaza con un descriptor abierto; los mapeos y sus fallos de página.
- `kernel/xnu/host/test_uvm_conn.c`: la conexión del kernel, que es C sin cabeceras de NVIDIA ni de Apple.
- `kernel/uvm/ukc/host/`: la capa ukc, con ASan y UBSan.
- `kernel/uvm/check_u2_link.sh`: los símbolos que quedarían sin definir al enlazar con `--uvm`, sin enlazar (sirve también en la nube).
- En el Mac, `kernel/uvm/u4/uvmprobe.c` habla con la conexión como usuario normal, con las estructuras de ioctl de NVIDIA (las de 620.70.06) y sin pasar por libcuda.
