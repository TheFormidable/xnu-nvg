# K0b. Especificación de comportamiento de la frontera RM↔SO para el controlador XNU propio

> **Histórico** (archivado el 24-dic-2026, antes en `kernel/docs/K0b-especificacion-comportamiento.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

**Parte de:** [docs/historico/diseno/K0-estudio-port.md](K0-estudio-port.md) · **Fecha:** 2026-12-04 · **Estado:** investigación en CPU. Nada se ha compilado para XNU ni se ha cargado.

**Fuente:** la capa SO de Linux de open-gpu-kernel-modules 620.70.06 (`kernel-open/`, MIT) y el *glue* unix del RM (`src/nvidia/arch/nvalloc/unix`). Se leen para extraer hechos (firma, códigos de error, contexto y asignaciones), **nunca para copiar código**.

**Datos:** `kernel/inventory/ogkm-620.70.06-os-behavior.csv`, regenerable con `gen_behavior.py`. Tiene una fila por función, con su fichero Linux, el tipo de retorno, los `NV_STATUS` que puede devolver, si puede dormir, si comprueba su contexto, si asigna memoria y las primitivas Linux que usa.

**Cobertura:** de las 330 funciones relevantes en una GPU de escritorio se encontró la definición de 319. Las 11 restantes son macros o inline de cabecera, o no existen en esta versión, y se revisan en K0c.

## 1. La regla que lo decide todo: el contexto de llamada

El RM llama a la capa SO desde tres contextos:
1. **Hilo:** ioctl del user client, arranque y energía. Puede dormir.
2. **Atómico:** con un spinlock de la capa SO tomado, o dentro de `rm_isr`. En Linux, `rm_isr` se llama en la interrupción dura (`nv.c`, `nvidia_isr`).
3. **Bottom half:** `rm_isr_bh` y las colas de trabajo.

Linux no le pasa el contexto al RM. Cada función de la capa SO lo pregunta con `NV_MAY_SLEEP()` (`!irqs_disabled() && !in_interrupt() && !in_atomic()`) y cambia de comportamiento según la respuesta. **20 funciones dependen de esa respuesta**, entre ellas:

| función | en atómico | en hilo |
|---|---|---|
| `os_alloc_mem` | `kmalloc` atómico, solo hasta el límite de kmalloc; si no hay memoria, `NV_ERR_NO_MEMORY` | `kmalloc` y, si falla, `vmalloc` |
| `os_acquire_mutex`, `os_acquire_semaphore`, `os_acquire_rwlock_*` | `NV_ERR_INVALID_REQUEST`, sin bloquear | bloquean |
| `os_cond_acquire_mutex/semaphore` | trylock; si está ocupado, `NV_ERR_TIMEOUT_RETRY` | igual |
| `os_schedule` | `NV_ERR_ILLEGAL_ACTION` | cede la CPU un tick |
| `os_semaphore_may_sleep` | devuelve la respuesta de `NV_MAY_SLEEP()` | |
| `os_map_kernel_space`, `os_lock_user_pages`, `os_flush_work_queue` y los métodos ACPI | rechazan | operan |

**En XNU no hay una pregunta equivalente que valga en todos los casos.** `ml_at_interrupt_context()` cubre la interrupción, pero no "tengo un spinlock tomado". **Decisión D-K12:** la capa XNU lleva su propio contador de contexto atómico por CPU:
- sube al entrar en `rm_isr` y en cada `os_acquire_spinlock`;
- baja al salir de ellos;
- `may_sleep()` es `!ml_at_interrupt_context() && contador == 0 && interrupciones activas`.

Todas las funciones de la tabla usan esa respuesta y devuelven **exactamente los mismos `NV_STATUS`** que Linux, porque el RM decide su camino según ese código (por ejemplo, reintenta con `NV_ERR_TIMEOUT_RETRY`). **[H]** Hay que confirmar en K0c que `ml_at_interrupt_context` y `ml_get_interrupts_enabled` son KPI exportadas a kexts de terceros en macOS 26.

## 2. Interrupciones (refina D-K6)

`rm_isr` devuelve `NV_OK`, `NV_ERR_NO_INTR_PENDING` o `NV_WARN_MORE_PROCESSING_REQUIRED`; este último significa que hay que ejecutar `rm_isr_bh`. En Linux corre en la interrupción dura y puede asignar memoria de forma atómica (ver `os_alloc_mem`). **En el contexto de interrupción primaria de XNU no se puede asignar memoria**, ni siquiera de forma atómica.

**Decisión D-K13, para la primera fase:**
- `rm_isr` y `rm_isr_bh` se ejecutan en el workloop de un `IOInterruptEventSource` (contexto de hilo, con la MSI enmascarada mientras tanto), no en un filtro;
- el contador de D-K12 marca ese tramo como atómico, para que el RM se comporte igual que en Linux;
- se mide la latencia de R7, las esperas de eventos.

Pasar a `IOFilterInterruptEventSource` solo se justifica si esa latencia es un problema y K0c/K1 demuestran que `rm_isr` no asigna memoria en la práctica. Para eso, la capa cuenta las asignaciones hechas en contexto atómico.

## 3. Especificación por categoría

| categoría | funciones | hechos de Linux que la capa XNU tiene que respetar | realización XNU |
|---|---|---|---|
| sincronización | 44 | 8 duermen y 8 comprueban el contexto. `os_acquire_spinlock` devuelve `NvU64`: el estado de interrupciones anterior (irqsave), que `os_release_spinlock` restaura. Los semáforos son contadores, no mutex | `lck_spin` + `ml_set_interrupts_enabled(FALSE)`, con el estado previo como valor de retorno. `lck_mtx`, `lck_rw` y semáforos de Mach (`semaphore_create`). `os_wait_*`/`os_wake_up` (que es `complete_all`) con `IOLockSleep`/`IOLockWakeup` y una bandera persistente, porque un `wake_up` antes del `wait` no se puede perder |
| memoria DMA y páginas | 38 | Ninguna duerme. `nv_alloc_pages` devuelve `NV_ERR_NO_MEMORY` o `NV_ERR_INVALID_ARGUMENT`. Las páginas contiguas y las de 32/40 bits respetan la máscara DMA del adaptador | `IOBufferMemoryDescriptor::inTaskWithPhysicalMask`, `IODMACommand` (respeta `IOMapper`). Toda asignación pasa por contadores (ya existen en la referencia: `nvrm_dma_live_bytes`) |
| memoria del kernel | 12 | `os_alloc_mem` es la de la tabla del §1; `os_free_mem` tiene que saber de qué asignador vino el bloque (Linux lo marca en el tamaño escondido) | `kalloc_data`/`IOMallocData` en hilo; en atómico, un pool por adaptador reservado de antemano, del que se devuelve `NV_ERR_NO_MEMORY` al agotarse, nunca bloqueo |
| entradas al RM (`rm_*`) | 84 | Las implementa el propio RM (`arch/nvalloc/unix`); la capa SO solo las llama en el contexto correcto. Solo 3 asignan memoria | arranque (`rm_init_rm`, `rm_init_adapter`), `rm_isr`/`rm_isr_bh` (§2), `rm_ioctl` desde el user client RMT (hilo), energía |
| tiempo | 17 | Ninguna duerme. `os_delay_us` es una espera activa válida en atómico. `os_get_monotonic_time_ns` es monótono | `mach_absolute_time` + `absolutetime_to_nanoseconds`; `IODelay` (activa); `IOSleep` solo desde hilo |
| PCI | 17 | Ninguna duerme; los fallos de lectura dan `NV_ERR_NOT_SUPPORTED` | `IOPCIDevice::configRead*/configWrite*`, BARs con `mapDeviceMemoryWithIndex` |
| ACPI | 12 | 4 comprueban el contexto (solo desde hilo): `_DSM`, `_DOD`, `_ROM` y mux | `IOACPIPlatformDevice::evaluateObject` sobre el nodo de la GPU, solo desde hilo |
| mapeos | 9 | `os_map_kernel_space` rechaza en atómico. El tipo de caché viene en el argumento (WC para BAR1) | `IOMemoryDescriptor::map` con `kIOMapWriteCombineCache` o `kIOMapInhibitCache`; requisito PAT (K0 §2.1) |
| hilos, interrupciones y estado | 8 + 8 | `os_queue_work_item` asigna (`NV_ERR_NO_MEMORY`, `NV_ERR_NOT_READY`) y puede llamarse desde atómico; `os_flush_work_queue` solo desde hilo (`NV_ERR_ILLEGAL_ACTION`) | `thread_call_allocate_with_options`, con los elementos tomados del pool del §3 (memoria del kernel) cuando el contexto es atómico; flush con `thread_call_cancel_wait` |
| procesos y seguridad | 11 + 8 | Ninguna duerme | `proc_selfpid`, `kauth_cred_issuser`, estado por conexión del user client |
| memoria de usuario | 2 + `os_lock_user_pages` | `os_lock_user_pages` duerme y fija páginas (`pin_user_pages`); `NV_ERR_INVALID_ADDRESS` si el rango no es válido | `IOMemoryDescriptor::withAddressRange(task)` + `prepare()`, liberado al cerrar la conexión (D-K5) |
| energía | 6 | 2 duermen (`nv_indicate_idle`, audio dinámico) | `IOService::setPowerState` + `rm_power_management` desde hilo |
| firmware | 3 | `nv_get_firmware` duerme (`request_firmware`) | D-K3: `OSKextRequestResource` desde hilo, con comprobación SHA-256 |
| ficheros | 5 | 3 duermen. Linux las usa para ficheros temporales y para leer el firmware o el registro | sin equivalente seguro en un kext: se devuelve `NV_ERR_NOT_SUPPORTED` y se registra la llamada. Si K0d demuestra que alguna se usa, se sustituye por un recurso del bundle |
| registro, consola, libc, plataforma, E/S de puertos, CPU | 32 | Ninguna duerme salvo una de CPU (caché) | `os_log`, boot-args + IORegistry, `bcopy`/`bzero`, instrucciones de puerto x86 |

## 4. Lo que cambia respecto a K0

- **D-K12** (nuevo): contador propio de contexto atómico, del que dependen 20 funciones.
- **D-K13** (refina D-K6): en la primera fase, `rm_isr` va en el workloop y no en el filtro, porque el RM puede asignar memoria en la ISR.
- **D-K14** (nuevo): la capa devuelve los mismos `NV_STATUS` que Linux para cada función y contexto. La conformidad se prueba en el host (Linux, en CI) con un arnés que llama a cada función de la capa XNU en hilo y en contexto atómico simulado, y compara los códigos con la columna `nv_status` del CSV. El arnés solo comprueba códigos de retorno: no simula ni la GPU ni el RM.

## 5. K0d: lo que el kext de la referencia deja sin implementar en uso real (Mac, 2026-12-04, solo lectura de logs)

El kext instalado (`NVRM` 0.1 de la referencia, `/Library/Extensions/NVRM.kext`) registra cada llamada a una función no implementada como `NVRM-xnu: STUB <función>`, no como `NV_XNU_STUB_HIT`. En 3 días de logs solo aparecen **6 funciones**, una vez por arranque, y siempre en los primeros 5 s tras el probe de 10de:2d83:

| stub | categoría | consecuencia para el controlador propio |
|---|---|---|
| `nv_acpi_ddc_method` | ACPI | EDID por ACPI; solo afecta a portátiles. Se puede devolver `NV_ERR_NOT_SUPPORTED` |
| `nv_audio_dynamic_power` | energía | energía del audio HDMI. Hay que implementarlo con la fase de audio |
| `nv_get_device_memory_config` | memoria | NUMA/coherente en Grace. Basta con `NV_ERR_NOT_SUPPORTED` |
| `os_get_acpi_rsdp_from_uefi` | ACPI/plataforma | el RM busca la RSDP por UEFI y luego usa otra vía; hay que comprobar que el valor que se devuelve no cambie lo que encuentra |
| `os_is_init_ns` | procesos | espacio de nombres inicial de Linux: en XNU siempre es `NV_TRUE` |
| `os_lookup_user_io_memory` | memoria de usuario | registrar memoria MMIO de un proceso. Hay que ver con K0c quién lo pide |

Durante la ejecución (MetalTest, la fachada, las ventanas de esa semana) **no se registró ninguna llamada a un stub**. La superficie que la RTX 5050 ejercitaba era la implementada por el driver de referencia. Datos: archivo local del laboratorio anterior (ruta no disponible).

**K0c, requisitos comprobados en el Mac:**
- No hay KDK instalado.
- El SDK es macOS 26.5 (Xcode 26.5) y trae las cabeceras de `Kernel.framework`.
- Apple clang 21.

Para compilar, y obtener así la lista de símbolos, basta con el SDK. El KDK de 25G342 solo hace falta para depurar o simbolizar un pánico (K1).

## 6. K0c, primera parte: la lista exacta de lo que el RM pide al sistema (nube, 2026-12-04)

El RM es independiente del sistema operativo, así que no hace falta el Mac para saber qué le pide. Se compiló `src/nvidia` 620.70.06 sin modificar, con el `make` de NVIDIA, en 58 s y 4 núcleos. Los **438 símbolos sin definir** de `nv-kernel.o` son la lista definitiva de lo que el controlador tiene que dar, como mínimo para que enlace. Sustituye a la clasificación por nombre de K0a.

Datos: `kernel/inventory/ogkm-620.70.06-rm-undefined.{txt,csv}`, regenerables con `gen_rm_undefined.py`. El RM exporta además 180 entradas `rm_*`.

| plan | símbolos | qué significa |
|---|---|---|
| implementar | 221 | `os_*`/`nv_*` relevantes en una GPU de escritorio, con las reglas de §1-§3 |
| stub honesto | 70 | Tegra/SoC, P2P, vGPU, cgroups, NUMA, computación confidencial y UVM. Tienen que existir y devolver `NV_ERR_NOT_SUPPORTED`/`NV_FALSE`, nunca fingir la función. **60 de ellos el inventario los había dado por "no aplica", pero el RM sí los referencia** |
| criptografía | 71 | `libspdm_*` (SHA, HMAC, HKDF, AES-GCM, EC, RSA, X.509). En Linux salen de la API crypto del kernel (`kernel-open/nvidia/libspdm_*.c`). En XNU no hay una API crypto pública para kexts: **D-K15**, implementarlos sobre mbedTLS 3.6.2 (Apache-2.0). Es la versión que nombra el Makefile del RM (`NV_USE_MBEDTLS`), pero no viene en la publicación abierta, así que habría que traerla aparte. Solo los usa SPDM, es decir, la atestación de computación confidencial. Si en uso real no se llaman, la alternativa es dejarlos como stubs honestos y medirlo en K1 |
| NVSwitch/NVLink | 52 | `nvswitch_os_*`, `nvlink_*`: sin hardware de fabric en este equipo, así que son stubs honestos |
| compilador | 13 | `__x86_indirect_thunk_*` (retpolines de los flags de Linux); el build XNU cambia el flag |
| constantes | 4 | tamaño y máscara de página |
| revisar a mano | 7 | `nv_printf`, `nv_dev_vprintf`, `nv_parms`, `nvidia_caps_root`, `out_string`, `os_*_record_for_crashLog` |

Al revés, **25 funciones que el inventario daba por relevantes no las llama el RM** (por ejemplo `nv_dma_map_sgt`, `nv_trigger_gpu_flr` y `os_open_and_read_file`): las usa solo la capa Linux, y una capa XNU no las necesita.

Lo que queda de K0c necesita el Mac:
- compilar lo mismo como Mach-O para el kernel (`-mkernel`, sin retpolines);
- enlazarlo con una capa XNU vacía, con el SDK 26.5 que ya hay en el Mac.

El resultado esperado es esta misma lista, más lo que aporte el ABI de Mach-O.

## 7. Siguiente

- **K0c, segunda parte** (Mac, solo compilación): el RM como Mach-O de kernel enlazado con una capa XNU vacía, y la confirmación de las KPI de D-K12.
- Revisión manual de las 11 funciones sin definición localizada y de las de "otras".
