# K-UVM. `/dev/nvidia-uvm` sobre NVGRM (CUDA, RT y NGX sin NullMoth)

**Parte de:** [K0-estudio-port.md](K0-estudio-port.md) (responde a D-K11) · **Fecha:** 2026-12-04 · **Grupo:** F
**Estado:** diseño y medida. No hay código de kernel todavía, no se ha cargado nada y nada está validado sobre NVGRM.

## 1. Por qué hace falta

En la RTX 5050, CUDA, ray tracing (rtcore), las extensiones NVX y NGX/DLSS pasan por `libcuda.so.1`. Su `cuInit` abre
`/dev/nvidia-uvm` y sin él falla: en f2/f3 (2026-12-03) fue el bloqueo confirmado. Con el kext de pruebas del stick
(NVGUVM ABI 2: `nvidia-uvm` entero dentro de un kext de NullMoth, sobre el RM de NullMoth) todo pasa en la 5050:
ray query, PTX por NVX, NGX, DLSS SR, DLAA, RR, FG y MFG (rondas ngx3a–3e, par1a y res1a–1c de este mismo día).

NVGRM (K1) no tiene UVM: el RM lo trae compilado, pero `kernel-open/nvidia/nv_uvm_interface.c` y `nvidia-uvm` no
están en el kext, y los puntos UVM de la capa XNU son stubs (K0b §6). Isaac quiere el camino completo **sin depender de
NullMoth**, así que NVGUVM y su capa `lkc` (licencia PolyForm-Noncommercial de NullMoth) no sirven como base: hay que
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
UVM; lo segundo choca con «nunca simules capacidades». En el experimento U1 del stick (`s148/runs/u1`) solo se enrutaban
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
| U5 | RT ray query, PTX por NVX, NGX completo (fases 3479) y concurrencia (`s148/par.sh`) sobre NVGRM | stick K1, ventana GPU |

Reglas de siempre: no se parchean las librerías de NVIDIA, no se toca WindowServer, no se quita ninguna validación,
contadores y guarda antes y después, y nada se anuncia sin demostrarlo en la 5050.

## 5. Lado de usuario ya preparado

- Rama `stage149-nvgrm`: `stage149-uvm-abi2` (CUDA, NGX y DLSS validados sobre el RM de NullMoth) fusionada con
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
