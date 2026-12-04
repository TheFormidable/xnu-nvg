# NVGA-A4. Superficies y memoria reales sobre el RM

Estado (2026-12-04): incremento 1 escrito, comprobado en la nube (§6) y compilado en el Mac (c469688), sin probar en la
tarjeta. Incremento 2a (holds, `NVGA_HOLD_ARM_FD`, `nvga_ctl hold`) escrito y comprobado en la nube (§8). `nvga-selectors` está en
el PR #42 (§2.1 de `NVGA-A3m-metal.md`). Por decisión de Isaac (22:50Z), la prueba física de A4 con Metal se hace con
NVGMetal desde F2, no con el plugin del fork. Hasta entonces se valida en la nube y con `nvga_ctl surf` sobre la tarjeta,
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
- **Lock.** Todo el núcleo va bajo el lock de la familia (`+0x88`, como lo toma la propia familia y el fork), que es el que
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
si no, hace falta un bit de VRAM que no esté en sistema. Es el mismo registro que el fork llama "validity words"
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
