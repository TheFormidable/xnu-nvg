# NVGA-0. NVGAccelerator: el contrato IOAccelerator de macOS y el diseño del reemplazo de NVAccel

> **Histórico** (archivado el 24-dic-2026, antes en `kernel/accel/docs/NVGA-0-contrato-y-diseno.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

**Pedido por:** Isaac, 2026-12-04 (punto 4 del plan de arranque independiente) · **Fase:** A0, diseño y núcleo probado en la nube · **Estado:** nada compilado como kext, nada cargado, nada ejecutado en la GPU. Ninguna función de este documento es operativa hasta su validación física.

Leyenda (la del informe consolidado): **[DF]** demostrado físicamente en la RTX 5050, **[DC]** demostrado en CPU, **[C]** leído en código fuente (NVIDIA 620.70.06 o la referencia), **[H]** hipótesis, **[P]** pendiente.

## 1. Qué reemplazamos

`NVAccel.kext` de la referencia (`kexts/NVRM/accel/nvrm-accel.cpp`, 4338 líneas) es el `IOAccelerator` de la RTX 5050: el servicio que abren WindowServer, IOSurface y Metal.framework. Lo que hace hoy **[C, referencia]**:

| función | cómo lo hace la referencia | problema para nosotros |
|---|---|---|
| ser el acelerador que macOS espera | subclase de `IOGraphicsAccelerator2` (IOAcceleratorFamily2 de Apple) con layouts de clase reconstruidos | los layouts son datos de interoperabilidad que hay que regenerar para 26.7.3 (§2.4) |
| IOSurfaces en VRAM | `NVVidMemory::allocPhysical` pide VRAM a NVRMFB, siempre mapeada por BAR1 | la ventana BAR1 se agota y rechaza un frame tras otro (#387 de la referencia) |
| zero-copy hacia el proceso | escape privada 0xE2 `SURF_VRAM` + `RM_DUP_OBJECT` en el proceso; 0xE3 `SURF_DIRTY` | funciona **[DF, Stage 145: 147→193 FPS]**, pero es un ABI privado del NVRM de la referencia |
| sincronización | stamps escritos por la CPU (`nvAccelWriteStamp`); surface fence en NVRM (selector 12) que sondea el canal del productor | sondeo; NVRM avisa cuando "renuncia" a un escritor |
| procesos con sandbox | tipos de user client `0x4E56xxxx` ("NV") en el acelerador que llevan a clientes RM, colgados de "carriers" | el acelerador "se duerme" con ~1019 hijos (medido por el fork) |
| presentación | display pipe (`performTransaction`) con flip a la superficie o copia al framebuffer, detrás del boot-arg K3 | depende de NVRMFB/NVKMS de la referencia |
| macOS 26 | 27 métodos de la familia pasaron a privados y 7 cambiaron de tipo; la referencia rellena esas ranuras saltando por la vtable exportada de la clase base | el layout de las vtables no cambió entre 15 y 26.7.1 (comprobado por la referencia con el KDK 26.7.1) |

NVGAccelerator (NVGA) cumple el mismo contrato con macOS, sin el NVRM de la referencia y sin ABI privados: se apoya en **NVGRM** (RM oficial 620.70.06) y en **NVGDisplay** (NVKMS oficial portado), y no toca WindowServer.

## 2. El contrato que macOS exige

### 2.1 Por qué hay que ser subclase de IOAcceleratorFamily2

Metal.framework (`MTLIOAccelDevice`, la clase de la que hereda el dispositivo del plugin), QuartzCore, IOSurface y WindowServer no hablan con el driver por una API propia: abren los **user clients de la familia de Apple** (`IOAccelSharedUserClient2`, `IOAccelDevice2`, la cola de comandos, `IOAccelDisplayPipeUserClient2`, la superficie heredada), que `IOGraphicsAccelerator2::newUserClient` crea **[C, referencia `re/IOGraphicsAccelerator2.h`]**. Reimplementar esos user clients sería reescribir una familia privada de Apple. **D-A1:** NVGA es subclase de `IOGraphicsAccelerator2` y deja a la familia todos sus user clients; solo añade tipos propios en su rango (§5).

### 2.2 Lo que la familia exige del fabricante

`IOGraphicsAccelerator2` tiene 84 virtuales propias (ranuras 268-351), de las que **17 son puras** y el fabricante debe implementar **[C, referencia]**:

| grupo | virtuales puras | qué decide NVGA |
|---|---|---|
| eventos | `getStampMemory`, `newEventMachine` | memoria de stamps del sistema y la máquina de eventos (§4.4) |
| dispositivo | `configureDevice`, `teardownDevice`, `populateAccelConfig`, `newDisplayMachine` | NVGRM ya posee la GPU; aquí no se toca el PCI. La configuración describe límites reales del RM |
| tareas GPU | `createUserGPUTask`, `createKernelGPUTask` | espacios de VA de la familia, sin uso por NVGMetal (D-A10) |
| contextos | `newGLContext`, `newCLContext`, `newSurface`, `new2DContext`, `newVideoContext` | objetos que existen pero rechazan el envío de comandos de la familia con `kIOReturnUnsupported`, contado y registrado (D-A10) |
| memoria | `newSysMemory`, `newVidMemory`, `newResource`, `newMemoryMap` | la residencia de las IOSurfaces (§4.2) |

Además hay fábricas con implementación por defecto que NVGA sobrescribe: `newDisplayPipe`/`createDisplayPipe(IOFramebuffer*, índice)` (presentación), `resourceTypeForIOSurface`, `newCommandQueue`, `newStatistics`, `newSharedUserClient`. Clases de la familia que NVGA subclasifica, igual que la referencia: `IOAccelResource2` (con `pageon`/`pageoff`), `IOAccelVidMemory` (`allocPhysical`/`deallocPhysical`), `IOAccelSysMemory`, `IOAccelMemoryMap`, `IOAccelTask`, `IOAccelEventMachineFast2` (`writeStamp`, barreras, progreso), `IOAccelLegacyDisplayMachine`, `IOAccelLegacyDisplayPipe` (`validateTransaction`, `isTransactionComplete`, `performTransaction`, `signalTransactionInterrupt`) y los contextos.

### 2.3 Propiedades del servicio

`IOClass` en la función de pantalla PCI de NVIDIA con `IOMatchCategory = IOAccelerator`; `MetalPluginName` y `MetalPluginClassName` (Metal.framework carga el bundle que nombran, en WindowServer también); `IOAccelRevision = 2`; `IOVARendererID`; `IOGLBundleName`; `PerformanceStatistics` (lo leen Monitor de Actividad, WindowServer y los juegos: utilización y VRAM); `IOAccelDisplayPipeCapabilities` solo cuando el display pipe hace flips de verdad **[C, referencia]**. Regla: NVGA publica solo valores medidos por el RM (nada inventado); lo que no tenga, no lo publica.

### 2.4 macOS 26 y los datos de interoperabilidad

Los layouts (tamaño de instancia de cada clase, orden de ranuras de la vtable, qué ranuras son puras) no están en ningún SDK. La referencia los reconstruyó del kernel collection y del KDK 26.7.1. **D-A2:** NVGA los regenera **por su cuenta** para cada build de macOS soportada desde el `BootKernelExtensions.kc` del Mac (lote A1, §8), usa los de la referencia solo como oráculo para comprobar, y guarda una tabla por build. El kext se niega a arrancar (probe falso, registrado) si la build de macOS no tiene tabla verificada: nunca se carga un layout supuesto.

Para las 27 ranuras que Tahoe hizo privadas, NVGA reenvía a la implementación de Apple a través de la vtable exportada de la clase base, que es lo que permite el enlazado de kexts de terceros sin nombrar un símbolo privado **[C, referencia]**. Hay que volver a comprobarlo en 26.7.3 (A1).

### 2.5 Procesos con sandbox

Una app con sandbox (y los procesos de WebKit) solo puede abrir user clients de servicios `IOAccelerator`, no de un `IOService` cualquiera **[C, referencia: por eso enruta los tipos "NV" por el acelerador]**. Las conexiones RMT de NVGRM tienen que llegar también por el acelerador (§5, `NVGA_UC_RMT_*`).

### 2.6 Medido en el Mac (lote A1, 2026-12-04, macOS 26.7.3 25G342, solo lectura)

Datos en `/mnt/project-files/nvga-a1.tgz` y `nvga-a1-skc.tgz.part-*`; tabla derivada en `kernel/accel/interop/iofam2-25G342.json`.

**Censo de user clients bajo NVAccel** (arranque UVM, con escritorio y apps abiertas) **[DF]**:

| clase | procesos | quién |
|---|---|---|
| `IOAccelDevice2` + `IOAccelSharedUserClient2` | 30 (34 de cada) | todo proceso que usa Metal: WindowServer, Finder, Safari, Firefox, Brave, Claude, Dock, VTDecoderXPCService, mediaanalysisd… |
| puente RM de la referencia (`IOAccelNVRMBridge`) | 30 (405 en total, sobre 32 portadores) | los mismos: ~13 conexiones RM por proceso |
| `IOAccelDisplayPipeUserClient2` | 1 | WindowServer |
| `NVSurface` (superficie heredada, `IOAccelLegacySurface`) | 1 (7 instancias) | WindowServer |
| `NV2DContext` (`IOAccel2DContext2`) | 1 | WindowServer |

Consecuencia: **WindowServer usa la superficie heredada y el contexto 2D**. D-A10 se corrige (§4.7).

**Tabla de interoperabilidad propia de 26.7.3** (`tools/iofam_contract.py`, desde los dos kernel collections del Mac; IOAcceleratorFamily2 487.4.4 vive en `SystemKernelExtensions.kc`, no en el de arranque) **[DC sobre datos del Mac]**:

| clase base | tamaño | ranuras | puras | privadas |
|---|---|---|---|---|
| IOGraphicsAccelerator2 | 0xdd8 | 350 | 17 | 3 |
| IOAccelResource2 | 0x180 | 79 | 7 | 6 |
| IOAccelVidMemory | 0x110 | 69 | 3 | 3 |
| IOAccelSysMemory | 0x198 | 66 | 0 | 3 |
| IOAccelMemoryMap | 0x118 | 57 | 3 | 2 |
| IOAccelTask | 0x258 | 51 | 0 | 0 |
| IOAccelEventMachineFast2 | 0xd30 | 95 | 4 | 1 |
| IOAccelLegacyDisplayMachine | 0x1f8 | 298 | 2 | 0 |
| IOAccelLegacyDisplayPipe | 0x380 | 318 | 0 | 0 |
| IOAccelLegacySurface | 0x13b0 | 334 | 7 | 2 |
| IOAccelGLContext2 / 2DContext2 / CLContext2 / VideoContext2 | 0x1238 / 0x1100 / 0x10e8 / 0x10e8 | 373 / 368 / 366 / 366 | 4 / 2 / 0 / 0 | 11 cada una |

- Los 24 tamaños que la referencia reconstruyó coinciden con los nuestros (0 diferencias): el oráculo confirma la herramienta, y la herramienta confirma que los layouts de la referencia valen para 25G342.
- Las 84 virtuales propias de `IOGraphicsAccelerator2` están en el mismo orden que en la referencia (ranuras 266-349 contando desde el destructor; la referencia cuenta las dos palabras de cabecera) y las 17 puras son las mismas.
- 30 métodos distintos ocupan ranuras **no exportadas** en esas 14 clases. Entre ellos `IOAccelResource2::pageon`/`pageoff`, `IOAccelLegacySurface::submitUpdate`/`submitCopyForward` y `IOGraphicsAccelerator2::getWorkLoop`: NVGA puede sobrescribirlos (su propia ranura), pero para llamar a la implementación de Apple tiene que saltar por la vtable exportada de la clase base.

**Pendiente:**
- **[P]** Si el RM limpia la VRAM al asignarla (decide si una IOSurface nueva necesita copia inicial; hoy se copia siempre).
- **[P]** Qué hace WindowServer exactamente con la superficie heredada y el contexto 2D (traza de la familia en el arranque USB, A3).

### 2.7 Línea base sin acelerador (primer arranque K1, 2026-12-04)

Con XnuNvgRM cargado y sin NVRM ni NVAccel de la referencia (este último está en el auxKC pero no se instancia porque su proveedor no arranca), no hay **ninguna** instancia de IOAccelerator. WindowServer abre entonces 7 IOHIDEventServiceUserClient, 3 RootDomainUserClient, 2 IOHIDParamUserClient, 2 AppleGPUWranglerClient y uno de cada: IOSurfaceRootUserClient, IOHIDUserClient, IOHIDEventSystemUserClient, IOGDiagnosticGTraceClient, IOFramebufferUserClient e **IOAccelerationUserClient** (el de IOGraphicsFamily, no el de IOAcceleratorFamily2). system_profiler: 1920x1080, VRAM 8 MB, sin Metal. Es la referencia contra la que A3–A6 miden qué añade NVGA.

## 3. Arquitectura: NVGA es el "nvidia-drm" de macOS

En Linux, NVIDIA separa tres módulos: `nvidia.ko` (RM), `nvidia-modeset.ko` (NVKMS: memoria de pantalla, superficies, flips, semáforos) y `nvidia-drm.ko`, que da a Linux lo que macOS pide a un IOAccelerator: buffers compartibles entre procesos (GEM/PRIME), fences y flips atómicos. `nvidia-drm` no habla con el hardware: consume la **KAPI de NVKMS** (`kernel-open/common/inc/nvkms-kapi.h`, 46 funciones) **[C, 620.70.06]**. NVGA ocupa exactamente ese lugar:

```
WindowServer, apps ─► Metal.framework ─► NVGMetal (plugin) ──┐   IOSurface.kext
        │                                                     │        │
        └──────── user clients de Apple ─► IOAcceleratorFamily2 ◄──────┘
                                              │ subclase
                                   NVGAccelerator.kext
                                   ├─ capa familia (C++): clases de la familia, tablas de interoperabilidad por build
                                   ├─ núcleo nvga (C, probado en host): superficies, exports, holds, coherencia, flips
                                   └─ backends
                                        ├─ NVGDisplay: NVKMS KAPI 620.70.06 sin cambios (memoria, flips, semáforos, vblank)
                                        ├─ NVGRM: operaciones RM de kernel + dueño de cada conexión RMT
                                        └─ NVGFramebuffer: los IOFramebuffer que reciben el display pipe
```

Principio de implementación: cada operación del user client propio de NVGA corresponde a un ioctl de `nvidia-drm` (`GEM_EXPORT_NVKMS_MEMORY`, `SEMSURF_FENCE_*`, `GEM_PRIME_FENCE_ATTACH`) y se ejecuta **en el hilo del proceso que llama**, como un ioctl de Linux. Así `nvkms_copyin` de la capa de NVGDisplay lee los parámetros privados de la KAPI (`NvKmsKapiPrivExportMemoryParams`, `NvKmsKapiPrivImportSemaphoreSurfaceParams`) de la memoria del proceso igual que en Linux, sin tocar el núcleo de NVKMS.

## 4. Diseño

### 4.1 Compartir la VRAM de una IOSurface (zero-copy)

**D-A3.** El camino principal es el de NVIDIA: **export de objeto RM a descriptor** (`NV0000_CTRL_CMD_OS_UNIX_EXPORT_OBJECT_TO_FD`, `ctrl0000unix.h`) **[C, 620.70.06]**:

1. El proceso convierte una conexión RMT de control suya en un descriptor vacío (la misma control con `FLAGS_EMPTY_FD`, `fd` = índice de la conexión), como hace la librería RMAPI de Linux.
2. Llama a `NVGA_SEL_SURF_EXPORT` con la IOSurface, el plano y ese índice. NVGA comprueba que la tarea tiene la superficie (búsqueda de IOSurface por tarea) y que el índice es suyo (NVGRM), pone la superficie en VRAM y asocia su objeto de memoria al descriptor con la misma control desde el cliente RM del kernel, que es lo que hace `ExportMemory` de la KAPI (`nvkms-kapi.c`) **[C]**.
3. El proceso importa como cualquier opaque fd: `VkImportMemoryFdInfoKHR(OPAQUE_FD)` → `IMPORT_OBJECT_FROM_FD`. vfd ya sabe hacer export/import entre conexiones propias **[DF, Stage 145, `test_import_fd`]**.

Ningún handle del cliente del kernel llega al proceso; el RM lleva la cuenta de referencias. **Compatibilidad:** `NVGA_SEL_SURF_GRANT`/`DIRTY` aceptan el registro de 40 bytes de las escapes 0xE2/0xE3 de la referencia (`nvg_surf_share` v2), con la semántica de concesión por política de compartición RM (`RS_SHARE_TYPE_CLIENT` + `RS_ACCESS_DUP_OBJECT`) y `RM_DUP_OBJECT` en el proceso. Es el camino ya validado y sirve mientras vfd migra; se retira cuando el export esté validado en el Mac.

### 4.2 Memoria

**D-A4.** La VRAM de cada IOSurface se asigna con `allocateMemory` de la KAPI (`useVideoMemory`, layout pitch, `noDisplayCaching` según uso, sin compresión) en el cliente RM de NVKMS, que es de kernel. **No se mapea en BAR1 de forma permanente**: solo se mapea (o se copia) mientras dure un lock de CPU. Esto elimina el agotamiento de BAR1 de la referencia. Presupuesto de VRAM para superficies configurable (`vram_budget`); al llegar al límite se desalojan solo superficies sin export, hold, lock de CPU ni scanout, copiándolas antes a sus páginas de sistema si la VRAM era la copia más nueva. Una superficie desalojada recibe otro nombre de bloque al volver: quien cite el antiguo recibe `NVGA_ST_MOVED`.

**D-A6.** Toda IOSurface compartida es **pitch-linear** en v1: es lo que entienden el scanout, el lock de CPU y el import con `VK_EXT_image_drm_format_modifier` `LINEAR` sin adivinar nada. Block-linear solo después de medir qué gana y con el modificador exacto (doc 05 §4).

### 4.3 Coherencia

| evento | copias válidas después | regla |
|---|---|---|
| IOSurface creada | sistema | sus páginas son el primer contenido |
| primer export/concesión/flip | VRAM + sistema | page-on (copia sistema → VRAM) |
| GPU escribió (`SURF_DIRTY`, o un hold que se retira) | VRAM | la copia de sistema queda vieja |
| lock de CPU | VRAM + sistema | page-off si hacía falta; `NVGA_ST_BUSY` mientras haya escritor |
| unlock tras escritura de CPU | VRAM + sistema | **page-on antes de soltar**: con exports vivos la VRAM es la copia de referencia |

**D-A5.** La VRAM es la copia de referencia en cuanto hay un export: un proceso que ya importó la memoria nunca lee un plano viejo. El page-off de v1 es por mapeo BAR1 de la superficie durante el lock (lento en lectura pero correcto); la copia con el copy engine desde un canal del cliente del kernel es la mejora siguiente **[P]**, como hizo la referencia.

### 4.4 Sincronización

**D-A7.** Los escritores declaran *write holds* (el R10 del contrato RMT): abren uno al grabar el primer comando que escribe el plano y lo arman con el valor que alcanzará su **semaphore surface** (`NV_SEMAPHORE_SURFACE`, clase 0x00da) cuando el trabajo termine. Según la auditoría de nvdriver, nuestras colas Vulkan ya usan semaphore surfaces 0x00da **[C, informe nvdriver §2]**. El kernel:

- obtiene el semáforo del proceso con `importSemaphoreSurface` de la KAPI, que lo duplica en un cliente de kernel ("Kernel clients are allowed to dup anything", `rs_client.c`) **[C]**;
- registra `registerSemaphoreSurfaceCallback` con el valor esperado: el aviso llega por interrupción, **sin sondeo** (el sondeo de `nvg_vfd_event_poll` puede añadir hasta 2 ms, auditoría §2 P1);
- al retirarse el hold escribe el stamp de la familia (`writeStamp` de la máquina de eventos), con lo que los caminos de espera de Apple (lock de IOSurface, `finish` de la familia, WindowServer) funcionan sin cambios.

Nadie espera para siempre: un hold abierto y nunca armado se abandona a los 2 s, uno armado que la GPU no alcanza a los 10 s; ambos se cuentan y se registran con el pid del escritor. Si muere el proceso, sus holds y exports se liberan (`nvga_task_gone`). Mientras no exista el callback, NVGA anuncia `NVGA_CAP_HOLDS_POLLED` en vez de `NVGA_CAP_HOLDS`: el modo nunca cambia en silencio.

### 4.5 Presentación

**D-A8.** Las transacciones del display pipe que manda WindowServer (`performTransaction`) se convierten en un flip de la VRAM de la IOSurface con `applyModeSetConfig` de la KAPI, a través de `nvgfb_flip` de NVGFramebuffer (§7). La KAPI oficial no deja que la capa espere sobre una semaphore surface cualquiera: el flip espera en hardware a un **semáforo de pantalla** del pool de NVKMS, que se señala cuando el semáforo 0x00da del escritor llega a su valor. Es el método de `nvidia-drm` y deja la CPU fuera del camino del frame (auditoría nvdriver §2 P8). Scanout directo desde VRAM, sin copia. Un flip en vuelo por cabeza; con vsync, cola FIFO; sin vsync, modo buzón (el frame más nuevo sustituye a los que esperan, contados como `replaced`). `registerVblankIntrCallback` completa la transacción y llama a `signalTransactionInterrupt`. Telemetría por cabeza: `submitted`, `flipped`, `completed`, `replaced`, espera por escritores y marcas de tiempo de commit, ready, flip y vblank (doc 05 §7). Hasta que NVGDisplay exista, NVGA **no** publica `IOAccelDisplayPipeCapabilities` y la familia sigue su camino por defecto: no se finge un flip.

### 4.6 Integración con NVGMetal y WindowServer

- `MetalPluginName` apunta al plugin que toque en cada fase de migración (doc 08): primero el de la referencia, NVGMetal cuando M6 lo permita. WindowServer carga el plugin que nombra el acelerador: **no se modifica WindowServer**.
- NVGMetal: el dispositivo hereda de `MTLIOAccelDevice` (único caso de herencia privada, doc 10). Para una textura sobre IOSurface usa `nvg_surface_import` → `NVGA_SEL_SURF_EXPORT` → import opaque fd; por cada command buffer que escribe una IOSurface abre y arma un hold con el semáforo de su cola; al terminar, release a `VK_QUEUE_FAMILY_EXTERNAL`.
- En WindowServer, el lector es NVGMetal también, con el mismo protocolo; los lectores que no son Metal (capturas por CPU, IOSurface lock) esperan por la familia, que ve los stamps.

### 4.7 Arranque, exclusión y recuperación

**D-A11.** NVGA solo hace match cuando el RM de esa sesión de arranque es NVGRM (`XnuNvgRM` publicado), nunca junto al NVRM de la referencia; boot-arg `nvga=0` lo desactiva; sin tabla de interoperabilidad verificada para la build, no arranca. El arranque normal (referencia) queda intacto como recuperación: NVGA solo existe en la configuración USB de K1. **Corrección (2026-12-04, hallazgo F1 de NVGFramebuffer):** OpenCore solo inyecta en el Boot KC y las librerías de NVGA (IOAcceleratorFamily2, IOGraphicsFamily, IOPCIFamily) están en el System KC, así que NVGA solo puede cargarse desde el KC auxiliar (/Library/Extensions), que ven todos los arranques. Por eso: sin dependencia de bundle hacia NVGRM ni NVGDisplay (XnuNvgRM se busca por nombre de clase en probe), y en el arranque normal el kext hace match pero su probe declina (sin `nvga=1`); el NVAccel de la referencia conserva la categoría IOAccelerator. Instalarlo en /Library/Extensions cambia el auxKC del sistema normal: necesita el visto bueno de Isaac antes de A3.

**D-A10 (corregida con el censo A1).** El trabajo de GPU de las apps va por Vulkan y RMT, nunca por los contextos de envío de la familia. Pero WindowServer abre siete superficies heredadas (`IOAccelLegacySurface`) y un contexto 2D, así que esos dos sí se implementan: la superficie heredada con sus operaciones de forma, lock, `submitUpdate` y `submitCopyForward` sobre el núcleo nvga (mismas reglas de coherencia y holds), y el contexto 2D con las copias que WindowServer pida, hechas por el copy engine. GL, CL y vídeo, que nadie abre, rechazan cualquier envío con `kIOReturnUnsupported`, contado y registrado. Qué pide exactamente WindowServer se traza en A3 antes de implementar nada a ciegas.

**D-A9.** Las conexiones RMT por el acelerador (`NVGA_UC_RMT_CTL/GPU`) usan los mismos selectores que `XnuNvgRMT` (0 caps, 1 escape, 2 índice, 3 eventos, 4 map, 5 unmap) sin traducir nada. Se cuelgan de objetos portadores, no del acelerador, por el límite de hijos que midió el fork **[P: volver a medirlo]**.

## 5. ABI y núcleo (fase A0, en este PR)

- `kernel/accel/include/nvga_abi.h`: tipos de user client (`0x4E47xxxx`), selectores, estados, registros con `_Static_assert` de tamaño. Incluye el registro compatible de 0xE2/0xE3.
- `kernel/accel/src/nvga_core.{h,c}`: núcleo en C sin cabeceras de Apple ni de NVIDIA y sin locks propios (lo serializa el lock de la familia). Todo lo que toca RM, GPU o pantalla pasa por `struct nvga_backend`: `vram_alloc/free`, `share`, `export_fd`, `client_of_task`, `fd_of_task`, `copy`, `sem_ref/read/unref`, `flip`.
- `kernel/accel/tools/kc_vtables.py` e `iofam_contract.py`: leen vtables, tamaños y exportación de símbolos de los kernel collections (sin desensamblar: tablas de símbolos, palabras de puntero con fixups en formato 11 y el inmediato del constructor de cada MetaClass). `interop/iofam2-25G342.json` es su salida para el Mac de Isaac.
- `kernel/accel/host/test_nvga_core.c` + `run_host.sh`: 99/99 comprobaciones con ASan y UBSan **[DC]**: concesiones y exports (dueño, tarea, tamaño, rango, límite, layout, falta de VRAM), coherencia (page-on/off, escritura de CPU), holds (armado con semáforo ajeno, valor alcanzado, abandono a 2 s y 10 s, cancelación, muerte del proceso), desalojo con presupuesto y renombrado de bloque, flips (FIFO, buzón, espera por escritor, rechazo de la pantalla, superficie borrada en cola). El backend de la prueba es un doble de prueba del RM y la pantalla que solo existe en el test.

## 6. Contexto de ejecución y locks

Contextos de la KAPI 620.70.06, leídos en el código oficial por el hilo NVGDisplay (PR #27) **[C]**:

| entrada | contexto | regla en NVGA |
|---|---|---|
| `exportMemory`, `importMemory`, `importSemaphoreSurface` y el camino de sincronización | hacen `nvkms_copyin` de sus parámetros privados desde la tarea del hilo que llama | se llaman **solo en el hilo del proceso** (método del user client), nunca desde un workloop ni un `thread_call`, donde la tarea es `kernel_task` |
| callback de vblank (`registerVblankIntrCallback`) | hilo de trabajo de NVKMS con `nvkms_lock` tomado | solo encola trabajo al workloop del acelerador |
| `eventCallback` | mismo hilo, sin `nvkms_lock` | solo encola |
| callback de semaphore surface (`registerSemaphoreSurfaceCallback`) | lo invoca el RM al notificar el evento (`NVOS10_EVENT_KERNEL_CALLBACK_EX`): en NVGRM, la mitad inferior de la interrupción en el workloop de la GPU, quizá con spinlocks del RM | atómico: sin bloquear, sin IOLock, sin KAPI; solo `thread_call_enter`/`IOEventSource`. El objeto del callback deja de existir al volver |
| cualquier otra función de la KAPI | duerme (`nvkms_pm_lock`, `nvkms_lock`, RM) | se puede llamar con un lock de NVGA tomado solo si ningún callback toma ese lock |

Regla de NVGA: las llamadas del user client y de la familia entran con el lock de la familia (`acceleratorDidLock`/`WillUnlock`), y el núcleo no tiene locks propios. Los callbacks nunca toman el lock de la familia: encolan al workloop del acelerador, y es ese workloop el que toma el lock y llama a `nvga_ready`/`nvga_present_vblank`. Así no hay bloqueo cruzado con `nvkms_lock`.

## 7. Lo que NVGA necesita de los otros hilos

| de | qué | por qué |
|---|---|---|
| NVGRM | exportar a otros kexts las operaciones RM de kernel, como `nvidia_get_rm_ops` en Linux. **Hecho (D-K24, `kernel/xnu/include/nvg_rm_ptrs.h`):** tabla `nvgRmPointers` pedida por `callPlatformFunction` al servicio XnuNvgRM (NVGA está en el auxKC y no enlaza contra él), ABI 1 | NVKMS y NVGA son clientes RM de kernel |
| NVGRM | `índice de conexión → tarea` y `cliente RM → tarea`. **Hecho (D-K24):** `client_owner`, `conn_owner` y `set_close_hook` (solo encola; llama a `nvga_task_gone` desde el workloop); falta el export/import por token (equivalente a 0x3d05/0x3d06), después de validar K1 | comprobar que el descriptor y el semáforo que nombra un proceso son suyos (en Linux lo da la tabla de fds del proceso) |
| NVGRM | crear conexiones RMT desde el acelerador (portadores) | procesos con sandbox (§2.5) |
| NVGDisplay | `nvKmsKapiGetFunctionsTable` accesible a otros kexts y un único `NvKmsKapiDevice` compartido con NVGFramebuffer | NVGA no abre su propia propiedad de modeset |
| NVGDisplay | `nvkms_copyin` desde la tarea que llama; callbacks de semáforo y vblank en un workloop | §3 y §6 |
| NVGFramebuffer | los `IOFramebuffer` y qué cabeza de NVKMS lleva cada uno | `createDisplayPipe(IOFramebuffer*, índice)` |
| NVGFramebuffer | **acordado 2026-12-04:** el único `NvKmsKapiDevice` es suyo (`nvgfb_kapi_device(gpu_id)`, `nvgfb_kapi_table()`, con callback de invalidación) y `nvgfb_flip(head, NvKmsKapiMemory*, ancho, alto, pitch, fourcc, layout, semaphore surface, índice, valor, done, ctx)`: un flip en vuelo por cabeza, layout explícito, `done` desde un workloop con la marca de vblank. El flip espera en hardware a un semáforo de pantalla (`tryInitDisplaySemaphore`/`signalDisplaySemaphore`, como `nvidia-drm-modeset.c`) que NVGFramebuffer señala desde `registerSemaphoreSurfaceCallback` sobre el 0x00da del escritor: ninguna espera de CPU en el camino del frame | §4.5 |
| NVGFramebuffer | **implementado en su PR #29** (`kernel/nvgfb/include/nvgfb_export.h`, bundle `com.theformidable.xnu-nvg.NVGFramebuffer`): formato como `NvKmsSurfaceMemoryFormat` y layout como `NvKmsSurfaceMemoryLayout` (solo pitch en v1); `nvgfb_flip` devuelve 0 o un `nvgfb_status` y, si no es 0, `done` no se llama; `nvgfb_set_invalidate(cb, ctx)` avisa en su workloop antes de cerrar el device; **`nvgfb_forget(mem)` antes de cada `freeMemory`**, que devuelve BUSY mientras la memoria está en pantalla; la superficie debe medir exactamente el modo activo (plano 1:1). En A2: NVGA mapea BGRA8/RGBA16F/RGB10A2 a ese enum, comprueba tamaño = modo antes de pedir el flip (si no coincide, la transacción va por el camino por defecto de la familia, contado), y `vram_free` reintenta en el workloop mientras `nvgfb_forget` diga BUSY | §4.5 |
| NVGMetal | holds por command buffer; import por `SURF_EXPORT`; `MTLIOAccelDevice` | §4.6 |
| xnu-nvg (vfd) | adaptador NVGA: descriptor vacío + `SURF_EXPORT` + import normal | §4.1 |

## 8. Fases y puertas

| fase | contenido | dónde | puerta de salida |
|---|---|---|---|
| **A0** | este diseño, ABI, núcleo y prueba de host | nube | 99/99 en host, CI verde |
| **A1** ✓ | censo de user clients, propiedades de NVAccel, imports de NVAccel, copia de los dos kernel collections de 26.7.3 | Mac, solo lectura, sin reinicio | hecho 2026-12-04: §2.6 y `interop/iofam2-25G342.json` |
| **A2** | (tabla de 26.7.3 ya hecha en A1) capa familia en C++ generada desde la tabla, con reenvío de las 30 ranuras privadas; el kext compila y enlaza con el SDK 26.5 con todos los indefinidos exportados. **Hecha** (`docs/historico/diseno/NVGA-A2-capa-familia.md`): 14 bases y 10 clases NVGA iguales ranura a ranura en el objeto, en la nube y con el SDK 26.5 en el Mac; 753 indefinidos, todos exportados por el kernel o la familia | nube + Mac (solo compilar) | 0 indefinidos privados |
| **A3** | arranque USB K1: NVGRM + NVGA cargados, sin el NVRM ni el NVAccel de la referencia. Offscreen: IOSurface en VRAM, export, import en Vulkan, lectura por CPU idéntica, 100 ciclos sin fugas | Mac, USB, por SSH | imagen idéntica a la referencia de CPU, contadores a cero |
| **A4** | holds con callback de semáforo; esperas de la familia; muerte de procesos a mitad de frame | Mac, USB | cero frames leídos a medias (oráculo de MetalTest) |
| **A5** | display pipe con flips de NVGDisplay en una pantalla de la RTX 5050 | Mac, USB, pantalla física | imagen en pantalla, vblank, sin tearing |
| **A6** | WindowServer acelerado con NVGMetal: escritorio, ventana de MetalTest, juegos | Mac, USB | criterios del doc 05 §8 y del grupo B |

A3 a A6 se agrupan con las ventanas de K1 de NVGRM para reiniciar lo menos posible.

**A3a (2026-12-04).** Antes de instalar nada en el auxKC, el lado RM de NVGA se prueba con NVGAControl.kext: solo KPI
del kernel e IOPCIFamily, proveedor XnuNvgRM, inyectado por OpenCore desde el stick K1 y con `nvga=1`. `nvga_ctl selftest`
prueba en la tarjeta la VRAM de NVGA, el page-on/off por BAR1, la concesión con la propiedad de NVGRM, el DUP del
proceso y el revoke. Detalle en `docs/historico/diseno/NVGA-A3-rm.md`. El resto de la fila A3 (IOSurface, export, Vulkan) sigue necesitando
NVGAccelerator en el auxKC y el visto bueno de Isaac.

## 9. Riesgos

1. **Layouts de la familia**: un tamaño de instancia o una ranura equivocados corrompen memoria del kernel. Mitigación: tablas regeneradas por build, comparadas con el oráculo de la referencia, y negativa a arrancar sin tabla.
2. **Cambios de la familia en actualizaciones de macOS**: cada build nueva necesita su tabla (A1 automatizado).
3. **Propiedad de la pantalla**: NVGFramebuffer y NVGA deben compartir un único dispositivo KAPI; dos dueños de modeset se pisan.
4. **El ICD y el export a descriptor**: el import de un descriptor exportado desde otro cliente (el del kernel) no está probado todavía en el Mac **[P, A3]**; el camino de concesión validado queda como respaldo.
5. **Copias de page-off por BAR1**: lentas en lectura; aceptables para capturas, no para vídeo de alta tasa. El copy engine es la mejora prevista. **Dato del primer arranque K1 (2026-12-04):** la 5050 de Isaac (10de:2d83, ASUS 1043:8a3f, Gen3 x8) expone un BAR1 de **64 MiB** con ReBAR sin redimensionar: una superficie 4K BGRA8 (~32 MiB) apenas cabe y dos no, así que el page-on/off por BAR1 se hace por trozos con mapeos temporales, nunca un mapeo permanente de la superficie entera.
6. **Tipos de retorno no registrados en el mangling** (A2): la capa generada declara `uint64_t` donde no conoce el tipo; exacto en x86_64 para enteros, punteros, bool y void, no para float ni struct por valor. Mitigación: antes de implementar cada ranura se comprueba cómo usa el retorno quien la llama (`docs/historico/diseno/NVGA-A2-capa-familia.md` §6).
7. **Raíces del SDK frente al KC** (A2): una ranura reservada que el SDK nombre distinto; la sonda en modo SDK lo detecta al comparar nombres exactos.
