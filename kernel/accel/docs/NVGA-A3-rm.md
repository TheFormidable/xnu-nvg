# NVGA fase A3: el lado RM de NVGAccelerator sobre NVGRM

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../../README.md) y lo que falta en [PENDIENTES](../../../docs/PENDIENTES.md).

Estado: **validado en la tarjeta** el 2026-12-04 (11.º arranque K1, RTX 5050, BAR1 de 8 GB): `nvga_ctl selftest` con 40
y 200 MiB, 0 fallos (§7). La concesión zero-copy por el RM de NVGRM funciona. Lo que no queda validado es lo que esta
prueba no toca: IOSurface, WindowServer, export a descriptor, holds y flips.

## 1. Qué se añade

- **`rm/nvga_rm.{h,c}`: el backend del núcleo nvga sobre el RM de NVIDIA dentro de XnuNvgRM.** Usa la tabla
  `nvgRmPointers` (D-K24 de NVGRM, `rm/nvg_rm_ptrs.h`, copia de la cabecera de NVGRM). Toda llamada al RM pasa por las
  rm ops que NVGRM entrega (`rm_kernel_rmapi_op`), en el hilo de quien llama, como hace NVKMS
  (`nvkms-rmapi-dgpu.c`).
  - **Apertura:** comprueba la versión ("620.70.06") y el ABI de la tabla; `get_rm_ops`; `alloc_stack`;
    `enumerate_gpus` y elige la GPU por su ubicación PCI; `open_gpu` (devuelve 0 si va bien, como `nvidia_dev_get`);
    cliente `NV01_ROOT` propio de NVGA; `NV0000_CTRL_CMD_GPU_GET_ID_INFO_V2`; `NV01_DEVICE_0` y `NV20_SUBDEVICE_0`.
    Si algo falla, se deshace todo lo creado.
  - **VRAM:** `NV01_MEMORY_LOCAL_USER` bajo el device, tipo IMAGE, pitch, VIDMEM, no contigua, `NO_SCANOUT`,
    `GPU_CACHEABLE_NO`, redondeada a 64 KiB. Son los atributos de la memoria offscreen de NVKMS KAPI
    (`nvKmsKapiAllocateVideoMemory`). Block linear se rechaza (NVGA-D6).
  - **Concesión (zero-copy):** `NV04_SHARE` con la política `RS_SHARE_TYPE_CLIENT` y solo el derecho `DUP_OBJECT` para
    el cliente del proceso; el revoke es la misma política con `RS_SHARE_ACTION_FLAG_REVOKE`.
  - **Propiedad:** `client_owner` y `conn_owner` de la tabla de NVGRM. Un cliente que no es del proceso que llama, o que
    NVGRM no puede atribuir (-E2BIG), se rechaza antes de cualquier llamada al RM.
  - **Page-on / page-off:** mapeos BAR1 del kernel (`NV04_MAP_MEMORY` sobre el subdevice) de **16 MiB como máximo**,
    copia y `NV04_UNMAP_MEMORY` en cada trozo. La RTX 5050 de Isaac tiene BAR1 de 64 MiB sin ReBAR (K1, `pci.txt`) y la
    consola del firmware ocupa 8,4 MiB de él. Si un mapeo falla a mitad, se devuelve el error y no queda ningún mapeo.
  - **Pendiente (devuelve `NV_ERR_NOT_SUPPORTED`):** export a descriptor (punto 2 de NVGRM), holds sobre semáforos (A4)
    y flips (A5).
- **`rm/host/`: prueba en la nube** contra un doble de las rm ops que registra cada llamada (solo en la prueba; el kext
  habla siempre con el RM real). Cubre la negociación de versión, la elección de GPU, los atributos de la VRAM, la
  política de share y revoke, la propiedad, los trozos de 16+16+8 MiB con los datos de ida y vuelta, el fallo de un
  mapeo a mitad, todos los caminos de error de la apertura y una concesión completa a través del núcleo nvga. Con ASan y
  UBSan. **45/45.** En CI se descargan solo las cabeceras de `NVIDIA/open-gpu-kernel-modules` en la etiqueta 620.70.06
  (clon parcial, 26 MB).
- **`control/`: NVGAControl.kext (A3a) y `nvga_ctl`,** para probar todo lo anterior en la tarjeta sin WindowServer.

## 2. Por qué NVGAControl va aparte (A3a)

NVGAccelerator depende de IOAcceleratorFamily2 e IOGraphicsFamily, que están en el System KC. OpenCore solo inyecta en
el Boot KC, así que NVGAccelerator solo puede ir en el auxKC del disco interno (D-A11), y eso necesita el visto bueno de
Isaac. NVGAControl no:

- depende solo de los KPI del kernel e IOPCIFamily, que están en el Boot KC, así que **OpenCore lo inyecta desde el
  stick K1 junto a XnuNvgRM**, sin tocar el disco interno;
- su proveedor es **XnuNvgRM** (`IOProviderClass`), que solo se registra cuando el RM de NVIDIA ya funciona en la
  tarjeta. En el arranque normal no hay nada con qué emparejar. Además exige el boot-arg `nvga=1`;
- **no abre la GPU al arrancar.** Solo pide la tabla `nvgRmPointers`. El lado RM de NVGA se abre en el primer
  SELFTEST, cuando la escalera K1 y NVGDisplay ya han hecho lo suyo. Si la apertura falla, se informa con el estado
  del RM y se reintenta en el siguiente SELFTEST;
- nunca se registra como IOAccelerator: WindowServer, IOSurface y Metal no lo ven;
- su user client (`NVGA_UC_CONTROL`, solo administradores) sirve `NVGA_SEL_CAPS` (sin anunciar ninguna capacidad:
  `caps = 0` hasta que se valide) y dos selectores de prueba (`control/nvga_selftest.h`).

## 3. Qué comprueba `nvga_ctl selftest [MiB]` en la tarjeta

Por defecto, 40 MiB: dos ventanas BAR1 completas y una parcial.

1. CAPS de NVGAControl.
2. **Apertura del RM de NVGA** (cliente, device instance, gpu id).
3. Un cliente RM del propio proceso por su conexión XnuNvgRMT de control, como hace libnvidia en Linux:
   `ATTACH_GPUS_TO_FD`, `NV01_ROOT_CLIENT` y `NV01_DEVICE_0`.
4. **SELFTEST:**
   - VRAM de NVGA;
   - page-on y page-off por BAR1, con tiempos y MiB/s;
   - comparación byte a byte;
   - concesión de un plano al cliente del proceso, con la propiedad comprobada por NVGRM;
   - concesión a un cliente ajeno, que debe rechazarse con `NVGA_ST_NOT_OWNER`.
5. **DUP de la memoria de NVGA en el device del proceso** (`NV04_DUP_OBJECT`). Es el import que harán WindowServer y
   Metal: la prueba física del camino zero-copy. Después se libera el DUP.
6. **SELFTEST_END** (revoke y free). Un segundo DUP debe ser rechazado.

`nvga_ctl` termina con 0 solo si todos los pasos pasan. Cada estado viene del RM o del núcleo; no se inventa ninguno.

## 4. Corrección de A2

`kext/build_kext.sh` de A2 enlazaba NVGAccelerator sin `kmod_info`: el binario del lote del Mac (`nvga-a2-mac2.tgz`) no
tiene ese símbolo, así que el kext no habría podido cargarse. Ahora los dos builds generan `kmod_info` como Xcode para un
kext C++ (`_realmain = _antimain = 0`, `_start`/`_stop` de libkmodc++) y comprueban que está.

## 5. Compilación previa en la nube

Sin el Mac, `nvga_core.c`, `nvga_rm.c` y `NVGAControl.cpp` se compilaron en la nube con `-mkernel -fapple-kext -Wall
-Werror` contra las cabeceras de Kernel.framework de un SDK público de macOS 11.3, solo para comprobarlas y sin añadir
nada al repositorio ni a CI. Resultado: 0 errores y 0 avisos, ninguna instrucción SSE, ningún global fuera de C++ o
`nvga_`, y los indefinidos son todos de IOKit, libkern, mach o IOPCIFamily. El clang 18 de la nube baja los destructores
globales a `__cxa_atexit`, cosa que el clang de Apple no hace para kexts (el binario A2 del Mac no lo referencia).
`build_kext.sh` falla si aparece. El SDK que manda es el 26.5 del Mac.

## 6. Lo que falta para la prueba física

- **Lote del Mac (solo compilar):** `kernel/accel/control/build_kext.sh vendor-local/ogkm620 OUT`. Compila el
  núcleo, el backend y el kext, y comprueba con kmutil (libraries y print-diagnostics) que no hay símbolos sin resolver,
  globales que choquen con el kernel (D-K23), instrucciones FPU/SSE ni marcos de pila grandes. También compila
  `nvga_ctl` y vuelve a compilar NVGAccelerator A2 con `kmod_info`.
- **Arranque K1 con la GPU abierta** (la escalera L2 de NVGRM tiene que pasar primero). NVGAControl se inyecta desde el
  stick después de XnuNvgRM (hace falta una opción `--nvga DIR` en `kernel/k1/k1_usb.sh`, que es de NVGRM) y se añade
  `nvga=1` a los boot-args. Después, `sudo nvga_ctl selftest` por la sesión remota. El sudo lo aprueba Isaac, así que
  la prueba va en el lote que se le presenta.
- La prueba no necesita reiniciar: se puede repetir sin reiniciar.

## 7. Resultado en la tarjeta (2026-12-04, 11.º arranque K1)

`sudo nvga_ctl selftest` y `selftest 200`, ejecutados por Isaac. NVGAControl venía de nvga-out1 (af30748) y nvga_ctl de
0222406. **Todos los pasos dan PASS, 0 fallos en las dos ejecuciones:**

- **RM:** NVGA abre su lado sobre NVGRM (cliente 0xc1d00041, gpu 0x100, device instance 0).
- **Cliente del proceso:** el proceso abre la GPU y crea su cliente y su device por XnuNvgRMT.
- **VRAM y copia:** 40 y 200 MiB de VRAM LOCAL_USER pitch (alloc en 112 y 183 µs). El page-on y el page-off por ventanas
  BAR1 de 16 MiB devuelven el contenido idéntico.
- **Concesión zero-copy:**
  - la concesión al cliente del proceso funciona;
  - la de un cliente ajeno se rechaza con `NVGA_ST_NOT_OWNER`;
  - el DUP del proceso de los 200 MiB funciona;
  - tras el revoke, el DUP se rechaza con `0x57` (NV_ERR_INSUFFICIENT_PERMISSIONS).

**Rendimiento por BAR1:**

| Operación | 40 MiB | 200 MiB |
|---|---|---|
| page-on (escritura de la CPU) | 1279 MiB/s | 1324 MiB/s |
| page-off (lectura de la CPU) | 9 MiB/s | 9 MiB/s |

Las lecturas de la CPU por BAR1 no se cachean: cada carga es un viaje por PCIe. Con ese ritmo, una superficie de
1920x1080 BGRA (8 MiB) tardaría casi un segundo en volver a memoria del sistema.

**D-A12 (consecuencia).** El page-off no puede hacerse con lecturas de la CPU. Lo hará el copy engine de la GPU, por DMA
de la VRAM a la memoria del sistema: un canal de copia propio de NVGA, como los que usa UVM para migrar. El page-on por
BAR1 vale para superficies pequeñas o de una sola vez. Las demás también irán por el copy engine, porque ahí la CPU
tampoco tiene que esperar. Mientras tanto, el núcleo nvga mantiene la regla de que la copia válida de la CPU se
conserva y solo hace page-off por desalojo o por un lock de lectura de la CPU.

Repetido en el 12.º arranque K1 (kernel de NVGRM con UVM, 2026-12-04 20:56Z, Isaac con sudo): `nvga_ctl selftest`
PASS con 0 fallos (40 MiB: page-on 1324 MiB/s, page-off 9 MiB/s, alloc 69 µs; grant, ajeno rechazado 0x80000003, DUP,
DUP tras revoke 0x57), y `NVGAControlUserClient = 0` después.

### 7.1 El copy engine medido (12.º arranque K1, `bench/nvga_vkcopy.c` en ccb3a8d)

Para medir el camino que usará D-A12 sin escribir todavía el canal de NVGA, se usó el ICD Vulkan propietario sobre
NVGRM: `vkCmdCopyBuffer` entre un buffer DEVICE_LOCAL y uno HOST_VISIBLE (HOST_CACHED), con 8 MiB. El dato se
comprobó palabra por palabra y no hubo ningún Xid.

Una copia suelta daba unos 790 MiB/s. Esa cifra es 8 MiB / ~10 ms, es decir, la latencia fija de cada submit con
fence sobre NVGRM (con la referencia era de 0,1–0,5 ms; el hilo K1 la investiga). Por eso cada tamaño se mide también con 16
copias por submit. La pendiente entre 1 y 16 copias da el ritmo del motor y la intercepción da la latencia:

| cola | page-on (pendiente) | page-off (pendiente) | latencia por submit |
|---|---|---|---|
| transfer (copy engine dedicado) | 11258 MiB/s | 11852 MiB/s | 9,48 / 9,48 ms |
| graphics | 5860 MiB/s | 11728 MiB/s | 8,81 / 9,45 ms |

**Corrección (run5, mismo binario, ICD con el arreglo del contador de eventos de NVGRM, 4be7345):** con la latencia de
submit ya en ~0 ms, la copia suelta de 8 MiB da directamente:

| cola | page-on | page-off | page-on x16 | page-off x16 |
|---|---|---|---|---|
| transfer | 6140 MiB/s | 6584 MiB/s | 6116 MiB/s | 6818 MiB/s |
| graphics | 6130 MiB/s | 6070 MiB/s | 6020 MiB/s | 6295 MiB/s |

La pendiente de run4 (11–12 GB/s) estaba sobreestimada: los ~9,5 ms no eran una latencia fija que se pudiera restar,
sino esperas que se resolvían a saltos, así que los tiempos de 1 y 16 copias no eran comparables. La cifra buena es la
de run5: **el copy engine mueve unos 6–6,8 GB/s hacia memoria del sistema cacheada, unas 700 veces más que la lectura
de la CPU por BAR1** (9 MiB/s). Una superficie de 8 MiB sale en ~1,2 ms. D-A12 se mantiene: el canal de copia de NVGA
usará la clase de copy engine en un canal propio del cliente RM del kernel, y agrupará varios page-off por submit.

Límites de esta medida: los buffers de host de más de 8 MiB y los HOST_VISIBLE|DEVICE_LOCAL los rechaza hoy la capa
nativa (heap32 function 2, errno 95), así que no hay cifra de BAR1 desde espacio de usuario.
