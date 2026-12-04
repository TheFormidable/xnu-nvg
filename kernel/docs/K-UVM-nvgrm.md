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
  2. **`nv_uvm_interface` para NVGRM**: las 79 funciones `nvUvmInterface*` que `nvidia-uvm` llama, sobre las 77
     `rm_gpu_ops_*` del RM ya compilado, con la pila y el estado de NVGRM (`nvxnu_*`) en lugar de `nvidia_stack_t` y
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
