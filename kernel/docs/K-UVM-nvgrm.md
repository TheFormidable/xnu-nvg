# K-UVM. `/dev/nvidia-uvm` sobre NVGRM (CUDA, RT y NGX sin la referencia)

> **Nota (22-dic-2026):** UVM está implementado y CUDA validado en la RTX 5050 sobre 620.85.02 (37 PASS). Las secciones que dicen que no hay código son el diseño original; ver [CUDA-UVM.md](../../docs/CUDA-UVM.md). El estado actual está en el [README](../../README.md) y lo que falta en [PENDIENTES](../../docs/PENDIENTES.md).

**Parte de:** [docs/historico/diseno/K0-estudio-port.md](../../docs/historico/diseno/K0-estudio-port.md) (responde a D-K11) · **Fecha:** 2026-12-04 · **Grupo:** F
**Estado:** diseño y medida. No hay código de kernel todavía, no se ha cargado nada y nada está validado sobre NVGRM.

## 1. Por qué hace falta

En la RTX 5050, CUDA, ray tracing (rtcore), las extensiones NVX y NGX/DLSS pasan por `libcuda.so.1`. Su `cuInit` abre
`/dev/nvidia-uvm` y sin él falla: en f2/f3 (2026-12-03) fue el bloqueo confirmado. Con el kext de pruebas del stick
(NVGUVM ABI 2: `nvidia-uvm` entero dentro de un kext de la referencia, sobre el RM de la referencia) todo pasa en la 5050:
ray query, PTX por NVX, NGX, DLSS SR, DLAA, RR, FG y MFG (rondas ngx3a–3e, par1a y res1a–1c de este mismo día).

NVGRM (K1) no tiene UVM: el RM lo trae compilado, pero `kernel-open/nvidia/nv_uvm_interface.c` y `nvidia-uvm` no
están en el kext, y los puntos UVM de la capa XNU son stubs (K0b §6). Isaac quiere el camino completo **sin depender de
la referencia**, así que NVGUVM y su capa `lkc` (licencia PolyForm-Noncommercial de la referencia) no sirven como base: hay que
escribir lo nuestro.

## 2. D-K11 medido: qué UVM usa libcuda en nuestras cargas

Trazas `NVG_UVM` de la ruta del invitado (`native/guest_entry.c`, cada ioctl UVM que hace el proceso), con NVGUVM ABI 2
en el stick, en las cargas reales de la 5050 (RT ray query, PTX por NVX, NGX completo con SR, DLAA, RR, FG y MFG):

| ioctl | número | ngx3e | res1c (5 ciclos NGX) | par1a (2 procesos) |
|---|---|---|---|---|
| `UVM_INITIALIZE` | 0x30000001 | 1 | 1 | 1 por proceso |
| `UVM_MM_INITIALIZE` | 75 | 1 | 1 | 1 por proceso |
| `UVM_PAGEABLE_MEM_ACCESS` | 39 | 1 | 1 | 1 por proceso |
| `UVM_REGISTER_GPU` | 37 | 1 | 1 | 1 por proceso |
| `UVM_REGISTER_GPU_VASPACE` | 25 | 1 | 5 | 2 por proceso |
| `UVM_UNREGISTER_GPU_VASPACE` | 26 | 1 | 5 | 2 por proceso |

Nada más: ni memoria gestionada (`cudaMallocManaged`), ni canales registrados en UVM, ni ioctls de fallos, ni
`UVM_MAP_EXTERNAL_ALLOCATION`. `UVM_MM_INITIALIZE` responde rmStatus 0x10006 con `SANDBOX_RUNTIME=1` (el servidor
cuda-uvmfd no se monta), y libcuda lo tolera.

**Conclusión de la medida:** para las cargas de juego que tenemos, la superficie que libcuda ejerce es pequeña. Pero
`UVM_REGISTER_GPU` y `UVM_REGISTER_GPU_VASPACE` no son triviales dentro de `nvidia-uvm`: retienen la GPU (sesión RM,
canales internos de UVM, buffers de fallos replayable y no replayable, el gestor de páginas) y duplican el espacio de
direcciones del RM con su árbol de tablas de páginas. Además, en cuanto un juego use memoria gestionada o haya un fallo de
página de GPU en un canal registrado, entra el resto de UVM.

## 3. Opciones

**A. `nvidia-uvm` de NVIDIA entero dentro de NVGRM, con una capa de compatibilidad propia.** (Recomendada)
- `kernel-open/nvidia-uvm` 620.70.06 tiene licencia MIT (cabecera de cada fichero): se puede compilar en el kext, sin
  modificarlo, igual que el RM (D-K1).
- Lo que falta es nuestro y se escribe desde cero, sin código GPL de Linux ni de `lkc`:
  1. **Capa de compatibilidad Linux para `nvidia-uvm`** («ukc»): las APIs del núcleo de Linux que usa (119 cabeceras
     `linux/*` y `asm/*` distintas): asignación, `struct page`, mapeos de kernel, DMA, `copy_{from,to}_user`, `mm_struct`
     y `vm_area_struct` mínimos, colas de trabajo, kthreads, spinlocks y mutex, semáforos, rbtree e interval tree,
     radix tree, bitmaps, atomics, `wait_queue`, temporizadores, `ktime`, `printk`. Cada una se comporta como Linux sin la
     función cuando XNU no la tiene (HMM, NUMA, `mmu_notifier` si no se usa, ATS/SVA), igual que la capa XNU del RM.
  2. **`nv_uvm_interface` para NVGRM** (revisado en §7: el `nv_uvm_interface.c` de NVIDIA es MIT y se compila sin
     modificar; lo nuestro se reduce a lo que pide de `nv.c`): las 79 funciones `nvUvmInterface*` que `nvidia-uvm`
     llama, sobre las 77 `rm_gpu_ops_*` del RM ya compilado, con la pila y el estado de NVGRM (`nvxnu_*`) en lugar de `nvidia_stack_t` y
     `nv_linux_state_t`. Más `nvUvmInterfaceRegisterUvmCallbacks` y la llamada a `nv_uvm_event_interrupt` desde el ISR de
     NVGRM, como hace `nv.c` (línea 3105) en Linux, para que los fallos de página de GPU lleguen a UVM.
  3. **User client `XnuNvgUVM`** en NVGRM, con el mismo contrato que ya usa el invitado (`native/uvm_fd.c`): apertura por
     proceso, selector `SET_FD` (el número que el invitado dio al descriptor, para `UVM_MM_INITIALIZE.uvmFd`), y un
     selector por ioctl con la dirección de los parámetros en la tarea (UVM copia dentro y fuera). Una propiedad
     `XnuNvgUVMABI`. `uvm_fd.c` elige `XnuNvgUVM` cuando existe el servicio `XnuNvgRM`, igual que `nvrm_backend.c` elige
     xnvg-v1; el resto del invitado no cambia.
  4. **mmap de `/dev/nvidia-uvm`** (lo usa la memoria gestionada y las herramientas): selector de mapeo como el R5 de
     XnuNvgRMT. No hace falta para la tabla de §2, así que va en un tramo posterior, rechazado con su errno hasta entonces.
- Ventaja: comportamiento de UVM de NVIDIA, no una reimplementación. Todo lo que CUDA pida más adelante ya está.
- Coste: una capa de compatibilidad de unas 4–6 mil líneas más la interfaz (~1.800), y depurar `nvidia-uvm` en XNU.

**B. Solo las seis ioctls de §2, escritas por nosotros.** Rechazada: tendríamos que reimplementar `REGISTER_GPU` y
`REGISTER_GPU_VASPACE` con todos sus efectos (retención, canales de UVM, fallos), o fingirlos. Lo primero es reescribir
UVM; lo segundo choca con «nunca simules capacidades». En el experimento U1 del stick (`tools/cuinit/runs/u1`) solo se enrutaban
`INITIALIZE`, `MM_INITIALIZE`, `PAGEABLE_MEM_ACCESS` y `DEINITIALIZE`, y el device NVX no se creó (vkCreateDevice -3).
La tabla de §2 muestra que lo que falta es justo lo pesado.

## 4. Tramos de A, cada uno probado antes del siguiente

| Tramo | Qué | Dónde se prueba |
|---|---|---|
| U0 | inventario exacto de símbolos que `nvidia-uvm` 620.70.06 pide al núcleo (enlace con `ld -r` contra nada, como K0e hizo con el RM) | nube, sin GPU |
| U1 | capa ukc por familias (memoria, sincronización, colas, árboles, tiempo), cada una con pruebas en el host | nube, sin GPU |
| U2 | `nv_uvm_interface` para NVGRM y los callbacks del ISR; `nvidia-uvm` compila y enlaza dentro de NVGRM | Mac, solo compilar |
| U3 | user client `XnuNvgUVM` y la selección en `uvm_fd.c`; pruebas de contrato en el host | nube y Mac sin GPU |
| U4 | arranque K1 con UVM: `UVM_INITIALIZE`, `REGISTER_GPU`, `REGISTER_GPU_VASPACE`, cuInit (fase 4 de rt_probe) | stick K1, ventana GPU |
| U5 | RT ray query, PTX por NVX, NGX completo (fases 3479) y concurrencia (`tools/cuinit/par.sh`) sobre NVGRM | stick K1, ventana GPU |

Reglas de siempre: no se parchean las librerías de NVIDIA, no se toca WindowServer, no se quita ninguna validación,
contadores y guarda antes y después, y nada se anuncia sin demostrarlo en la 5050.

## 5. Lado de usuario ya preparado

- Rama `stage149-nvgrm`: `stage149-uvm-abi2` (CUDA, NGX y DLSS validados sobre el RM de la referencia) fusionada con
  `claude/nvgrm-k1` (adaptador RMT xnvg-v1). El tráfico RM de libcuda, rtcore y NGX ya va a NVGRM cuando está
  registrado `XnuNvgRM`. Sin compilar todavía: el Mac está en pausa en el arranque K1.
- Sobre NVGRM, mientras no exista §3.A, `/dev/nvidia-uvm` da `ENODEV` (no hay servicio) y cuInit falla con su error
  real. Vulkan sin RT/NVX no carga libcuda (fase P2 de rt_probe), así que sigue funcionando.

## 6. Contrato del user client `XnuNvgUVM` (ABI 1)

Es el que el invitado ya habla con NVGUVM ABI 2 (`native/uvm_fd.c`), para que nada por encima cambie:

- Servicio IOKit `XnuNvgUVM`, con la propiedad numérica `XnuNvgUVMABI` = 1. `uvm_fd.c` lo usa solo si hay un servicio
  `XnuNvgRM`, y entonces nunca NVGUVM: el kernel de UVM tiene que ser el dueño de los clientes RM que nombran las ioctls.
- `IOServiceOpen(type 0)`: una apertura de `/dev/nvidia-uvm` (un `struct file` de `nvidia-uvm`) por conexión. Como
  usuario, nunca root. El cierre de la conexión es el `release` del fichero y espera a las ioctls en curso.
- Selector `0xFFFF0001` (SET_FD), un escalar de entrada: el número de descriptor que el invitado dio a esta apertura, una
  sola vez (`EBUSY` si se repite). `UVM_MM_INITIALIZE.uvmFd` y `UVM_TOOLS_*.uvmFd` lo usan para encontrar el fichero.
- Cualquier otro selector es el comando de la ioctl (`UVM_INITIALIZE` 0x30000001, `UVM_IOCTL_BASE(i)` = i), con un
  escalar de entrada (la dirección de los parámetros en la tarea; `nvidia-uvm` copia dentro y fuera con
  `copy_from_user`/`copy_to_user`) y uno de salida (el valor de retorno de `unlocked_ioctl`: 0 o un errno negativo de
  Linux). Los errores de IOKit son del transporte, no de UVM.
- Pendiente (tramo posterior): el mapeo de la conexión (mmap de `/dev/nvidia-uvm`), con selector propio como el R5 de
  XnuNvgRMT. Hasta entonces, `ENODEV`/`EINVAL` reales, nunca un mapeo fingido.

`native/uvm_fd.c` ya elige el servicio así (rama `stage149-nvgrm`), sin compilar todavía.

### 6.1 Lado kernel escrito (U3), sin compilar todavía

- `kernel/xnu/include/nvxnu_uvm.h`: lo que el backend de UVM (U2) da al kext, como `uvm_init`/`uvm_exit` y las
  `file_operations` de `/dev/nvidia-uvm` (`open`, `unlocked_ioctl`, `release`), más `bind_fd` para que el `fget` de
  `UVM_MM_INITIALIZE.uvmFd` encuentre el fichero. Tipos de C sin cabeceras, como `nvxnu_glue.h`.
- `kernel/xnu/src/nvxnu_uvm_conn.c`: lo que hace una conexión con cada llamada (contrato de §6), en C puro.
  `kernel/xnu/host/test_uvm_conn.c` lo prueba en el host con un registrador de llamadas (no es UVM ni GPU), y
  `host/run_conformance.sh` lo ejecuta.
- `kernel/xnu/src/nvxnu_uvm_absent.c`: el backend mientras `nvidia-uvm` no está en el kext. Responde como Linux sin
  `nvidia-uvm.ko` (`-ENODEV`), así que el servicio no se publica. U2 lo sustituye y lo borra.
- `kernel/xnu/kpi/nvxnu_uvm_service.{h,cpp}`: el nub `XnuNvgUVM` (propiedad `XnuNvgUVMABI` = 1, `IOUserClientClass`
  `XnuNvgUVMC`) y sus conexiones. El nub cuelga del `XnuNvgRM` de la GPU y solo se publica si `nvxnu_uvm_start` da 0;
  `XnuNvgRM::stop` lo retira antes de quitar el dispositivo: espera a que se cierren todas las aperturas y llama a
  `uvm_exit`, como `nvidia-uvm.ko` se descarga antes que `nvidia.ko`. Cada conexión espera a sus ioctls en curso antes
  del `release`, y una conexión usada desde otra tarea que no la abrió se rechaza (`kIOReturnNotPermitted`), porque la
  dirección de los parámetros es de la tarea que abrió.
- `build_layer.sh` compila `nvxnu_uvm_service.cpp` en el Mac; `src/*.c` ya se compilaba entero.

## 7. Mapa de U2: `nv_uvm_interface` sobre NVGRM (leído en 620.70.06, sin compilar)

**Cambio respecto a §3.A.2: `kernel-open/nvidia/nv_uvm_interface.c` también es MIT** (cabecera SPDX) y se compila sin
modificar, igual que `nvidia-uvm`. No hay que escribir las 79 `nvUvmInterface*`. Ese fichero solo pide fuera de las
`rm_gpu_ops_*` (que el RM de NVGRM ya trae) lo siguiente, medido con un recuento de llamadas en el fuente:

| Lo que pide | Qué es en Linux (`nv.c`, `nv-pci.c`) | Qué es en NVGRM |
|---|---|---|
| `nv_kmem_cache_alloc_stack` / `free_stack` (44/47 usos) | pila alternativa del RM | en x86_64 no hay pilas alternativas: NULL con éxito, como ya hace `nvxnu_modeset.c` |
| `nvidia_dev_get_uuid` | busca la GPU por UUID, `nv_open_device` y `rm_set_external_kernel_client_count(TRUE)` | `nvxnu_device_open` más el mismo contador, como el `nvidia_dev_get` de `nvxnu_modeset.c`, buscando por `rm_get_gpu_uuid_raw` en la lista de GPUs |
| `nvidia_dev_put_uuid` | `nv_close_device` y contador a FALSE | `nvxnu_device_close` y el contador |
| `nvidia_dev_block_gc6` / `unblock_gc6` | `rm_ref_dynamic_power` / `rm_unref_dynamic_power` (FINE) | lo mismo: NVGRM ya llama a `rm_ref_dynamic_power` en `start_device` |
| `nvidia_dev_get_pci_info` | `struct pci_dev *` de la GPU y el rango DMA direccionable | el `struct pci_dev` de ukc tiene que envolver el dispositivo DMA de NVGRM (`nvxnu_pci`), porque UVM mapea con `dma_map_page(&pci_dev->dev, ...)`. **Punto de unión entre ukc (U1) y NVGRM**; el rango sale de `nv->dma_dev` |
| semáforos `up`/`down`, `atomic_long_*`, `READ_ONCE`, `on_each_cpu`, `NV_MAY_SLEEP`, `WARN_ON`, `EXPORT_SYMBOL` | núcleo de Linux | ukc (`on_each_cpu` lo usa `flush_top_half` para esperar a los ISR en curso) |

Y en la otra dirección, lo que NVGRM tiene que llamar:

- `nv_uvm_init` / `nv_uvm_exit` en el arranque y la parada del módulo (`nvxnu_module_start`/`stop`), como `nv.c` líneas
  989 y 1099. Es distinto de `uvm_init`, el de `nvidia-uvm`, que es nuestro `nvxnu_uvm_start` y registra los
  callbacks con `nvUvmInterfaceRegisterUvmCallbacks`.
- En el ISR (`gpu_interrupt` de `src/nvxnu_device.c`): `nv_uvm_event_interrupt(nv_get_cached_uuid(nv))` antes de
  `rm_isr`, con el mismo orden que `nvidia_isr` (línea 3088 `rm_gpu_handle_mmu_faults`, luego 3105 UVM, luego
  `rm_isr`). Cuenta como manejada si UVM devuelve `NV_OK`.
- `nv_schedule_uvm_isr`, `nv_schedule_uvm_drain_p2p` y `nv_schedule_uvm_resume_p2p` hoy son stubs generados
  (`gen/nvxnu_stubs_os.c`). Con UVM enlazado pasan a llamar a `nv_uvm_event_interrupt`, `nv_uvm_drain_P2P` y
  `nv_uvm_resume_P2P` como `nv.c` líneas 1443–1461.
- `nv_uvm_suspend` / `nv_uvm_resume` en suspensión y reanudación (líneas 5015 y 5090). NVGRM no hace PM todavía, así
  que no hay llamador; se anotan para cuando lo haga.

Con esto U2 queda en: compilar `nv_uvm_interface.c` y `nvidia-uvm` sobre ukc, más un fichero nuestro
(`src/nvxnu_uvm_dev.c`) con las cinco `nvidia_dev_*` y las dos pilas, el cambio del ISR, los tres `nv_schedule_uvm_*`
y el sustituto de `src/nvxnu_uvm_absent.c`, que llama a `uvm_init`/`uvm_exit` y a las `file_operations` de
`/dev/nvidia-uvm`. Nada de esto está compilado ni probado.

## 8. U0 y U1 hechos (nube, sin GPU)

**U0.** `kernel/uvm/u0/build_uvm_linux.sh` compila `nvidia` + `nvidia-uvm` 620.70.06 contra cabeceras reales de Linux
6.8 (`NV_KERNEL_MODULES="nvidia nvidia-uvm"`: el conftest de `nvidia-uvm` solo no sale bien) y
`gen_uvm_inventory.py` clasifica cada símbolo indefinido. Resultado en `kernel/inventory/ogkm-620.70.06-uvm-*`: 340
símbolos. 79 son la interfaz (`nvUvmInterface*`, que pone `nv_uvm_interface.c`), 153 los implementa ukc, 25 son inline
de ukc, 20 los emite el compilador, 49 son de funciones que XNU no tiene (HMM, mmu_notifier, NUMA, dma-buf, SVA) y 14
solo de pruebas.

**U1.** `kernel/uvm/ukc` (README propio): cabeceras, respuestas de conftest y 17 fuentes, todo propio y Apache-2.0.

- Puerta (`build_uvm_ukc.sh`): los 117 fuentes de `nvidia-uvm` más `nv_uvm_interface.c` compilan **sin modificar**
  como objetos x86_64 de kernel macOS, y ukc compila igual. Al juntarlo todo solo quedan 143 nombres sin definir, todos
  en `u2-symbols.txt`: el núcleo (`memcpy`, `memset`, `memcmp`, `__stack_chk_*`), la KPI de NVGRM y lo de U2. Ninguno
  pertenece a ukc. Ningún global de ukc choca con el núcleo (D-K23). Se comprobó también contra las listas de exports
  de XNU (`config/*.exports`): de ahí salió `msleep`, que ahora es `ukc_msleep`.
- Pruebas en el host (`host/run_ukc_host.sh`, ASan y UBSan): árbol rojo-negro (invariantes), árbol radix, bitmaps
  contra una referencia bit a bit, cadenas, `kstrto*`, `jhash` con los vectores de lookup3, `sort`, contexto atómico,
  mutex, rwsem, semáforos, bits de espera y spinlocks con 6 kthreads, colas de espera con timeout y con señal,
  workqueues, delayed work y temporizadores, kmalloc y su reserva atómica, `kmem_cache`, páginas (orden 0–4,
  `virt_to_page`, `pfn_to_page`, referencias de cola, `lock_page`), vmalloc, vmap, mm y copias de usuario, chardev,
  `fget` y cierre, procfs con `seq_file` grande y DMA por el dispositivo envuelto. 162 ejecuciones seguidas sin fallos,
  también con 1 y 2 CPU.
- Decisiones nuevas respecto a §3.A: los temporizadores son una lista propia con un hilo de ukc, no uno de XNU por
  temporizador (así no se pierde nada si se libera la estructura, y se puede armar en contexto atómico). `CONFIG_PROC_FS`
  está activado porque `uvm_perf_thrashing.c` no compila sin él, y su árbol procfs es real aunque no esté montado.

**Lo que pasa a U2** (además de §7): las cuatro `ukc_kpi_*` en el lado XNU (`signal_pending` del proceso,
`on_each_cpu` por IPI, `yield`, ranura de `preempt_disable` por CPU), llamar a `ukc_init`/`ukc_exit` alrededor de
`uvm_init`/`uvm_exit`, envolver el `struct pci_dev` de la GPU con `ukc_pci_dev_wrap` para `nvidia_dev_get_pci_info`, y
en cada llamada del user client `ukc_task_enter_user(task, pid, euid)`, luego `ukc_file_*`, luego `ukc_task_exit_user`.
Todo esto se compila en la nube. Funcionar solo se puede comprobar en la 5050 (U4).

## 9. U2 hecho (nube, sin GPU)

U2 une `nvidia-uvm` con NVGRM. Todo compila en la nube. Funcionar solo se demuestra en la 5050 (U4).

**Lado NVGRM (`kernel/xnu/src/nvxnu_device.c`).** Lo que `nv.c` y `nv-pci.c` dan a `nv_uvm_interface.c` en Linux,
leído del 620.70.06 y escrito de nuevo:

- `nv_uvm_init`/`nv_uvm_exit` en `nvxnu_module_start`/`stop`, donde los llama `nvidia_init_module`: después del
  estado del módulo y antes de cualquier probe; al parar, antes de `nv_module_exit`. Van a través de
  `nvxnu_uvm_layer_init`/`exit`, que arrancan ukc antes y lo paran después.
- La mitad superior de UVM en `gpu_interrupt`, después de `rm_gpu_handle_mmu_faults` y antes de `rm_isr`, como
  `nvidia_isr`. Una interrupción que UVM atiende no cuenta como no atendida. Diferencia: sin UUID en caché no se
  pregunta a UVM, porque UVM registra las GPU por UUID y Linux le pasaría NULL.
- `nv_schedule_uvm_isr`, `nv_schedule_uvm_drain_p2p` y `nv_schedule_uvm_resume_p2p` (los llama el RM desde `os.c`).
  Salen de los stubs generados (`gen_stubs.py`, `IMPLEMENT_INSTEAD`), igual que `nv_uvm_suspend`/`resume`.
- `find_uuid` y `find_uuid_candidate`, con el cerrojo de dispositivos y el `ldata_lock` de la GPU, y con ellas
  `nvidia_dev_get_uuid`, `put_uuid`, `block_gc6` y `unblock_gc6`. Para eso `nvxnu_device_open`/`close` se separan en
  `open_locked`/`close_locked`, con el mismo comportamiento. Diferencia: si una GPU sigue sin UUID después de abrirse,
  Linux avisa y vuelve a buscar, y encontraría la misma GPU para siempre; aquí se cierra y devuelve `-ENODEV`.
- `nv_ats_supported` y `nv_non_ats_device_present` se fijan al final del probe, como en `nv-pci.c`. La 5050 en macOS
  no tiene ATS. `nvidia_stack_t_cache` existe pero queda NULL: `rm_is_altstack_in_use()` es falso en x86_64.
- `nvxnu_uvm_gpu_dma`: la mitad NVGRM de `nvidia_dev_get_pci_info`. Da el IOPCIDevice por el que mapea el RM y su
  ventana DMA.

**Lado ukc (`kernel/uvm/glue/nvxnu_uvm_glue.c`).** Ocupa el lugar de `nvxnu_uvm_absent.c` cuando se enlaza UVM:

- `nvxnu_uvm_layer_init` llama a `ukc_init` y luego a `nv_uvm_init`.
- `nvxnu_uvm_start`/`stop` son `uvm_init`/`uvm_exit` (`ukc_module_init`/`exit`). Buscan el chardev `nvidia-uvm`,
  menor 0.
- `nvidia_dev_get_pci_info` envuelve una vez por GPU el IOPCIDevice como `struct pci_dev` (`ukc_pci_dev_wrap`), con
  los BAR y sus flags como los guarda Linux, y en cada llamada ajusta la máscara DMA al límite que haya puesto el RM.
- `open`, `ioctl` y `bind_fd` corren en el hilo del proceso que llama, dentro de
  `ukc_task_enter_user(proc, pid, euid)`. `release` no entra porque es el último `fput`, que en Linux puede correr en
  cualquier tarea.

**Lado XNU (`kpi/nvxnu_kpi_xnu.c`).** Las cuatro `ukc_kpi_*`:

| Función | Implementación |
|---|---|
| `signal_pending` | `proc_issignal(proc_selfpid(), …)`, con todas las señales o solo SIGKILL |
| `on_each_cpu` | `mp_rendezvous_no_intrs` (`Unsupported.x86_64.exports`) |
| `yield` | `thread_block(THREAD_CONTINUE_NULL)` |
| ranura de `preempt_disable` | una por CPU, indexada por `cpu_number()` |

Este fichero solo compila contra Kernel.framework, así que hay que probarlo en el Mac.

**Kext.** `kernel/k1/build_kext.sh OGKM OUT --uvm` pasa la puerta U1 y enlaza `nvidia-uvm`, `nv_uvm_interface.c`,
ukc y el glue en lugar de `nvxnu_uvm_absent.o`. Deja fuera el `nvstatus.o` de `nvidia-uvm`, que es el mismo
`nvstatus.c` que ya enlaza el RM. Sin `--uvm` sale el kext de antes, sin `/dev/nvidia-uvm`. En ese caso
`nvxnu_uvm_absent.c` responde como un `nvidia.ko` compilado sin `NV_UVM_ENABLE`:

- UVM nunca atiende la interrupción.
- El drenado P2P da `NV_ERR_NOT_SUPPORTED`.
- `nv_uvm_suspend`/`resume` dan `NV_OK`.

**Pruebas.**

- Conformidad en el host (`kernel/xnu/host/run_conformance.sh`): 496/0. Cubre el orden de arranque y parada con UVM,
  el fallo de `nv_uvm_init`, UVM antes de `rm_isr`, las tres `nv_schedule_uvm_*`, `nvidia_dev_*_uuid` con y sin UUID
  en caché, el contador de clientes externos, GC6, la ventana DMA y el flag de no-ATS.
- Pruebas de ukc en el host: PASS.
- Puerta U1 con el glue: 118/118. Enlace: 148 nombres, todos en `u2-symbols.txt`. D-K23: 0 choques, también contra
  los exports de XNU.
- `kernel/uvm/check_u2_link.sh K0C LAYER UVM [XNU_EXPORTS]` junta los objetos que enlazaría `--uvm` sin enlazar.
  Resultado: 0 globales duplicados con UVM. Fuera de `nvxnu_kpi_*`/`ukc_kpi_*` solo quedan seis nombres sin definir
  (`memcpy`, `memset`, `memcmp`, `__bzero`, `__stack_chk_fail`, `__stack_chk_guard`), y libkern exporta los seis.
  Todas las `rm_gpu_ops_*` las define el RM.

**Falta en el Mac:**

1. `build_layer.sh` para compilar las `ukc_kpi_*` del lado XNU.
2. `build_kext.sh --uvm`: enlace real, `kmutil libraries`, sin instrucciones FPU/SSE en los objetos de UVM y tamaño
   de los marcos de pila.

Cargar ese kext es U4: necesita una ventana de GPU autorizada por Isaac.

## 10. U4 y U5 en la RTX 5050, y el registro del kernel

**Resultado físico (duodécimo arranque K1 desde el stick, kext `k1uvm-u4` en db7e3d4, autorizado por Isaac).**
`kernel/uvm/u4/uvmprobe` pasó U1–U5 después de la escalera L1–R8, sin ningún Xid:

- `xnvg-uvm = ready`, `XnuNvgUVMABI = 1`;
- `SET_FD` correcto y el segundo da `kIOReturnBusy`;
- `UVM_INITIALIZE` y `UVM_PAGEABLE_MEM_ACCESS` correctos (sin ATS);
- U5: `REGISTER_GPU` de la 5050 da ret 0 y rmStatus 0x0 en 150 ms; `UNREGISTER_GPU` también.

**El registro no salía.** En ese arranque ninguna línea de XnuNvgRM, ukc ni nvidia-uvm apareció en el log unificado,
ni con `sender == "XnuNvgRM"` ni con `process == "kernel"`. Es lo mismo que le pasó a NVGDisplay en el segundo
arranque K1 (D-D15). Además `nvguvm.uvm_debug_prints=1` no podía hacer nada: los `module_param` de ukc no leían nada.
Dos cambios:

- **Anillo propio (`xnvg-log`).** `nvxnu_kpi_log` es la única salida de los mensajes del RM (`nv_printf`), de ukc y
  de nvidia-uvm (`printk`). Ahora, además de `IOLog`, guarda cada mensaje en un anillo de 64 KiB
  (`src/nvxnu_log.c`, `nvxnu_log_ring_put`/`copy`), protegido por un *spin lock* con las interrupciones apagadas, así
  que vale en cualquier contexto. Antes de `nvxnu_log_init`, en el arranque del módulo, escribe sin cerrojo porque
  ahí hay un solo hilo. `XnuNvgRM` lo publica como la propiedad `xnvg-log` y la refresca en cada lectura
  (`serializeProperties`). `kernel/uvm/u4/uvmlog.sh DIR` la extrae a `DIR/xnvg-log.txt`. Solo hace una lectura de
  ioreg, como usuario.
- **Parámetros de nvidia-uvm desde boot-args.** Se escriben como en la línea de comandos de Linux:
  `nvidia_uvm.<nombre>=<valor>`, por ejemplo `nvidia_uvm.uvm_debug_prints=1`. Así funciona:
  - `module_param` deja un registro global `ukc_param__<nombre>`. La comprobación de tipo es la de Linux, así que un
    `int` declarado como `uint` pasa; en 620.70.06 hay dos.
  - `build_uvm_ukc.sh` saca de los objetos la tabla de esos registros (`gen/ukc_params_table.c`; en 620.70.06 son 55).
  - `module_init` la aplica (`src/ukc_params.c`) antes de `uvm_init`.
  - Valores, con las reglas de `kernel/params.c`:
    - `int`, `uint` y `ulong` con `kstrto*` en base 0;
    - `bool` con 1/y/Y/on y 0/n/N/off;
    - `charp` como texto.
  - Un valor que no se entiende deja el valor por defecto y lo dice con el mensaje de Linux ("invalid for
    parameter"). Cada parámetro aplicado deja una línea `nvidia_uvm: parameter X=V from boot-args`.
  - En XNU, `ukc_kpi_boot_arg` es `PE_parse_boot_arg_str` (exportada en `IOKit.exports`), que devuelve el valor como
    texto aunque parezca un número. Con `PE_parse_boot_argn`, un número se guardaría como `int` en el búfer.

**Pruebas en la nube.**

- Conformidad: 532/0, con seis comprobaciones nuevas del anillo (orden, copia corta, desbordamiento de 64 KiB y
  argumentos).
- Pruebas de ukc en el host: PASS, con `params`. Cubre:
  - los cinco tipos y `module_param_named`;
  - un valor inválido;
  - un nombre que solo es prefijo de otro;
  - un `charp` numérico;
  - un nombre sin prefijo.
- Puerta U1: 118/118, 55 parámetros; enlace 149, todos en `u2-symbols.txt`; D-K23 0.
- `check_u2_link`: 0 duplicados y 0 nombres sin resolver.

Falta compilar en el Mac `nvxnu_kpi_xnu.c` y `nvxnu_service.cpp`, que solo compilan contra Kernel.framework, y leer
`xnvg-log` en el próximo arranque K1.

**U6, solo lado de usuario (sirve el kext de U4).** `uvmprobe --upto U6` añade, después de U5:

- `PAGEABLE_MEM_ACCESS_ON_GPU`, que debe dar falso.
- Un segundo `REGISTER_GPU` en el mismo va_space. nvidia-uvm responde `NV_ERR_INVALID_DEVICE`.
- 20 ciclos completos de open, `SET_FD`, `INITIALIZE`, `REGISTER`, `UNREGISTER` y close. En cada ciclo nvidia-uvm crea
  y destruye los canales de la GPU, porque ningún otro va_space la retiene.
- Un proceso hijo que registra la GPU y sale sin cerrar nada. Así la liberación corre desde la salida del proceso
  (`clientDied`) y no desde un close. Después, la GPU debe registrarse otra vez.

`MM_INITIALIZE` da `NV_WARN_NOTHING_TO_DO` (0x10006), y es lo esperado. ukc no define `CONFIG_MMU_NOTIFIER`, así que
`uvm_va_space_mm_enabled()` es falso, igual que en un Linux sin notificadores MMU. libcuda lo acepta.

## 11. Medida en la 5050: k1cu1 (11.º arranque K1, 2026-12-04, rama 73add3d, sin sudo)

`tools/cuinit/cuinit.sh k1cu1`, lanzado por el hilo del arranque con la autorización escrita de Isaac. Ficheros:
archivo local del laboratorio anterior (ruta no disponible) y `tools/cuinit/runs/s148-k1cu1/probe.log`.

- rc 4 (cuInit no llega a terminar, como se esperaba). Líneas Xid/assert del kernel: 0 antes y 0 después.
  WindowServer no cambió.
- libcuda se carga (251 ms) y su tráfico RM va a NVGRM por xnvg-v1: `ALLOC64` de clase 0x41 (status 0), controles
  0x101 y 0xd04 (status 0), mapeos persistentes, heap virtual y TSG nativos del driver Vulkan, todo con status 0.
- `/dev/nvidia-uvm`: `ENODEV` (no hay servicio `XnuNvgUVM`). Es el único fallo nuevo respecto al stick con la referencia,
  y es el error real: no se finge un dispositivo. El device NVX no se crea (`vkCreateDevice` -3), igual que en U1.
- Los rechazos del runtime que aparecen antes (`NV0000_CTRL_CMD_SYSTEM_GET_FEATURES` 0x1f0, el control 0x20810107 y
  la ioctl 0xc0384627, todos con errno 95) ya salían igual en el stick (`tools/cuinit/runs/s148-abi2f`), donde CUDA y NGX
  pasaron después. No son de NVGRM. Quedan anotados aparte; no se habilitan sin medirlos.
- `RES done rm_live=37`: objetos RM que el proceso tenía al llegar a la marca final, antes de salir. El cierre de las
  conexiones RMT (`clientClose`) los libera al terminar el proceso; NVGRM no publica todavía un contador para
  comprobarlo desde fuera.

Conclusión: sobre NVGRM, la ruta de CUDA llega exactamente hasta `/dev/nvidia-uvm`. Lo que falta es U0–U2 (nvidia-uvm
dentro del kext); el lado de usuario y el user client (U3) ya están. La repetición de cuInit con UVM (U4) necesita
antes que U2 compile y enlace.

## 12. Medida en la 5050: k1cu2 y k1rt1 (12.º arranque K1, 2026-12-04, rama 5c8e05b, sin sudo)

Lanzados por el hilo del arranque con la autorización escrita de Isaac, sobre NVGRM con `nvidia-uvm` dentro
(`claude/nvgrm-uvm-u4`, U0–U2 y U4 del hilo de la nube sobre el U3 de este documento). Ficheros:
archivo local del laboratorio anterior (ruta no disponible) y `tools/cuinit/runs/s148-{k1cu2,k1rt1}/probe.log`.

**Kexts del arranque** (`kmutil showloaded`): el RM es `com.theformidable.xnu-nvg.NVGRM`, que publica `XnuNvgUVM`
(`xnvg-uvm` = ready). No está cargado ni el NVRM ni el NVGUVM de la referencia. Sí siguen cargados NVRMFB, NVRMAGDC,
NVAccel y NMXAudio de la referencia, que con `-nvoff` dejan la tarjeta (D-K21).

- **k1cu2 (cuInit, fase 4): rc 0.** `/dev/nvidia-uvm` abre. Las seis ioctls de §2 devuelven rc 0:
  `UVM_INITIALIZE`, `MM_INITIALIZE` (rmStatus 0x10006, igual que en el stick con `SANDBOX_RUNTIME`),
  `PAGEABLE_MEM_ACCESS`, `REGISTER_GPU`, `REGISTER_GPU_VASPACE` y `UNREGISTER_GPU_VASPACE`.
  NVX PTX 1024/1024 PASS.
- **k1rt1 (fases 3479): rc 0.** Pasan RAY_QUERY, NVX PTX, NGX_INIT, DLSS SR (patrón contra la referencia de CPU:
  nonfinite 0, written = W·H, mae 0,0028–0,0049), DLAA (mae 0,0002–0,0003), UltraPerformance, Performance, Balanced,
  RR, FG y MFG. UltraQuality no está disponible, igual que en el stick. Las cifras coinciden con las rondas
  ngx3a–3e sobre el RM de la referencia.
- **Guarda:** WindowServer no cambió. Las líneas Xid/assert del kernel son 2 antes y 2 después, pero las dos son la
  propia línea de comando de `log show`, que contiene "Xid" en su predicado. Real: 0 Xid. `k1-cuinit.sh` ya no las
  cuenta.
- **Recursos:** k1rt1 RES `rm_live` pasa de 57 a 58 tras el ciclo NGX; rss sube de 415 a 748 MB, que son los modelos
  de NGX. Los fds nuevos son los logs de NGX en su directorio de app. Los rechazos del runtime (shm_open,
  timerfd_create, fork del actualizador de NGX) son los ya conocidos del stick.

Conclusión: **CUDA, ray query, PTX por NVX y NGX/DLSS (SR, DLAA, RR, FG, MFG) funcionan en la RTX 5050 sobre NVGRM,
con su propio `/dev/nvidia-uvm`, sin el RM ni el UVM de la referencia.** Es una validación de la sonda (corrección contra
referencia); no mide FPS. DLSS y FG se medirán aparte en juegos. Pendiente: concurrencia (`tools/cuinit/par.sh`) y varios
ciclos NGX sobre NVGRM, y retirar `SANDBOX_RUNTIME` (sbx2a) también aquí.

## 13. Ciclos, concurrencia y SANDBOX_RUNTIME sobre NVGRM (12.º K1, rama 646f44c)

| Ronda | Qué | rc | Notas |
|---|---|---|---|
| k1cyc1 | 3479, 3 ciclos NGX | 1 | Solo `NGX_CYCLES LEAK`: el par de pipe del actualizador de NGX (problema conocido 1). Todo PASS en los 3 ciclos |
| k1par1 | 3479, 2 procesos | 0 | Las dos copias PASS en todo, `RES done` igual en ambas (fds 28, rm_live 58) |
| k1sbx1 | 4, sin `SANDBOX_RUNTIME` | 0 | Las 6 ioctls UVM rc 0, PTX PASS |
| k1sbx2 | 3479, sin `SANDBOX_RUNTIME`, 3 ciclos | 1 | Solo la misma fuga conocida; todo PASS en los 3 ciclos |

0 Xid y WindowServer igual en todo el arranque.

**Qué cambia sin `SANDBOX_RUNTIME`: nada observable sobre NVGRM.** Comparé k1cu2 (con) y k1sbx1 (sin) quitando
direcciones, pids, índices y tiempos: solo difiere la línea del loader y la numeración de eventos. Ni un socket nuevo
(5 en ambas), ningún `socket`/`bind`/`connect`, y los mismos rechazos del runtime (siete controles con errno 95, un
`FREE` de 0x5c000002 con EINVAL, `shm_open` y `timerfd_create`), que tampoco dependen del sandbox.

**Por qué.** `UVM_MM_INITIALIZE` responde `NV_WARN_NOTHING_TO_DO` (0x10006) en los dos casos. Es la respuesta del
propio `nvidia-uvm` (`uvm.c`, `uvm_api_mm_initialize`) cuando `uvm_va_space_mm_enabled` es falso, y su comentario
dice que el fd de MM «no hace falta y puede liberarse sin perder funcionalidad». En nuestra compilación es falso porque
`UVM_CAN_USE_MMU_NOTIFIERS()` lo es: XNU no tiene `mmu_notifier` y ukc no lo finge. El servidor `cuda-uvmfd` de libcuda
existe para mantener ese fd de MM, así que libcuda no lo monta, haya sandbox o no. `SANDBOX_RUNTIME=1` solo quitaba
algo que, sobre NVGRM, no se usa.

**Consecuencia para sbx2a.** El código SEQPACKET propio (`guest_events.c`) no se ejercita con libcuda en esta
configuración. Está probado en el host (`test_guest_seqpacket`), no en la 5050. Si algún día se activan los
`mmu_notifier` en ukc, `MM_INITIALIZE` daría NV_OK, libcuda montaría `cuda-uvmfd` y habría que medirlo entonces.

El mensaje del loader «cuda-uvmfd server on the framed SEQPACKET» promete más de lo que pasa. Se corrige junto con el
cambio de valor por defecto.

**Falta para quitar `SANDBOX_RUNTIME` de la ruta normal:** concurrencia sin sandbox (`k1sbx3 3479 sbx=0,par=2`). Si
da rc 0 y 0 Xid, el valor por defecto del loader pasa a no ponerlo. `NVG_SANDBOX_RUNTIME_DEFAULT=1` queda como vuelta
atrás.

**k1sbx3 (3479, sin `SANDBOX_RUNTIME`, 2 procesos): rc 0**, 0 Xid, WindowServer igual. Las dos copias pasan todo, las
6 ioctls UVM dan rc 0 en cada una y sockets se queda en 5. Con eso pasa la regresión que pedía Isaac. El loader
(`native/inproc/nvg_loader.c`) ya no pone `SANDBOX_RUNTIME` cuando `XnuNvgRM` está registrado. Sobre el NVRM de la referencia
y NVGUVM (el stick) sigue poniéndolo, porque allí no hay ninguna ejecución sin él. `NVG_SANDBOX_RUNTIME_DEFAULT=1`/`=0`
fuerza cualquiera de los dos (`k1-cuinit.sh ... sbx=1` para volver atrás).

**Validado (12.º K1, rama 6a8c7ae):** `build_inproc` PASS, `test_abi_runtime` 194/0. k1def1 (fase 4) y k1def2 (3479, 2 procesos)
sin `sbx`: rc 0, 0 Xid, WindowServer igual. El loader escribe «not set (NVGRM default)» en cada proceso y todo lo demás
coincide con k1sbx1 y k1sbx3. `SANDBOX_RUNTIME` queda fuera de la ruta normal sobre NVGRM.

## 14. Vulkan sin CUDA y pipeline de ray tracing sobre NVGRM (12.º K1, rama 2a2a3fc)

- **k1p2 (P0–P2): rc 0.** Un device Vulkan sin RT ni NVX deja libcuda en «deferred» (`NO_RT_NO_CUDA PASS`), sin
  cargarla. Las apps sin RT no inicializan CUDA sobre NVGRM. RES: sockets 0, rm_live 39.
- **k1rtp1 (P6, `VK_KHR_ray_tracing_pipeline` con SBT): rc 0, `RT_PIPELINE PASS`**, la primera vez sobre NVGRM: BLAS,
  TLAS y trace-rays, con submit→fence en 10,1 ms y los 256 rayos comprobados contra la CPU. libcuda se carga porque
  el device pide ray tracing: el ICD de NVIDIA usa libcuda y rtcore para RT (igual que con ray query en el stick).
- **k1all1 (01234567):** pasan NO_RT_NO_CUDA, RAY_QUERY, NVX PTX, RT_PIPELINE y NVML (`ngx_arch` 0x1b0). NGX no
  arrancó por un fallo del script (los directorios solo se preparaban para la fase 9), ya corregido (17d471c).
- Rechazo del runtime en las tres: solo el control 0x20810107, el conocido de antes. 0 Xid y WindowServer igual.
- **k1all2 (012345679 + rtpipe, un solo proceso): rc 0**, 0 Xid. Toda la regresión pasa seguida sobre NVGRM:
  NO_RT_NO_CUDA, RAY_QUERY, NVX PTX, RT_PIPELINE, NVML, NGX_INIT, DLSS SR (patrón), DLAA, UltraPerformance, Performance,
  Balanced, RR, FG y MFG. UltraQuality no está disponible, como siempre. RES done: fds 28, rm_live 58.

## Memoria gestionada: fallos de página de CPU (18-dic)

`cuMemAllocManaged` hace el mismo `mmap` de `/dev/nvidia-uvm` que un pool de semáforos, pero `uvm_mmap` no inserta
páginas: llegan por fallos (`uvm_vm_ops_managed.fault`) y se retiran con `unmap_mapping_range` cuando migran a la GPU.

- **Kext.** `ukc_file_mmap` conserva ese VMA solo con `UKC_MMAP_RESERVED` (`prot | 0x100` en el selector MMAP): el
  proceso mantiene el rango como reserva inaccesible. `vm_insert_page` mapea una página sobre la reserva
  (`nvxnu_kpi_user_page_map`: `createMappingInTask` con `kIOMapOverwrite`, solo lectura o lectura/escritura) y
  `unmap_mapping_range` la sustituye de nuevo por reserva en un paso (`vm_map` anónimo sin acceso, fijo y con
  sobrescritura): nunca queda un hueco ni un instante con acceso. El selector FAULT (`0xFFFF0004`, dirección y
  escritura) llama al `fault` del VMA con el `mmap_lock` de lectura, como el fallo de página de Linux. La propiedad
  `XnuNvgUVMFault = 1` lo anuncia; la ABI sigue en 2 para no dejar fuera a los runtimes ya instalados.
- **Runtime.** `guest_consumers.c` reintenta el `mmap` como gestionado cuando el kext responde `EOPNOTSUPP`
  (`nvg_uvm_mmap_faulting`); `uvm_fd.c` encadena un manejador de SIGSEGV/SIGBUS que envía al kext los fallos dentro de
  esos rangos y reintenta el acceso; los demás van al manejador que tuviera el proceso.
- **Límites conocidos.** Un acceso del kernel a memoria gestionada sin página (un `read()` del host o un `copyin` del RM
  sobre ese puntero) da `EFAULT` en vez de servirse. Un proceso con puerto de excepciones Mach propio (informadores de
  fallos) ve el fallo antes que la señal.
- **Pruebas de host.** `kernel/uvm/ukc/host/run_ukc_host.sh` (VMA con fallos, permisos, retirada, cierre),
  `kernel/xnu/host/test_uvm_conn.c` (selector), `native/tests/test_uvm_fd.c` y `native/tests/test_guest_consumers.c` (fallos reales
  con señales). En GPU: `tools/tanda/70-cuda.sh DIR optix,managed`.
