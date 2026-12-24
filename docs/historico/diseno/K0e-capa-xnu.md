# K0e. La capa XNU del RM de NVIDIA

> **Histórico** (archivado el 24-dic-2026, antes en `kernel/docs/K0e-capa-xnu.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

**Parte de:** [docs/historico/diseno/K0-estudio-port.md](K0-estudio-port.md) · **Fecha:** 2026-12-04 · **Estado:** solo compilación. No se ha enlazado ningún kext ni se ha cargado nada; K1 sigue sin estar autorizado.

K0c dejó el RM compilado como Mach-O de kernel, pidiendo 426 símbolos al sistema ([docs/historico/diseno/K0c-rm-macho.md](K0c-rm-macho.md)). K0e escribe la capa que los da. Este documento crece con cada tramo.

## Progreso

| tramo | símbolos | estado |
|---|---|---|
| declaraciones exactas | 425 de 426 (`__bzero` lo emite el compilador y lo da XNU) | hecho |
| stubs honestos, generados | 159: 69 stub, 19 fabric, 71 cripto | hecho, compilan con `-Werror` contra las cabeceras de NVIDIA |
| núcleo: memoria, cadenas, locks, semáforos, tiempo, registro, CPU, constantes de página | 67 | hecho, probado en el host (D-K14) |
| utilidades de NVLink/NVSwitch | 33 | hecho |
| proceso, derechos, memoria de usuario, ficheros, consola, registro (`nv_parms`, `os_registry_init`) | 21 | hecho, probado en el host |
| estado por GPU y por conexión: temporizadores, eventos, búsqueda de conexiones, locks de mmap, informes | 22 | hecho, probado en el host |
| dispositivo, primera parte: espacio de configuración PCI, DVSEC de NVIDIA, puertos de E/S, plataforma, colas de trabajo, hilos, búsqueda de dispositivos | 41 | hecho, probado en el host (salvo los puertos de E/S) |
| firmware GSP, capacidades, ACPI, energía, I2C, consola de arranque | 34 | hecho, probado en el host |
| lo que macOS no tiene: dma-buf, DRM, memoria NUMA de la GPU, SVA, retirada de páginas | 19 | hecho, probado en el host |
| núcleo de memoria: páginas para la GPU, mapeos del kernel, DMA, páginas de usuario | 31 | hecho, probado en el host |
| lado XNU (`kpi/nvxnu_kpi_xnu.c`, `kpi/nvxnu_kpi_iokit.cpp`) | las 76 funciones de `nvxnu_kpi.h` | compila en el Mac; solo KPI enlazables (D-K18) |

Medido con `kernel/xnu/build_layer.sh`: **de los 426, la capa define 425.** El que falta es `__bzero`, que da XNU. Fuera de sí misma, el lado NVIDIA solo necesita las 76 funciones de `nvxnu_kpi.h` y `memcmp`, que exporta libkern. Ningún símbolo de la capa choca con uno del RM. `memcpy` y `memset` los define el propio RM.

## Declaraciones exactas

`kernel/inventory/gen_rm_prototypes.py` busca, para cada símbolo, una unidad del RM que lo usa (`llvm-nm -u` sobre los objetos de K0c). Después analiza esa unidad con libclang y sus mismos flags de K0c, y anota la declaración que el RM ve: tipo, retorno, parámetros, si es variádica y la cabecera.

El resultado está en `kernel/inventory/ogkm-620.70.06-rm-prototypes.csv`. Si una cabecera no se analiza bien, el script se detiene, porque libclang convierte en silencio un tipo desconocido en `int`.

## Stubs honestos

`kernel/xnu/gen_stubs.py` genera `kernel/xnu/gen/nvxnu_stubs_{os,crypto,nvswitch,nvlink}.c`. Cada fichero incluye las cabeceras de NVIDIA que declaran sus funciones, así que el compilador comprueba cada stub contra el prototipo de NVIDIA.

El valor de cada stub sale, por este orden, de:
1. **Una entrada explícita en `POLICY`, con su origen.** Puede ser lo que devuelve Linux en una dGPU de escritorio sin esa función, o el fallback que el propio `os-interface.h` de NVIDIA define para los unix que no son Linux.
2. **El "no soportado" de su tipo:** `NV_ERR_NOT_SUPPORTED`, `NVL_ERR_NOT_SUPPORTED`, `false` o `NULL`.

Un stub que devuelve un entero sin entrada en `POLICY` es un error del generador, porque no hay un valor honesto por defecto. Las variables que indican si existe una función (`os_cc_*`, `os_tdisp_enabled`, `os_dma_buf_enabled`, `os_imex_channel_is_supported`) valen `NV_FALSE`.

Cada stub registra su primera llamada con `nvxnu_stub_hit()` y la marca `NVRM-xnu: STUB <función>`, la misma del kext de la referencia. Así las medidas de K0d se pueden repetir con nuestro controlador. La tabla completa, con el valor y el origen de cada uno, está en `kernel/xnu/gen/stubs.csv`.

**Precisión sobre D-K16.** De los 19 símbolos que solo existen con `NV_LINUX`, los de cgroups siguen el fallback de NVIDIA para los otros unix. En uno de ellos eso es un éxito auténtico, no fingido:
- `os_dmem_cgroup_try_charge` devuelve `NV_OK` con el pool a `NULL`. Sin controlador de cgroups no hay límite que superar.
- `memacct.c` guarda ese pool y luego lo descarga con `os_dmem_cgroup_uncharge`, que no hace nada.

**No se generan como stub:**
- Las 33 utilidades de NVLink/NVSwitch (memoria, cadenas, locks, tiempo, impresión), porque un lock o un `memcpy` no tienen una respuesta "no soportado". Se escriben de verdad.
- `os_get_cpu_frequency`, que K0b planeaba como stub. Linux la mide, y XNU conoce la frecuencia del TSC.

## D-K17. Dos lados que no se mezclan

Las cabeceras de NVIDIA y las de `Kernel.framework` no conviven en la misma unidad de compilación: chocan tipos y macros (`bool`, `NULL`, `PAGE_SIZE`, `min`/`max`). Por eso la capa tiene dos lados.

- **Lado NVIDIA (`kernel/xnu/src`, `kernel/xnu/gen`).** Incluye solo cabeceras de NVIDIA y `nvxnu_kpi.h`, compila con los flags del RM y se puede comprobar en la nube.
- **Lado XNU (`kernel/xnu/kpi`).** Incluye solo `Kernel.framework` y `nvxnu_kpi.h`, y solo compila en el Mac con el SDK.
- **`nvxnu_kpi.h`** es una interfaz C estrecha (tipos de ancho fijo, punteros opacos) entre los dos lados. Es el equivalente de lo que `kernel-open` hace en Linux, pero con una frontera explícita.

## El núcleo de la capa (segundo tramo)

**D-K12, afinada.** `os_acquire_spinlock` desactiva las interrupciones, igual que el `irqsave` de Linux. Por eso "tengo un spinlock" ya es "interrupciones desactivadas", y no hace falta el contador por CPU que proponía K0b. Además, ese contador se rompería: el workloop de D-K13 es desalojable y puede cambiar de CPU.

`may_sleep()` queda así: `!ml_at_interrupt_context() && interrupciones activas && el hilo no está dentro de rm_isr`. El lado XNU guarda en una tabla pequeña qué hilos están dentro de `rm_isr`/`rm_isr_bh`.

- **Memoria.** En contexto de hilo, `os_alloc_mem` usa `IOMalloc`. En contexto atómico usa un pool reservado al cargar, de 352 KiB en cuatro tamaños (128 B, 512 B, 2 KiB y 8 KiB). Si el pool se agota o el bloque no cabe, devuelve `NV_ERR_NO_MEMORY`; nunca bloquea. Linux, en atómico, llega hasta 128 KiB con `kmalloc` atómico: esa es la diferencia que K1 tiene que medir.
  - Un bloque del heap liberado en atómico se encola y vuelve al heap en la siguiente llamada desde hilo.
  - Una cabecera oculta dice de dónde vino cada bloque. Una doble liberación o una cabecera corrupta se registra con backtrace y el bloque se pierde, en vez de corromper el heap.
  - Los contadores (`nvxnu_get_counters`) responden a la pregunta de D-K13: si el RM asigna memoria en atómico en la práctica.
- **Locks.**
  - Los semáforos son contadores y un mutex es un semáforo de 1, como en Linux. Están protegidos por un spin lock de XNU sin desactivar interrupciones, y se duerme con `lck_spin_sleep`.
  - Los rwlock son `lck_rw`.
  - Las colas de espera son una completion con `complete_all`: un `wake_up` antes del `wait` no se pierde.
- **Tiempo.**
  - `os_delay` duerme si se puede y espera activamente si no, y nunca vuelve antes de tiempo.
  - Dentro de `rm_isr`, las esperas por encima de 20 ms (o 20.000 µs con `os_delay_us`) se rechazan con `NV_ERR_GENERIC`, como en Linux.
  - El reloj monótono es `mach_absolute_time`, más fino que los jiffies de Linux, y la resolución que se informa es la real.
- **Registro.**
  - `nv_printf` filtra por nivel igual que Linux: por defecto, solo avisos y errores. La clave de registro `ResmanDebugLevel` lo cambia.
  - Las líneas `NVRM: Xid` las imprime el propio RM con `nv_printf`, así que el guard las ve igual que en Linux.
  - `nv_log_error` no hace nada, porque en Linux solo alimenta un tracepoint.
- **Lo que XNU no da.**
  - `os_flush_cpu_cache_all`: ningún KPI deja a un kext de terceros ejecutar WBINVD en todas las CPU. Devuelve `NV_ERR_NOT_SUPPORTED` y lo registra como stub, en vez de vaciar solo la CPU actual y darlo por completo.
  - `os_get_reclaimable_memory_usage` devuelve 0, porque no hay KPI. Es la respuesta conservadora y se revisa en K1.
- **Constantes de página.** 4 KiB, y el bloque contiguo máximo es de orden 10 (4 MiB), como en Linux x86.

## Proceso, memoria de usuario y registro (tercer tramo)

- **Proceso.** macOS tiene un solo espacio de PID, así que `os_is_init_ns` es cierto. Las capacidades que Linux pide (`CAP_PERFMON`, `CAP_SYS_NICE`) aquí son "ser root", que es lo que protegen en macOS.
  - `os_get_pid_info` devuelve el proceso con una referencia (`proc_self`), igual que Linux devuelve un `struct pid` con referencia: la identidad sobrevive a que se reutilice el PID.
  - `os_find_ns_pid` da `NV_ERR_OBJECT_NOT_FOUND` para el PID 0, igual que Linux.
- **Memoria de usuario.** `copyin`/`copyout` del hilo que llama, con `NV_ERR_INVALID_ADDRESS` si hay un fallo. `os_get_max_user_va` es `MACH_VM_MAX_ADDRESS`.
- **Ficheros temporales.** La capa se comporta como Linux sin acceso a ficheros: crear da `NV_ERR_OPERATING_SYSTEM` y leer o escribir da `NV_ERR_NOT_SUPPORTED`. Solo los usa `NVreg_PreserveVideoMemoryAllocations` al suspender.
- **Consola.** Linux bloquea la consola VT al traspasar la pantalla. macOS no tiene una consola VT que un kext pueda o deba bloquear, así que no hay nada que excluir.
- **Registro.**
  - `nv-reg.h` de NVIDIA, sin cambios, define todas las variables `NVreg_*` y la tabla `nv_parms[]`.
  - `os_registry_init` repite los pasos de Linux. La fuente de los valores es el boot-arg `NVreg_RegistryDwords`, con la misma sintaxis que el parámetro del módulo (`Clave=Valor;Clave=Valor`), y lo interpreta el propio RM.

## Estado por GPU y por conexión (cuarto tramo)

`kernel/xnu/src/nvxnu_state.h` define las dos estructuras propias de la capa. Equivalen a `nv_linux_state_t` y `nv_linux_file_private_t` de Linux, pero solo con lo que necesita XNU:
- **`nvxnu_gpu_t`** empieza por `nv_state_t`. Una por GPU, más el dispositivo de control (menor 255).
- **`nvxnu_file_t`** empieza por `nv_file_private_t`. Una por conexión RMT.

- **Temporizadores.** El nano-temporizador y el temporizador RC (una vez por segundo) son `thread_call` de prioridad alta.
  - Linux ejecuta sus callbacks en softirq, donde `NV_MAY_SLEEP()` es falso. Aquí corren en un hilo marcado como atómico (D-K12 amplía la tabla de hilos marcados), así que el RM toma los mismos caminos.
  - El temporizador RC no llama al RM si la GPU es inaccesible (`NV_IS_DEVICE_INACCESSIBLE`), como Linux.
  - Cancelar espera a que termine el callback en curso y anula un disparo que se haya rearmado mientras corría.
- **Eventos.** `nv_post_event` puede venir de contexto atómico: encola con el pool atómico y, si no hay memoria, descarta el evento, como Linux con `GFP_ATOMIC`. `nv_get_event` devuelve los mismos códigos. La espera de eventos de RMT (selector 6) es `nvxnu_file_wait_event`, con tiempo límite.
- **Conexiones.** Linux resuelve el `fd` de un fichero de dispositivo NVIDIA. Aquí ese "fd" es el índice de conexión RMT, y la búsqueda toma una referencia que `nv_put_file_private` suelta.
- **mmap.** `mmap_lock` es un semáforo de 1 y `fileVaLock` es un rwlock, como en Linux. No hay gestión de energía en tiempo de ejecución, así que `nv_allow/disallow_runtime_suspend` no hacen nada, igual que Linux sin `NV_PM_RUNTIME_AVAILABLE`.
- **Sin consumidor en macOS.**
  - `nv_emit_tracepoint_gpu_op_event` valida el nivel como Linux y no emite nada, porque no hay tracepoints.
  - `nv_acquire_fabric_mgmt_cap` responde `NV_ERR_INSUFFICIENT_PERMISSIONS`, porque sin NVLink no hay capacidad que conceder.

## Dispositivo, primera parte (quinto tramo)

- **PCI** (`src/nvxnu_pci.c`). El "handle" PCI del RM es el `IOPCIDevice` del lado XNU (`kpi/nvxnu_kpi_iokit.cpp`). La tabla del lado XNU lo retiene hasta que el kext se detiene, porque el RM guarda el handle mientras viva el dispositivo y nunca avisa de que ha terminado.
  - Buscar un dispositivo solo es posible en un hilo. Desde contexto atómico devuelve `NULL`.
  - Lecturas y escrituras de 1, 2 y 4 bytes llegan hasta 4 KiB (espacio extendido de PCIe), como `NV_PCIE_CFG_MAX_OFFSET` en Linux. Más allá: `NV_ERR_NOT_SUPPORTED` y todo unos. Un acceso que falla se lee como todo unos, igual que un dispositivo caído en Linux.
  - macOS en x86 tiene un único segmento PCI, así que el dominio debe ser 0.
- **DVSEC de NVIDIA.** `nv_pci_read_gpu_pdi_from_dvsec` recorre la cadena de capacidades extendidas con el mismo límite de pasos y los mismos códigos de error que Linux: ciclo, desplazamiento mal alineado, capacidad corta, PDI 0 o todo unos. Es código propio, no copiado. `nv_pci_cxl_set_caching` informa de que no hay DVSEC de CXL, como Linux en una GPU de escritorio.
- **Lo que macOS no tiene, dicho tal cual.**
  - Quitar un dispositivo PCI: no hay KPI para sacarlo del IORegistry, así que `os_pci_remove_supported` es falso.
  - Atómicas de PCIe hacia el host: requieren comprobar todos los puentes hasta el puerto raíz, y eso aún no está escrito. Responde `NOT_SUPPORTED` y el RM usa su alternativa. Se revisará en K1.
  - GPUDirect RDMA: sin mapeos entre dispositivos, ninguna topología lo admite.
  - S0ix y s2idle: macOS en x86 duerme con S3.
  - SMBIOS: macOS lo publica en el IORegistry, no como una dirección física que el kext pueda entregar. Responde `NOT_SUPPORTED` y deja el aviso de stub. Se revisará en K1.
- **Puertos de E/S.** Las instrucciones `in` y `out` de x86, igual que Linux. El arnés no las ejecuta, porque en el host requieren privilegios.
- **Plataforma.**
  - Portátil: el modelo que publica la plataforma contiene "Book". En un Hackintosh es el modelo SMBIOS que fija OpenCore.
  - Versión: la de Darwin, más el texto de versión del kernel.
  - Arranque UEFI: siempre, con firmware de Apple o con OpenCore.
  - RM abierto: sí.
  - Interrupciones de SoC (solo Tegra): no hay ninguna, así que se responde lo mismo que Linux sin una en curso.
- **Colas de trabajo** (`src/nvxnu_workq.c`).
  - Cada cola es FIFO y la atiende un hilo del kernel propio, que llama a `rm_execute_work_item`, como `nv_kthread_q`.
  - La cola global vive entre `nvxnu_layer_init` y `nvxnu_layer_fini`. Cada GPU tiene la suya.
  - Encolar funciona desde contexto atómico, porque usa el pool.
  - Vaciar la cola espera a todo lo encolado antes, informa de un vaciado por descarga a los elementos que espera, y se niega desde contexto atómico (como Linux) y desde el propio hilo de la cola (se esperaría a sí mismo).
- **Hilos.** `os_get_current_thread` da el identificador del hilo Mach, y 0 dentro de la ISR o de una sección atómica de temporizador, como Linux en `in_interrupt()`. `os_schedule` duerme 1 ms, o devuelve `ILLEGAL_ACTION` en atómico.
- **Búsqueda de dispositivos.**
  - Las GPU forman una lista que se recorre por dominio, bus y ranura.
  - El dispositivo de control es propio de la capa.
  - Una GPU es accesible si el proceso que llama tiene abierta una conexión RMT con ella. Linux pregunta lo mismo con ficheros abiertos.
  - La información de SO de un cliente es su conexión, y solo coincide con la GPU de esa conexión mientras siga abierta.

## Prueba de enlace en el Mac

`xcrun ld -r` une el objeto del RM de K0c y los 23 objetos de la capa en un solo objeto de kernel (`nvrm-xnu.o`, 17 MB), sin símbolos duplicados. Quedan 99 sin definir, y todos tienen un origen conocido:

| origen | símbolos |
|---|---|
| com.apple.kpi.libkern (con `__bzero` y `memcmp`) | 38 |
| com.apple.kpi.iokit | 24 |
| com.apple.kpi.mach | 20 |
| com.apple.kpi.bsd | 8 |
| kext com.apple.iokit.IOPCIFamily (métodos de `IOPCIDevice`) | 7 |
| `libkmod.a` del SDK (`OSKextGetCurrentIdentifier`) | 1 |
| com.apple.kpi.unsupported (`cpu_number`) | 1 |

Ninguno viene de com.apple.kpi.private. Esto es lo que K1 tendría que declarar en `OSBundleLibraries`. No se cargó nada.

## Firmware, capacidades y lo que macOS no tiene (sexto tramo)

- **Firmware GSP.** *(Sustituido en K1 por D-K20: lectura desde `/Library/Application Support/xnu-nvg/firmware/620.70.06/` con tamaño y SHA-1; ver [docs/historico/diseno/K1-primer-arranque.md](K1-primer-arranque.md) §3.)* Los nombres salen de `nv-firmware.h` de NVIDIA (por ejemplo `gsp_ga10x.bin` para Blackwell). El kext los llevará en `Contents/Resources` y los pide con `OSKextRequestResource`, con un límite de 60 s porque la petición pasa por el demonio de gestión de kexts. El firmware es de NVIDIA, del paquete del driver 620.70.06; el repositorio no lo incluye. **Riesgo para K1:** el GSP pesa decenas de MB y hay que comprobar que esa vía los admite. Si no, irían en un kext de firmware aparte.
- **Capacidades.** El árbol que monta el RM (MIG, IMEX, perfilador) existe en memoria, pero ningún descriptor puede demostrar una capacidad: macOS no tiene procfs. El RM responde `INSUFFICIENT_PERMISSIONS` y solo quedan sus caminos de administrador. Cómo llegan a espacio de usuario (un selector RMT) es trabajo de K1.
- **ACPI, energía en tiempo de ejecución, I2C.** Responden como Linux compilado sin ellos, y el RM tiene un camino para eso. Cada llamada ACPI deja su aviso de stub la primera vez, para ver en K1 cuáles pide el RM en esta máquina. Los caminos reales de macOS son K1: `IOACPIPlatformDevice::evaluateObject` en el nodo ACPI de la GPU, energía de IOKit e IOI2C.
- **Notificadores de suspensión: no.** La capa no registra interés de reposo de IOKit, así que no puede decir que sí.
- **Consola de arranque.** `IOPlatformExpert::getConsoleInfo` da el framebuffer GOP, y solo se informa si está en la BAR1 de esta GPU, como `NV_IS_CONSOLE_MAPPED`. Queda por confirmar en el Mac que la dirección es física.
- **Sin equivalente en macOS:**
  - dma-buf y objetos GEM de DRM;
  - memoria de la GPU como nodo NUMA y sus operaciones de `struct page`;
  - retirada de páginas por fallo de memoria;
  - SVA/PASID del IOMMU;
  - pagemaps coherentes y la ventana de memoria de sistema para fabric.

  Todos responden como Linux sin esa función.

## Núcleo de memoria (séptimo tramo)

- **Asignaciones.** La asignación que el RM ve como opaca es `nvxnu_alloc_t`: una entrada por página de 4 KiB con su dirección física y, si la capa la mapeó, su dirección de kernel. La memoria viene del lado XNU (`IOBufferMemoryDescriptor`): cableada, por debajo de la máscara DMA de la GPU y mapeada en el kernel con el tipo de caché que pide el RM (WB, UC o WC).
  - Contigua: un solo trozo alineado a la potencia de dos de su tamaño, como el buddy de Linux (máximo 4 MiB).
  - Páginas de 4 KiB: un trozo discontiguo.
  - Páginas mayores: un trozo contiguo por página.
  - Solo hay un nodo NUMA (el 0). En contexto atómico falla como lo haría `GFP_ATOMIC`.
- **Liberar.** Con referencias vivas (mapeos), liberar devuelve éxito y la memoria se suelta con la última, como Linux.
- **DMA.** Los arrays de páginas llevan direcciones físicas de CPU y `nv_requires_dma_remap` es verdadero, así que el RM pide las direcciones de bus a `nv_dma_map_alloc`. Esta usa `IODMACommand` con el mapper del sistema (si no hay IOMMU en uso, bus = físico) y comprueba la ventana de la GPU con los mismos códigos que Linux.
- **Mapeos del kernel.** Si la capa ya tiene las páginas mapeadas y contiguas, se reutiliza ese mapeo. Si no, se mapean las páginas físicas con un descriptor físico. La RAM de usuario se mapea siempre write-back: x86 no admite ver la misma página de RAM con dos tipos de memoria, y el proceso ya la tiene write-back.
- **Páginas de usuario.** Se cablean con un `IOMemoryDescriptor` del proceso, preparado hasta que se desbloquean. Al terminar se marcan sucias si el dispositivo pudo escribirlas.
- **Mapeos de usuario.** El RM solo recibe el desplazamiento que el proceso mapeará, igual que en Linux. El mapeo lo hará la conexión RMT (K1). Hasta entonces no existe ninguno, y revocarlos no tiene nada que hacer.
- **`os_map_kernel_space`.** Lleva un registro dirección → mapeo para poder deshacerlo. La dirección 0 no se mapea: macOS no tiene un mapa directo que un kext pueda usar.

## D-K18. Solo KPI que un kext de terceros puede enlazar

El lado XNU ya compila en el Mac (SDK 26.5, kernel 25G342). Cada símbolo que pide se comprobó contra los symbol sets del kernel (`__LINKINFO,__symbolsets`):
- **Permitidos:** com.apple.kpi.mach, .bsd, .libkern e .iokit.
- **Con aviso:** com.apple.kpi.unsupported. Hoy solo `cpu_number`; Apple no garantiza que siga entre versiones.
- **Prohibido:** com.apple.kpi.private. Se sustituyeron `thread_call_cancel_wait` (la espera del callback en curso se hace en la capa), `thread_call_allocate_with_priority` (`thread_call_allocate`, que ya da prioridad alta), `kauth_cred_issuser` (uid 0) y `PE_current_console` (`IOPlatformExpert::getConsoleInfo`).
- **De otros kexts:** los métodos de `IOPCIDevice` los exporta com.apple.iokit.IOPCIFamily. El kext lo declarará en `OSBundleLibraries` en K1.
- **Estático:** `OSKextGetCurrentIdentifier` viene de `libkmod.a` del SDK.
- **Compilación:** el lado XNU se compila con `-DKERNEL` y las cabeceras de `Kernel.framework`. El SDK marca `IOPCIDevice` como obsoleto en favor de PCIDriverKit, que es para drivers en espacio de usuario; un kext que maneja una GPU solo tiene esa clase, así que el aviso se silencia solo en ese fichero.

## Arnés de conformidad (D-K14)

`kernel/xnu/host/run_conformance.sh` compila el lado NVIDIA para el host, con los mismos defines e includes del RM. Lo enlaza con `host/nvxnu_kpi_host.c`, que implementa `nvxnu_kpi.h` con pthreads, y ejecuta `host/test_conformance.c` con ASan y UBSan.

Las pruebas cambian el contexto como lo vería la capa: interrupciones desactivadas, o dentro de `rm_isr`. Después comparan cada código de retorno con el de `kernel-open` en ese contexto. No simulan ni la GPU ni el RM.

**Resultado: 196 de 196.** Las comprobaciones cubren:
- `os_alloc_mem`, con sus límites y el pool atómico;
- mutex, semáforos y rwlock, en hilo, en atómico y dentro de `rm_isr`;
- el spinlock, que devuelve `EFLAGS.IF` y restaura las interrupciones;
- las colas de espera entre hilos;
- los límites de espera dentro de la ISR;
- `os_strtoul` con la semántica de `simple_strtoul`;
- `snprintf` y el filtro de `nv_printf`;
- el proceso, los derechos y los fallos de `copyin`/`copyout`;
- que el boot-arg llega al intérprete del RM y que se escriben todas las entradas de `nv_parms`;
- los temporizadores (disparo, cancelación, contexto atómico del callback), los eventos con y sin datos, la búsqueda de conexiones y los locks de mmap;
- el espacio de configuración PCI (anchos, límites, fallos), el recorrido del DVSEC de NVIDIA con sus siete casos de error, y las respuestas de plataforma;
- las colas de trabajo (orden, encolado atómico, vaciado por descarga, vaciado desde la propia cola, cola por GPU), los identificadores de hilo y la búsqueda de dispositivos;
- el firmware por su nombre de NVIDIA, las capacidades, la consola de arranque y las respuestas de ACPI, energía e I2C;
- la memoria: asignaciones contiguas, discontiguas y de páginas grandes, cero cuando se pide, referencias y liberación diferida, fallo a mitad sin fugas, alias y páginas físicas registradas, páginas de usuario de punta a punta, DMA con la ventana de la GPU y mapeos del kernel;
- un stub que registra su primera llamada una sola vez.

El espacio de configuración del arnés es un arreglo de 4 KiB que el propio test rellena. Sirve para probar el código que lo recorre; no es una GPU.

Para `os_registry_init` y `os_dbg_init`, la prueba registra las llamadas a las entradas del registro del RM (`rm_parse_option_string`, `rm_write_registry_*`), a sus callbacks de temporizador (`rm_run_rc_callback`, `rm_run_nano_timer_callback`) y a `rm_execute_work_item`. Esos registradores solo existen en el test y no simulan el RM.

## Cómo se reproduce

```
python3 kernel/inventory/gen_rm_prototypes.py <ogkm> <k0c-out> kernel/inventory/ogkm-620.70.06-rm-undefined-macho.txt kernel/inventory/ogkm-620.70.06-rm-prototypes.csv
python3 kernel/xnu/gen_stubs.py kernel/inventory/ogkm-620.70.06-rm-prototypes.csv kernel/inventory/ogkm-620.70.06-rm-undefined.csv kernel/xnu/gen
bash kernel/xnu/build_layer.sh <ogkm> <k0c-out> <salida>
bash kernel/xnu/host/run_conformance.sh <ogkm> <k0c-out> <salida-host>   # gcc con ASan/UBSan
```

`<k0c-out>` es la salida de `kernel/k0c/build_rm_macho.sh`. Para generar las declaraciones hacen falta libclang 18 y `pip install clang==18.1.8`. `build_layer.sh` funciona igual en el Mac (`xcrun clang`), donde además compila el lado XNU contra `Kernel.framework`.
