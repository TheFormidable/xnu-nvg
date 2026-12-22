# NVGA-A4. Superficies y memoria reales sobre el RM

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../../README.md) y lo que falta en [PENDIENTES](../../../docs/PENDIENTES.md).

Estado (2026-12-04): incremento 1 escrito, comprobado en la nube (§6) y compilado en el Mac (c469688), sin probar en la
tarjeta. Incremento 2a (holds, `NVGA_HOLD_ARM_FD`, `nvga_ctl hold`) escrito y comprobado en la nube (§8). `nvga-selectors` está en
el PR #42 (§2.1 de `NVGA-A3m-metal.md`). Por decisión de Isaac (22:50Z), la prueba física de A4 con Metal se hace con
NVGMetal desde F2, no con el plugin de la referencia. Hasta entonces se valida en la nube y con `nvga_ctl surf` sobre la tarjeta,
sin Metal.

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

Lo que faltaba es el pegamento de IOKit, que es A4 (los puntos 1 a 3 son el incremento 1, §6):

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
- La referencia ponía en `+0xc8` la dirección física BAR1 de una ventana permanente. D-A4 lo prohíbe: aquí no hay ventana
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
que escribe la CPU llega a NVGMetal. Es lo que la referencia resolvió con sus VRAM "aparcadas": sin eso, el plugin dibujaba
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

Lo que se puede validar en la tarjeta antes de NVGMetal, con `nvga_ctl surf` (arranque K1 con `nvga=1 nvgaccel=1`; no
necesita NVGAControl ni WindowServer de por medio). Para una IOSurface de 1920×1080 BGRA y otra de 3840×2160:

1. `IOSurfaceCreate`, rellena con el patrón A por la CPU. Abrir `NVGA_UC_CONTROL` en NVGAccelerator: `CAPS` no anuncia
   nada (caps 0) hasta que esto pase en la tarjeta. Cliente RM y device propios por RMT (`CARD_INFO` y
   `ATTACH_GPUS_TO_FD`, como `k1ladder` L1–L2).
2. `SURF_STATE` antes de conceder: el plano no está registrado (`NO_SURFACE`). Rechazos: concesión a un cliente RM que no
   es del proceso (`NOT_OWNER`) y de una superficie que el proceso no tiene (`NO_SURFACE`).
3. `SURF_GRANT`: VRAM reservada y page-on desde la IOSurface. DUP, mapeo BAR1 (`MAP_MEMORY` y mapa RMT, como `k1ladder`
   L4) y comparación con el patrón A.
4. Patrón B escrito por ese mapeo, `SURF_DIRTY`, y `SURF_STATE` dice que la VRAM es la única copia nueva.
5. `SURF_EXPORT` a una conexión RMT de control nueva y vacía, e `IMPORT_OBJECT_FROM_FD` en el cliente del proceso (lo que
   hará NVGMetal con `VkImportMemoryFdInfoKHR`). Lo importado, mapeado, tiene el patrón B.
6. Cerrar la conexión de NVGA: NVGA revoca las concesiones de la tarea, hace page-off del plano (su VRAM es la copia
   nueva) y libera la VRAM. `IOSurfaceLock` de lectura ve el patrón B, y un DUP nuevo de la memoria de NVGA se rechaza.

Incremento 2: `IOSurfaceLock` mientras hay concesión (page-off por la caché de dispositivo de §3), y tras escribir con la
CPU y desbloquear, un mapeo nuevo de la VRAM ve lo escrito.

## 5. Orden de trabajo

1. ~~Análisis de `+0xc8` y `getPhysicalSegment` en el KC~~ (§2, hecho).
2. ~~User client de NVGA en el acelerador, lookup de IOSurface y backend `page`~~ (incremento 1, §6). El pegamento que
   queda fuera del núcleo es IOKit puro; el núcleo sigue con sus 99 pruebas de host.
3. ~~`nvga_ctl surf` (§4)~~ (escrito; falta pasarlo en la tarjeta).
4. `NVGAResource`/`NVGAVidMemory` sobre el plano y registro como caché de dispositivo (§2, §3).
5. ~~Holds (PR #34) sobre el mismo user client, con `NVGA_HOLD_ARM_FD`~~ (incremento 2a, §8; falta `nvga_ctl hold` en
   la tarjeta).

## 6. Incremento 1 (`kext/nvga_surf.cpp`)

- **User client.** `NVGAccelerator::newUserClient` crea `NVGAUserClient` para `NVGA_UC_CONTROL` y no pasa los tipos
  `0x4E47xxxx` a la familia (los RMT por el acelerador aún no: `kIOReturnUnsupported`). Sirve `CAPS`, `SURF_GRANT`,
  `SURF_DIRTY`, `SURF_EXPORT` y `SURF_STATE`; `HOLD` y `PRESENT_STATS` responden `kIOReturnUnsupported` hasta el
  incremento 2 y A5. Cada apertura y cada llamada se cuentan en `nvga-selectors` (tipo `NVGA`, y `open type 0x4e47xxxx`).
- **RM.** El cliente RM propio de NVGA se abre en la primera llamada (como `NVGAControl::openRM`, validado en el 11.º K1),
  no en `start()`. `nvga-rm` y `nvga-rm-open-status` lo publican en ioreg.
- **Export.** `be_export_fd` de `rm/nvga_rm.c` hace lo que `ExportMemory` de NVKMS KAPI: `NV0000_CTRL_CMD_OS_UNIX_EXPORT_OBJECT_TO_FD`
  desde el cliente de NVGA a la conexión de control del proceso. NVGRM ya resuelve el índice de conexión
  (`nv_get_file_private`) y libera el export al cerrarla (`rm_cleanup_file_private`), así que no hacía falta nada más en
  NVGRM. El RM rechaza `EMPTY_FD` en el kernel: "vacía" es una conexión de control recién abierta.
- **Superficie → plano.** `IOSurfaceRoot::lookupSurface(id, tarea)` (la tarea tiene que tener la superficie). El plano se
  describe con los getters de IOSurface (anchos de retorno leídos en el KC) y su lado de sistema es un
  `IOSubMemoryDescriptor` del descriptor de la superficie, preparado solo durante cada copia.
- **Lock.** Todo el núcleo va bajo el lock de la familia (`+0x88`, como lo toma la propia familia y la referencia), que es el que
  tendrá la familia al llamar a `NVGAResource` en el incremento 2: un solo lock y un solo orden.
- **Vida del plano en el incremento 1.** NVGA retiene la IOSurface mientras el plano está registrado. El plano se suelta
  (con page-off antes si la VRAM es la copia nueva; si el page-off falla, se queda) cuando no le quedan concesiones,
  holds, locks de CPU ni scan-out: tras una concesión rechazada y al cerrarse la conexión de NVGA de una tarea. Una tarea
  con dos conexiones de NVGA pierde las concesiones de ambas al cerrar la primera. En el incremento 2 la vida del plano
  pasa a la IOSurface (NVGA como su caché de dispositivo, §3).
- **Comprobado en la nube:** compila contra las cabeceras del kernel; solo símbolos KPI públicos o de IOAcceleratorFamily2
  e IOSurface (`check_kpi.py`, que ahora acepta `IOSurface` e `IOSurfaceRoot`; `Info.plist` enlaza
  `com.apple.iokit.IOSurface`); vtables de la familia sin cambios (`host_check.sh`); núcleo 99/99 y `nvga-selectors` bajo
  ASan/UBSan y TSan. Falta: compilación en el Mac y `nvga_ctl surf` en la tarjeta.

## 7. Incremento 2: lo que dice el KC (25G342, leído 2026-12-04)

**Caché de dispositivo (`IOSurfaceDeviceCache`, kext IOSurface).** `init` guarda la IOSurface (retenida) en `+0x10`, el
acelerador en `+0x18`, el recurso de la familia en `+0x20` (lo pone `setControlFunc`), el índice del acelerador
(`accel+0x178`) en `+0x48` y el plano en `+0x54`. `IOSurface::deviceCacheForAccelerator(surface, accel, índice, plano)`
busca por acelerador y plano y devuelve la caché retenida. `IOGraphicsAccelerator2::deviceCacheForIOSurface` la devuelve
retenida, crea el recurso si `+0x20` está vacío y le pone `deviceCacheControl` como función de control.

**El recurso** (`IOAccelResource2::newResourceWithIOSurfaceDeviceCache`): tipo `resourceTypeForIOSurface` (288) en `+0x14`
(`0xc0` para una superficie), memoria de sistema de la familia sobre el descriptor de la IOSurface en `+0x80`, su
longitud en `+0xd0`, la caché en `+0xe0`. Para el tipo `0xc0` llama a la ranura 62 de NVGA,
`calculateIOSurfaceDeviceCacheVRAMBytes(&+0xc8, &+0xb8)`, con `+0xe0` ya puesto: ahí NVGA sabe qué superficie y qué plano
es el recurso (`cache+0x10`, `cache+0x54`).

**`deviceCacheControl(cache, op, a, b)`**, bajo el lock de la familia:

| op | qué hace |
|---|---|
| 0 | lock de CPU: si `requirePageoff()` y `acceleratorWaitEnabled()`, `pageoffIfNeeded(0x3f, ~0)` (ranura 76) |
| 2 | ranura 78 del recurso y aviso a `accel+0x380` |
| 3 | espera: `requirePageoff()` y `acceleratorWaitEnabled()` |
| 4 | la caché se va: page-off si hace falta, ranura 78, `+0xe0 = 0` y `release` del recurso |
| 5 | limpia un registro de `+0x30` del recurso |
| 6, 7, 8 | `unpurge`, `setPurgeableIOSurface`, `testIOSurfacePurgeable` |
| 9 | valla de `IOSurfaceSharedEvent` en la máquina de vallas |

**`requirePageoff()`** no es virtual. Lee las palabras de validez de la familia: puntero en `+0x30`, cuenta en `+0xac`;
`w[i]` = la memoria de sistema está al día, `w[i+6]` = la VRAM. Con el bit 14 de `+0xc` basta con que haya algo en VRAM;
si no, hace falta un bit de VRAM que no esté en sistema. Es el mismo registro que la referencia llama "validity words"
(`nvAccelSurfDirty`: `w[6] |= bit; w[0] &= ~bit`; tras su page-off, `w[0] |= 1`).

**Plan del incremento 2:**

1. Ranura 62 (`calculateIOSurfaceDeviceCacheVRAMBytes`): anotar en el `NVGAResource` la superficie y el plano, y
   responder con el tamaño del plano (lo que reservaría NVGA), sin reservar nada.
2. `SURF_GRANT`/`SURF_EXPORT` llaman a `deviceCacheForIOSurface` antes de dar la VRAM. El plano del núcleo pasa a vivir
   con el recurso (`NVGAResource::free` lo quita, con page-off si hace falta) y deja de retener la IOSurface.
3. `SURF_DIRTY` marca también las palabras de validez del recurso (`w[6] |= 1; w[0] &= ~1`), para que `requirePageoff`
   devuelva verdadero y el lock de CPU llegue a NVGA.
4. `pageoff` (ranuras 56 y 57) de un `NVGAResource` con plano de NVGA: `nvga_cpu_lock` (espera holds y copia por BAR1;
   más adelante por copy engine, D-A12), `w[0] |= 1` y `*out = true`. Sin plano de NVGA, la familia como hasta ahora.
   `pageon` (54 y 55) deshace el lock y sube lo que escribió la CPU (`nvga_cpu_unlock`).
5. `NVGA_HOLD_ARM_FD` sobre el mismo user client, y los holds esperados en el `pageoff` del paso 4.

**`pageoffIfNeeded(mask, bits)`** (ranura 76) solo sigue si el recurso tiene memoria de vídeo de la familia en `+0x88`
(si no, lo registra y vuelve) y su estado (`+0xc & 6`) no es 4. Si hace falta, crea la memoria de sistema de `+0x80`.
Busca una palabra `i` del `mask` con `w[i+6] & ~w[i] & bits` y, para una superficie, comprueba antes el estado
purgable del descriptor de la IOSurface. Por tanto el `NVGAResource` de una superficie de NVGA necesita su `NVGAVidMemory`
en `+0x88` (lo crea la familia con `newVidMemory`) aunque la VRAM real sea la del plano del núcleo. Eso encaja con §3:
`allocPhysical` toma la VRAM del plano.

Lo que hay que medir antes de fiarse: si la familia llama a `pageon` tras cada `pageoff` de un lock de CPU (o solo cuando
la GPU vuelve a usar el recurso), y qué hace la ranura 78. Se puede ver sin Metal con `nvga_ctl surf` ampliado
(`IOSurfaceLock` con una concesión viva) y los contadores de `nvga-slots`.

## 8. Incremento 2a: holds y `NVGA_HOLD_ARM_FD`

- **ABI 1.1.** `NVGA_HOLD_ARM_FD = 4` en `nvga_hold_req`: `sem_client` es el índice de la conexión RMT del llamante a la
  que exportó su timeline, `sem_object` tiene que ser 0, `sem_index` y `value` como en `NVGA_HOLD_ARM`. El núcleo
  comprueba que la conexión sea de la tarea (`fd_of_task`, lo mismo que `SURF_EXPORT`) antes de llamar al backend.
- **RM.** `be_sem_ref_fd` importa el objeto con `NV0000_CTRL_CMD_OS_UNIX_IMPORT_OBJECT_FROM_FD` en el cliente de NVGA, bajo
  su subdevice (el padre de un semaphore surface), y pregunta su clase con `NV0000_CTRL_CMD_CLIENT_GET_HANDLE_INFO`
  (`INDEX_CLASSID`). Si no es `NV_SEMAPHORE_SURFACE` (0xda) lo libera, escribe la clase en el log de NVGA y responde
  `NVGA_ST_UNSUPPORTED`. Si lo es, sigue el mismo camino que `NVGA_HOLD_ARM` (`REF_MEMORY` y mapeo de la página del
  índice), compartido en `sem_attach`. Así el primer K1 con NVGMetal dirá qué exporta el ICD para un timeline aunque no
  sea un semaphore surface.
- **Kext.** El user client sirve `NVGA_SEL_HOLD` (abrir, armar por handles o desde un fd, cancelar) bajo el lock de la
  familia; el escritor se registra por pid. El barrido de planos ya no mira solo si hay holds: llama a `nvga_ready`, que
  retira los que llegaron a su valor y abandona los caducados, y solo entonces suelta el plano. `CAPS` sigue sin anunciar
  nada.
- **Prueba sin Metal: `nvga_ctl hold`.** Un semaphore surface del propio proceso (memoria de sistema cacheada de 4 KiB:
  el RM solo acepta memoria PCI, `sem_surf.c`) cuyos valores se ponen desde la CPU con
  `NV_SEMAPHORE_SURFACE_CTRL_CMD_SET_VALUE`. Pasos: `HOLD OPEN` (no ready); `ARM` con los handles del proceso (valor 5):
  con 4 sigue armado, con 5 ready y retirado; `ARM_FD` desde una conexión con el semaphore surface exportado (valor 7);
  `ARM_FD` desde una conexión con la memoria exportada (rechazado, el hold sigue abierto); `CANCEL` (ready). Necesita lo
  mismo que `surf` (NVGAccelerator con este incremento en la auxKC) y no usa sudo.
- **Comprobado en la nube:** núcleo 109/109 y backend RM 86/86 (con el doble del RM que comprueba los parámetros exactos de
  la exportación y la importación, el rechazo de una clase ajena y que el hueco queda libre), kext compilado contra las
  cabeceras del kernel, `host_check.sh` PASS, `nvga_ctl` sin errores de sintaxis con stubs de los frameworks.
- **Sin medir:** qué objeto exporta el ICD para un timeline `VkSemaphore` y si su semáforo es el índice 0 del surface.

## 9. Incremento 2b: NVGA como caché de dispositivo de la IOSurface (paquete 1)

Rama `claude/nvga-cache` sobre `claude/nvga-a4-referencia-reuse`. Código: `kext/nvga_cache.cpp` (ranuras de `NVGAResource` y
`NVGAVidMemory`, y 266/267 de `NVGAccelerator`), `kext/nvga_cache.h`, `kext/nvga_lock_owner.h`, `kext/nvga_cache_model.h`,
`kext/nvga_surf.cpp` (grant, export y dirty por la caché), núcleo `nvga_cpu_pageoff`/`nvga_plane_vram`,
`control/nvga_ctl_cpulock.c`. Nada de esto se declara operativo hasta pasar `nvga_ctl cpulock` en la tarjeta.

### 9.1 Lo que dice el KC (25G342; direcciones del SystemKC para IOAcceleratorFamily2, del BootKC para IOSurface)

Corrige y completa §7 (que tenía las ops 2 y 3 cambiadas y suponía que todas van bajo el lock).

| Qué | Dónde | Lo que hace |
|---|---|---|
| `IOGraphicsAccelerator2::deviceCacheForIOSurface` | `0x14ba3c58` | `IOSurface::deviceCacheForAccelerator(surf, accel, accel+0x178, plano)` (retenida). Si `cache+0x20` está vacío: `newResourceWithIOSurfaceDeviceCache`, `retain` del recurso, `setControlFunc(res, deviceCacheControl)`, ranura 40 del recurso y luego `allocMemory(NULL)` (ranura 36); si falla, lo registra y suelta caché y recurso. Devuelve la caché retenida. **No toma el lock de la familia.** La llaman también `newResourceWithIOSurface` (`0x14b87a0c`), `IOAccelDisplayPipeTransaction2::set_transaction_args` (`0x14bb0886`), `IOAccelDisplayPipe::copySurface` y `IOAccelSurfaceMTL::signal_shared_event`. |
| `IOAccelResource2::newResourceWithIOSurfaceDeviceCache` | `0x14b8777c` | `+0x80` memoria de sistema sobre el descriptor de la IOSurface, `+0xd0` su longitud, `+0xe0` la caché; para tipo `0xc0` llama a la ranura 62 (`0x14b87893`) con `(&+0xc8, &+0xb8)` y no lee el resultado. `+0x88` (memoria de vídeo) queda vacío. `+0xc8` se suma a `accel+0x1c4`. |
| `IOAccelResource2::allocMemory` | `0x14b88918` | tipo `&0x40` y bit 21 de `accel+0xc90` a 0: `getMemoryAllocParameter` (59) y `createVidMemory(shared, res, +0xc8, param)` (`accel` vtable `+0x8c0`) en `+0x88`, que acaba en `NVGAVidMemory::allocPhysical`. |
| `deviceCacheControl` | `0x14ba3d8c`, tabla en `0x14ba422c` | op 0 `0x14ba3dc1` page-off: toma el lock (`+0x90`++, `IOLockLock(+0x88)`, `+0x158`++, `acceleratorDidLock` `+0x850`), `retain` del recurso, `requirePageoff` y `acceleratorWaitEnabled` → `pageoffIfNeeded(0x3f, ~0)` (`0x14ba3e42`). op 1 nada. op 2 `0x14ba3f1e` espera **sin lock**: `gartEvent` (78) y espera en la máquina de eventos (`+0x178`). op 3 `0x14ba3e4d` con lock: `requirePageoff`, `acceleratorWaitEnabled`, `release` de la caché. op 4 `0x14ba4021` la caché se va, **sin lock**: si `requirePageoff`, `accel+0xc78 & 2` y la comprobación de la IOSurface → `pageoffIfNeeded` (`0x14ba4057`); `gartEvent`; `+0xe0 = 0`; `release` del recurso. op 5 purga (palabras a 0, bit 0 de `+0x1c`), 6 unpurge, 7 setPurgeable, 8 testPurgeable, 9 valla de evento compartido. |
| `IOAccelResource2::pageoffIfNeeded` (76) | `0x14b8a1ea` | vuelve para tipos 0, 4, 0x80, 0x82; necesita `+0x88` y `vidmem+0xc & 6 != 4`; bit 15 de `+0xc` → vuelve; busca `w[i+6] & ~w[i] & bits` con `i < +0xac`; solo sigue con `accel+0xdc8 == 0`; si `accel+0xccc` llama a `pageoffWithCPU`, si no a la ranura 57 (`0x14b8a60b`) con `done` en la pila; `+0xc` bit 7 = `done`; para tipos que no son 0xa hace **siempre** `w[i] |= w[i+6]` (`0x14b8a78f`), haya copiado o no. |
| `IOAccelResource2::pageonIfNeeded` (77) | `0x14b89c40` | ranura 55 (`0x14b89e15`) si algún `w[i] & ~w[i+6]`. Solo la llaman `load` (`0x14b89761`), `lockForCPUAccess` (`0x14b8b448`) y `pageoffInLinear` (`0x14b8b197`): **la familia nunca hace page-on tras un lock de CPU de la IOSurface.** |
| `pageon` 54 / `pageoff` 56 de la familia | `0x140e9008` / `0x140e900e` | vacías. 55 (`0x14b8d0be`) y 57 (`0x14b8d0d6`) reenvían por la vtable a 54 y 56. |
| `requirePageoff` | `0x14b8a0e4` | bit 14 de `+0xc`: algún `w[i+6] != 0`; si no, algún `w[i+6] & ~w[i]`. Palabras: puntero en `+0x30`, `uint16_t`, cuenta (byte) en `+0xac` (1 para una caché). |
| `gartEvent` | `0x14b89fc2` | tipo `&0xf == 0` (0xc0) → `+0x38`. |
| `IOSurface::synchronize_device_caches` (BootKC) | `0xffffff8002b8e2b4` | desde `lockSurface` y `bind_accel`: si la caché actual (`+0x38`) no es la de (acelerador, plano) pedidos, op 0, op 2, op 3 sobre la actual y la borra. **Solo la caché actual pasa por page-off**, y tras un lock de CPU deja de serlo. |
| `IOSurface::set_current_device_cache` | `0xffffff8002b8e8fe` | sin actual o la misma: `shared(+0x178)+0xc`++ y `+0x10`++ si eran distintas, y la pone; si hay otra actual no hace nada. `unlockSurface` sube `+0x10`; `processorDataUpdated` sube `+0xc`. No hay seed en el kernel: el seed que ve el usuario es esa página. |
| `IOSurfaceDeviceCache` | BootKC | `+0x10` IOSurface, `+0x18` acelerador, `+0x20` contexto (el recurso), `+0x28` función de control, `+0x48` índice del acelerador, `+0x50` resultado de `setCurrent`, `+0x54` plano. |

Exportados (N_EXT) que usa NVGA: `IOGraphicsAccelerator2::deviceCacheForIOSurface`, `IOSurfaceDeviceCache::setCurrent`,
`acceleratorDidLock`/`acceleratorWillUnlock`. `tools/check_kpi.py` admite ya `IOSurfaceDeviceCache` como clase de familia;
que kmutil enlace `__ZN20IOSurfaceDeviceCache10setCurrentEv` en la auxKC se comprueba con `kext/build_kext.sh` en el Mac.

### 9.2 Lo que hace NVGA

- **Grant y export** piden primero (sin el lock de la familia) `deviceCacheForIOSurface(superficie, plano)`. La primera vez
  la familia crea `NVGAResource`: la ranura 62 mide el plano (`+0xc8` = bytes redondeados a 64 KiB, `+0xb8` = bytes por
  fila; la referencia escribía 1 en el segundo) y `NVGAVidMemory::allocPhysical` registra el plano en el núcleo **sin retener la
  IOSurface**, lo ata al recurso y le da VRAM con `nvga_plane_vram` (presupuesto, desalojo y page-on). Desde entonces el
  plano vive con el recurso: `NVGAResource::free` lo quita (con page-off si su VRAM es la copia nueva). Un grant sin caché
  de NVGA se rechaza (si `allocPhysical` la rechazó, con su estado, p. ej. `NVGA_ST_NO_VRAM`; si no, `NVGA_ST_UNSUPPORTED`) y se cuenta.
- **Palabras de validez** según el núcleo tras grant, export, dirty, page-on y page-off: `w[0]` sistema, `w[6]` VRAM, con
  el bit del plano. Tras grant, export y dirty NVGA hace su caché la actual (`setCurrent`, fuera del lock).
- **Page-off** (56/57; `nvga_cache_model.h`): si la memoria de sistema está al día, nada. Si hay holds: con el lock de la
  familia soltado hasta 2 s cuando el hilo lo tiene a un nivel y NVGA no lo fijó (op 0 desde `lockSurface`; op 4 sin
  lock, que NVGA toma), o con él tomado hasta 100 ms (caminos de NVGA, que lo fijan). Tras la espera, la numeración de
  copias de la referencia decide si otra copia ya hizo la suya. Copia con `nvga_cpu_pageoff` (copy engine); si el plazo se acabó,
  copia forzada (`pageoff_forced`, registrada con el pid del escritor), nunca con el plano en scan-out. `*done` es el
  resultado de la copia, pero la familia marca la memoria de sistema al día de todos modos: un fallo se registra.
- **Page-on** (54/55): `nvga_plane_vram`.
- **Escritura de CPU:** la familia no avisa. NVGA guarda los contadores de la IOSurface (`+0x178` → `+0xc`, `+0x10`) tras
  cada `setCurrent` y, en el siguiente grant o export, si se movieron y el plano tiene VRAM, sube la memoria de sistema
  (`nvga_cpu_lock(1)` + `nvga_cpu_unlock`). Un lock de solo lectura también mueve `+0x10`: cuesta una copia de más.
- **Lock de la familia:** no es recursivo. 266/267 apuntan qué hilo lo tiene (`nvga_lock_owner.h`); las ranuras que la
  familia puede llamar con o sin él (`free`, `pageon`, `pageoff`, `allocPhysical`) solo lo toman si este hilo no lo tiene.
  Los caminos de NVGA lo fijan (pin) para que un page-off que provoquen no lo suelte debajo de ellos. Las IOSurfaces que
  NVGA suelta bajo el lock se liberan después (`a4_drain`): su último `release` llama a la familia desde IOSurface, que
  toma sus locks antes que el de la familia.
- **Contadores** en `nvga-slots`: `cache: …`, `NVGAResource::pageoff: …` (copiado, forzado, esperas con y sin lock, ya
  copiado por otro, plano cambiado), `NVGAVidMemory::allocPhysical (IOSurface plane)`, `NVGAResource::free (bound plane
  dropped)`.

### 9.2.1 Corrección tras el 14.º K1 (05-dic): la VRAM no se asigna al crear la caché

En la tarjeta (0.5.2), `SURF_GRANT` devolvía 0x80000008 con el log "cache: the device cache's resource is not bound to
this plane". Por los contadores, la familia creaba `NVGAResource` y medía el plano (slot 62), pero nunca llamaba a
`NVGAVidMemory::allocPhysical`. El desensamblado del KDK 25G342 lo confirma:
`IOAccelResource2::newResourceWithIOSurfaceDeviceCache` llama a newResource, newSysMemory,
`IOAccelSysMemory::withMemoryDescriptor` y al slot 62, pero no a `allocMemory`. `allocPhysical` (slot 61, vtable +0x1e8)
solo se llama desde `IOAccelVidMemory::wire`, es decir, cuando la familia fija la VRAM para trabajo de GPU. El primer
párrafo de §9.1 suponía otra cosa.

Desde 0.5.6, `nvgak::cache_bind` (nvga_cache.cpp) hace bajo el lock de la familia lo que antes hacía `allocPhysical`:
`a4_bind`, `nvga_plane_vram` y las palabras de validez. Lo llaman el primer grant o export del plano, con la IOSurface
que retiene el llamante (nvga-slots: "cache: bound at grant/export"), y `allocPhysical` si la familia llega a fijar la
VRAM. En ese caso toma la IOSurface de la caché del recurso, porque el puntero del slot 62 ya no es válido.

El fallo de WindowServer del mismo arranque ("IOAccelSurface::surfaceStart(): failed to get the vram descriptors") es
otro problema. `IOGraphicsAccelerator2::find_vram_descriptor` recorre los framebuffers de la display machine y pide a
cada uno su rango de VRAM (`getVRAMRange`, vtable +0x9b0). En 0.5.2 la display machine no tiene ninguno. El registro
tardío de A8 (#98, 0.5.5) se los da, y NVGFramebuffer devuelve su apertura.

### 9.2.2 Corrección tras el 15.º K1 (05-dic): sin wire no hay page-off

Con 0.5.7, el grant ya funcionaba ("cache: bound at grant/export"), pero el page-off a la IOSurface no llegaba:
`nvga_ctl surf` paso 6 y `cpulock` pasos 2–5. La causa está en el KDK 25G342:

- `deviceCacheForIOSurface` sí llama a `allocMemory(NULL)` (ranura 36), y crea `NVGAVidMemory` en el recurso +0x88. Lo
  que no hace es fijar esa VRAM.
- `IOAccelResource2::pageoffIfNeeded` (0x25270) mira los flags de esa memoria (+0xc). Si es VRAM (0x4) sin fijar (sin
  0x2), escribe en el log y vuelve sin hacer page-off.

Desde 0.5.8, después de `cache_bind` el grant o export llama a `nvgak::cache_wire`. Este hace `IOAccelVidMemory::wire`
(ranura 54), que es lo que haría el uso de GPU de la familia: `allocPhysical` encuentra el plano ya enlazado, pone el flag
0x2 y la familia lleva la cuenta en `vidmem_wired`. Al liberar el recurso, `IOAccelVidMemory::free` lo desfija.
nvga-slots: "cache: wired at grant/export".

### 9.2.3 0.5.9: la VRAM cubre el layout del ICD (15.º K1, G4)

El ICD importa la imagen lineal de una IOSurface con su propio layout: filas alineadas a 128 B y altura redondeada a 128
filas (1920x1080 BGRA: 7680 × 1152 = 8 847 360 B; RGhA 17 694 720 B). Con 0.5.8 la VRAM del plano medía bpr × alto
redondeado a 64 KiB, y el import se rechazaba (-2, luego 0x80000002). Desde 0.5.9:

- `nvga_plane_desc.vram_min = nvga_vram_min(bpr, alto)` (src/nvga_core.h). `ensure_vram` reserva max(bytes, vram_min).
  `calculateIOSurfaceDeviceCacheVRAMBytes` devuelve ese mismo tamaño a la familia.
- GRANT/EXPORT sin rango aceptan un `size` mayor que el plano, hasta el doble de lo que NVGA reservaría. Antes de la
  primera reserva fija la reserva. Después, pedir más de lo ya compartido es LIMIT. Con rango, todo sigue dentro de
  `desc.bytes`. `size` devuelve lo reservado.
- Page-on y page-off copian solo `desc.bytes`, el layout de la IOSurface.

Queda del lado del ICD (D1): el pitch. La IOSurface alinea las filas a 64 B, y el ICD a 128 (832 → 896 a 200 px). El
contenido de la VRAM lleva el pitch de la IOSurface. Los bytes por fila de una IOSurface no los decide ningún kext (no
hay propiedad de alineación en IOSurface.kext de 25G342), así que el import debe usar el bpr de la IOSurface.

### 9.3 Contrato con NVGMetal (y con quien lea un plano)

- **Píxeles viejos:** un lector que importó la VRAM y no vuelve a pedirla no ve lo que la CPU escribió después. NVGMetal
  tiene que volver a hacer `SURF_GRANT`/`SURF_EXPORT` cuando cambie `IOSurfaceGetSeed` (el bloque no cambia; el grant
  sube lo escrito antes de responder).
- **Escritor:** abrir y armar el hold antes de escribir, y `SURF_DIRTY` cuando la VRAM sea la copia nueva: sin dirty, las
  palabras dicen que la memoria de sistema está al día y `IOSurfaceLock` no pasa por NVGA.

### 9.4 Límites conocidos

- Una caché actual por IOSurface: en un lock de CPU, IOSurface solo hace page-off de su caché actual. Desde 0.6.31 el
  page-off de un plano de NVGA (`pageoff_bound`, nvga_cache.cpp) baja también los otros planos de la misma superficie
  cuya VRAM es más nueva (`a4_res_of`); antes, el otro plano conservaba lo que tenía la memoria de sistema (K1 12-dic:
  VTPixelTransfer x420 → 420v desde 1280x720 perdía la croma en el fotograma 0 y la luma después).
- Tabla de 256 planos: los planos con caché quedan registrados mientras viva la IOSurface (su VRAM se desaloja si hace
  falta).
- `set_transaction_args` de la familia (flips, paquete 3) también crea la caché: esos planos quedan atados y con VRAM por
  `allocPhysical`; `a4_plane_of` los encuentra ya registrados.
- Supuestos del KC que se miden en la tarjeta por los contadores: `accel+0xccc` a 0 (si no, la familia usa su
  `pageoffWithCPU` y NVGA no ve el page-off), bit 21 de `accel+0xc90` a 0 (si no, no hay `allocPhysical`),
  `accel+0xdc8` a 0 y `acceleratorWaitEnabled` verdadero. Los offsets privados (`+0x30`, `+0xac`, `+0xe0`, `cache+0x10`,
  `+0x20`, `+0x54`, `IOSurface+0x178`) son de 25G342.
- `getPhysicalSegment` sigue rechazando: NVGA no da direcciones de GPU por la familia (NVGMetal usa handles del RM).
- `CAPS` sigue en 0 hasta validar en la tarjeta.

### 9.5 Lo que necesita la tarjeta (K1)

Kext de esta rama compilado en el Mac (`kext/build_kext.sh`, que también dice si kmutil acepta `setCurrent`) e instalado
en la auxKC (sudo de Isaac, por el coordinador), arranque K1 con `nvga=1 nvgaccel=1`, y sin sudo:

1. `nvga_ctl surf` (incremento 1; el paso 6 pasa ahora por el page-off de la caché, no por el barrido).
2. `nvga_ctl hold` (2a, sin cambios esperados).
3. `nvga_ctl cpulock`: grant por la caché (VRAM con el patrón A), dirty + `IOSurfaceLock` ve B, lock que espera a un hold
   armado y ve C (≥ 250 ms), hold que nunca llega (≈ 2 s, forzado, ve D), escritura de CPU subida por el grant siguiente
   (E), la IOSurface se va y el recurso suelta el plano; lee los contadores de `nvga-slots`.
4. `ioreg -r -c NVGAccelerator -l | grep -A80 nvga-slots` y `log show --last 5m --predicate 'eventMessage CONTAINS "NVGA"'`
   para guardar contadores y avisos.

**Todo de una vez (P9, 15.º K1 en adelante):** `nvga_ctl all` (`control/nvga_ctl_all.c`) corre publish, surf, hold,
cpulock, ce (40 y 256 MiB) y flip, por ese orden y cada uno en su propio proceso (el mismo binario relanzado con su
subcomando), y da un veredicto por etapa: PASS (salida 0), FAIL (salida distinta de 0), SKIP (necesita sudo, o una etapa
anterior paró la prueba), TIMEOUT (60 s sin salida o 300 s en total: SIGINT y, 5 s después, SIGKILL) o CRASH (señal).
Tras cada etapa lee el log unificado buscando líneas `NVRM: Xid` desde que empezó (sin contar el registro que `log` hace de su propia consulta) y el pid de WindowServer (por la información BSD corta, legible sin root): un Xid nuevo, un
WindowServer caído o reiniciado, un TIMEOUT o un CRASH paran la prueba y todo lo que queda sale SKIP. Un FAIL normal no
la para. Salida: 0 si todo PASS, 1 si algo falló o se paró, 3 si no falló nada pero algo se saltó (sin sudo), 2 uso.
Opciones: `--only`, `--skip`, `--ce 40,256`, `--frames 240`, `--idle 60`, `--max 300` y `--log DIR` (cada etapa en
`DIR/<n>-<etapa>.txt` y el resumen en `DIR/resumen.txt`). Sin sudo corre publish, surf, hold y cpulock; con sudo, las
seis.

**Pruebas de host de nvga_ctl (P9):** `host/ctl/run_ctl_host.sh OGKM` compila `nvga_ctl.c`, `nvga_ctl_ce.c`,
`nvga_ctl_publish.c` y `nvga_ctl_all.c` sin cambios contra un Mac falso (`host/ctl/fake_mac.c`, con cabeceras falsas de
CoreFoundation, IOKit e IOSurface en `host/ctl/sys/`): las conexiones RMT de XnuNvgRM sobre un modelo pequeño del RM, y el
cliente de NVGAccelerator y el lock de CPU de la IOSurface enrutados como en `nvga_surf.cpp`, `nvga_cache.cpp` y
`nvga_present.cpp`, llamando al **núcleo real** (`src/nvga_core.c`) y a la **decisión real del page-off**
(`kext/nvga_cache_model.h`). Solo es falso el `struct nvga_backend` de debajo (VRAM = memoria del host, copia = memcpy,
semáforo = el valor del modelo del RM) y el registro de SELFTEST_CE. Comprueba: (1) las seis etapas dan PASS; (2) los
criterios pillan lo que deben: un page-off que no copia hace fallar surf y cpulock (y no hold), un semáforo que no avanza
hace fallar hold (y no surf), una guardia de layout que rechaza hace fallar publish, una espera del CE con timeout hace
fallar ce, flip sin root falla; flip en RGhA y `present on` pasan; (3) `all`: resumen, `--log`, sin sudo (salida 3), Xid, WindowServer reiniciado, TIMEOUT
por SIGINT y por SIGKILL, CRASH y uso. 64/64 con ASan y UBSan, ~55 s (cpulock espera de verdad sus 2 s). En CI
(`host-tests.yml`). Lo que no prueba: el kext, IOKit de verdad ni la GPU; eso es el K1.

**Comprobado en la nube:** núcleo 135/135 (con `test_cpu_pageoff`), dueño del lock 22/22 (ASan/UBSan y TSan), modelo del
page-off 20815/20815, cabeceras como C++, backend RM 86/86, `host_check.sh` PASS (vtables: 54–57 de `NVGAResource` y 60 de
`NVGAVidMemory` propios, 266/267 de `NVGAccelerator`), `nvga_cache.cpp` y `nvga_surf.cpp` compilados contra
`Kernel.framework` de MacOSX11.3.sdk sin SSE, `nvga_ctl.c` sin errores de sintaxis contra el SDK 11.3.

## 10. F4: solo el compositor retiene sus planos

Petición de NVGMetal para F4 (presentación, 2026-12-05), con el criterio que fijó su hilo: se decide por **de quién es el
plano**, no por si está en la ruta de presentación.

- **Compositor:** la conexión de NVGA que abre `WindowServer` como cuenta de sistema (`proc_selfname` y
  `kauth_getuid() < 500`: root y `_windowserver`), como las marcas de GPU de la referencia (`nvSurfGpuEscape`). El nombre solo
  no basta: cualquier usuario puede llamar así a un ejecutable. `NVGAUserClient::initWithTask` lo decide en el contexto
  del que abre; la primera llamada con el núcleo abierto lo registra (`nvga_compositor`), y `nvga_task_gone` lo olvida
  al cerrar la conexión (un WindowServer que se reinicia se registra de nuevo).
- **Dueño del plano:** la primera tarea que pide **escribirlo** (`NVGA_HOLD_OPEN`). GRANT y EXPORT no cuentan: WindowServer
  puede llevar a la GPU la superficie de una app para leerla antes del primer dibujo de la app, y con la regla anterior
  («la primera que la lleva a la GPU») la app quedaba sin poder escribirla (Terminal, 22-dic: texto sin refrescar hasta
  redimensionar; `NVGA_ST_COMPOSITOR` en cada cuadro). La referencia también marca por escritura (`nvSurfGpuEscape`,
  sobre las superficies que renderiza un command buffer de WindowServer).
- **Regla:** un `NVGA_HOLD_OPEN` sobre un plano cuyo dueño fue un compositor, pedido por una tarea que no lo es, da
  `NVGA_ST_COMPOSITOR` (ABI 1.3; `NVGA_ST_NOT_OWNER` sigue siendo "sin grant"), contado en `holds_refused_compositor`
  y publicado en ioreg como `nvga-holds-refused-compositor`. Así ninguna otra app puede frenar lo que WindowServer
  compone. En el resto de planos sigue como hasta ahora: puede retener quien tenga GRANT, con el límite por plano y los
  plazos de 2 s / 10 s. Una app sí puede retrasar el flip de sus propias superficies, incluido el direct-to-display de
  un juego a pantalla completa: su hold es lo que evita que salga un cuadro a medio pintar.
- **Pendiente físico (K1 de F4):** comprobar que el direct-to-display de CoreAnimation pasa por `NVGADisplayPipe` con la
  superficie de la app, y que WindowServer registra su conexión como compositor (`NVGA: compositor (WindowServer, pid
  N): registered` en el log).

## 11. P6: las ranuras de `NVGAResource` y `NVGAVidMemory` que quedaban rechazadas

Rama `claude/nvga-p6-slots` sobre `NVGA A4` 391bd15 (0.5.0). Solo toca `kext/nvga_cache.cpp`,
`nvga_cache.h`, `nvga_cache_model.h` (con su prueba) y una función nueva en `nvga_surf.cpp`; ni ABI ni núcleo ni
backend. Cada ranura queda implementada o rechazada **por diseño**: el rechazo se cuenta en `nvga-slots` con su motivo
en el nombre (`… refused (…)`) y ya no se anota como "sin implementar". Quién llama a cada una, leído en el SystemKC de
25G342 (búsqueda de todas las llamadas indirectas a ese desplazamiento de la vtable y del receptor en cada una):

| Ranura | Quién la llama en la familia | Qué hace NVGA |
|---|---|---|
| 58 `rebuildPagingBuffer` (`+0x1d0`) | `IOAccelResource2::lockForCPUAccess` (`0x14b8b58d`), justo antes de `pageoffIfNeeded(1, 1)` cuando el bit 6 de `+0xc` está a 0 | **Implementada (nada que rehacer).** El proveedor rehace ahí el búfer de paginación de GPU con el que copia. El page-off de NVGA no lo tiene: copia por su propio canal de copy engine (o BAR1), que monta el backend en cada copia. Contada. |
| 60 `getLevelOffset` (`+0x1e0`) | Nadie en la familia (las llamadas a `+0x1e0` son `IOAccelVidMemory::init` desde `createVidMemory` y otras clases). Son del proveedor, para sus propios comandos de GPU. | **Implementada** para los planos de NVGA: un plano es una cara y un nivel, pitch-linear. Cara 0 y nivel 0 dan offset 0 y `*pitch` = bytes por fila. Cualquier otra cara o nivel, o un recurso sin plano, se rechaza con offset 0 y pitch 0. Regla pura `nvga_level_offset` en `nvga_cache_model.h`, probada en `test_cache_model`. |
| 61 `getBackingLevelOffset` (`+0x1e8`) | Nadie en la familia (`IOAccelResource2::complete` llama a `+0x1e8` sobre el objeto de `+0xe0` de un recurso de tipo 3, no sobre el recurso). | **Implementada** igual que la 60, pero en la memoria de sistema: la de la familia (`+0x80`) cubre toda la IOSurface, así que el offset es el del plano en su descriptor (`a4_plane_offset`, anotado en la ranura 62). |
| 62 con un plano inservible | `newResourceWithIOSurfaceDeviceCache` | **Rechazo por diseño** (ya estaba hecha la ranura): un plano fuera del descriptor, o sin tamaño, no tiene VRAM. Sin VRAM no hay caché, y por tanto tampoco grant. |
| 63 `addToAperture`, 65 `getApertureMemoryDescriptor`, 64 `removeFromAperture` | Solo `IOAccelResource2::lock_vidmem` (`0x14b887be`): `addToAperture`, y luego `getApertureMemoryDescriptor(&offset)`, cuyo descriptor mapea en la tarea con `+0xc8` bytes. Si falla, `removeFromAperture`. A `lock_vidmem` lo llaman `lockForCPUAccess`, `allocDataBufferMemory`, `pageoffWithCPU` y `pageonWithCPU`. | **Rechazo por diseño.** La CPU lee el plano en la memoria de sistema, adonde lo baja el copy engine. Por BAR1 la CPU leyó a 9 MiB/s en la tarjeta (D-A12), y en K1 la BAR1 tiene 64 MiB, poco para dejar planos mapeados. El rechazo es la vía alternativa de la propia familia: si `lock_vidmem` no da nada (`0x14b8b3fe`), `lockForCPUAccess` sigue hacia `pageoffIfNeeded`, que llega al page-off de NVGA. `pageoffWithCPU` y `pageonWithCPU` solo corren con `accel+0xccc` puesto, y NVGA lo deja a 0. `allocDataBufferMemory` es para recursos a los que NVGA no da VRAM (fila 61 de VidMemory). La 64 se cuenta (nunca hay nada añadido). La 65 pone `*offset = 0`. |
| VidMemory 43 `getPhysicalSegment` (`+0x158`) | `IOAccelMemory::createMappingInTaskAtAddressLength` y `IOAccelMemoryMap::getGPUVirtualAddress` (tablas de páginas de GPU de la familia). También `IOAccelResource2::getPhysicalOffset`, que llama `IOAccelSharedUserClient2::get_resource_offset` y que devuelve la dirección al proceso. | **Rechazo por diseño, con `*length = 0`.** Los espacios de direcciones de GPU de la familia no llevan trabajo de NVGA (`NVGAMemoryMap` rechaza los commits, A3m §4). La VRAM de un plano se alcanza por handle del RM (grant, export) en el espacio de quien la lee. Además, NVGA no da a un proceso la disposición física de la VRAM. |
| VidMemory 61 `allocPhysical` de algo que no es un plano de IOSurface | `IOAccelVidMemory::init` desde `createVidMemory`, para cualquier recurso de tipo `&0x40` (`new_resource`, búferes de datos) | **Rechazo por diseño.** Nada que corra NVGA leería esa VRAM: los canales y las tablas de páginas de la familia no llevan trabajo de GPU (A3m §4), y la memoria de Metal es la de NVGMetal, por el RM. `createVidMemory` falla y `allocMemory` lo registra (no tiene alternativa en memoria de sistema: `0x14b889c3`). Si un camino de `MTLIOAccelDevice` que NVGMetal no sobrescriba pidiera VRAM a la familia, este contador lo dirá. |
| VidMemory 62 `deallocPhysical` | `IOAccelVidMemory` | Ya implementada (el plano conserva su VRAM). |

Los `NVGA_NOT_YET` que quedan en `nvga_cache.cpp` no son ranuras sin hacer. Son caminos de fallo en tiempo de ejecución
(sin lock de la familia, copia rechazada, page-off forzado, `deviceCacheForIOSurface` rechazado) y se registran para que
el K1 los vea.

**Comprobado en la nube:** `nvga_cache.cpp` y `nvga_surf.cpp` contra `Kernel.framework` de MacOSX11.3.sdk,
`host_check.sh` PASS y `run_host.sh` (modelo 20823/20823, con `nvga_level_offset`). **En la tarjeta:** las ranuras
60 y 61 no tienen llamador en la familia. Las demás se ven en `nvga-slots` durante `nvga_ctl surf`, `hold` y `cpulock`
(§9.5).

## 12. P5: eventos de la familia sobre los semáforos de los escritores, y mapas de GPU reales

Rama `claude/nvga-events` sobre `NVGA A4` 4b14912. Código: `kext/nvga_event_core.c` (C de kernel puro,
probado en host), `kext/nvga_event.cpp` (IOKit, solo SDK del Mac), `rm/nvga_vamap.c` (RM, probado con su doble). Ni ABI
ni núcleo ni `struct nvga_backend`: el RM gana `nvga_rm_sem_retain`/`nvga_rm_sem_unref` y `nvga_vamap_*`.

### 12.1 Lo que dice el KC (25G342, IOAcceleratorFamily2 487.4.4)

- `IOAccelEvent` son 8 pares de 64 bits: índice de sello abajo, valor arriba; `0xffffffff` es un par vacío
  (`initEvent` `0x14b95092`). Un par está completo cuando `(int32)(valor - palabra) <= 0`, con la palabra del sello en
  la memoria de sellos (`testEventUnlocked` `0x14b95414`), leída por la tabla de direcciones del event machine (+0x28).
- Esa tabla solo la construye `setStampBaseAddress` (ranura 38, `0x14b778be`), y solo la llama el `init` de un
  proveedor. **NVGA no la llamaba**: la tabla quedaba NULL y el primer `signalStamp` o `waitForStamp` la habría
  desreferenciado. P5 sobrescribe `init` (ranura 35); `host_check.sh` exige que la ranura sea de NVGA.
- El número de sellos es `IOAccelConfig+0x18` (acelerador +0xca0, lo lee `createEventMachine` `0x14ba3863`; la familia
  admite 1..128). NVGA pasa de 8 a 64.
- `waitForStamp` (`0x14b77954`) duerme 1 s cada vez; el primer esperador de un sello llama `enableStampInterrupt`
  (ranura 72), el último `disableStampInterrupt` (73), ambas vacías en la familia. `signalStamp` (69) despierta.
  `finishEvent` espera **con el lock de la familia**. Si la palabra no se mueve en `waitForGPUTimeoutSeconds`
  (`IOAccelConfig+0x68`, acelerador +0xcf0; `initializeConfigStructure` `0x14b9f36a` pone 5), `waitForStamp` devuelve
  `kIOReturnTimeout` y `finishEvent` llama `handleFinishChannelRestart` (`finishEventUnlocked`, `signalHardwareError`).
- El lock de CPU de una IOSurface (`deviceCacheControl` `0x14ba3d8c`) hace primero `pageoffIfNeeded` (`0x14ba4057`, el
  page-off de NVGA) y **después** `finishEvent(gartEvent)` (`0x14ba4063`/`0x14ba407b`) con el lock tomado.
- `IOAccelMemoryMap::commit_pte` (`0x14bb77d0`) llama la ranura 46 y espera `true`; `update_pte` (`0x14bb7834`) espera el
  evento del mapa y llama la 48; `release_pte` (`0x14bb7488`) la 47. La dirección de GPU sale de los rangos de la tarea
  (`IOAccelTask::allocate` `0x14b9e2a2`: rango `map+0x78`, longitud ranura 45, alineación `map+0x80`), o del usuario
  (`reserveGPUVirtualAddress`, bandera 0x4000, longitud `+0xc8`).

### 12.2 Lo que hace NVGA

- **Sellos [0, 8)** siguen siendo de la familia (`writeStamp` por CPU, como en A3m). **Sellos [8, 64)** son espejos: cada
  uno sigue el semáforo de un escritor (un `sem_ref` del RM, retenido por el espejo con `nvga_rm_sem_retain`).
  `palabra(v) = inicio + (u32)(v - base)`; la base solo se mueve cuando no queda nada pendiente, así que una palabra
  nunca retrocede, tampoco entre enlaces. Valores a 2^30 o más de la base se rechazan.
- Al armar un hold (`NVGA_HOLD_ARM`/`ARM_FD` con `NVGA_ST_OK`, bajo el lock de la familia), los holds armados del plano
  pasan a pares `(sello, palabra(valor))` en el `gartEvent` (ranura 78) del recurso de caché del plano. Si el evento ya
  espera 8 sellos pendientes, no se añade (contado `merge-full`).
- Un **hilo bomba** con lock propio lee los semáforos, adelanta las palabras y llama `signalStamp`. **Nunca toma el lock
  de la familia ni llama a nada de NVGA que lo tome**: `finishEvent` espera un sello con ese lock tomado, y sería un
  interbloqueo. Duerme en `rm->gen` (las llamadas de vuelta de REGISTER_WAITER con `nvgace=1`) con respaldo de 16 ms,
  o sondea cada 1 ms sin llamadas de vuelta, y solo mientras hay un valor pendiente. `signalStamp` y el RM se llaman
  fuera de su lock (`waitForStamp` llama `enableStampInterrupt`, que toma ese lock, con el lock del event machine).
- **Un valor que el semáforo no alcanza en 2 s se da por perdido** (la palabra salta a él, contado `abandoned`). Son los
  mismos 2 s que el page-off espera a los holds con el lock suelto (`NVGA_PO_UNLOCKED_WAIT_NS`, `static_assert`): así
  la espera de `finishEvent(gartEvent)` que viene después no retiene el lock de la familia cuando el page-off ya dio
  al escritor por perdido (paso D de `nvga_ctl cpulock`, 1,9–4 s, igual que sin P5), y llega mucho antes de los 5 s en
  que la familia reiniciaría el canal.
- Un espejo sin nada pendiente ni esperadores durante 1 s se suelta (waiter del RM retirado, referencia devuelta).
- **Mapas de memoria.** Los 32 rangos de la familia, que antes cubrían todos `[0, 1 TiB)` (como en la referencia), son ahora
  `[2^45 + i·2^40, +2^40)`: no se solapan. `commitIntoGPUPageTable` mapea de verdad la VRAM de un plano (la
  `NVGAVidMemory` de su caché) en la dirección del mapa, en el espacio de VA de NVGA en el RM: la ventana `i` se reserva
  (NV50_MEMORY_VIRTUAL en su dirección fija) en el primer mapa, y el mapa es NV04_MAP_MEMORY_DMA con
  `DMA_OFFSET_FIXED` (dirección absoluta, `dma.c`) y páginas de 4 KiB; la respuesta del RM se comprueba. `update` sigue a
  la VRAM actual del plano; `release` y `free` desmapean. La **memoria de sistema se rechaza** (contada
  `map-refused-sysmem`): su objeto RM (NV01_MEMORY_LIST_SYSTEM sobre las páginas de la IOAccelMemory) es el siguiente
  paso. Ningún canal de la familia lleva aún trabajo de GPU: estos mapas existen para el día que lo lleve.
- `stop()`: `ev_stop` antes de `present_stop` para la bomba, da por perdidos los valores pendientes, suelta los espejos
  y libera las ventanas (y con ellas los mapas). Los esperadores que quedaran ven la palabra en ≤ 1 s.
- Telemetría: `nvga-events` en ioreg (espejos, pares, adelantos, abandonos, armados, mapas, ventanas).

### 12.3 Fuera de P5

- Eventos compartidos entre procesos (`MTLSharedEvent` por handle, `IOSurfaceSharedEvent`, el camino
  `IOAccelSharedEventFence` de `deviceCacheControl` op 9): siguen rechazados como en NVGMetal (paquete 3).
- Mapas de memoria de sistema (arriba) y canales de la familia con trabajo de GPU.

### 12.4 Lo que necesita la tarjeta (K1)

Kext de esta rama compilado en el Mac e instalado en la auxKC (sudo de Isaac, por el coordinador), arranque K1 con
`nvga=1 nvgaccel=1` (y, para probar las llamadas de vuelta, `nvgace=1`), sin sudo:

1. `ioreg -r -c NVGAccelerator -l | grep -A3 nvga-slots`: `NVGAEventMachine::init` debe aparecer con 1 llamada; si no
   hay event machine, la familia no arranca y el registro del kernel dice por qué (`NVGA: P5: …`).
2. `nvga_ctl hold` y `nvga_ctl cpulock` como en §9.5. Esperado: C ≥ 250 ms y ve C; D entre 1,9 y 4 s.
3. `ioreg -r -c NVGAccelerator -l | grep -A45 nvga-events`: `holds-merged` > 0, `advanced` > 0, `abandoned` = 1 (el
   hold de D), `signals` > 0, `family-writes-refused` = 0, `pump-failed` = 0. Con `nvgace=1`, `arms` > 0.
4. Ningún `handleFinishChannelRestart`/`signalHardwareError` en
   `log show --last 5m --predicate 'eventMessage CONTAINS "IOAccel"'`.
5. Mapas: solo se verán con una carga que mapee planos por la familia (`map-commits`, `va-windows`); en este K1 lo
   esperable es `map-*` a 0.

**Comprobado en la nube:** núcleo de eventos 154/154 (ASan/UBSan, `-Wconversion`), RM 128/128 (con retain/unref), CE
3338/3338, vamap 34/34, `run_host.sh` completo, `host_check.sh` PASS (ranuras 35, 72, 73 y 18 de `NVGAEventMachine` y 18
de `NVGAMemoryMap` propias de NVGA), y `nvga_event.cpp`, `nvga_gate.cpp`, `nvga_surf.cpp`, `nvga_cache.cpp`,
`NVGAccelerator.cpp`, `nvga_event_core.c`, `nvga_vamap.c` compilados contra `Kernel.framework` de MacOSX11.3.sdk sin
instrucciones SSE y con solo KPI públicos sin resolver.

**0.6.6 (28.º K1):** pánico "Attempt to remove resource not on the resident list" (IOAccelListMachine.cpp:818) al podar
SecurityAgent sus cachés de dispositivo huérfanas. `deviceCacheForIOSurface` pone el recurso nuevo en la lista de residentes del
acelerador (accel+0xb00, `IOAccelResourceList::addResource`, sin lock propio) y la familia solo la llama con su lock tomado
(`newResourceWithIOSurface`, `set_transaction_args`, 25G342). NVGA la llamaba en GRANT/EXPORT antes del lock, en carrera con
cualquier otro cambio de la lista. Ahora va dentro del lock de la familia; `allocPhysical` ya lo toma solo si no está tomado.
