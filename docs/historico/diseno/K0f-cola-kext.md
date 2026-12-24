# K0f. La cola del kext: el módulo y la vida de cada GPU

> **Histórico** (archivado el 24-dic-2026, antes en `kernel/docs/K0f-cola-kext.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

**Parte de:** [docs/historico/diseno/K0-estudio-port.md](K0-estudio-port.md) · **Sigue a:** [docs/historico/diseno/K0e-capa-xnu.md](K0e-capa-xnu.md) · **Fecha:** 2026-12-04 · **Estado:** completo y compilado en el Mac, solo compilación. No se ha enlazado ningún kext ni se ha cargado nada; K1 sigue sin estar autorizado.

K0e dio al RM los 425 símbolos que pide al sistema. Faltaba quien llame al RM: el arranque del módulo, el probe de la GPU, su apertura y cierre, las interrupciones y, más adelante, la conexión con los procesos (RMT). K0f escribe esa parte por tramos.

## Progreso

| tramo | contenido | estado |
|---|---|---|
| 1. vida del módulo y de la GPU (`src/nvxnu_device.c`) | arranque y parada del módulo, probe y remove, apertura y cierre, interrupciones, exclusión de GPUs | hecho, probado en el host |
| 1. lado XNU (`kpi/nvxnu_kpi_iokit.cpp`) | recursos del `IOPCIDevice`, bus master, interrupciones en un workloop propio | compila en el Mac (SDK 26.5) tras corregir 4 errores (ver abajo) |
| 2. el servicio IOKit (`kpi/nvxnu_service.cpp`, `kext/Info.plist.in`) | rutinas de arranque y parada del kext; la clase `XnuNvgRM` que hace match con la función de pantalla de NVIDIA, la abre en exclusiva y llama a `nvxnu_device_probe`/`remove` | compila en el Mac. La plantilla del plist no se convierte en bundle (K1) |
| 3. RMT (`src/nvxnu_rmt.c`, `kpi/nvxnu_userclient.cpp`) | conexiones de control y de GPU, escapes con la validación de Linux, índice de conexión y espera de eventos (R1-R4, R7) | lado NVIDIA probado en el host; el user client compila en el Mac |
| 4. mmap (R5) | memoria del RM en el proceso, retenida hasta que el proceso la desmapea | lado NVIDIA probado en el host; el lado XNU compila en el Mac |

## D-K19: la interfaz en el otro sentido

`include/nvxnu_glue.h` es lo que el lado NVIDIA ofrece al lado XNU: once funciones con tipos de C puros (`nvxnu_module_start/stop`, `nvxnu_device_probe/remove/open/close` y `nvxnu_rmt_open/close/index/ioctl/event_wait`). Así la clase IOKit no incluye ninguna cabecera de NVIDIA, igual que `nvxnu_kpi.h` en el otro sentido (D-K17).

## Tramo 1: el orden de Linux

El código sigue `nvidia_init_module`, `nv_pci_probe_body`, `nv_start_device`, `nv_open_device`, `nv_close_device`, `nv_stop_device`, `nv_shutdown_adapter`, `nvidia_isr` y `nv_pci_remove_helper` de kernel-open (leídos para conocer el comportamiento, no copiados). Las llamadas al RM son las mismas y van en el mismo orden, y cada fallo deshace lo mismo que en Linux.

- **Módulo.** Arranca la capa (registro, memoria, cola global, raíz de capacidades), luego `rm_init_rm` y luego los locks del dispositivo de control. Para en orden inverso y termina con `rm_shutdown_rm`.
- **Probe.** `rm_wait_for_bar_firewall`, `rm_is_supported_pci_device`, habilitar la memoria, comprobar que hay interrupción y BAR0, `rm_init_event_locks`, `rm_is_supported_device`, `rm_init_private_state`, validar todos los BAR, asignar registros, framebuffer e instancia saltando la mitad alta de cada BAR de 64 bits, bus master, `rm_init_dynamic_power_management`, UUID, firmware, exclusión, arranque si toca, alta en la lista, `rm_notify_gpu_addition` y, al final, `rm_enable_dynamic_power_management`.
- **Init-on-probe.** La política es la de `NVreg_GpuInitOnProbe` (AUTO por defecto). En una GPU PCI sin NUMA ni computación confidencial, el RM se inicializa en el probe, como en Linux 620.
- **Apertura y cierre.** El primer open arranca la GPU si no arrancó en el probe. El último close la para salvo que arrancara en el probe. Se devuelven los mismos errores que en Linux (`EPERM` si está excluida, `ENODEV` si se está quitando, `EIO` si su inicialización falló, `EBUSY`).
- **Interrupciones (D-K13).** `rm_gpu_handle_mmu_faults` y `rm_isr` se ejecutan en el workloop de la GPU, marcadas como contexto de interrupción. Si el RM pide la mitad inferior, `rm_isr_bh` va justo después en el mismo hilo, que puede dormir, como el handler con hilo de Linux. Si solo hay fallos de MMU, `rm_isr_bh_unlocked` va a la cola propia de la GPU.
- **Remove.** Primero baja de la lista y `rm_notify_gpu_removal`. Espera a que se cierren las conexiones abiertas. Luego vienen la parada, `rm_cleanup_dynamic_power_management`, los locks de eventos, `rm_i2c_remove_adapters` y `rm_free_private_state`.

### Diferencias con Linux, a propósito

| Linux | aquí | por qué |
|---|---|---|
| `request_mem_region` sobre BAR0 | no existe | IOKit entrega el `IOPCIDevice` a un solo driver |
| el minor se asigna al final del probe | se asigna antes de `rm_init_private_state` | `nv_get_dev_minor` es correcto desde el principio |
| `nv_resize_pcie_bars`, ATS/SVA | no | en el Mac el firmware (OpenCore) dimensiona los BAR; macOS no tiene SVA |
| MSI-X si el RM lo permite | un vector MSI o la línea | se mide en K1 si el RM necesita más |
| `primary_vga` por la bandera ROM shadow | la consola de arranque cae dentro de uno de sus BAR | es el mismo criterio del árbitro VGA de Linux en EFI |
| la cola de la mitad inferior se para antes de liberar la IRQ | la interrupción se enmascara y se espera al handler, luego se vacía la cola | no queda ninguna ventana en la que llegue trabajo a una cola parada |
| FLR con `pcie_reset_flr` | se registra y se descarta | macOS no da a un kext un reset de función PCIe |
| claves por dispositivo (`NVreg_RegistryDwordsPerDevice`) | todavía no | su única fuente serían boot-args (K1) |

### Lado XNU

- `nvxnu_kpi_pci_info` lee identificadores, clase, línea de interrupción, MSI y MSI-X del espacio de configuración. Los BAR salen de `getDeviceMemoryWithRegister`, y la mitad alta de un BAR de 64 bits queda vacía, como `pci_resource` en Linux.
- `nvxnu_kpi_pci_enable` habilita la memoria y `nvxnu_kpi_pci_set_master` el bus master. Al quitar la GPU solo se apaga el bus master: `NV_PCI_DISABLE_DEVICE` también deja la memoria encendida.
- Cada interrupción tiene su `IOWorkLoop` y un `IOInterruptEventSource`. Se elige el primer índice MSI (`kIOInterruptTypePCIMessaged`) si se pide, y si no la línea. `disable` ejecuta una acción vacía con `IOWorkLoop::runAction`, que toma la puerta del workloop: al volver, ningún handler sigue en marcha (`closeGate` es protegido en el SDK 26.5).

## Tramo 3: las conexiones RMT

Una conexión RMT es lo que en Linux es un fichero abierto de `/dev/nvidiactl` (tipo 0) o de `/dev/nvidiaN` (tipo 1). `src/nvxnu_rmt.c` sigue `nvidia_ctl_open`, `nvidia_open`, `nvidia_ctl_close`, `nvidia_close_callback` y `nvidia_ioctl`:
- **Apertura.** La de control marca el dispositivo de control (`NV_FLAG_INITIALIZED | NV_FLAG_CONTROL`). La de GPU abre el dispositivo, y si es la primera vez lo arranca. Cada conexión recibe un índice libre, que es el "fd" con el que el RM la busca (`nv_get_file_private`).
- **Escapes (R3).** Primero se valida contra la tabla del propio RM (`rm_validate_ioctls`) y después contra las escapes del sistema con su tamaño exacto, como `nv_validate_ioctl_data`. Las de solo control (`CARD_INFO`, `ATTACH_GPUS_TO_FD`, `CHECK_VERSION_STR`, `SYS_PARAMS`) y las de solo GPU (`QUERY_DEVICE_INTR`, `NUMA_INFO`, `SET_NUMA_STATUS`, `EXPORT_TO_DMABUF_FD`) responden lo mismo que en Linux sin NUMA ni dma-buf. Todo lo demás va a `rm_ioctl`.
- **Cierre.** `rm_cleanup_file_private`, y después se cierra el dispositivo. Una conexión de control devuelve también las GPU que tenía adjuntas.
- **Diferencias a propósito.** No se sigue `NV_ESC_IOCTL_XFER_CMD`, porque el transporte lleva la escape y su tamaño reales y así nunca se sigue un puntero de usuario anidado. `WAIT_OPEN_COMPLETE` siempre dice éxito, porque las aperturas son síncronas. Si el RM pide quitar la GPU tras el último cierre, se registra y no se hace nada (lo decide K1).

`kpi/nvxnu_userclient.cpp` es el `IOUserClient` (`XnuNvgRMT`, el `IOUserClientClass` de la personalidad). Solo usa escalares: 0 caps, 1 escape (escape, dirección, tamaño: el kernel copia el argumento de la tarea y lo devuelve, como `nvidia_ioctl`), 2 índice y 3 espera de eventos. `clientClose` espera a las llamadas en curso antes de cerrar la conexión, así que el RM nunca pierde una conexión en mitad de una escape. Los selectores 4 y 5 mapean y desmapean (tramo 4).

## Tramo 4: mapear memoria del RM en el proceso (R5)

Como `nvidia_mmap_helper`: el mapeo toma el contexto que la última escape de mapeo del RM dejó en la conexión (`nv_acquire_file_va`). Sin contexto no hay mapeo.
- **Conexión de GPU (memoria de BAR).** El tamaño tiene que ser exactamente el del área del RM. Si `rm_disable_iomap_wc` lo pide, WC pasa a UC. Bajo el lock de mmap se comprueba `safe_to_mmap` y se marca que hay mapeos.
- **Conexión de control (páginas de sistema).** Las páginas `[page_index, page_index + n)` de la asignación, unidas cuando son consecutivas, con su modo de caché. El mapeo retiene la asignación (`nv_inc_alloc_refcount`), y desmapear la suelta: si el RM ya la liberó, se libera entonces, como hace el cierre de la VMA en Linux.
- **Solo lectura** si el contexto no tiene `NV_PROTECT_WRITEABLE`, o si lo pide el proceso (`RMT_MAP_READ_ONLY`).
- **Lado XNU.** `nvxnu_kpi_map_user` crea un `IOMemoryDescriptor` físico y lo mapea en la tarea con `createMappingInTask`. El user client guarda cada mapeo y lo quita al desmapear o al cerrarse la conexión (antes que la conexión, como las VMA antes que el fichero).
- **Diferencia a propósito.** Cuando no es seguro mapear (`safe_to_mmap` falso), Linux deja la VMA sin páginas y el proceso falla después, al tocarla. Aquí se rechaza con `EAGAIN`. La revocación de mapeos ya hechos (`nv_revoke_gpu_mappings`) solo se anota: quitar las páginas a los procesos es trabajo de K1, junto con la gestión de energía.

**Corrección de K0e.** Al liberar una conexión, ahora se espera a que terminen los avisos de eventos que el RM tenga en curso sobre ella (`event_posting_refcount`, `os.c`) y se liberan sus registros de mapeo, como `nv_free_file_private`. Antes no se hacía.

### Primera pasada en el Mac (SDK 26.5)

El lado NVIDIA y `nvxnu_kpi_xnu.c` compilan, y RM + capa enlazan con `ld -r` sin duplicados. `nvxnu_kpi_iokit.cpp` tenía 4 errores, ya corregidos en la rama:
- `findPCICapability` recibe el offset como `UInt8 *`, no `UInt32 *`;
- `IOWorkLoop::closeGate`/`openGate` son protegidos: la espera al handler usa `runAction` con una acción vacía.

### Segunda pasada en el Mac (8e6ddd6)

Compilan las 25 unidades, sin errores; solo quedan avisos `-Wsign-conversion` de una cabecera de NVIDIA. RM + capa enlazan con `ld -r` (rc 0) y quedan 391 símbolos indefinidos: los 99 de K0e más 292 nuevos, 238 de `com.apple.kpi.iokit` y 54 de `com.apple.kpi.libkern`. Casi todos son la vtable heredada de `IOService` (106 son ranuras `_RESERVED*`). Las llamadas directas nuevas son `IOWorkLoop::workLoop`, `IOInterruptEventSource::interruptEventSource`, `IOEventSource::setRefcon/getRefcon` e `IOMemoryDescriptor::getPhysicalAddress`. Ninguno es privado ni de unsupported; D-K18 se mantiene.

### Tercera pasada en el Mac (805404a)

Compilan las 27 unidades, sin errores. RM + capa enlazan con `ld -r` (rc 0), y quedan 431 indefinidos: los 391 de la segunda pasada más 40 de `com.apple.kpi.iokit`, que son la vtable y los métodos heredados de `IOUserClient` (16 son ranuras `_RESERVED*`), además de `IOService::probe` y `IOService::stop`. Los mapeos al proceso no añaden ninguno. Ninguno es privado ni de unsupported, así que D-K18 se mantiene: **K0f compila entero en el Mac.**

## Arnés del host (D-K14)

`host/test_device.c` añade 72 comprobaciones y `host/test_rmt.c` 44; **pasan 418 de 418** en total. Los `rm_*` son grabadores solo de prueba: apuntan su nombre en una traza y devuelven lo que pide la prueba. Cada caso compara la traza con el orden de Linux:

- arranque y parada del módulo, y que un `rm_init_rm` fallido no deja nada vivo;
- probe con arranque (registros de BAR0, framebuffer de BAR1, instancia de BAR3, MSI, VGA primaria, lista, DMA de 32 bits);
- las dos mitades de la interrupción, en qué hilo van y si pueden dormir;
- apertura y cierre con y sin init-on-probe, cierre desequilibrado;
- probe rechazado (no es una controladora de pantalla), sin interrupción, con `rm_init_private_state` fallido y con un BAR inválido;
- `rm_init_adapter` fallido, sin fuente de interrupción;
- exclusión por UUID (con espacios) y de todas las GPU;
- remove con la GPU arrancada y sin arrancar;
- conexiones RMT: índices distintos, validación por la tabla del RM y por tamaño, XFER rechazado, escapes de control y de GPU, adjuntar GPU (que las arranca) y devolverlas al cerrar, el RM encuentra su conexión por índice;
- mapeos: sin contexto, tamaño que no coincide, longitud sin redondear, rangos de BAR con WC, rechazo cuando no es seguro, páginas de una asignación unidas en un rango de solo lectura, y la asignación que sigue viva mientras está mapeada aunque el RM la libere.

Ningún caso simula la GPU ni el RM.
