# NVGA-A3m. NVGAccelerator mínimo para que Metal vea la GPU en K1

> **Nota (24-dic-2026):** la refactorización movió ficheros. `air2nvvm.cpp` está en `shader/nvvm_graphics/air2nvvm/src/`, las carpetas `s145`–`s148` se retiraron (lo vivo en `native/ngx/`, `native/inproc/cubin/`, `tools/cuinit/`) y las sondas Python de la raíz se borraron. Las rutas antiguas que siguen aquí son historia.

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../../README.md) y lo que falta en [PENDIENTES](../../../docs/PENDIENTES.md).

Estado: diseño e implementación en la nube (rama `claude/nvga-a3m`, sobre `claude/nvga-a4`). Isaac aprobó instalarlo en
el auxKC cuando compile (2026-12-04 20:48Z). Nada de esto se da por funcionando sin la prueba en la tarjeta.

## 1. Por qué ahora

MetalTest y el plugin Metal de la referencia crean su `MTLDevice` desde un servicio IOAccelerator:

- MetalTest (`provenance.mm`, `loadPluginDevice`) busca `IOServiceMatching("NVAccel")`.
- El plugin (`plugin/NVMTLDevice.m`) es subclase de `MTLIOAccelDevice`. Su único init es `initWithAcceleratorPort:`.
  Comprueba que el puerto sea conforme a `NVAccel` o `NMXAccel` (`nvmtl_card_wanted`, `nvmtl_vk_set_accelerator`), hace
  `[super initWithAcceleratorPort:]`, que abre los user clients de IOAcceleratorFamily2, y luego `nvmtl_vk_init`.

En K1 no hay ningún IOAccelerator (NVGA-0 §2.7). El NVAccel de la referencia no puede ser el puente:

- `NVAccel::start()` sale con `-nvoff` (`nvrm_driver_off`) y pide `nvaccel=1`;
- espera `nvrm-claimed` de la clase NVRM, busca `NVRM` y `NVRMNVDAFramebuffer` por clase, y hace 34 llamadas
  `callPlatformFunction` a la ABI privada de NVRM. Hacerlo funcionar sobre NVGRM sería reimplementar esa ABI;
- un shim llamado `NVAccel` chocaría con la clase del kext de la referencia, que está en el mismo auxKC.

## 2. Qué es A3m

NVGAccelerator (A2: subclase de `IOGraphicsAccelerator2`, tabla de la familia de 25G342 verificada) **arranca de verdad**
en K1 sin pantalla, y la familia sirve sus user clients: dispositivo, compartido, colas de comandos y memoria.

- **Propiedades**: `NVAccelPrimary`, `NVAccelHeadless`, `IOAccelRevision`, `IOVARendererID`, `nvga-phase`. Los IDs
  PCI los lee el plugin del IOPCIDevice padre. **No** se publica `NVAccelAirNir`: era el arranque seguro de AIR→NIR
  (false lo desactivaba) y la ruta es AIR→NVVM. `NVAccelSurfaceWait` y `NVAccelSurfPlanes` son opcionales para el
  plugin (0 / vía normal si faltan) y no se publican hasta que NVGA haga esas esperas y planos (A4).
- **`MetalPluginName` no se publica al arrancar.** La referencia lo retiene cuando la GPU no tiene pantalla NVIDIA y no hay
  otra GPU (es el caso de K1 en esta máquina), porque WindowServer pedía su dispositivo al plugin al arrancar, el plugin
  lo rechazaba y WindowServer abortaba en bucle ("Failed to create MetalDevice"). Root lo arma después del login:
  `sudo nvga_ctl metal on` publica `MetalPluginName` (`../../../Library/GPUBundles/NVMTLDriver`) y
  `MetalPluginClassName` (`NVMTLDevice`); `off` los retira. Solo los procesos nuevos ven el dispositivo. MetalTest
  carga el plugin por su ruta (`--plugin`), así que probablemente no lo necesita; la primera prueba va sin armar.
- **Puertas**: las de A2 (`nvga=1`, build 25G342, XnuNvgRM sobre la misma función PCI) y una propia, `nvgaccel=1`.
  En el arranque normal no hay ninguna de las dos ni XnuNvgRM, así que el kext instalado en el auxKC no hace probe. Un
  K1 puede llevar NVGAControl (`nvga=1`) sin el acelerador.
- **RM**: `start()` solo comprueba la tabla de NVGRM (`nvgRmPointers`) y **no abre la GPU**. Ninguna ranura de A3m usa
  el RM, y abrir la GPU durante el arranque adelantaría un open de GPU a la escalera de K1 (cuyo L2 es justamente eso) y
  a todas las pruebas del arranque. El cliente RM (`nvga_rm_open`, validado con NVGAControl) se abrirá cuando una ranura
  lo necesite: VRAM por la familia o el canal de copia de D-A12.
- **Estado legible sin el log del kernel** (el 5.º arranque no mostró líneas `NVGA:`): `nvga-state`, `nvga-rm`,
  `nvga-rm-version` y `nvga-slots`, un diccionario con cuántas veces la familia llamó a cada ranura (las rechazadas,
  además, una línea en el log). La primera prueba física dice así exactamente qué falta, sin depender del log.

### 2.1 A4: `nvga-selectors`, quién llama a qué

Para saber qué piden WindowServer y Metal a la familia, y qué les rechaza, sin root, sin el log del kernel y sin dtrace,
NVGA publica junto a `nvga-slots` (rama `claude/nvga-a4-selectors`, sobre A3m):

- `nvga-selectors`: `{"<proceso> <cliente> <selector>": {"calls": n, "0x<código>": n, …, "other-errors": n}}`. Los
  clientes son `Device2`, `Shared2`, `CommandQueue`, `Surface` y `2DContext`. Se guardan hasta 4 códigos de error
  distintos por registro; los demás se suman en `other-errors`. Un éxito (0) solo cuenta en `calls`.
- La apertura de cada user client (`IOGraphicsAccelerator2::newUserClient`) cuenta como `"<proceso> open type <t>"`,
  con su resultado. Así se ven también los clientes que la familia crea ella misma y NVGA no puede subclasificar: la
  display pipe (tipo 4), SurfaceMTL (0x20), GL drawable (9) y memory info (0x21). Tipos en 25G342, leídos del
  `newUserClient` de la familia: 0 superficie, 1/3/7 `newContext(tipo)`, 2 contexto 2D, 5 dispositivo, 6 compartido,
  8 cola de comandos.
- `nvga-selectors-total` (todas las llamadas) y `nvga-selectors-dropped` (llamadas sin registro libre; la tabla tiene 256).

Cómo: `newDevice`, `newSharedUserClient` y `newCommandQueue` de la familia son `new IOAccelDevice2` (0x188 bytes),
`new IOAccelSharedUserClient2` (0x168) y `new IOAccelCommandQueue` (0x6a8), nada más. NVGA los sustituye por
`NVGADevice`, `NVGASharedUserClient` y `NVGACommandQueue`: la misma clase de la familia, del mismo tamaño, con un
`externalMethod` que llama al de la familia con los mismos argumentos, cuenta y devuelve su resultado sin tocarlo.
`NVGASurface` y `NVGA2DContext` hacen lo mismo. Las tres clases nuevas están en `interop/iofam2-25G342.json`, leídas de
los kernel collections de 25G342 como las demás (las clases que ya estaban no cambian), y `host_check.sh` comprueba su
vtable slot a slot. La tabla (`kext/nvga_selstat.h`) no usa locks ni memoria dinámica en el camino del que llama, y
tiene prueba de host con hilos (`host/run_host.sh`, ASan, UBSan y TSan).

Para el arranque normal, donde los user clients los sirve el NVAccel de la referencia y NVGA no está, el mismo censo se puede
tomar solo observando con `tools/nvga_selectors.d` (DTrace, sondas fbt de entrada y retorno de los `externalMethod` y
de `newUserClient` de la familia; no cambia nada): `sudo dtrace -qs kernel/accel/tools/nvga_selectors.d 60`. Necesita
sudo de Isaac y que SIP permita DTrace (`csrutil status`: "DTrace Restrictions: disabled"); si no lo permite, dtrace
rechaza las sondas y no se ejecuta nada. No se ha ejecutado todavía.

## 3. Qué hace cada ranura en A3m

El trabajo de GPU del plugin va por el ICD Vulkan propietario sobre RMT: sus `MTLBuffer` son memoria Vulkan
(`nvmtl_vk_buffer_create`). Las colas de comandos de la familia **no llevan trabajo de GPU** en A3m. Eso decide lo que
cada ranura puede hacer sin simular nada:

| ranura | A3m |
|---|---|
| `getStampMemory` | 16 KiB contiguos en memoria del sistema (4096 stamps), como la familia espera |
| `newEventMachine`, `NVGAEventMachine::writeStamp` | el stamp se escribe con la CPU. Es correcto solo porque ningún canal de la familia lleva trabajo de GPU: no hay nada que esperar. Cuando NVGA envíe trabajo (copy engine, D-A12), el stamp lo escribirá el semáforo de ese canal |
| barreras de la event machine | nada que hacer sin trabajo de GPU; se cuentan en `nvga-slots` |
| `populateAccelConfig` | la configuración que la referencia midió para la familia (límites de textura 16384, capacidades) |
| `configureDevice` / `teardownDevice` | el RM ya tiene la tarjeta (NVGRM): verdadero / nada |
| `createUserGPUTask` / `createKernelGPUTask` | `NVGATask` con su rango de direcciones de GPU |
| `newGLContext`, `newCLContext`, `newVideoContext` | rechazados (D-A10) |
| `NVGA2DContext::blitCopy/blitFill`, `NVGASurface::*` | rechazados y contados: son de WindowServer (A5/A6), no de Metal |
| `NVGAVidMemory::allocPhysical` | **falso en A3m**: la familia no recibe VRAM. Ver §4 |
| `NVGASysMemory` | lo de la familia (memoria del sistema) |
| `NVGAMemoryMap::commitIntoGPUPageTable` | falso para todo lo que no sea VRAM de NVGA, como la referencia; con VRAM, mapeo real en el espacio de direcciones del cliente RM de NVGA (A3m-2) |
| `NVGAResource::addToAperture`, `getApertureMemoryDescriptor` | falso / NULL: nada de VRAM en BAR1 de forma permanente (D-A4) |

Ninguna ranura devuelve éxito sin haber hecho lo que promete. Toda ranura rechazada lo cuenta en `nvga-slots`.

## 4. VRAM por la familia: después, no en A3m

La referencia respalda cada recurso de VRAM de la familia con una ventana BAR1 permanente. Aquí BAR1 mide 64 MiB, y la consola
ya usa 8,4 MiB. Con D-A4, la VRAM de la familia debe vivir sin BAR1 y moverse por el copy engine (D-A12, 11,8 GB/s
medidos). Mientras ese canal no exista, A3m no da VRAM por la familia: los recursos de la familia van a memoria del
sistema, y la VRAM la usa el plugin por Vulkan, que es donde está su trabajo de GPU. Si la prueba física muestra que
`MTLIOAccelDevice` exige VRAM por la familia para inicializarse, `nvga-slots` lo dirá y será la siguiente pieza.

## 5. Espacio de usuario (hecho por el hilo MetalTest)

- Plugin: the reference driver, rama `claude/nvgaccelerator-port` (500df34e, sobre el PR #40).
  `nvmtl_is_nvidia_accel` acepta `NVAccel` o `NVGAccelerator`, y lo usan `nvmtl_card_wanted`, `nvmtl_vk_set_accelerator`
  y `nvmtl_vk_vendor`.
- MetalTest: TheFormidable/metaltest, rama `claude/nvgaccelerator-port` (c3daab4). `loadPluginDevice` busca `NVAccel` y
  después `NVGAccelerator`.
- `[super initWithAcceleratorPort:]` es el `MTLIOAccelDevice` de Apple: abre él mismo los user clients de la familia
  (dispositivo, compartido, colas). Los sirve la familia sobre las ranuras de §3; si algo falta, el plugin registra
  "super initWithAcceleratorPort: returned nil" y `nvga-slots` dice qué ranura se rechazó.

## 6. Prueba física (próximo K1)

Lección del primer `check` (2026-12-04 22:01Z, Isaac): kmutil no enlazó 0ed3aee porque llamaba a
`thread_call_cancel_wait`, que solo exporta `com.apple.kpi.private` (kexts de Apple), aunque `kmutil libraries` lo daba
por resuelto. El `check` no cambió nada, como estaba previsto. Desde entonces el publicador de `nvga-slots` es un
`IOTimerEventSource` en un work loop propio, y `build_kext.sh` (los dos) pasa `tools/check_kpi.py`: todo símbolo
indefinido tiene que ser un KPI público de xnu (`interop/xnu-12377.1.9-kpi-x86_64.txt`, generado de `config/*.exports`
sin `Private`) o de una clase de las familias de `OSBundleLibraries`.

Preparación en el arranque normal, con sudo de Isaac, usando `kext/install_auxkc.sh` sobre la salida de `build_kext.sh`:

1. `sudo kernel/accel/kext/install_auxkc.sh check OUT_DIR`. No cambia nada: kmutil construye una colección de prueba en
   una carpeta privada con `/Library/Extensions` más NVGAccelerator. Pasa solo si esa colección contiene NVGAccelerator
   y todos los bundles que tiene la colección actual (la referencia incluido).
2. `sudo kernel/accel/kext/install_auxkc.sh install OUT_DIR`. Repite la prueba y copia la colección actual a
   `/Library/Application Support/xnu-nvg-backup-…/` con un `restore.sh`. Después instala el kext y construye la
   colección nueva al lado de la actual. Solo la mueve a su sitio si contiene lo mismo más NVGAccelerator.
3. Para deshacer: `sudo "/Library/Application Support/xnu-nvg-backup-…/restore.sh"`, o
   `sudo kernel/accel/kext/install_auxkc.sh remove`.

En el arranque normal el kext está en la colección pero no hace probe (no hay `nvga=1` ni `nvgaccel=1`). Si macOS pide
aprobar la extensión en Ajustes, esa aprobación es de Isaac.

En K1, con `nvga=1 nvgaccel=1` en los boot-args del stick:

1. `ioreg -r -c NVGAccelerator -l`: `nvga-state` = `started`, `nvga-rm-version` = `620.70.06`, propiedades de §2,
   `nvga-slots`. WindowServer con el mismo pid que antes.
   Con A4 instalado, también `nvga-selectors`: lo que WindowServer abre y llama sin que nadie haga nada.
2. MetalTest sin armar Metal, con el plugin y MetalTest de §5 (comando del hilo MetalTest, `s145/metaltest-run.sh`).
   Después, otra vez `ioreg` para `nvga-slots`.
3. Solo si 2 no crea el dispositivo por falta de `MetalPluginName`: `sudo nvga_ctl metal on`, repetir 2, y
   `sudo nvga_ctl metal off`.

Riesgo: `IOGraphicsAccelerator2::start` recorre los framebuffers de la función PCI. Si adopta el de la consola de K1,
WindowServer podría pedir superficies a NVGA, que en A3m las rechaza (ranuras de `NVGASurface` y `NVGA2DContext` en
`nvga-slots`). Si WindowServer se degrada, el arranque siguiente va sin `nvgaccel=1` y el normal no cambia.

Criterios: sin Xid, WindowServer igual que antes, `NVGAControlUserClient` y los objetos de la familia vuelven a cero al
cerrar los procesos.
