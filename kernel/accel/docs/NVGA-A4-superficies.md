# NVGA-A4. Superficies y memoria reales sobre el RM

Estado: diseño (2026-12-04). Nada implementado todavía, salvo `nvga-selectors` (§2.1 de `NVGA-A3m-metal.md`, PR #42). Por
decisión de Isaac (22:50Z), la prueba física de A4 se hace con NVGMetal desde F2, no con el plugin del fork. Hasta entonces
se valida en la nube y con `nvga_ctl` sobre la tarjeta, sin Metal.

## 1. Qué hay ya y qué falta

Ya existe y está validado en la tarjeta (A3a, 11.º K1, `nvga_ctl selftest` 40/200 MiB):

- `rm/nvga_rm.c`: cliente RM propio de NVGA sobre NVGRM. Reserva VRAM `NV01_MEMORY_LOCAL_USER` pitch, sin scanout ni
  caché. Hace la concesión zero-copy (`NV04_SHARE`, solo `DUP_OBJECT`, para el cliente RM del proceso, con propiedad
  comprobada por NVGRM) y page-on/page-off por mapeos BAR1 temporales de 16 MiB como máximo. Con `xnvgbar1` el BAR1 es
  de 8 GiB, pero se mantiene el mapeo por trozos (D-A4).
- `src/nvga_core.c`: planos, concesiones, export a descriptor, dirty, holds, lock de CPU, desalojo y presentación.
  Probado en la nube (99/99) contra un doble del backend.
- `include/nvga_abi.h`: el user client propio de NVGA (`NVGA_UC_CONTROL`, tipos `0x4E47xxxx`) con `SURF_GRANT`,
  `SURF_DIRTY`, `HOLD`, `SURF_STATE` y `SURF_EXPORT`.

Lo que falta es el pegamento de IOKit, que es A4:

1. **El user client de NVGA en el acelerador.** `NVGAccelerator::newUserClient` ya pasa por NVGA (A4, contador). Para
   los tipos `0x4E47xxxx` creará el user client de NVGA en lugar de pasarlo a la familia. Las apps con sandbox solo
   pueden abrir clientes de un IOAccelerator, por eso va aquí y no en NVGAControl (NVGA-0 §2.5).
2. **IOSurface → plano.** Busca la superficie por ID (`IOSurfaceRoot::lookupSurface(id, task)`, que también comprueba que
   la tarea la tiene), lee sus propiedades (ancho, alto, bytes por fila, formato, planos, modo de caché) y su
   `IOMemoryDescriptor`, y la registra en el núcleo (`nvga_plane_add`).
3. **Backend `page` del núcleo sobre el descriptor de la IOSurface:** page-on y page-off con `nvga_rm` (trozos BAR1),
   prepare/complete del descriptor de la superficie y copia por trozos de su memoria.
4. **La familia.** `NVGAVidMemory::allocPhysical/deallocPhysical` y `NVGAResource::pageon/pageoff` sobre el mismo plano
   del núcleo, para que un recurso de la familia y una concesión de NVGA sobre la misma IOSurface sean la misma VRAM
   (§3).

## 2. Qué hace la familia con la VRAM (25G342, leído del KC)

- `IOAccelVidMemory` guarda la longitud en `+0x40` y la "dirección física" en `+0xc8`. `getPhysicalSegment(off, *len)`
  devuelve `[+0xc8] + off` con `*len = [+0x40]`. `withPhysicalAddress(accel, phys, len)` crea un VidMemory ya respaldado
  (`+0xc8 = phys`, bits `0xa` en `+0xc`). `wire()` llama a `allocPhysical` (ranura 61), pone el bit `0x2` en `+0xc` y
  avisa a `vidmem_wired`.
- El fork ponía en `+0xc8` la dirección física BAR1 de una ventana permanente. D-A4 lo prohíbe: aquí no hay ventana
  permanente.
- **Quién usa esa dirección** (análisis estático del KC de 25G342, 2026-12-04):
  - **Acceso de CPU a la VRAM:** la familia nunca mapea `+0xc8`. Su page-off por CPU (`IOAccelResource2::pageoffWithCPU`
    → `lock_vidmem`) pide el descriptor a `getApertureMemoryDescriptor` del recurso (ranura 65), y la apertura se monta
    con `addToAperture` (63). Las dos ranuras son puras y son de NVGA. En A3m rechazan (NULL/false), y `lock_vidmem` falla
    limpio. Con D-A4 siguen sin dar una ventana permanente: el acceso de CPU va por `pageoff`/`pageon` de NVGA (§3).
  - **Espacio de usuario:** `IOAccelSharedUserClient2::get_resource_offset` devuelve `getPhysicalOffset` del recurso, que
    es `getPhysicalSegment` de su memoria. Es solo un número para el proceso. NVGA pondrá el offset de la VRAM en el RM, o
    0, nunca una dirección de CPU.
  - **GPU:** las direcciones de GPU de la familia (`IOAccelMemoryMap`, `IOAccelTask::allocate`) se hacen efectivas en
    `NVGAMemoryMap::commitIntoGPUPageTable`, que es de NVGA y en A4 sigue rechazando: el trabajo de GPU no pasa por la
    familia (D-A10).
  - **Estadística y registro:** `logAllVidMemory`, `createAllocationList` y `IOAccelMemoryInfoUserClient` solo leen.
  Conclusión: `allocPhysical` puede respaldar el VidMemory con VRAM del RM sin ventana BAR1 y con el offset de la VRAM en
  `+0xc8`, sin que ningún camino de la familia lo trate como memoria de CPU.

## 3. Una superficie, una VRAM

Hay dos caminos por los que una IOSurface puede acabar en VRAM:

1. **NVGA (`SURF_GRANT` / `SURF_EXPORT`).** NVGMetal pide la VRAM del plano y la importa en Vulkan: con DUP en su
   cliente RM, o con el descriptor exportado (`VkImportMemoryFdInfoKHR`, NVGA-D3). Es zero-copy y el núcleo lleva la
   coherencia: la VRAM es la copia de referencia en cuanto hay una concesión (D-A5). `DIRTY` marca escrituras de GPU
   terminadas y los holds esperan las que están en vuelo.
2. **La familia (`IOAccelResource2` sobre IOSurface).** Cuando un proceso usa la IOSurface por los user clients de la
   familia (WindowServer con la superficie heredada; `MTLIOAccelDevice` al crear una textura sobre IOSurface), la
   familia crea su recurso, puede pedir VRAM (`wire` → `allocPhysical`) y llama a `pageon`/`pageoff` en los locks de
   CPU.

Regla: **el plano del núcleo es el único dueño de la VRAM de una IOSurface.** `allocPhysical` de un recurso de IOSurface
toma la VRAM del plano (la reserva si no la hay) y `deallocPhysical` solo la suelta del recurso. La VRAM se libera
cuando el plano deja de tener concesiones, holds y recursos. `pageoff` es `nvga_cpu_lock` (espera holds, copia si la
VRAM es más nueva) y `pageon` lo deshace. Así un lock de CPU que llega por la familia ve lo que NVGMetal escribió, y lo
que escribe la CPU llega a NVGMetal. Es lo que el fork resolvió con sus VRAM "aparcadas": sin eso, el plugin dibujaba
en una VRAM que la familia ya había soltado y salían marcos negros.

Sin recurso de la familia, nadie avisaría a NVGA de un lock de CPU de la IOSurface. NVGMetal **no** crea recursos de la
familia: sus texturas sobre IOSurface (también los drawables de CAMetalLayer) importan la VRAM solo por NVGA, con
`SURF_EXPORT` como ruta principal (hilo del escritorio, 2026-12-04 23:05Z). Por eso NVGA se registra él mismo como
caché de dispositivo de la IOSurface, por el camino de la propia familia (25G342, leído del KC):

- `IOGraphicsAccelerator2::deviceCacheForIOSurface(IOSurface*, plane)` (exportado, no virtual) llama a
  `IOSurface::deviceCacheForAccelerator(surface, id del acelerador, plane)`. Si la caché aún no tiene recurso, crea uno
  con `IOAccelResource2::newResourceWithIOSurfaceDeviceCache` (que pasa por `resourceTypeForIOSurface` y
  `createResource`, y por tanto por `newResource` de NVGA: un `NVGAResource`) y le pone `deviceCacheControl` como función
  de control.
- Desde ese momento IOSurface llama a la familia en los locks de CPU, y la familia a `NVGAResource::pageoff/pageon`. Si
  un cliente de la familia ya había creado el recurso (WindowServer), se reutiliza la misma caché: hay uno por
  acelerador y plano.

`SURF_EXPORT` y `SURF_GRANT` llaman a `deviceCacheForIOSurface` en el kernel antes de dar la VRAM. NVGA lo declara con
una etiqueta de ensamblador sobre el símbolo exportado (`__ZN22IOGraphicsAccelerator223deviceCacheForIOSurfaceEP9IOSurfacej`),
que `check_kpi.py` acepta como clase de la familia.

**Holds de NVGMetal.** La ABI de hold cita un `NV_SEMAPHORE_SURFACE` (0xda) por cliente RM, objeto e índice, pero
NVGMetal no conoce esos handles: los crea el ICD dentro de su timeline `VkSemaphore`. Propuesta acordada con el hilo
del escritorio: NVGMetal exporta el timeline (`VK_EXTERNAL_SEMAPHORE_HANDLE_TYPE_OPAQUE_FD`) a una de sus conexiones RMT
y arma el hold con `NVGA_HOLD_ARM_FD` (índice de la conexión y valor). El kernel lo importa en su cliente
(`NV0000_CTRL_CMD_OS_UNIX_IMPORT_OBJECT_FROM_FD`) y solo lo acepta si es un semaphore surface. Si no lo es, responde
`NVGA_ST_UNSUPPORTED`. **Qué objeto exporta el ICD para un timeline está sin medir:** se mide en el primer K1 con
NVGMetal.

## 4. Prueba sin Metal (`nvga_ctl surf`)

Lo que se puede validar en la tarjeta antes de NVGMetal, con `nvga_ctl` como root y sin WindowServer de por medio:

1. `IOSurfaceCreate` de 1920×1080 BGRA (y una de 4K), rellena con un patrón por la CPU.
2. Abrir `NVGA_UC_CONTROL` en NVGAccelerator. `CAPS` tiene que anunciar solo lo que esté validado.
3. Su propio cliente RM por su conexión RMT (como en `selftest`) y `SURF_GRANT` con ese cliente: la VRAM se reserva y se
   hace page-on desde la IOSurface. DUP, mapeo BAR1 por RMT y comparación con el patrón.
4. Escribir otro patrón en la VRAM por el mapeo, `DIRTY`, y comprobar con `SURF_STATE` que la VRAM es la copia nueva.
5. Revocar, cerrar el cliente y liberar la IOSurface: la VRAM se libera y `NVGAControlUserClient`, el cliente de NVGA y
   los planos vuelven a cero.

6. `IOSurfaceLock` de lectura en `nvga_ctl` tras el paso 4: tiene que ver el segundo patrón (page-off por la caché de
   dispositivo de §3), y tras escribir con la CPU y desbloquear, un nuevo mapeo de la VRAM tiene que ver lo escrito.

## 5. Orden de trabajo

1. ~~Análisis de `+0xc8` y `getPhysicalSegment` en el KC~~ (§2, hecho).
2. User client de NVGA en el acelerador, lookup de IOSurface y backend `page`, con pruebas de host del pegamento que no
   depende de IOKit.
3. `nvga_ctl surf` (§4).
4. `NVGAResource`/`NVGAVidMemory` sobre el plano y registro como caché de dispositivo (§2, §3).
5. Holds (PR #34) sobre el mismo user client, con `NVGA_HOLD_ARM_FD`.
