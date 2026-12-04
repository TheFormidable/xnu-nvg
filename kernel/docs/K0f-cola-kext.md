# K0f. La cola del kext: el módulo y la vida de cada GPU

**Parte de:** [K0-estudio-port.md](K0-estudio-port.md) · **Sigue a:** [K0e-capa-xnu.md](K0e-capa-xnu.md) · **Fecha:** 2026-12-04 · **Estado:** solo compilación. No se ha enlazado ningún kext ni se ha cargado nada; K1 sigue sin estar autorizado.

K0e dio al RM los 425 símbolos que pide al sistema. Faltaba quien llame al RM: el arranque del módulo, el probe de la GPU, su apertura y cierre, las interrupciones y, más adelante, la conexión con los procesos (RMT). K0f escribe esa parte por tramos.

## Progreso

| tramo | contenido | estado |
|---|---|---|
| 1. vida del módulo y de la GPU (`src/nvxnu_device.c`) | arranque y parada del módulo, probe y remove, apertura y cierre, interrupciones, exclusión de GPUs | hecho, probado en el host |
| 1. lado XNU (`kpi/nvxnu_kpi_iokit.cpp`) | recursos del `IOPCIDevice`, bus master, interrupciones en un workloop propio | compila en el Mac (SDK 26.5) tras corregir 4 errores (ver abajo) |
| 2. el servicio IOKit (`kpi/nvxnu_service.cpp`, `kext/Info.plist.in`) | rutinas de arranque y parada del kext; la clase `XnuNvgRM` que hace match con la función de pantalla de NVIDIA, la abre en exclusiva y llama a `nvxnu_device_probe`/`remove` | compila en el Mac. La plantilla del plist no se convierte en bundle (K1) |
| 3. RMT | el `IOUserClient` que despacha `rm_ioctl`, eventos y mmap | después |

## D-K19: la interfaz en el otro sentido

`include/nvxnu_glue.h` es lo que el lado NVIDIA ofrece al lado XNU: seis funciones con tipos de C puros (`nvxnu_module_start/stop`, `nvxnu_device_probe/remove/open/close`). Así la clase IOKit no incluye ninguna cabecera de NVIDIA, igual que `nvxnu_kpi.h` en el otro sentido (D-K17).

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

### Primera pasada en el Mac (SDK 26.5)

El lado NVIDIA y `nvxnu_kpi_xnu.c` compilan, y RM + capa enlazan con `ld -r` sin duplicados. `nvxnu_kpi_iokit.cpp` tenía 4 errores, ya corregidos en la rama:
- `findPCICapability` recibe el offset como `UInt8 *`, no `UInt32 *`;
- `IOWorkLoop::closeGate`/`openGate` son protegidos: la espera al handler usa `runAction` con una acción vacía.

### Segunda pasada en el Mac (8e6ddd6)

Compilan las 25 unidades, sin errores; solo quedan avisos `-Wsign-conversion` de una cabecera de NVIDIA. RM + capa enlazan con `ld -r` (rc 0) y quedan 391 símbolos indefinidos: los 99 de K0e más 292 nuevos, 238 de `com.apple.kpi.iokit` y 54 de `com.apple.kpi.libkern`. Casi todos son la vtable heredada de `IOService` (106 son ranuras `_RESERVED*`). Las llamadas directas nuevas son `IOWorkLoop::workLoop`, `IOInterruptEventSource::interruptEventSource`, `IOEventSource::setRefcon/getRefcon` e `IOMemoryDescriptor::getPhysicalAddress`. Ninguno es privado ni de unsupported; D-K18 se mantiene.

## Arnés del host (D-K14)

`host/test_device.c` añade 71 comprobaciones; **pasan 373 de 373** en total. Los `rm_*` son grabadores solo de prueba: apuntan su nombre en una traza y devuelven lo que pide la prueba. Cada caso compara la traza con el orden de Linux:

- arranque y parada del módulo, y que un `rm_init_rm` fallido no deja nada vivo;
- probe con arranque (registros de BAR0, framebuffer de BAR1, instancia de BAR3, MSI, VGA primaria, lista, DMA de 32 bits);
- las dos mitades de la interrupción, en qué hilo van y si pueden dormir;
- apertura y cierre con y sin init-on-probe, cierre desequilibrado;
- probe rechazado (no es una controladora de pantalla), sin interrupción, con `rm_init_private_state` fallido y con un BAR inválido;
- `rm_init_adapter` fallido, sin fuente de interrupción;
- exclusión por UUID (con espacios) y de todas las GPU;
- remove con la GPU arrancada y sin arrancar.

Ningún caso simula la GPU ni el RM.
