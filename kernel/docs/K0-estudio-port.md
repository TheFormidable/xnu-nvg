# K0. Estudio del port del controlador XNU desde open-gpu-kernel-modules 620.70.06

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../README.md) y lo que falta en [PENDIENTES](../../docs/PENDIENTES.md).

**Parte de:** diseño de independencia de la referencia (`metal/docs/00-INDICE.md`), pista K · **Fecha:** 2026-12-03 · **Estado:** investigación en CPU. Nada se ha compilado para XNU ni se ha cargado en ningún kernel.

**Autorización (Isaac, 2026-12-03):** diseño e investigación del controlador XNU independiente, la formalización de RMT, las especificaciones de comportamiento, las interfaces RM/GSP y el estudio del port desde los componentes oficiales de NVIDIA. **No** está autorizado sustituir físicamente el kext operativo.

Fuentes: `NVIDIA/open-gpu-kernel-modules`, etiqueta `620.70.06` (commit e6a2e015), la misma versión que el RM/GSP y las librerías de usuario del proyecto. La referencia se usa solo como referencia de comportamiento observado: sus nombres de función y su organización, nunca su código.

## 1. Anatomía de 620.70.06

| árbol | líneas (c/cpp/h) | qué es | para un port a XNU |
|---|---|---|---|
| `src/nvidia` | 1.588.448 | RM independiente del sistema operativo (en Linux, `nv-kernel.o`). En Turing+ con GSP, la mayor parte del RM corre en el firmware y la CPU ejecuta la parte "kernel RM" | se compila sin cambios |
| `src/common` | 497.896 | código compartido (sdk, headers de clases, uproc, nvlink…) | se compila sin cambios |
| `kernel-open/nvidia` | 53.104 | capa OS de Linux: implementa la frontera de §2 para Linux. Incluye NVSwitch, SPDM y Tegra, que aquí no aplican | **es lo que hay que escribir para XNU**; sirve de referencia semántica (doble licencia MIT/GPL, se usa bajo MIT) |
| `src/nvidia-modeset` + `kernel-open/nvidia-modeset` | 110.035 + 3.219 | NVKMS: modos, cabezas, vblank | fase de pantalla, posterior |
| `kernel-open/nvidia-uvm` | 154.800 | memoria unificada de CUDA, muy ligada al gestor de memoria de Linux | fuera de la primera fase; ver §5 D-K11 |
| `kernel-open/nvidia-drm` | 18.690 | integración DRM/KMS de Linux | no aplica |

## 2. La frontera entre el RM y el sistema operativo

Es el contrato exacto que tiene que cumplir un controlador XNU propio:

| lado | sentido | funciones | relevantes en GPU de escritorio | de ellas, con nombre presente en el port de la referencia |
|---|---|---|---|---|
| `os_*` (`os-interface.h`) | RM → SO | 166 | 135 | 125 |
| `nv_*` (`nv.h`) | RM → SO | 188 | 111 | 96 |
| `rm_*` (`nv.h`) | SO → RM | 98 | 84 | 22 (el resto lo llama el propio RM) |

**No aplican en una GPU de escritorio (122):** Tegra/SoC 62, NVLink/P2P/Grace 21, vGPU/GRID 15, cgroups/dmem de Linux 12, NUMA 8, computación confidencial 3, UVM 1.

El inventario completo, función por función, con su categoría, relevancia y presencia en el port de la referencia, está en `kernel/inventory/ogkm-620.70.06-os-boundary.csv` (452 filas), regenerable con `kernel/inventory/gen_os_boundary.py` para cualquier versión de NVIDIA. La clasificación es automática por nombre y se revisa a mano en K0b.

### 2.1 Realización en XNU por categoría (las 246 funciones `os_*`/`nv_*` relevantes, más las 84 entradas `rm_*`)

| categoría | nº | qué pide el RM | realización propuesta en XNU |
|---|---|---|---|
| memoria DMA y páginas | 38 | páginas de sistema (contiguas o no), direcciones de bus, sg-lists, referencias de página | `IOBufferMemoryDescriptor` (con máscara física para contiguas), `IODMACommand` para direcciones de bus, que respeta `IOMapper`/VT-d. En el equipo de Isaac (AMD) macOS no usa IOMMU **[H]** |
| sincronización | 44 | spinlocks, semáforos, rwlocks, condiciones, esperas | `lck_spin`, `lck_mtx`, `lck_rw`, `IOLockSleep`/`IOLockWakeup` |
| memoria del kernel | 12 | asignación, copia, `memset`, mapeos de kernel | `IOMalloc*`/`kalloc`, con contadores propios para detectar fugas |
| entradas al RM | 84 | `rm_init_rm`, `rm_init_adapter`, `rm_isr`, `rm_ioctl`, `rm_shutdown_*`, fallos MMU… | las llama el driver: arranque, interrupciones, user client RMT y energía |
| PCI | 17 | configuración, BARs, capacidades | `IOPCIDevice::configRead/Write*`, `mapDeviceMemoryWithIndex` |
| tiempo | 17 | reloj, retardos, temporizadores | `mach_absolute_time`, `clock_get_calendar_nanotime`, `IODelay`/`IOSleep`, `thread_call` |
| mapeos | 9 | BAR y memoria del sistema en el kernel y en procesos | `IOMemoryDescriptor` + `map()` con `kIOMapWriteCombineCache` para BAR1. Requisito heredado del entorno, no de la referencia: con el parche "Fix PAT" de AMD_Vanilla la entrada WC de la PAT es UC-, y hay que corregirlo o escribir en BAR1 se vuelve lento **[DF, documentado en la referencia]** |
| energía | 6 | suspensión, reanudación, inactividad | gestión de energía de `IOService` (`setPowerState`), `rm_power_management` |
| ACPI | 12 | `_DSM`, `_ROM`, métodos de la plataforma | `IOACPIPlatformDevice::evaluateObject` sobre el nodo ACPI de la GPU |
| procesos y seguridad | 19 | proceso actual, credenciales, acceso privilegiado, datos privados por cliente | `proc_selfpid`, `kauth_cred_issuser`, estado por conexión del user client |
| hilos, interrupciones y estado del dispositivo | 16 | ISR, bottom half, colas de trabajo, kthreads, estado del adaptador | MSI con `IOFilterInterruptEventSource` (parte rápida `rm_isr`), bottom half en un hilo propio, `kernel_thread_start` para la cola |
| registro y logs | 12 | `NVreg_*`, impresión, volcado | boot-args + propiedades del IORegistry; `os_log`/`IOLog` |
| firmware | 3 | `nv_get_firmware` (en Linux, `request_firmware` de `/lib/firmware/nvidia/<versión>/gsp_*.bin`) | ver D-K3 |
| E/S de pantalla | 5 | I²C/DDC, retroiluminación | fase de pantalla |
| otras (CPU, puertos de E/S, plataforma, consola, archivos, libc, memoria de usuario) | 36 | | sin dificultad especial; `os_open_and_read_file` y similares no tienen equivalente directo seguro en un kext (ver D-K3) |

## 3. El port de la referencia como referencia de comportamiento

- Son unas 14.500 líneas en `kexts/NVRM` (`os-xnu.cpp`, `os-xnu2.cpp`, `nv_xnu_*.cpp`, `NVRM.cpp`, más la política propia: fences, superficies, energía, BAR).
- Implementa o da nombre a 125 de las 135 funciones `os_*` relevantes y a 96 de las 111 `nv_*`. Las que no aparecen por nombre (por ejemplo `os_open_and_read_file`, `nv_dma_map_sgt`, `nv_trigger_gpu_flr`, `nv_acpi_method`) pueden no llamarse nunca en esta GPU o estar resueltas por otra vía; se comprueba en K0d.
- Tiene un mecanismo de "stub" que registra cada llamada a una función no implementada (`NV_XNU_STUB_HIT`). **Leer en el Mac qué stubs se disparan en uso real** es la forma más barata de saber qué parte de la frontera ejercita de verdad la RTX 5050 (K0d, solo lectura de logs).
- **No hay port de UVM:** las entradas UVM son stubs. Ver D-K11.

## 4. Lo que el controlador propio tiene que ofrecer hacia arriba

Es el RMT de `metal/docs/04-contrato-xnu-nvg-kernel.md` y de `include/rmt_abi.h`: R1-R7 ya en uso por xnu-nvg y R8-R11 nuevas (salud con Xid por evento, IOSurface compartida, holds de escritura, telemetría). El controlador propio aplica en el kernel la lista blanca de escapes (`RMT_CAP_ESC_ALLOWLIST`), cosa que la referencia no hace.

## 5. Decisiones de diseño propuestas

| # | decisión | motivo |
|---|---|---|
| D-K1 | Compilar `src/nvidia` y `src/common` **sin modificarlos**, fijados a la misma versión que el userland (620.70.06) | el RM es de NVIDIA (MIT); cambiarlo rompe la correspondencia con GSP y con las librerías de usuario |
| D-K2 | Capa OS nueva para XNU escrita desde los headers de NVIDIA (contrato), la implementación de Linux en `kernel-open` (semántica, bajo MIT) y la documentación de IOKit; la referencia solo como comportamiento observado | independencia real con riesgo técnico acotado |
| D-K3 | **Firmware GSP:** dentro del bundle del kext y leído con `OSKextRequestResource`, con SHA-256 comprobado contra el manifiesto; alternativa: que un cargador de usuario lo entregue por el user client antes del arranque del RM | XNU no tiene `request_firmware`; abrir archivos arbitrarios desde un kext no es una KPI pública. **[H]** comprobar que `OSKextRequestResource` funciona con kexts del Auxiliary Kernel Collection en macOS 26 y con el tamaño del firmware |
| D-K4 | RMT nativo en el user client, con lista blanca de escapes y de comandos de control aplicada en el kernel | hoy un proceso sin privilegios puede pasar cualquier escape al RM |
| D-K5 | Toda la memoria de proceso por `IOMemoryDescriptor` de la tarea dueña y liberada al cerrar la conexión | propiedad por conexión (RMT §2.3) |
| D-K6 | Interrupciones MSI con un filtro mínimo (`rm_isr`) y el resto en un hilo propio | latencia de las esperas de eventos (R7) |
| D-K7 | Primero RM + GSP + RMT, sin pantalla. NVKMS, framebuffer, acelerador (IOSurface) y audio después, cada uno con su fase | reduce la primera superficie a lo que necesita xnu-nvg |
| D-K8 | Convivencia: una sola GPU tiene un solo dueño por arranque. El driver propio solo hace `probe` con un boot-arg propio (`nvgrm=1`) y la referencia se aparta con el suyo (`-nvoff`). Sin cambio en caliente | volver atrás es reiniciar con la entrada de OpenCore anterior |
| D-K9 | Nombres provisionales: kext `NVGRM.kext`, servicio IOKit distinto de `NVRM`, adaptador RMT `nvg-kernel` | xnu-nvg elige el adaptador por `RMT_OP_CAPS`, sin depender del nombre |
| D-K10 | Investigar como opción, sin comprometerla: el RM en una extensión **PCIDriverKit** (espacio de usuario) | un fallo del RM no tumbaría el kernel. Pero IOSurface, IOAccelerator e IOFramebuffer exigen kexts, y no se sabe si DriverKit da las interrupciones y el DMA que el RM necesita **[H]** |
| D-K11 | **UVM fuera de la primera fase**, y aviso al grupo F | en Linux, CUDA abre `/dev/nvidia-uvm` y `nvidia-uvm` son 155k líneas muy ligadas al gestor de memoria de Linux. La referencia no tiene port de UVM (solo stubs). Qué parte mínima de UVM necesita `libcuda.so.1` para RT/NGX es la pregunta crítica del grupo F **[P]** |

## 6. Fases de K0 (todas sin cargar nada en el kernel)

| fase | trabajo | dónde | estado |
|---|---|---|---|
| K0a | inventario de la frontera RM↔SO | nube | **hecho**: este documento y el CSV |
| K0b | especificación de comportamiento por categoría: semántica, códigos de error, contexto permitido (si se puede llamar en interrupción o con un spinlock tomado), propiedad de la memoria | nube | siguiente |
| K0c | esqueleto de compilación: `src/nvidia` + capa OS vacía, compilado con el SDK y el KDK de macOS 26. Los símbolos que falten al enlazar dan la lista definitiva de lo que hay que implementar | Mac, **solo compilación**, nunca `kextload` | pendiente de una sesión en el Mac |
| K0d | censo de stubs: qué funciones no implementadas llama el kext de la referencia en uso real (logs `NV_XNU_STUB_HIT`) y qué `os_*`/`nv_*` se ejercitan | Mac, solo lectura de logs | pendiente |
| K1+ | carga física en una entrada de arranque alternativa | Mac | **no autorizado** hasta cumplir las condiciones de estabilidad |

## 7. Riesgos

| riesgo | efecto | mitigación |
|---|---|---|
| Apple retira KPIs de kexts de terceros en versiones futuras de macOS | el driver deja de cargar | KPIs públicas solamente; estudiar D-K10 |
| SIP/AMFI y firmas en el Auxiliary Kernel Collection | carga del kext | la misma configuración que ya usa la referencia; documentar sus requisitos sin copiarlos |
| fallos del RM en el kernel | pánico del sistema | K1 solo con arranque alternativo y vuelta atrás por OpenCore |
| UVM para CUDA | grupo F bloqueado en el kernel | D-K11: medirlo en el lado de usuario antes de diseñar nada de kernel |
| versiones de NVIDIA | cada versión exige recompilar el RM y revisar la frontera | inventario regenerable con el mismo script; el CSV lleva la versión en el nombre |
