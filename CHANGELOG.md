# Cambios de xnu-nvg

Rama de trabajo `claude/nvga-24H241` (macOS Sequoia 15.8.3, 24H241). Solo los cambios que se notan. El detalle está en los commits y en `k1-results/`.

Las rutas `docs/historico/...` de entradas antiguas están en git (`git show 2508c38b:<ruta>`); esa carpeta se borró el 25-dic.

## 2027-01-02

- **CUDA arranca también en las tarjetas que no son RTX 50** (causa vista en una RTX 4060; el arreglo, sin validar en la tarjeta: para el paquete que siga a `cand15.5`). `cuInit` iba bien, pero al crear el contexto CUDA pide el motor de copia con otros valores que en una RTX 50, y nuestra capa los rechazaba porque solo conocía los de esa. Sin contexto, ningún programa de CUDA funciona, y Minecraft se cerraba al activarse Smooth Motion. Ahora esos valores, los avisos del canal y las palabras de la memoria de CUDA los juzga el driver de NVIDIA, como en Linux.
- **`xnvg informe` dice si CUDA arranca y, si no, en qué paso falla y con qué error.** A mano: `nvidia-smi --cuda-check`.
- El programa con que el instalador prueba CUDA compila para todas las series (antes, solo desde `sm_90`).
- **Lo que se compila con `xnvg-cuda cmake` en un Mac sin tarjeta vale para todas las series** (`sm_75`; antes `sm_90`, que no arranca en GTX 16 ni RTX 20, 30 y 40). Con tarjeta no cambia nada.

## 2027-01-01

- **Abrir CUDA pasa de 1,5 a 0,6 s** (validado en la RTX 5050 con `cand15.2`; las copias van igual): cada programa esperaba 0,74 s a dos búsquedas de páginas de 2 MiB que macOS no da nunca. NVGRM contesta ahora que no las hay sin buscarlas, y el driver de NVIDIA sigue con las de 64 KiB ([medidas](k1-results/cuda-20270101-cand15/RESUMEN.md)).
- **Nuestro cargador abre CUDA y Vulkan en 0,23 s, antes 0,54, y cada programa gasta 33 MB de RAM, antes 313** (medido en la RTX 5050 con `cand14`; para el paquete que sigue a `cand15`): lee las piezas del driver a la vez y las usa desde su archivo.
- **Un programa con CUDA ya no depende de la carpeta donde se compiló el toolkit.** Lo que abre se copia a `/Library/GPUBundles/xnu-nvg-cuda` (en APFS, sin ocupar más disco): sirve a todos los usuarios del Mac y sigue ahí aunque se borre el clon. Es también donde lo pueden leer las apps aisladas. Quien tenga CUDA puesta de antes: `xnvg cuda`.
- **Los proyectos con años también encuentran CUDA**: los del `find_package(CUDA)` antiguo de CMake, como OpenCV, no la veían o no compilaban. `nvcc` está ahora en `/usr/local/cuda/bin`, en el PATH de cada Terminal nueva, y trata las comillas y las listas de archivos como el de NVIDIA. ccache y sccache guardan por fin lo compilado con CUDA.
- **`nvcc` da a los núcleos las funciones que a clang le faltaban** (32 de 33; la otra es de texturas dispersas), y `atomicAdd` y las suyas salen como las escribe el de NVIDIA: atómicas para la tarjeta y no para todo el sistema. Una prueba recorre las 1382 que declara el toolkit. CTranslate2 (voz y traducción), candle (Rust) y stable-diffusion.cpp (imágenes) compilan ya su parte de CUDA sin tocar una línea. En la tarjeta, las funciones: bien (1-ene).
- **`assert` dentro del código de tarjeta compila en un Mac**: la macro de Apple llama a una función que clang no daba a la tarjeta, así que fallaba todo programa que lo usara sin `NDEBUG`, también por `cuda::atomic`.
- **Una tabla de funciones del procesador a la vista de otros archivos ya no para al compilador de NVIDIA** (la lleva stable-diffusion.cpp), y `nvcc -ptx` escribe en el archivo que se le da aunque ya esté abierto (así lo lee tinygrad).
- Una app firmada con *hardened runtime* usa CUDA sin permisos especiales. Una aislada (*sandbox*, las de la App Store) podrá con el paquete que siga a `cand15`: el acceso a UVM que macOS le negaba va también por `NVGAccelerator` (sin validar en la tarjeta).
- Lo que falla al presentar imágenes con Vulkan (`nvg_vkpresent`) va al registro del sistema, no a la salida del juego.

## 2026-12-31

- **CUDA está donde está en Linux.** El instalador (o `xnvg cuda`) deja `/usr/local/cuda`, `nvcc` y `nvidia-smi` en el PATH y las librerías con sus nombres de siempre; en `/usr/local` solo pone enlaces, no toca nada ajeno y se quita con `xnvg cuda quitar`. Un motor activa CUDA en su compilación y nada más: llama.cpp y Ollama, con el código de su autor sin tocar, compilan y generan en la RTX 5050 (Qwen3.5-9B: 54,3 t/s con sus 33 capas y 39,6 con 31; macOS 26.7.5, 0 Xid). Falta instalarlo de verdad en ese Mac.
- Guía nueva para quien hace un motor o una app, sin conocer este proyecto: [docs/OTROS-MOTORES.md](docs/OTROS-MOTORES.md), con una muestra completa y la lista de lo que hubo que ajustar en cada motor y de quién era. Lo del compilador pasa a [docs/CUDA-COMPILADOR.md](docs/CUDA-COMPILADOR.md). `tools/probar-guia-cuda.sh` comprueba lo que promete, en un Mac de GitHub en cada cambio.
- El `nvcc` nuestro entiende lo que le faltaba: clang 23.1.7 por defecto (90 MB), `__nv_atomic_*`, código de tarjeta siempre optimizado, archivos `.c`, `.cpp` y `.cu` en una sola orden, `native` y las librerías propias con núcleos que hace CMake.
- CUDA ya no pide visto bueno en cada arranque, y el driver no escribe nada en la salida de los programas (`NVG_STDERR=1` para verlo): esto último entra con `xnvg cuda` en los programas de CUDA y con el próximo paquete en los de Metal.
- CUDA en `cand13` (macOS 26.7.5): la tanda pasa entera, 68 PASS, 0 FAIL, sin Xid ([datos](k1-results/cuda-20261231-cand13/RESUMEN.md)). Estrenar memoria gestionada baja de 442 ms a 0,5, y lo que usa de CUDA la capa de Smooth Motion pasa por primera vez en macOS 26. llama.cpp pasa allí su prueba completa de operaciones (24 832 de 24 832), y Ollama genera a 52,7 t/s con el modelo entero en la tarjeta (54,7 en Sequoia).
- Sin instalar: 612 pruebas de host de funciones del driver (`tests/generadas/correr.py`) y tres arreglos: audio HDMI con VSDB corto, y `trylock`/`timedlock` de lectura-escritura como glibc.

## 2026-12-30

- `cand12` (`ccff3ed8`) instalado en macOS 26.7.5: prueba corta 77 pasan, 11 omitidas, 0 fallos, 0 Xid. Falla la sonda `reflect` (`kdepth`).
- DLSS en apps del sistema: no era un fallo del driver; `libnvg_ngx_probe.so` faltaba en el paquete y desde `cand12` carga.
- `cand11`: instalado y sano; las pruebas de fallos de CUDA pasan enteras. El TRIM de arranque de macOS colgaba el SSD del Mac de referencia (ajeno al driver).

## 2026-12-29

- `cand10` (`df2e75b2`) arrancado en macOS 26.7.5: 103 PASS, 1 FAIL de un programa de prueba, 12 sin verificar, 0 Xid, Metal 4 6/6.
- DLSS no carga en varias apps del sistema con `cand10`; NVGMetal registra ahora el motivo (sin instalar).

## 2026-12-28

- CUDA e IA en macOS 26.7.5 (`cand2`): la tanda de CUDA pasa (47 PASS, 0 FAIL, sin Xid) y Qwen3.5-9B en llama.cpp, con las 33 capas en la tarjeta, va a 53,2 t/s, frente a 53,7 en Sequoia, con el mismo texto ([datos](k1-results/cuda-20261228-macos26/RESUMEN.md)).
- CUDA: estrenar memoria gestionada desde el procesador ya no espera 0,4 s por cada bloque de 2 MiB (macOS recorría toda la memoria buscando un hueco). En el próximo paquete; no validado físicamente.
- La preparación de CUDA (`xnvg cuda`, `xnvg-cuda setup`) ya no se para en macOS 26.7.5 con Xcode 26.2: una prueba compilada con el ASan de ese Xcode moría al arrancar.
- La tanda de CUDA ya no da por fallo los `assert` que el driver escribía antes de la corrida, y lee el registro del sistema entero una sola vez.
- Metal 4 activado por defecto y anunciado (macOS 26), con mapas de color lógicos, despacho indirecto de hilos y funciones cosidas; `xnvg ajustes metal4 no` lo apaga. Sondas 44/44 en la tarjeta, sin instalar; el escritorio, sin probar hasta el próximo paquete.
- Smooth Motion activado por defecto: validado por Isaac en Minecraft (macOS 26.7.5, `cand2`).
- macOS 26.7.5 con `cand2`: arranque limpio; HDR en Ajustes > Pantallas funciona; sonido, Ajedrez y Mapas bien; menú del Dock 12/12 en 30 a 121 ms.
- Limpieza de la documentación: PENDIENTES rehecho con solo lo abierto; corregidos README, INSTALAR, K1-PLAN, B1-B4, NOTAS-v0.1.0, METAL4, GL y audio; fuera las filas cerradas de AUDITORIA-REFERENCIA y las instrucciones de arranques viejos (`k1-results/*-prep`, en git).
- Metal 4: tensores en shaders 6/6 y Tensor cores 10/10 en la tarjeta (sin instalar).

## 2026-12-27

- macOS 26.7.5: el candidato `cand1` arranca en el Mac de referencia, acelera con Metal 3 y suena por HDMI (VoodooHDA en lugar de NMHDA). Sin arrancar en Sequoia.
- Borrados los documentos superados de dormir (24-dic) y de la corrupción del 23-dic (causa: RestrictEvents, `revcpu=0`).
- reinicio37, instalado con `xnvg instalar`: 0 Xid; pasan los 9 fallos con la VRAM llena de reinicio36; cursor, audio HDMI, Ajedrez, Mapas, Ajustes, QuickTime, Brave y sonido confirmados. El fallo de tiempo en la presentación entre dos programas era de la prueba.
- Sin instalar: dos arreglos de Mapas (validados en la GPU) y la guardia contra la congelación de pantalla del 26-dic (sin probar).
- macOS 26.7.5 arranca sin aceleración; adaptación en curso. Metal 4 escrito, apagado y sin probar. La prueba de 2 horas deja de ser requisito del release.
- NVGMetal, sin probar en GPU: un destino de dibujo con DontCare empieza a cero como en una GPU Apple (antes dejaba lo que hubiera en memoria); una barrera cubre cada combinación de etapa y acceso que lee después de una escritura; los IOSurface quedan «en uso» hasta que la GPU acaba con ellos.

## 2026-12-26

- La recuperación tras un fallo de la GPU viene activada también en el escritorio, sin tocar `env.txt`; `xnvg ajustes recuperacion no` la apaga. Entra en el próximo paquete, sin validar aún con una instalación normal.
- Isaac confirma en reinicio35 que va fluido junto al Dock; Smooth Motion se nota «un poco» en Minecraft.
- reinicio35 (candidato): tanda sin CUDA 82/0/11, 0 Xid; Smooth Motion activado por defecto en apps Vulkan; una app (9/9) y el escritorio se recuperan de un fallo real de la GPU; el escritorio, confirmado a ojo por Isaac.
- reinicio34: rotación con sus clics, Minecraft y Smooth Motion, reposo, Pantallas y HDR validados; tanda 81/1/11, 0 Xid (el FAIL, por VRAM llena, es la vía prevista). Las apps de llama.cpp y Basalt no abren.

## 2026-12-25

- CUDA en reinicio32, la tanda entera en la RTX 5050: 58 PASS, 1 FAIL, 7 SKIP y 1 INFO, sin errores de la tarjeta. OptiX pasa con el denoiser, y las 4 conexiones que dejaba sin explicar no crecen con el uso (83 la primera vez y 83 la segunda): son estado que la librería crea una vez. El FAIL es el modo en que CUDA comparte una cola de Vulkan, que el driver 620.85.02 de NVIDIA no ofrece: queda como «no disponible». Lo que usa de CUDA Smooth Motion, las 51 funciones, pasa en la tarjeta con un contexto propio.
- Prueba nueva, `native/cuda/cuda_dylib_scrub.c`: un proceso no lee en la memoria de la tarjeta lo que escribió el anterior, ni si aquel la liberó ni si salió sin liberarla. Pasa en la RTX 5050 (4288 MiB por proceso, 0 palabras del anterior).
- La tanda de CUDA tiene una parte nueva, `img`, para lo que usa de CUDA Smooth Motion (la capa de Vulkan de NVIDIA que va en reinicio32): las 51 funciones de libcuda que importa, en el contexto primario y en un contexto propio creado como lo crea la capa (`cuCtxCreate_v4`), cada modo dos veces en el mismo proceso. Son 20 comprobaciones más. Una, `cig`, dice si ese contexto comparte la cola de Vulkan del programa: el driver 620.85.02 de NVIDIA no ofrece esa extensión (`VK_NV_external_compute_queue`), así que sale «no disponible en este driver» y no cuenta como fallo. No cambia nada del paquete.
- reinicio30 arrancado (base actual): 0 Xid, Ajustes → Pantallas carga y H.264 acelerado validado en Brave y QuickTime. Sin interruptor de HDR. La recuperación con un fallo real devuelve la sesión en segundos, pero pide iniciar sesión. reinicio31 compilado, sin instalar.
- La prueba de OptiX usa ahora OptiX dos veces en el mismo proceso, la segunda con un contexto de CUDA nuevo, y la tanda de CUDA solo da por explicadas las 4 conexiones que quedan tras usarlo si la segunda vez no suma ninguna (`optix-again`). Preparado y probado sin tarjeta; en la tarjeta toca en el próximo arranque. No cambia nada del paquete.
- reinicio30 compilado, sin instalar: modos HDR10 propios para que Ajustes → Pantallas cargue, y H.264 cuadro a cuadro en el plugin de vídeo (en Brave no salía ninguno). Sin validar.
- CUDA en reinicio28, sin Isaac delante: la tanda entera da 45 PASS y 2 FAIL, sin Xid ni pánico. Pasan la API de CUDA, la memoria unificada, las librerías del toolkit, CUPTI 13, Vulkan con CUDA repetido (`vk-again`, 49 conexiones y 49) y el trazado de OptiX. Los 2 FAIL son de OptiX. El denoiser no se creó porque a la copia de pruebas le faltaba `nvoptix.bin`, sus pesos: el paquete instalado lo lleva, `prepare_driver.py` lo saca ya del instalador de NVIDIA, y con el archivo en su sitio la fase de OptiX sola pasó entera. Y tras usar OptiX quedan 4 conexiones con el driver del kernel sin explicar (antes iban dentro de las del contexto que retiene el denoiser). También se repitió lo validado de la guía de motores: el ejemplo, `test-backend-ops` de llama.cpp (24 832 de 24 832, séptimo arranque), CUPTI 13.0.85 y la comparación de las dos compilaciones de llama.cpp (35,42 y 35,53 t/s). Detalle: [docs/CUDA-UVM.md](docs/CUDA-UVM.md#la-tanda-de-cuda) y [k1-results/cuda-20261225-r28](k1-results/cuda-20261225-r28/RESUMEN.md).
- Batería completa en reinicio28: tanda 82/0/11, 0 Xid; vídeo, Vulkan para apps, apps de Apple, cambio de Hz y apagado de pantalla bien. Ajustes → Pantallas sigue sin cargar. Los cuadros negros de Strata se reproducen al cargar un modelo; desactivar el dibujo acelerado de WebKit los evita (rodeo, no arreglo).
- Validado antes ese día: audio HDMI (solo, tras dormir y al reconectar), HDR10 activado por software y arranque desde disco interno.
- Las 3 conexiones con el driver del kernel que quedaban tras usar Vulkan con CUDA ya tienen explicación: son tres bloques de memoria (2 MiB, 512 KiB y 512 KiB) que la librería de Vulkan de NVIDIA mapea al crear el primer dispositivo y en el primer envío, y que conserva hasta que el programa acaba. No es una fuga ni cambia nada del paquete. El probe repite ahora la fase entera en el mismo proceso y la tanda exige que la segunda vez no sume ninguna (`vk-again`); en la RTX 5050, 48 tras la primera vez y 48 tras la segunda, en reinicio26 y otra vez en reinicio27. Detalle: [docs/CUDA-UVM.md](docs/CUDA-UVM.md#la-tanda-de-cuda).
- Auditoría de la documentación: se borraron `docs/historico/` (planes, diseños e inventarios superados) y el análisis del cuelgue de audio ya resuelto; la auditoría y los comportamientos de la referencia quedan solo con lo abierto. Todo sigue en el historial de git.
- Las dos guías de CUDA, auditadas: [docs/CUDA-UVM.md](docs/CUDA-UVM.md) describe el diseño de hoy (`nvidia-uvm` dentro de NVGRM, sobre ukc) en lugar del de principios de diciembre, y dice qué está validado con el driver 620.85.02 (corregido el mismo día: la primera versión decía que la tanda de CUDA no se había pasado con él, y sí pasó el 21-dic); en [docs/OTROS-MOTORES.md](docs/OTROS-MOTORES.md), los guiones de cada motor enlazan a su fork, cada apartado empieza por la versión vigente y la historia de cada arranque queda resumida.
- La tanda de CUDA, repetida en el arranque actual (reinicio26, driver 620.85.02, con el visto bueno de Isaac): 42 PASS, 3 FAIL y 1 SKIP, sin Xid nuevos ni pánico. Pasan la API del driver, la memoria gestionada, IPC, Vulkan con CUDA y las librerías, las ocho del toolkit incluidas. De los tres FAIL, cuDNN había pasado (el guion leyó mal su resultado, arreglado) y el del denoiser era OptiX sin ejecutar (el probe de esa copia no tenía sus cabeceras: OptiX queda sin repetir desde el 21-dic). El tercero es real y antiguo: tras la fase de Vulkan quedan 3 conexiones con el driver del kernel sin explicar, las mismas desde el 18-dic con 620.70.06; la tanda lo tapaba cuando corría OptiX y ahora lo dice. Detalle: [docs/CUDA-UVM.md](docs/CUDA-UVM.md#la-tanda-de-cuda).
- `tools/tanda/70-cuda.sh` lee cada resultado esté donde esté en su línea y cuenta fase por fase lo que queda abierto al acabar. Tiene prueba sin tarjeta, hecha con las líneas de dos corridas reales, que corre también con el bash y el grep de macOS.

## 23-dic-2026: CUDA para otros motores (sin reinicio)

- `tools/xnvg-cuda`: un comando prepara el compilador y el toolkit CUDA, y otro compila un proyecto CMake con CUDA sin cambiarlo. Compilar no pide tarjeta ni driver.
- `xnvg-cuda setup` ya no usa el `vendor-local` de otro clon: un clon nuevo prepara el suyo, y avisa si monta un árbol de CUDA que servía a otro clon.
- En el Mac de GitHub, sin tarjeta ni driver, compilan el proyecto de ejemplo y llama.cpp sin modificar, y un segundo `setup` añade las librerías extra.
- En el Mac con la RTX 5050, desde un clon nuevo, lo compilado así corre en la tarjeta: el ejemplo, `test-backend-ops` de llama.cpp (24 832 de 24 832) y Qwen3.5-9B (31/33 capas, 39,9 t/s), sin Xid. Repetido tras reiniciar con los módulos del kernel actualizados: mismo resultado (38,3 t/s).
- `xnvg-cuda gpu` ya no toma por error de la tarjeta que otro programa busque «Xid» en el registro del sistema. `probar-guia-cuda.sh` usa el modelo que haya en Descargas y apunta la memoria libre de la tarjeta antes de cada prueba.
- [docs/OTROS-MOTORES.md](docs/OTROS-MOTORES.md) reescrita para autores de motores: llama.cpp, PolyStrata y Strata.
- La guía tiene un apartado nuevo, [Basalt (experimental)](docs/OTROS-MOTORES.md#basalt-experimental): un motor hecho solo para la serie RTX 50, portado a macOS en la rama [`macos-intel`](https://github.com/TheFormidable/basalt/tree/macos-intel) de un fork. Compila para sm_120 con clang 23.1.7 y en la RTX 5050 genera con un modelo de 34 GB: 60, 159 y 68 tokens por segundo en las tres pruebas de `basalt-bench`, con su borrador acertando (primera medida, 23-dic). La carga de ese modelo ya no cuelga el escritorio, con el arreglo `8e806771` del driver. Medido además junto a Strata y PolyStrata, en el mismo equipo y con el mismo modelo: [tabla y límites](docs/BASALT.md#basalt-strata-y-polystrata-con-el-mismo-modelo). Sigue siendo experimental: tres de las nueve pruebas de núcleos que se lanzaron no dan el resultado exacto (una pasa con una opción de compilación) y la rama, tal como está publicada, no se ha vuelto a compilar en el Mac.
- [docs/BASALT.md](docs/BASALT.md) cuenta el caso de Basalt entero (24-dic): cómo se adaptó paso a paso, con cada error y su causa; qué falló al ejecutar (el escritorio colgado al fijar 15 GiB, el Xid 13 de los grupos de bloques, la orden que no conecta el borrador); cómo se midió, con las preguntas y la forma de contar; por qué la misma pregunta da textos distintos en los tres motores; y qué enseña para portar otro motor.
- Código propio para la serie RTX 50: `NVG_CUDA_LLVM=20.1.7` o `23.1.7` en `xnvg-cuda setup` trae un clang que escribe sm_120 y sm_120a, y con `-DCMAKE_CUDA_ARCHITECTURES=120` lo compilado lleva código de NVIDIA para esa tarjeta en vez de PTX que el driver compila al cargar. El tope de sm_90 era de clang 19, no de NVIDIA. En el Mac con la RTX 5050, el ejemplo y llama.cpp sin modificar, compilados para sm_120a con clang 23.1.7, pasan en la tarjeta con su código propio y la compilación de PTX desactivada (`CUDA_DISABLE_PTX_JIT=1`): `test-backend-ops` 24 832 de 24 832 y Qwen3.5-9B a 37,5 t/s, sin Xid. Lo que se gana es el primer arranque: con la caché de núcleos vacía, la primera evaluación tarda 0,12 s en vez de los 62 s que el driver necesita para compilar los de sm_90. Al generar van igual: 39,2 t/s frente a 39,0, con las mismas 31 capas y tres medidas de cada uno. Lo hecho con clang 20.1.7 compila en la nube y en el Mac de GitHub; **no validado físicamente**.
- `-use_fast_math` se traduce ya como lo entiende el compilador de NVIDIA (denormales a cero y operaciones aproximadas, sin reordenar sumas) y no como el `-ffast-math` de clang, que deshacía las sumas compensadas. Sin esa opción, con clang 23.1.7 la raíz cuadrada es la exacta, como con `nvcc`. `--fmad=false` ya se entiende. Sale de comparar núcleo a núcleo con el compilador de NVIDIA para Linux: [coma flotante](docs/CUDA-COMPILADOR.md#coma-flotante). Su prueba, `native/cuda/tools/test_fast_math.sh`, lo pregunta también a la tarjeta si se le añade `gpu` (compara sus cuentas con las de la CPU, bit a bit). Validado en la RTX 5050 (23-dic, antes y después del cambio, con clang 19.1.7 y 23.1.7): con la traducción de antes, `-use_fast_math` deshacía la suma compensada en 12 351 de 16 384 filas y no ponía a cero los productos diminutos; con la de ahora las 16 384 salen como en la CPU. llama.cpp y los demás motores, recompilados con ella, no se han ejecutado todavía. El compilador de NVIDIA, además, nunca junta una resta con un producto y clang sí (medido en 32 núcleos): ningún modo de clang da siempre sus mismos bits, y quien los necesite tiene `--fmad=false`, que da las mismas operaciones en los dos.
- El árbol de CUDA trae las cabeceras de NVTX. Con clang 20 o posterior el PTX se sigue guardando junto al código.
- `xnvg-cuda`: un núcleo declarado con `__cluster_dims__` ya no compila en silencio. clang no lleva esa orden al código de tarjeta (el 19 y el 20 no la conocen; el 23.1.7 la acepta y la descarta sin avisar) y el núcleo se lanzaba con grupos de un bloque. Ahora la compilación se detiene con un mensaje que dice cómo dar la forma del grupo al lanzar (`cudaLaunchKernelEx`). Ese lanzamiento compila y enlaza, y en la RTX 5050 se ha visto funcionar con dos núcleos de otro motor (una corrida, sin Xid); no es una validación completa.
- `tools/toolchain.sh` (las herramientas con que se compila el driver y que `xnvg-cuda setup` usa) ya no deja nada en la carpeta personal: micromamba apuntaba cada entorno en `~/.conda/environments.txt` y abría `~/.mamba`; ahora lo hace dentro de `vendor-local/toolchain`.
- Las descargas de `xnvg-cuda setup` que no lo hacían (micromamba, en `tools/toolchain.sh`, y las librerías del toolkit, en `tools/cuda-toolkit.sh`) se intentan hasta cuatro veces si se corta la conexión y, si no llegan, dicen qué no se pudo bajar. Antes un corte acababa la preparación, y en el caso de micromamba sin decir qué faltaba.
- CUPTI funciona en la RTX 5050 (25-dic): `xnvg-cuda setup` deja ahora la versión 13.0.85, que admite esa tarjeta y entrega los registros de las copias de memoria. La 12.9.79, última de la línea CUDA 12 y la que se bajaba hasta ahora, es anterior a la tarjeta y no conoce su chip (GB207): el propio CUPTI contesta que no la admite, y da `CUPTI_ERROR_INVALID_DEVICE` sin entregar nada, como en Linux en el caso equivalente. Las dos se probaron en la tarjeta con el mismo cargador (`tools/cupti-prueba.sh`). Un programa incluye `<nvg_cupti_cuda12.h>` en vez de `<cupti.h>`; `NVG_TOOLKIT_CUPTI=12` en `setup` deja la 12.9.79. Un árbol ya montado pasa a la 13.0.85 con otro `setup` (13 MB). El resto de CUPTI, no validado físicamente ([detalle](docs/CUDA-UVM.md#cupti-y-la-rtx-5050)).
- Los cinco motores, al día con la última versión de su autor (24-dic) y con paquete para Mac Intel: llama.cpp `b13705` sin modificar, Ollama `v0.40.25` con una línea cambiada (sin ella descarta una RTX 50), Strata `64056e7d`, PolyStrata `739e18e9` y Basalt `354283a`. Los cambios de cada uno están en una rama de su fork, y los paquetes, publicados el 25-dic en la Release `mac-intel-0.1` de cada fork: [llama.cpp](https://github.com/TheFormidable/llama.cpp/releases/tag/mac-intel-0.1), [Ollama](https://github.com/TheFormidable/ollama/releases/tag/mac-intel-0.1), [Strata](https://github.com/TheFormidable/Strata/releases/tag/mac-intel-0.1), [PolyStrata](https://github.com/TheFormidable/PolyStrata/releases/tag/mac-intel-0.1) y [Basalt](https://github.com/TheFormidable/basalt/releases/tag/mac-intel-0.1). En la RTX 5050 generan los cinco desde su paquete (25-dic, pruebas cortas): 54,6, 54,7, de 43 a 45, 49,3 y 74,1 t/s, cada uno con su modelo. No verificado: las apps de Ollama y de Strata generando texto y una instalación desde cero. La guía lo cuenta motor por motor ([docs/OTROS-MOTORES.md](docs/OTROS-MOTORES.md#los-cinco-motores-de-un-vistazo-25-dic-2026)).
- llama.cpp recompilado con la herramienta del 24-dic, comparado en la RTX 5050 con el compilado antes (25-dic, commit `b4db4ebf`, Qwen3.5-9B con 30 de 33 capas): pasa `test-backend-ops` (24 832 de 24 832) y genera a la misma velocidad, 35,50 frente a 35,49 t/s. Los dos escriben textos distintos, cada uno siempre el suyo; no verificado cuál escribiría `nvcc`. Ese día el ejemplo y `test-backend-ops` pasaron por sexta vez, en el sexto arranque ([docs/CUDA-COMPILADOR.md](docs/CUDA-COMPILADOR.md#comparar-dos-compilaciones-en-la-tarjeta)).
- `-use_fast_math` usa ya las once funciones rápidas que usa el compilador de NVIDIA, no solo las cinco que conoce clang: `expf`, `exp10f`, `log10f`, `powf` y `tanf` pasan de entre 10 y 92 operaciones a 2 o 3, y `tanhf` a una instrucción de la tarjeta (de sm_75 en adelante). Salen las mismas operaciones que escribe NVIDIA, con clang 19.1.7, 20.1.7 y 23.1.7. En llama.cpp cambian 76 de sus 172 archivos de tarjeta (38 934 `expf` y 6966 `tanhf`, en los núcleos de atención y de matrices cuantizadas). Validado en la RTX 5050 con su prueba, `test_fast_math.sh gpu` (24-dic, clang 19.1.7 y 23.1.7): ninguna de las seis se aparta de la función más de una milésima, y el error mayor es 7,8e-6, en `tanhf`. llama.cpp compilado con ellas no se ha ejecutado todavía.
- `tools/llama-comparar.sh` compara en la tarjeta dos compilaciones del mismo llama.cpp, la de antes y la nueva: comprueba la nueva contra la CPU y mide un modelo con las dos, alternándolas y con las mismas capas. Usado en la RTX 5050 el 25-dic. `NVG_CUDA_REBUILD=1` en `xnvg-cuda setup` compila otra vez nuestro cargador tras actualizar el clon; la prueba de CUPTI lo usa para que sus dos pasadas corran sobre el mismo cargador.
- Multiplicar y sumar se juntan en una sola operación (FMA) donde las junta `nvcc`, sin que el motor pida nada. clang, por su cuenta, las juntaba en más sitios, y el último bit de un resultado podía salir distinto. Comparado el 24-dic con el `nvcc` de NVIDIA (12.9.86), núcleo a núcleo y hasta el código máquina: de 85 núcleos de prueba salen distintos 6 (antes 21), todos bucles con el mismo cálculo desplegado de otra forma. En llama.cpp entero (7381 núcleos, clang 23.1.7) escriben las mismas operaciones que `nvcc` 141 núcleos más y ninguno menos; en código máquina son 83 más y 32 menos, y en esos 32 el resultado no cambia. No da los mismos bits que `nvcc` donde los dos compiladores dejan el código con otra forma. `--fmad=false` sigue sin juntar nada, `-G` tampoco, y de varios `--fmad` cuenta el último, como en `nvcc`. La guía decía que NVIDIA no junta las restas: corregido, las junta su ensamblador. Validado en la RTX 5050 con la prueba de coma flotante (24-dic, clang 19.1.7 y 23.1.7): `a * b + c` y `a * b - c` salen juntas y un producto que además se guarda, no, en 1 048 576 valores. En Basalt, dos pruebas de núcleos que comparan bit a bit y fallaban (`gdn_seg_split` y `dec_gdn`) pasan sin ninguna diferencia compiladas así (24-dic, en la tarjeta); un motor entero compilado así no se ha ejecutado todavía. [Las cifras](docs/CUDA-COMPILADOR.md#las-fusiones-medidas).

## 24-dic-2026: reinicio26

- El sonido por HDMI funciona (NMHDA con INTx, activado por pasos). Su encendido automático va en el paquete siguiente, sin validar.
- `revcpu=0` en los boot-args: se acaban los cierres por `hash_mismatch` del 23-dic; la causa era RestrictEvents, no el driver.
- Dormir y despertar: la GPU despierta bien. Pantalla apagada/encendida, gamma, vídeo y cambio de Hz, bien.
- Tanda 82 PASS, 1 FAIL (`mpslanczos`), 12 SKIP, 0 Xid.
- Fallan: Pantallas con HDR, MPS Lanczos y convertir a HEVC (arreglos para el próximo paquete). Recuperación de la GPU sin validar.

## 24-dic-2026: reinicio25

- Arranque actual (b86ce3c4): tanda 82 PASS, 0 FAIL, 12 SKIP, 0 Xid y 0 `hash_mismatch`. CUDA: ejemplo y `test-backend-ops` 24 832/24 832.
- NVGRM y NVGA ya no devuelven páginas que aún pueden usarse (canal de copia colgado, mapeos de kernel); un registro de páginas soltado aún mapeado se libera con el último mapeo. No está demostrado que sean la causa de los cierres de Brave y Terminal.
- Tablas de objetos de libnvg_abi ampliadas (No Man's Sky, sin probar en el juego).
- Ajustes → Pantallas con HDR sigue sin cargar; segundo arreglo (812ae2d0) para el próximo paquete.

## 24-dic-2026: reinicio24

- Arranque actual (f150e897): sondas 52/0/0 y `vramgate` PASS antes de instalar; 0 Xid y 0 pánicos tras arrancar. Tanda completa sin correr. CUDA repetido: ejemplo y `test-backend-ops` 24 832/24 832, 0 Xid.
- Driver refactorizado; un solo `tools/reinicio.sh`; fuera las herramientas de la primera fase.
- HDR y 10 bits encendidos; HiDPI y audio HDMI apagados.
- Con la VRAM casi llena, imágenes y buffers van a memoria del sistema; XnuNvgRM libera el grupo de canales si falla la reserva.
- `tools/xnvg-cuda` compila proyectos CUDA sin cambiarlos; llama.cpp a ~39 tokens/s en `sm_90` y `sm_120a`; motor experimental Basalt.
- Abierto: Ajustes → Pantallas con HDR, No Man's Sky con MetalFX, cuadros negros de Strata. reinicio23 se retiró por cuadros negros.

## 22-dic-2026: reinicio20 a 22

- reinicio20: arreglo del cuelgue del HDMI (NVGA↔NVGFB); tanda 83/0/10, 0 Xid.
- reinicio21 y 22 (23-dic): con HiDPI, Ajustes → Pantallas no cargaba; se volvió a apagarlo.

## 22-dic-2026: reinicio19

- Arranque actual (f28bbf2f), sin pánicos. Tanda instalada 82 PASS, 0 FAIL, 10 SKIP, 0 Xid.
- 10 bits aceptados por el enlace; `gemv_parity` 117/117 y el personaje de No Man's Sky pasan en pruebas.
- Arreglo del EDID al reconectar HDMI instalado, sin probar. NMHDA cargado sin activar.
- Sin validar: No Man's Sky en el juego, recuperación de escritorio, HiDPI, HDR y audio HDMI. Abiertos: Brave lento y CUPTI.

## 22-dic-2026: reinicio18

- Arranque actual (eabbc24d), sin pánicos. Tanda instalada 79 PASS, 2 FAIL (M27 de tiempo y un falso positivo ya corregido), 10 SKIP, 0 Xid.
- Terminal vuelve a redibujar (`f4sonda` 0/8).
- Compilador en hilo persistente, límite de tiempo de compilación con reintento sin optimizar, atómicos sobre texturas, `timerfd` corregido y menos ruido «prepared read only».
- Color a 10 bits encendido, sin validar. HiDPI y HDR apagados. NMHDA fuera.

## 22-dic-2026: reinicio16c y reinicio17

- reinicio16c: arreglados los rectángulos negros (binds de 2 MiB repetidos con páginas de 64 KiB). Tanda 79/0/11, 0 Xid.
- reinicio17 (final56, b54c34d7), arrancado limpio: tile shading (también MSAA) y convolución de MPSGraph. Tanda instalada 78 PASS, 1 FAIL (de tiempo), 11 SKIP, 0 Xid, sin pánicos.
- Librerías CUDA opcionales: cuRAND, cuFFT, cuSPARSE, cuSOLVER, NPP, nvJPEG y cuDNN 9 (08:23Z, sobre reinicio17) pasan una prueba básica en GPU.
- Nueva guía [docs/OTROS-MOTORES.md](docs/OTROS-MOTORES.md).
- Conocido: activar el audio HDMI (NMHDA) colgó el Mac (08:27Z); queda para reinicio18 y sale de la v0.1.0.
- Conocido: Terminal a veces no redibuja; reproducido con `tools/f4sonda` (8/8), arreglo 09917926 sin instalar.
- [docs/PENDIENTES.md](docs/PENDIENTES.md) y docs/historico/DECISIONES-22DIC.md recogen lo que falta y lo decidido.
- Historial del repositorio reescrito para quitar capturas de escritorio: hay que clonar de nuevo y nunca fusionar el historial viejo.

## 22-dic-2026: reinicio16

- reinicio16 sin NMHDA (reinicio16b) es el arranque actual, sobre 620.85.02: tanda 79 PASS, 0 FAIL, 11 SKIP, 0 Xid y 0 pánicos. DPMS y CUDA sin repetir.
- Isaac confirma Ajedrez, un vídeo y el nombre RTX 5050 (el que da el RM) en Acerca de este Mac.
- El primer arranque, con NMHDA (audio HDMI), se quedó sin escritorio. NMHDA queda fuera; su freno (no engancharse al arrancar) está sin probar. El sonido por HDMI sigue sin funcionar.
- Ray tracing de Metal por defecto en las apps que crean estructuras de aceleración (58/58 en GPU), con curvas, instancias indirectas e `intersection_query`.
- PB7: textura nula, `air.atomic.fence`, arrays de buffers y funciones visibles.
- En la rama, apagados y sin probar en GPU: HiDPI, controles de color y HDR10.
- El paquete ya no lleva binarios de NVIDIA: se sacan del `.run` oficial verificado al instalar.
- Limpieza: fuera el paginador y la ruta de copia P2 de IOSurface; el traductor de shaders pasa a `shader/nvvm_graphics`.

## 22-dic-2026: ray tracing, CUDA sobre 620.85.02 y repaso de la documentación

- CUDA y OptiX validados sobre 620.85.02 (37 PASS, 0 Xid). Qwen 33/33 capas a ~53 tokens/s.
- Ray tracing de Metal en GPU (44/44), con tablas de funciones de intersección; sin anunciar (M36).
- PA8: relleno y depth clamp como estado dinámico del driver. PA5: más llamadas al RM fuera del candado de vfd.
- PB7: más casos de shader (stage-in empaquetado, barycentrics, nivel/bias en ejecución, Winograd de MPS).
- M11: mesh y object comparten ranura de textura (322/322 en GPU).
- Caché de pipelines en una carpeta escribible para apps con sandbox (espera a reinicio16).
- GitHub Actions compila todo el driver (`compilar.yml`).
- Asphalt 8 funciona. El sonido por HDMI no funciona.

## 21-dic-2026: reinicio15, primer arranque sobre NVIDIA 620.85.02

- reinicio15 arranca con imagen (1920x1080 a 99 Hz, Metal) con XnuNvgRM, NVGDisplay y NVGA 620.85.02, NVGFB 0.1.13 y final51. Faltaban en NVGDisplay `nvkms_lock/unlock_pm_from_kapi` (dbab92fd); el build falla ahora si un kext queda con símbolos sin resolver.
- `tools/check_paquete.sh` comprueba antes de instalar los símbolos de los kexts, el bit de ejecución de los scripts y que haya una sola versión de NVIDIA.
- `tools/compilar.sh` hace el paquete instalable en cualquier Mac Intel, también en el runner Intel de GitHub.
- Tanda: 79 PASS, 1 FAIL, 11 SKIP, 0 Xid y 0 pánicos; NGX/DLSS 16/16 y captura A4 PASS. El FAIL (nv12, plano 1) venía de sondas compiladas para 620.70.06; con las de final51 pasa (58/0). 
- Validado en GPU antes del reinicio (620.70.06): teselado que escribe en device (M43, 10/10), lecturas de cube y cube array (PB7, 4/4) y el aviso de páginas movidas en el vídeo (PA7, 5/5).
- Para reinicio16: copy engine sin staging en 620.85.02 (9206ff7d), nombre de la tarjeta en Información del sistema (29f9c789) y, en NVGMetal, M11 y más casos de PB7.
- La referencia pasa a GPL-3.0-only: se puede copiar su código posterior a la 3.4.1, con su copyright y SPDX.

## 21-dic-2026: compatibilidad UVM 620.85.02

- Añadido `div64_u64` a ukc (`linux/math64.h`) para la nueva unidad `uvm_perf_dynamic_threshold.c` de NVIDIA 620.85.02. Pruebas host cubren la aritmética unsigned de 64 bits.

## 21-dic-2026: migración de build a NVIDIA 620.85.02

- `620.85.02` queda como versión predeterminada del build; OGKM, bibliotecas user-space y firmware se seleccionan desde `driver_versions.py` y se exigen de la misma versión.
- `prepare_driver.py` verifica el SHA-256 oficial del `.run`, extrae bibliotecas y firmware sin ejecutar el instalador y registra hashes/tamaños del firmware real.
- NVGRM/K1 genera su allowlist desde los blobs extraídos y validados; ya no reutiliza tamaños/SHA-1 escritos para `620.70.06`.
- NVGDisplay, NVGA y NVGUVM aceptan el árbol OGKM `620.85.02`; orquestador y CI pasan a usar ese tag.
- En NVML propio, las consultas RM generales se conservan. Las tablas internas de arquitectura/exportación medidas con `.70.06` quedan bloqueadas en `.85.02` hasta inspeccionar su binario.
- Esta es una base de build y CI: la validación física de GB207/RTX 5050 con `.85.02` sigue pendiente.

## 21-dic-2026: mejoras de host de improve/r14-p0-p1 (sin instalar todavía)

- NVGVideo: `nvg_vdec_read`/`nvg_vdec_read_host` validan argumentos, desbordamientos, croma impar, recorte y `bufferRowLength` antes de tocar la GPU (`NVG_VIDEO_E_ARGUMENT`, tests con sanitizers).
- NVGGL: `nvggl_log()` deja de reintentar tras `EACCES`/`EPERM` (spam de sandbox); `resolve_source()` no crea `rs_depth` si el framebuffer 0 no tiene profundidad.
- PA5: `guest_fd` suelta su candado antes de llamar a vfd en `alloc_*`, `index`, `register`, `os_event`, `alloc_event`, `numa_info`, `map_*` y export/import; `vfd_mem` ya no lee un heap viejo si el RM falla.
- NVGMetal: `NVG_PAGER` y la recuperación B5 conviven salvo con un movimiento en vuelo.
- Virtual Lab (`virtual_lab/`, `docs/historico/VIRTUAL-LAB.md`): pruebas de host deterministas, etiquetadas SIMULATED, sin GPU.

## 20/21-dic-2026: reinicio14

**reinicio14-usb** (`k1-results/reinicio14-prep/LEEME.md`) arrancó sin pánicos ni Xid. Lleva final49, NVGA 0.6.53, NVGFB 0.1.13 y NVGRM con DDC/CI.

**Kexts**
- DDC/CI por el RM: adaptadores I2C en NVGRM y `doI2CRequest` en NVGFB 0.1.13 (PB13).
- Atributos de color de la conexión, como la referencia (PB14).
- El copy engine lee y escribe las páginas de la IOSurface sin búfer intermedio (PA4, NVGA 0.6.53).

**Metal y runtime**
- Dispositivo perezoso: el VkDevice se crea con el primer trabajo de GPU (ff606aca), lo que ahorra VRAM en las apps que no lo usan.
- El asignador crece en bloques de 8, 16, 32 y 64 MiB por tipo de memoria (60d9907a).
- PA5: las altas de canal, heap, TSG, motor y espacio VA llaman al RM sin el candado de vfd.
- ICB de render y de compute codificados por kernel, validados en GPU (M12).
- ROG anunciado con evidencia en GPU (S6/M42).
- Las etapas que escriben sin leer ya no se rechazan (M43, 318/318).
- LD/ST genéricas tratadas como memoria de device (S3).

**Vídeo**
- NVGVideo deja de esperar con `QueueWaitIdle` y lee cada plano de una vez (PA7).
- La escritura directa en la IOSurface queda apagada por defecto porque hacía parpadear el vídeo de Angry Birds. Se enciende con `NVGVIDEO_HOST=1` (b28f5e59).
- Acepta H.264 Main (`screencapture -v`).

**GL (NVGGL)**
- El Ajedrez solo presentaba 2 cuadros; arreglado (013b9468 a 0b9bd0b7).
- Los errores GL los informa NVIDIA, por KHR_debug.
- `GL_EXT_texture_rectangle` se anuncia como en el GL de Apple.
- glReadPixels de profundidad en un framebuffer multimuestra.

**CUDA**
- `tools/chat-qwen.command` usa la memoria unificada por defecto: 33 de 33 capas en GPU, ~54 tokens/s.

**Herramientas**
- `xnvg`: un solo comando para instalar, ver el estado, volver, quitar y sacar un informe. El paquete `.tar.gz`/`.pkg` se hace con `tools/paquete.sh`.
- `tools/vram` (coste en VRAM de un dispositivo Metal) y `nvml_vram`.

## 19-dic-2026 (noche): runtime más rápido (nube, sin GPU todavía)

- Los mutex, condiciones y rwlock de Linux que usa el ICD de NVIDIA ya no pasan por un candado global ni por una búsqueda lineal: tabla hash con 64 candados (PA1). En la nube, 8 hilos sobre 2000 mutex: 3411 → 83 ns por lock/unlock.
- Las notas del runtime (el anillo que se vuelca antes de un rechazo) ya no toman un candado global ni formatean texto en cada ioctl correcto: se formatea solo al volcar (PA2). 328 → 79 ns por nota. No se pierde ninguna línea.
- Pipelines de Metal en varios hilos a la vez (PA3), por defecto en las apps desde final47 (`NVG_COMPILE_PARALLEL=0` apaga; WindowServer solo con `=1`): la traducción AIR→NVVM ya no espera a las demás, y pedir pipelines mientras se precompila tarda la mitad (713 → 349 ms en la sonda M27).
- air2nvvm lee de la biblioteca matemática solo lo que el shader usa (PA9): −20 % por traducción con matemáticas, salida idéntica.
- Validado en final47 (d21b1a1f): test_abi 0 FAIL en el Mac, tanda 55/0/3 igual que final46.

## 19-dic-2026 (tarde): reinicio12 con final46 y reinicio13

**reinicio13-usb** (`k1-results/reinicio13-post-20261219-162641`): tanda 76 PASS, 1 FAIL y 13 SKIP, con 0 Xid y 0 pánicos. NGX da 17/17 y la VRAM en reposo queda en 1232 MiB. El FAIL es la captura A4: Terminal no tiene permiso de Grabación de pantalla.

**Kexts**
- NVGDisplay: temporizadores de NVKMS con ref_ptr y retardo, como en Linux (PB18).
- NVGA 0.6.52: `ps_setup` duerme en un cerrojo y ya no usa `IOSleep(1)` en bucle (PA10).
- Un solo `nvg_rm_ptrs.h` y un solo cliente RM para las sondas (PC7).

**Metal (final46–final48)**
- Con la VRAM llena, un buffer va a la memoria del sistema con el mismo acceso de CPU (4afe8a7), y la memoria exportable cede a memoria normal (9f6a000).
- La recuperación tras Xid va por defecto en las apps.
- Pipelines en paralelo por defecto en las apps (PA3).
- Runtime: mutex, cond y rwlock sin candado global, y semáforos por hash (PA1). Notas sin candado (PA2). `metal_math` con carga perezosa (PA9).
- Se anuncian Metal3 y ARGBUF Tier2, además de SAMPLES_2/8, VERTEX_AMPLIFICATION, SAMPLE_POSITIONS y DYNAMIC_LIBRARIES (M37).
- Vulkan para apps sin copia por CPU (9b93e12).

**Herramientas**
- `tools/medicion` y `nvg-gpu`: medidas propias sobre el NVML, el Vulkan y el GL de NVIDIA.
- La prueba de captura mata `screencapture` si se cuelga sin permiso.

## 19-dic-2026 (madrugada): reinicio12

**reinicio12-usb** (`k1-results/reinicio12-post-20261219-015549`): arranque limpio, 0 Xid, 0 pánicos y 0 rechazos de AMFI. Incluye NVGA 0.6.52 y final45 (tanda 55/0/3, compute 63/63, reflect 25/25, NGX 16/16). WindowServer corre con la recuperación tras Xid y la memoria aparcada se devolvió 5 de 5 veces.

**Metal**
- Mesh (`NVG_MESH`) y la recuperación tras Xid (`NVG_RECOVER`) ya van por defecto en las apps (ee2e803). WindowServer los toma con `=1` en `/Users/Shared/xnu-nvg/env.txt`.
- air2nvvm para los shaders de No Man's Sky:
  - textura y sampler de un argument buffer unidos por un phi (9664e9f);
  - handle solo consultado con `get_width`/`get_height`;
  - copias locales muertas del struct (c00f76c).
- Diagnóstico:
  - `NVG_SHADER_DUMP=<dir>` guarda todas las librerías Metal de la app con sus constantes;
  - `NVG_PASS_DUMP` muestra load/store, mezcla, writeMask y uso por textura, y lee las texturas Private con un blit;
  - se registran las consultas MetalFX de la app.

**Captura de pantalla:** screencaptureui recibía NO_MEMORY y luego cientos de rechazos. Ahora el status del RM llega tal cual al ICD (74dd1df).

**NVGA 0.6.52:** el fallo del pool de scan-out deja la hora en el log (el primero y luego uno de cada 1024).

**Vulkan para apps**
- FIFO real (un cuadro por refresco).
- MAILBOX e IMMEDIATE, con un hilo presentador por swapchain.
- Estadísticas de presentación cada 2 s.

**CUDA al 100 %:** validación final ox38, todo por defecto: tanda 37 PASS, 0 FAIL y 0 Xid. El NVML de NVIDIA vuelve a ser el de por defecto (`NVG_NVML=own` usa el propio).

## 19-dic-2026

**Arranques K1 desde el USB: reinicio10 (18-dic) y reinicio11 (19-dic)**
- reinicio10: XnuNvgRM con memoria unificada de UVM (f36ffbc, propiedad `XnuNvgUVMFault`) y NVGA 0.6.51, que deja de escribir en el log del kernel en cada flip (c4f9c36): 4 líneas en todo el arranque. Tanda 74 PASS, 0 FAIL, 13 SKIP; 0 Xid.
- reinicio11: los mismos kexts con la entrega final41 (frontal 0efa3e6d, tanda 55/0/3) y Vulkan para apps.

**CUDA** (runtime libnvg_abi, sin kexts nuevos)
- Memoria unificada (`cuMemAllocManaged`) y OptiX pasan en la GPU sin pánico (ox12).
- Bibliotecas del toolkit de NVIDIA: NVRTC, cudart, cuBLAS/cuBLASLt, nvfatbin y nvJitLink cargan con sus manifiestos, con dylib nativas (`native/cuda/build_cuda_dylib.sh`).
- IPC entre procesos (DUP_FOREIGN al RM) e interop con Vulkan (memoria y semáforo por fd) pasan en la GPU.
- Cadena de compilación en macOS: clang `-x cuda` con el ptxas y el fatbinary de NVIDIA. llama.cpp compila y corre en la GPU (`tools/cuda-llama.sh`): Qwen3.5-9B Q4_K_M a 35,4 tokens/s con 30/33 capas en la tarjeta y `test-backend-ops` 13 621 OK, 0 FAIL (ox27); `redux.sync` arreglado para clang < 21 (06bcc55) y `-ffast-math` sin `-ffinite-math-only` (01733cc).
- NVML de NVIDIA (`libnvidia-ml`) desde programas nativos de macOS: ve la RTX 5050 con memoria, temperatura y potencia, y NGX arranca con él (ox35–ox37). Es otra vez el de por defecto; `NVG_NVML=own` usa el propio. Arreglos del runtime, todos como Linux: F_GETFL/F_SETFL en `/dev/nvidia*` (55a5ce3), `NV_ESC_WAIT_OPEN_COMPLETE` (5ebb39a), NV01_DEVICE_0 con el perfil que valide el RM (2ef8cfb), controles hasta el límite del RM de 2 MiB (b6f5515), RUSD mapeable con el Device (ee84db5) y `GPU_DETACH_IDS` al RM (908427f). Validación final ox38: tanda CUDA 37 PASS, 0 FAIL, 0 Xid.

**Juegos y apps**
- **DLSS SR/DLAA** en el puente MetalFX con las convenciones medidas en la RTX 5050 (8a45cfa). NGX se inicia en 16 de 16 sondas.
- **No Man's Sky** ya no cae a los 2 s con NGX: el dispositivo se crea en un hilo de 16 MiB cuando la pila del que llama es corta (4925600).
- **Minecraft**: los cuadros van a un CALayer hijo del CAMetalLayer, sin el aviso «changing contents on CAMetalLayer» (c91cc49).
- Java/JVM: `NVG_CRASH_LOG` registra solo las 4 primeras señales y anula la alarma si el manejador de la app vuelve (c4f9c36).
- Diagnóstico por pases de un cuadro con `NVG_PASS_DUMP=<dir>` (bf2d75cc).

**Metal**
- VRAM: la memoria aparcada de las apps quietas vuelve al driver (texturas a 1 s, bloques y memoria dedicada a 5 s; `NVG_IDLE_RELEASE=0` lo apaga), y `recommendedMaxWorkingSetSize` es el `heapBudget` del driver, sin el 10 % propio (b2d601a).
- Límite de FPS por app con `NVG_FPS_LIMIT` (M32) y cola de prioridad alta del driver para juegos con `NVG_GAME_GPU_PRIORITY=1` (M33).

## 18-dic-2026

**Arranques K1 desde el USB (reinicio8 y reinicio9), sin pánicos ni Xid**
- reinicio8: XnuNvgRM con los cambios de CUDA, NVGA 0.6.50 (cerrojo propio del copy engine; página A1 apagada por defecto). Tanda 73 PASS, 0 FAIL, 12 SKIP.
- reinicio9: XnuNvgRM con R6 (tope de páginas fijadas a 3/4 de la RAM, salvo root y WindowServer, como la referencia) y NVGFB 0.1.12.

**Pantalla**
- **Cambio de tasa de refresco** (NVGFB 0.1.12, 1806a33): el flip pendiente se drena antes de quitar el vblank, como espera nvidia-drm antes de un modeset. Antes NVGFB rechazaba el cambio con «flip pending at light». Validado por Isaac en reinicio9.

**CUDA y OptiX** (runtime libnvg_abi)
- CUDA pasa de punta a punta en la GPU: contexto, `cuMemAlloc`, cubin sm_120 y kernels (cuc20). Arreglos: MAP_FIXED como Linux (8b63622, 4c1dc59), BINAPI 0x20810108 y NVOS02 clase 0x71 al RM (f1743cc, 676da67).
- OptiX corre su fase en la GPU (rt_probe fase o).

**Juegos y apps**
- **No Man's Sky entra al mundo** (final33, 369–462 pipelines, 0 Xid):
  - `currentAllocatedSize` cuenta todos los recursos (05c5846).
  - El driver ve la RAM real por `/proc/meminfo`, tanto con fopen como con open+read (8c4d0b2, 20988bd): heap1 pasa de 1,5 GiB a 24 GiB.
  - Copia buffer→textura 3D con `bytesPerImage` que no es múltiplo de filas (fe4ca13).
  - Redonación cuando el driver pide COMPILE_REQUIRED (af8d87eb).
  - `sample_compare` sobre texturas del heap (13080d1).
  - Queda una rejilla sobre la imagen; en diagnóstico con NVG_PASS_DUMP.
- **Minecraft con el Vulkan propietario** (MoltenVK redirigido, `tools/vulkan-apps.sh`): reservas de VA tipadas DEPTH/TEXTURE (570830d).
- **WebGL de Firefox con el GL de NVIDIA**: `eglBindAPI` por hilo (ec93517c). `NVGGL_APPLE=1` deja un proceso en el GL de Apple (G3 medible).

**Metal**
- `replaceRegion` sin espera fuera de WindowServer (M28, a04cd7e): 49,6 µs frente a 105,4 µs.
- Kernels de cada biblioteca nueva compilados en segundo plano (M27): pipelines 2,8 veces más rápidos.

## 17-dic-2026

**Arranques K1 desde el USB (reinicio2 a reinicio7), todos sin pánico**
- reinicio2: NVGA 0.6.43 (filas de 128 B) y la valla de la ISR de NVGRM (8da6b47).
- reinicio3: B2, AMFI encendido sin `amfi_get_out_of_my_way` y 0 rechazos de AMFI.
- reinicio6: tanda de 66 PASS y 0 FAIL reales, con UVM.
- reinicio7: NVGA 0.6.49, gamma por el display pipe validada.

**Pantalla (NVG-ACC / NVG-FBR)**
- NVGA 0.6.43: VRAM con las filas del driver (128 B) para las IOSurface de 64 B. Los planos van por la ruta directa y no por la copia P3.
- 0.6.44: registra por qué se rechaza un plano.
- 0.6.45: el RM decide la VRAM de las superficies (sin tope de 2 GiB) y las tablas crecen.
- 0.6.46–0.6.49: gamma por el display pipe (`IOAccelDisplayPipeGammaTable2`), con rango [0, 1] fijo y sin tablas oscuras. Arregla la pantalla negra de reinicio6.
- 0.6.47: un plano sin otro detrás se queda sus filas enteras.
- Menos boot-args: `nvgace`, `nvgfbgamma`, `nvgfbhdr`, `nvgfbxform` y `nvgaspm` van por defecto (`=0` los apaga).

**Metal (NVG-MTL / NVG-AIR)**
- WindowServer ya no cae con SIGILL al liberar muchas texturas: las liberaciones diferidas no se anidan (968f598).
- Se añaden los selectores de Metal de macOS 15 que faltaban.
- Se imitan, en vez de rechazarse:
  - stage-in de stride dinámico;
  - `attributeStride` de los ICB;
  - funciones enlazadas en pipelines mesh;
  - funciones object en ICB, con su memoria threadgroup.
- Unas 42 filas del historial del driver de referencia arregladas en sala limpia ([docs/COMPORTAMIENTOS-REFERENCIA.md](docs/COMPORTAMIENTOS-REFERENCIA.md)):
  - intrínsecos AIR (sinpi, sincos, gather_compare, mad_hi…);
  - reflexión de arrays de texturas;
  - vistas BGRA/RGBA;
  - heaps grandes por trozos.
- air2nvvm: clip distances de vértice, `is_function_constant_defined` fuera de inicializadores y tiempo lineal en kernels grandes. Una AIR corrupta da un rechazo con mensaje y ya no termina el proceso.
- Captura de shaders rechazados en apps (`tools/refused_shaders.sh`) y pruebas con píxeles de apps reales (`tools/pixeles`).

**Runtime (libnvg_abi)**
- Solo se rechaza lo que rechaza el RM o el driver de referencia (filas R2–R12 y T1–T17).
- Binds sparse en tabla dinámica (Angry Birds con Cmd+Tab).
- B6: root puede usar el driver solo en procesos de plataforma de Apple (`loginwindow`).
- B5: se rehace el dispositivo tras un Xid (`NVG_RECOVER=1`), con `recover_probe --fault` PASS en la GPU.

**OpenGL (NVGGL)**
- 5 entradas más servidas por NVIDIA.
- Firma B2 de NVGGL, NVGGL.loader y sus dylibs (`tools/install/b2_sign_extra.sh`).

**Apps**
- El vídeo de Apple Arcade en Angry Birds ya no parpadea.
- La app de Claude se ve completa.
- Ajedrez estable con el GL de NVIDIA.

**CUDA (no prioritario)**
- UVM sin pánico (dc9055a) y `cuInit` PASS.
- `munmap` parcial como en Linux.
- `P2P_CAPS_MATRIX` arreglado.
- Sigue el 801 del contexto primario. Pendiente: el `mmap` de `/dev/nvidia-uvm` del pool de semáforos.

## 15-dic-2026
- Tanda única: 56 PASS, 16 FAIL, 8 SKIP y 0 Xid.
- GL de NVIDIA en todo el sistema, con Firefox incluido.
- Rotación.
- Vídeo de Angry Birds sin negro.
- Detalle en docs/historico/ESTADO-13-15DIC.md.

## 13-14-dic-2026
- Escritorio acelerado estable.
- Angry Birds jugable.
- Vista Previa y QuickTime bien.
- BAR1 automático.
- Sueño y despertar por defecto.
- Detalle en el mismo archivo histórico.
