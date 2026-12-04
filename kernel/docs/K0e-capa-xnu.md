# K0e. La capa XNU del RM de NVIDIA

**Parte de:** [K0-estudio-port.md](K0-estudio-port.md) · **Fecha:** 2026-12-04 · **Estado:** solo compilación. No se ha enlazado ningún kext ni se ha cargado nada; K1 sigue sin estar autorizado.

K0c dejó el RM compilado como Mach-O de kernel, pidiendo 426 símbolos al sistema ([K0c-rm-macho.md](K0c-rm-macho.md)). K0e escribe la capa que los da. Este documento crece con cada tramo.

## Progreso

| tramo | símbolos | estado |
|---|---|---|
| declaraciones exactas | 425 de 426 (`__bzero` lo emite el compilador y lo da XNU) | hecho |
| stubs honestos, generados | 159: 69 stub, 19 fabric, 71 cripto | hecho, compilan con `-Werror` contra las cabeceras de NVIDIA |
| núcleo: memoria, cadenas, locks, semáforos, tiempo, registro, CPU, constantes de página | 67 | hecho, probado en el host (D-K14) |
| utilidades de NVLink/NVSwitch | 33 | hecho |
| proceso, derechos, memoria de usuario, ficheros, consola, registro (`nv_parms`, `os_registry_init`) | 21 | hecho, probado en el host |
| estado por GPU y por conexión: temporizadores, eventos, búsqueda de conexiones, locks de mmap, informes | 22 | hecho, probado en el host |
| lado XNU (`kpi/nvxnu_kpi_xnu.c`) | 56 funciones de `nvxnu_kpi.h` | escrito, falta compilarlo en el Mac |
| dispositivo: DMA y páginas, PCI, ACPI, mapeos, IRQ, energía, puertos, pantalla, firmware, capacidades | 123 | pendiente |

Medido con `kernel/xnu/build_layer.sh`: de los 426, la capa ya define 302 y faltan 124. Fuera de sí misma, el lado NVIDIA solo necesita las 55 funciones de `nvxnu_kpi.h` y `memcmp`, que exporta libkern. Ningún símbolo de la capa choca con uno del RM. `memcpy` y `memset` los define el propio RM.

## Declaraciones exactas

`kernel/inventory/gen_rm_prototypes.py` busca, para cada símbolo, una unidad del RM que lo usa (`llvm-nm -u` sobre los objetos de K0c). Después analiza esa unidad con libclang y sus mismos flags de K0c, y anota la declaración que el RM ve: tipo, retorno, parámetros, si es variádica y la cabecera.

El resultado está en `kernel/inventory/ogkm-620.70.06-rm-prototypes.csv`. Si una cabecera no se analiza bien, el script se detiene, porque libclang convierte en silencio un tipo desconocido en `int`.

## Stubs honestos

`kernel/xnu/gen_stubs.py` genera `kernel/xnu/gen/nvxnu_stubs_{os,crypto,nvswitch,nvlink}.c`. Cada fichero incluye las cabeceras de NVIDIA que declaran sus funciones, así que el compilador comprueba cada stub contra el prototipo de NVIDIA.

El valor de cada stub sale, por este orden, de:
1. **Una entrada explícita en `POLICY`, con su origen.** Puede ser lo que devuelve Linux en una dGPU de escritorio sin esa función, o el fallback que el propio `os-interface.h` de NVIDIA define para los unix que no son Linux.
2. **El "no soportado" de su tipo:** `NV_ERR_NOT_SUPPORTED`, `NVL_ERR_NOT_SUPPORTED`, `false` o `NULL`.

Un stub que devuelve un entero sin entrada en `POLICY` es un error del generador, porque no hay un valor honesto por defecto. Las variables que indican si existe una función (`os_cc_*`, `os_tdisp_enabled`, `os_dma_buf_enabled`, `os_imex_channel_is_supported`) valen `NV_FALSE`.

Cada stub registra su primera llamada con `nvxnu_stub_hit()` y la marca `NVRM-xnu: STUB <función>`, la misma del kext del fork. Así las medidas de K0d se pueden repetir con nuestro controlador. La tabla completa, con el valor y el origen de cada uno, está en `kernel/xnu/gen/stubs.csv`.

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

## Arnés de conformidad (D-K14)

`kernel/xnu/host/run_conformance.sh` compila el lado NVIDIA para el host, con los mismos defines e includes del RM. Lo enlaza con `host/nvxnu_kpi_host.c`, que implementa `nvxnu_kpi.h` con pthreads, y ejecuta `host/test_conformance.c` con ASan y UBSan.

Las pruebas cambian el contexto como lo vería la capa: interrupciones desactivadas, o dentro de `rm_isr`. Después comparan cada código de retorno con el de `kernel-open` en ese contexto. No simulan ni la GPU ni el RM.

**Resultado: 115 de 115.** Las comprobaciones cubren:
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
- un stub que registra su primera llamada una sola vez.

Para `os_registry_init` y `os_dbg_init`, la prueba registra las llamadas a las entradas del registro del RM (`rm_parse_option_string`, `rm_write_registry_*`) y a sus callbacks de temporizador (`rm_run_rc_callback`, `rm_run_nano_timer_callback`). Esos registradores solo existen en el test y no simulan el RM.

## Cómo se reproduce

```
python3 kernel/inventory/gen_rm_prototypes.py <ogkm> <k0c-out> kernel/inventory/ogkm-620.70.06-rm-undefined-macho.txt kernel/inventory/ogkm-620.70.06-rm-prototypes.csv
python3 kernel/xnu/gen_stubs.py kernel/inventory/ogkm-620.70.06-rm-prototypes.csv kernel/inventory/ogkm-620.70.06-rm-undefined.csv kernel/xnu/gen
bash kernel/xnu/build_layer.sh <ogkm> <k0c-out> <salida>
bash kernel/xnu/host/run_conformance.sh <ogkm> <k0c-out> <salida-host>   # gcc con ASan/UBSan
```

`<k0c-out>` es la salida de `kernel/k0c/build_rm_macho.sh`. Para generar las declaraciones hacen falta libclang 18 y `pip install clang==18.1.8`. `build_layer.sh` funciona igual en el Mac (`xcrun clang`), donde además compila el lado XNU contra `Kernel.framework`.
