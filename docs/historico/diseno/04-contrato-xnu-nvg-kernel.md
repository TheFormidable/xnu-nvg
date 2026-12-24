# 04. Contrato entre xnu-nvg y el controlador XNU

> **Histórico** (archivado el 24-dic-2026, antes en `metal/docs/04-contrato-xnu-nvg-kernel.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

**Parte de:** [docs/historico/diseno/00-INDICE.md](00-INDICE.md) · **Estado:** diseño · **Fecha:** 2026-12-03

No se reescribe el kext ahora (decisión de Isaac). Este documento define la **costura** para que, el día que exista un controlador XNU propio, xnu-nvg no cambie: el contrato **RMT (RM Transport)** que xnu-nvg necesita de cualquier controlador de kernel, cómo lo cumple hoy el NVRM.kext de la referencia y qué tendría que ofrecer un controlador propio.

## 1. Qué usa hoy xnu-nvg del kernel [DF, native/nvrm_backend.c, vfd.c, rm_*.h]

Servicio IOKit `NVRM` (uno; si hay dos, falla), cliente tipo 0 (control) y tipo 1 (dispositivo), proceso no root.

| selector de la referencia | uso en xnu-nvg |
|---|---|
| 1 (`sEsc`, estructura variable) | escapes RM de Linux: `RM_ALLOC` 0x2b, `RM_FREE` 0x29, `RM_CONTROL` 0x2a, `ALLOC_MEMORY` 0x27, `VID_HEAP_CONTROL` 0x4a (incluye `ALLOC_OS_DESCRIPTOR`, función 27), `MAP_MEMORY` 0x4e / `UNMAP` 0x4f, `DMA_MAP` 0x57 / `UNMAP` 0x58, `ALLOC_OS_EVENT` 0xce / `FREE` 0xcf, `CARD_INFO` 200, `REGISTER_FD` 201, `CHECK_VERSION` 210 |
| 2 (`sGetFd`) | índice del cliente (lo que en Linux es el fd) |
| 6 (`sWaitEvent`) | espera de eventos OS por conexión (cuenta + timeout) |
| 7 (`sCaps`) | bits de capacidades del kext |
| 8 (`sForgetToken`) | olvidar un token de mapeo |
| `clientMemoryForType` | mapear memoria RM en el proceso (tokens) |

Nunca se usa el selector 3 (`sBindFd`). El resto de selectores de la referencia (fence 12, boost 13, GPU caps 14, escapes privadas 0xE2/0xE3/0xE8) los usan NVK, el plugin o NVAccel, no xnu-nvg.

**Conclusión:** xnu-nvg ya depende de un subconjunto pequeño y tipado. Ese subconjunto es la base de RMT.

## 2. Principios de RMT

1. **El kernel es un transporte de RM, no un driver de usuario.** Lleva escapes RM, mapeos, memoria del proceso y eventos. No conoce Vulkan, Metal, ni pipelines.
2. **Lista blanca de escapes.** El kernel acepta solo las escapes RM que el contrato enumera, con tamaño fijo por escape. Hoy la referencia pasa la escape al RM tal cual; un controlador propio debe validar número y tamaño antes de entrar en RM.
3. **Propiedad por conexión.** Todo objeto RM, mapeo, memoria bloqueada y evento pertenece a la conexión que lo creó y se libera cuando el proceso muere, aunque no llame a `free`. xnu-nvg ya demuestra 4676/4676 descriptores liberados en 100 ciclos **[DF]**; el contrato lo convierte en obligación del kernel.
4. **Versionado por capacidades.** Una consulta de capacidades devuelve versión mayor/menor y bits; xnu-nvg se adapta por bits, nunca por número de versión del kext.
5. **Sin privilegios especiales para el usuario normal.** Root y WindowServer no son necesarios para el plano gráfico de una app; xnu-nvg sigue negándose a correr como root **[DF]**.

## 3. Operaciones de RMT v1

| # | operación | semántica | hoy (reference) |
|---|---|---|---|
| R1 | `open(kind)` | conexión de control o de dispositivo | `IOServiceOpen` tipo 0/1 |
| R2 | `caps()` | versión de RMT, bits, versión de RM/GSP, PCI id, nº de GPUs | selector 7 + `CHECK_VERSION` + `CARD_INFO` |
| R3 | `rm(escape, in, out)` | escape RM de la lista blanca | selector 1 |
| R4 | `client_index()` | identificador de la conexión para RM | selector 2 |
| R5 | `map(token) / unmap` | memoria RM (VRAM por BAR1 o sysmem) en el espacio del proceso, WC o cacheada según el objeto | `clientMemoryForType` + selector 8 |
| R6 | `lock_user_pages(addr, len) / unlock` | memoria del proceso visible para la GPU (`ALLOC_OS_DESCRIPTOR`) | dentro de `VID_HEAP_CONTROL` → `os_lock_user_pages` |
| R7 | `event_wait(seen, timeout)` | espera de eventos OS de la conexión; devuelve cuenta y motivo | selector 6 |
| R8 | `health()` | estado de energía, contador de Xid, último Xid con código y canal, estado del GSP | parcial: escape 0xE8 (solo NVK), sysctl `debug.nvrm_xid_*` |
| R9 | `surface_share(IOSurfaceID, plane) → objeto RM` | duplica en el cliente del proceso el objeto de memoria RM de una IOSurface en VRAM | escape 0xE2 (`NVRM_ESC_SURF_VRAM`), hoy solo la usa NVK |
| R10 | `surface_fence(op, …)` | holds de escritura sobre IOSurfaces (quién dibuja en qué superficie y hasta qué valor) | selector 12 (`NVRMFenceReq`), hoy solo NVK |
| R11 | `telemetry()` | relojes, potencia, temperatura, utilización y VRAM usada (lecturas de RM) | selector 14 (GPU caps) + `NVMETRICS`, sin consumidor en xnu-nvg |

R1-R7 están en uso y demostradas **[DF]**. R8-R11 existen en la referencia para NVK/NVAccel y xnu-nvg no las usa todavía **[P]**. Son las que desbloquean presentación ([05](05-iosurface-presentacion.md)) y recuperación/telemetría ([07](07-inicializacion-recuperacion-telemetria.md)).

### 3.1 Lista blanca de escapes RM (R3)

Hoy **[DF]**: 0x27, 0x29, 0x2a, 0x2b, 0x4a, 0x4e, 0x4f, 0x57, 0x58, 0xce, 0xcf, 200, 201, 210. Más las que el ICD emita por caminos aún no trazados (duplicación de objetos, export/import de memoria para `VK_KHR_external_memory_fd`, attach de GPUs a fd: `nvg_vfd_export_fd`, `nvg_vfd_attach_gpus_fd`). El inventario exacto se saca de las trazas `NVG_REF` de `linux_ioctl_trace.c` sobre MetalTest y se fija como tabla en `include/rmt_abi.h`.

Para `RM_CONTROL` (0x2a) la lista blanca es de **comandos de control** (`cmd`), no solo de la escape. Primer caso conocido (ventana P1 del grupo F, 2026-12-03): `cuInit` llega a RM pero vfd rechaza `NV0000_CTRL_CMD_SYSTEM_GET_BUILD_VERSION` (0x101), que lleva punteros embebidos en sus parámetros. RMT no puede pasar punteros de usuario anidados al kernel tal cual: cada control con punteros embebidos necesita una entrada tipada que copie los búferes apuntados con tamaños acotados (como ya hace vfd con sus controles de solo lectura), o queda rechazado con motivo. El `shm_open` que también falla en esa ventana no es de RMT: es del shim de glibc del runtime ELF compartido. Los controles que xnu-nvg ya conoce como pendientes (0x20808159, 0x20810107 **[P, STAGE-144]**) entran solo con prueba.

## 4. Cuestiones que el contrato debe cerrar

### 4.1 Memoria del proceso (R6)
`ALLOC_OS_DESCRIPTOR` bloquea páginas de usuario para la GPU **[DF]**. El contrato exige: bloqueo con IOMemoryDescriptor de la tarea dueña, desbloqueo al morir el proceso, límite por proceso configurable, y comportamiento con IOMMU/VT-d (la referencia ya distingue `NVRM_SS_NO_DMA`). En el equipo de Isaac (AMD Ryzen) **[P]** no consta si hay IOMMU activa.

### 4.2 Mapeos (R5)
Tipo de caché por objeto (WC para VRAM por BAR1, cacheada para sysmem coherente). La referencia corrige la PAT para WC en máquinas AMD con el parche "Fix PAT" de AMD_Vanilla **[DF, HOW-IT-WORKS]**: un controlador propio debe cumplir el mismo requisito o el rendimiento de escritura en BAR1 cae.

Desde RMT 1.1, `map()` recibe flags: `RMT_MAP_READ_ONLY` (mapeo de solo lectura) y `RMT_MAP_PAGE_ROUNDED` (acepta también el tamaño redondeado a 4 KiB). Sin ese flag, el tamaño del mapeo tiene que ser exactamente el pedido. Un mapeo de cualquier otro tamaño se deshace (unmap y olvido del token) antes de volver, y la llamada falla. Un flag desconocido o un tamaño 0 se rechazan sin llegar al kernel. vfd usa `xnvg-v1` para todos los mapeos por token y para la palabra de capacidades que expone a sus clientes.

### 4.3 Eventos (R7)
Hoy es una cuenta por conexión que xnu-nvg convierte en `poll` para el ICD **[DF, Stage 142]**. Requisito para colas múltiples y async compute: eventos por objeto (al menos por canal o por timeline), para no despertar todos los hilos con cada evento. Es un cambio de contrato (v2) que hay que diseñar con medición; no bloquea v1.

### 4.4 Salud (R8)
Requisito nuevo: cada Xid registrado con código, canal/cliente afectado y marca de tiempo, legible por el proceso afectado y en global. El informe no pudo atribuir los 16 Xid uno a uno porque el código de cada evento no se registra **[IP, informe §8]**.

### 4.5 Objetos compartidos entre procesos
`MTLSharedEvent` entre procesos y la IOSurface necesitan que un objeto RM de un proceso se pueda duplicar en el cliente de otro con un permiso explícito. R9 lo hace para IOSurfaces; para eventos compartidos falta la operación equivalente **[P]**.

## 5. Adaptadores

```
xnu-nvg (vfd)  ──RMT v1──►  adaptador
                              ├─ (legacy-v0 quitado el 19-dic, fila PC4)
                              └─ nvg-kernel: controlador propio futuro (misma tabla, nativa)
```

- `native/rmt_xnvg.c` es el único adaptador; `native/rmt.h` es la interfaz.
- vfd solo llama a `rmt_*`. Cambiar de kernel es cambiar de adaptador, elegido por `caps()`.
- El adaptador `legacy-v0` (kext de la referencia) se quitó el 19-dic (fila PC4): `xnvg-v1` es el único.

## 6. El controlador XNU propio (solo diseño de alto nivel)

Cuando se decida empezarlo, el contrato fija su alcance mínimo:

| capa | origen | nota |
|---|---|---|
| RM + GSP | NVIDIA open-gpu-kernel-modules 620.70.06 (MIT) | el código de NVIDIA no es de la referencia; lo que es de la referencia es el port (`os-xnu*.cpp`, glue) |
| capa OS de XNU | nueva, escrita contra la interfaz `os_*` de open-gpu y la documentación de IOKit | se puede usar el comportamiento observado del port de la referencia como especificación, no su código |
| RMT | nueva | implementa §3 de forma nativa |
| framebuffer, accel, audio | fuera del primer alcance | se quedan en los kexts de la referencia hasta su fase ([08](08-migracion.md)) |

Requisitos que no se negocian: coexistir con el kext de la referencia mediante un selector de arranque (boot-arg) para poder volver atrás, no tocar WindowServer hasta su fase, y pasar la suite de conformidad RMT (§7) antes de servir a ninguna app.

## 7. Suite de conformidad RMT

Una batería que corre contra cualquier adaptador:

1. **Host (sin GPU):** estructuras, tamaños, lista blanca, rechazo de escapes fuera de lista, versionado de `caps()`. Ya existen pruebas de este tipo en `native/test_rm_*.c` **[DC]**.
2. **Hardware (sondas aisladas, en serie, con WindowServer y contadores NVRM comprobados antes y después):** apertura, alloc/free jerárquico, mapeos, `lock_user_pages`, eventos, primera transferencia (Stage 142), limpieza al matar el proceso, 100 ciclos sin fugas.
3. **Criterio:** el adaptador `legacy-v0` debe pasar la suite entera antes de que exista otro, para que la suite sea la especificación y no al revés.
