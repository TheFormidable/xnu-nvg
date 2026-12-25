# CUDA y la memoria unificada (UVM)

Estado de CUDA en xnu-nvg y cómo está hecho `/dev/nvidia-uvm`, el dispositivo que las librerías de CUDA de NVIDIA abren al arrancar. Para compilar y ejecutar un motor de inferencia, la guía es [OTROS-MOTORES.md](OTROS-MOTORES.md).

## Estado (25-dic-2026)

CUDA pasa de punta a punta en la RTX 5050. Necesita XnuNvgRM (NVGRM) compilado con `--uvm`: `ioreg -r -c XnuNvgRM -d 1 | grep xnvg-uvm` tiene que decir `ready`. Con él va `XnuNvgUVMFault`, que atiende los fallos de página de la memoria gestionada.

**Validado en la tarjeta con el driver actual, 620.85.02:**

- cuFFT, cuRAND, cuSPARSE, cuSOLVER, NPP, nvJPEG y cuDNN 9 (ids 51-81 del cargador, con libstdc++, libgcc_s y zlib de conda-forge): una prueba básica de cada una, comprobada por CPU (`tools/cuda-libs-prueba.sh`).
- CUPTI (id 82): **funciona en la RTX 5050 con la versión 13.0.85**, la que deja `setup` desde el 25-dic (activa la traza y llegan los registros de las copias de memoria). La 12.9.79 no admite esa tarjeta ([CUPTI y la RTX 5050](#cupti-y-la-rtx-5050)). Solo se probó el trazado de copias de memoria: el resto de CUPTI, no validado físicamente. Las librerías `nvperf` (métricas de hardware) no están conectadas.
- El proyecto de ejemplo, llama.cpp entero (`test-backend-ops`, 24 832 de 24 832, en seis arranques) y cinco motores generando texto: [OTROS-MOTORES.md](OTROS-MOTORES.md#qué-está-validado-en-la-tarjeta). Esa tabla recoge también llama.cpp con su memoria unificada (las 33 capas de Qwen3.5-9B, unos 54 t/s).

**Validado con el driver anterior, 620.70.06, y sin repetir una a una con el actual:**

- el contexto primario, `cuMemAlloc`, un cubin sm_120 y sus núcleos, y el resto de la API del driver;
- la memoria gestionada (`cuMemAllocManaged`, con fallos de página de CPU y de tarjeta a través de UVM);
- IPC entre dos procesos;
- la interoperación con Vulkan (memoria y semáforo);
- cudart, NVRTC y cuBLAS a través de nuestras `.dylib`;
- OptiX: trazado y denoiser.

Casi todo eso lo lanza la tanda `tools/tanda/70-cuda.sh DIR api,dylib,vk,optix,managed`, con el cerrojo de la GPU. Su última pasada completa (estado del 19-dic) dio 37 PASS, 0 FAIL y 1 INFO (el contexto primario que retiene la librería tras el denoiser), sin Xid, y NGX arrancó (`Init` 0x1, MetalFX PASS). En las tandas guardadas desde el 22-dic, ya con 620.85.02, sale omitida (SKIP): solo lanza procesos CUDA con un visto bueno de Isaac para el NVGRM cargado (`/Users/Shared/xnu-nvg/cuda-gpu-ok`), y no se ha renovado. Que `nvidia-uvm` compile contra 620.85.02 y que los motores corran no equivale a validar esas partes una a una: **no validado físicamente con 620.85.02** hasta repetir la tanda.

NVML: con 620.70.06 sirvió por defecto el de NVIDIA (RTX 5050, 8151 MiB, temperatura y potencia). Con 620.85.02 el predeterminado es el propio, con las tablas de arquitectura y de exportación desactivadas hasta auditar el binario nuevo ([NVIDIA-620-85.02.md](NVIDIA-620-85.02.md#límite-deliberado-de-nvml)).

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

The text below is the original design (December). "NVRM.kext" there means the old kext; today the RM is XnuNvgRM.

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

- `native/tests/test_uvm_fd.c` (dentro de `native/tests/test_abi_runtime.sh`), con un transporte que graba las llamadas: `ENODEV` cuando no hay kext; cada apertura atada a su conexión; el ioctl pasa con la dirección del programa y vuelve con el valor de `nvidia-uvm`; el `uvmFd` se reescribe en una copia, y pasa como -1 si no es de UVM; `dup`, `dup2` y `close` comparten y sueltan una conexión; `fork` se rechaza con un descriptor abierto; los mapeos y sus fallos de página.
- `kernel/xnu/host/test_uvm_conn.c`: la conexión del kernel, que es C sin cabeceras de NVIDIA ni de Apple.
- `kernel/uvm/ukc/host/`: la capa ukc, con ASan y UBSan.
- `kernel/uvm/check_u2_link.sh`: los símbolos que quedarían sin definir al enlazar con `--uvm`, sin enlazar (sirve también en la nube).
- En el Mac, `kernel/uvm/u4/uvmprobe.c` habla con la conexión como usuario normal, con las estructuras de ioctl de NVIDIA (las de 620.70.06) y sin pasar por libcuda.
