# NVGDisplay D0–D1: el NVKMS oficial de NVIDIA 620.70.06 sobre XNU

**Fecha:** 2026-12-04 · **Estado:** D0 y D1 hechos en la nube (compilación Mach-O y arnés de host). **No se ha cargado nada.** Nada de esto se declara operativo hasta la validación física (D2, en la ventana K1 con USB).

**Objetivo (Isaac, 2026-12-04 06:10Z):** portar el NVKMS oficial de NVIDIA 620.70.06 a XNU conservando su núcleo sin modificaciones y escribiendo solo la capa de integración. Primero la RTX 5050 (GB207) con una pantalla.

## Resultado

| fase | qué | resultado |
|---|---|---|
| D0 | `src/nvidia-modeset` + `src/common/displayport` + kapi + nvidia-3d/push/headsurface, **sin modificar**, como Mach-O de kernel x86_64 (`d0/build_nvkms_macho.sh`) | **225 unidades C/C++ + 5 blobs de shaders, 0 fallos.** Quedan **61 símbolos indefinidos**: 59 `nvkms_*` de `nvidia-modeset-os-interface.h` + `__bzero` y `memcpy` (del kernel). Ningún símbolo de C++ en tiempo de ejecución: la librería DP trae su propio `operator new/delete`. |
| D1 | capa XNU (`xnu/src/nvgd_os.c`, `xnu/src/nvgd_q.c`) | Define **las 59** `nvkms_*`. Al núcleo solo le faltan `__bzero` y `memcpy`. La capa pide a NVGRM 31 `nvxnu_kpi_*` y `nvidia_get_rm_ops`, más `nvgd_kpi_yield` propio (`xnu/build_display.sh`). |
| D1 | frontera RM en NVGRM (`kernel/xnu/src/nvxnu_modeset.c`) | Puerto de `nv-modeset-interface.c` + `nvidia_dev_get/put`. Compila como Mach-O con las banderas del RM. |
| D1 | arnés de host del display (`xnu/host/run_host.sh`) | **El núcleo NVKMS real** compilado para el host + la capa + el KPI de pthreads de NVGRM: **77/77** con ASan/UBSan/LSan, 5 repeticiones sin fallos ni fugas (38 de D1 + 23 de `nvg_display_mem_bar1` + 3 de los punteros del nub + 13 del cliente de consola). |
| Mac | SDK 26.5, cf61f09 | D0: 225 fuentes, 230 objetos, 0 fallos, 61 indefinidos. D1: las 4 unidades (incluido el lado XNU `nvgd_kpi_xnu.c` y `nvgd_service.cpp`) compilan sin fallos; al núcleo solo le faltan `__bzero` y `memcpy`. |
| D2 | `NVGDisplay.kext` en el Mac (`build_kext.sh`, 0c0b7ad sobre K1 3e6f9a4, SDK 26.5) | **D2 BUILD PASS**, sin cargar nada: ejecutable de 1,6 MB (sha256 497e617e…), contra `XnuNvgRM` build2 (50e3927a…). `kmod_info` presente y los 3 exports; 34 símbolos vienen de NVGRM, todos exportados por él; kmutil resuelve 297 en los KPI de Apple y deja 0 sin resolver; 0 instrucciones FPU/SSE; marco de pila mayor de 1112 B (`UpdateEvoLockState`). kmutil no comprueba la dependencia porque NVGRM no está instalado (lo inyecta OpenCore). |
| D1 | arnés de NVGRM (`kernel/xnu/host/run_conformance.sh`) | **437/437** (418 anteriores + 19 nuevos de `test_modeset.c`). |

## Arquitectura

```
NVGFramebuffer (kernel/nvgfb, IOFramebuffer)       ← consumidor de KAPI, como nvidia-drm en Linux
      │  nvKmsKapiGetFunctionsTable (nvkms-kapi.h 620.70.06, sin cambios)
      ▼
NVGDisplay.kext  ┌──────────────────────────────────────────────┐
                 │ núcleo NVKMS 620.70.06 SIN MODIFICAR (D0)     │  evo4 (Blackwell), DP, HDMI/FRL, VRR, HDR, LUT, cursor…
                 ├──────────────────────────────────────────────┤
                 │ nvgd_os.c: las 59 nvkms_* (D1)                │  ≈ nvidia-modeset-linux.c
                 │ nvgd_service.cpp: kext + nub NVGDisplayDevice │  lado XNU
                 └──────────────────────────────────────────────┘
      │  nvidia_get_rm_ops (op = rm_kernel_rmapi_op)     nvxnu_kpi_* (spin, sleep, timers, rw, hilos, log)
      ▼
NVGRM.kext (RM oficial 620.70.06 + capa XNU K0e/K0f + nvxnu_modeset.c)
```

## Decisiones

- **D-D1. El núcleo se compila con las líneas de NVIDIA.** Igual que K0c (D-K16): `make -n` con `TARGET_OS=Linux` para que las definiciones coincidan con el RM con el que enlaza, y solo se cambia la cadena de herramientas (clang/clang++ para `x86_64-apple-macos13` con `-mkernel`; C++ además con `-fapple-kext`). Se quitan solo banderas de GCC/Linux (`-mcmodel=kernel`, *thunks* retpoline, `-mfunction-return`, `-fcf-protection`, `-mno-3dnow`). Los cinco blobs de shaders comprimidos (Linux: `ld --format=binary`) se incrustan con `.incbin` en `__TEXT,__const` con los mismos símbolos `_binary_<arch>_shaders_xz_{start,end}` que espera `nvidia-3d-init.c`. El `OUTPUTDIR` de make va al directorio de salida propio y el id de NVIDIA (`g_nvid_string.c`) se escribe allí, así que **no se escribe nada dentro del árbol de NVIDIA** (que en el Mac se comparte entre compilaciones). Ningún fichero fuente de NVIDIA se toca.
- **D-D2. NVGDisplay es un kext aparte que depende de NVGRM.** Como `nvidia-modeset.ko` sobre `nvidia.ko`. Así el primer arranque K1 va sin pantalla (la da el GOP) y NVGDisplay se carga después. `OSBundleLibraries`: NVGRM 620.70.06 + KPI. `CFBundleVersion` = `OSBundleCompatibleVersion` = 620.70.06.
- **D-D3. Un solo KPI.** La capa usa `nvxnu_kpi.h` de NVGRM (ya probado en K0e/K0f, con su versión de pthreads para el host). NVGRM tiene que exportar esos símbolos y `nvidia_get_rm_ops` (acordado con el hilo K1). Lo único propio es `nvgd_kpi_yield` (`thread_block` sin espera pendiente, como `schedule()` en un bucle de sondeo).
- **D-D4. Frontera con el RM = `nvidia_get_rm_ops`.** `nvxnu_modeset.c` en NVGRM: `alloc_stack`/`free_stack` (en x86_64 no hay pila alternativa: NULL con éxito, como Linux), `enumerate_gpus` (toda la lista de GPU, también las excluidas, como Linux), `open_gpu`/`close_gpu` (= `nvidia_dev_get/put`: abre el dispositivo y cuenta un cliente de kernel externo salvo `reset_aware`), `op = rm_kernel_rmapi_op` (el del RM), `set_callbacks` (rechaza doble registro y doble borrado). `allow_write_combining = TRUE` como Linux 620. Ganchos `nvxnu_modeset_probe/remove/suspend/resume`: el hilo K1 los llama donde `nv-pci.c` y `nv.c` llaman a los suyos (probe tras `rm_notify_gpu_addition`; remove al principio).
- **D-D5. Contextos y temporizadores.**
  - Un hilo de trabajo (`nvkms_kthread_q`) ejecuta temporizadores y eventos KAPI, en orden. El de temporizador toma el *PM lock* (lectura) y `nvkms_lock`, como `nvkms_kthread_q_callback`.
  - **Los temporizadores con *ref_ptr* se piden desde el contexto de *callback* del RM** (vblank, hotplug, DP IRQ, HDMI FRL, framelock: los 6 llamadores de 620.70.06 piden retardo 0). En Linux es un *tasklet* con `GFP_ATOMIC`. Aquí no se reserva memoria en ese contexto: salen de un **pool preasignado de 256** y, si se vacía, se rechaza como puede rechazar `GFP_ATOMIC`. Un retardo distinto de 0 en ese camino también se rechaza (contado en `nvgd_get_stats`).
  - Al parar: los temporizadores con retardo que aún no dispararon se cancelan y liberan; lo que ya está en cola se ejecuta (como `nv_kthread_q_stop`).
  - **Para NVGFramebuffer:** `eventCallback` corre en el hilo de trabajo **sin** `nvkms_lock` (puede llamar a KAPI). Los *callbacks* de `registerVblankIntrCallback` corren en el mismo hilo **con** `nvkms_lock` (no llamar a KAPI desde ahí). Nunca en el filtro de interrupción.
- **D-D6. Sin clientes de espacio de usuario.** No hay `/dev/nvidia-modeset`: el único cliente es KAPI (NVGFramebuffer). `nvkms_get_per_open_data(fd)` → NULL y `nvkms_fd_is_nvidia_chardev(fd)` → FALSE: es la respuesta de Linux para un fd que no es de NVKMS. Sin la cola de cierre diferido (solo existe para ficheros de usuario).
- **D-D7. Parámetros del módulo** con los valores por defecto de Linux 620.70.06 (`hdmi_deepcolor=1`, `max_output_color_depth=10`, `opportunistic_flip_sync=1`, `output_rounding_fix=1`…). Se cambian con boot-args `nvgd_<nombre>=<valor>` (p. ej. `nvgd_debug=1`, `nvgd_disable_hdmi_frl=1`).
- **D-D8. Sin syncpoints de Tegra, sin *backlight*, sin extcon:** las respuestas de Linux sin nvhost, sin clase backlight y sin `CONFIG_EXTCON_DISP_CABLE_STATE`. La 5050 de escritorio no tiene panel interno.
- **D-D9. Exportaciones de KAPI** iguales a `nvidia-modeset.ko`: `nvKmsKapiGetFunctionsTable` y los siete helpers F16/F32.
- **D-D10. Nub por GPU** `NVGDisplayDevice` (hijo de `XnuNvgRM`), con `nvg-gpu-id`, `nvg-kapi-version`=620.70.06 y `nvg-display-abi`=1. La GPU se identifica comparando el `IOPCIDevice` con `os_device_ptr` de `enumerate_gpus`. Contrato acordado con NVGFramebuffer (`kernel/nvgfb/docs/NVGFB-00-diseno.md` §2, PR #26).
- **D-D11. Rango BAR1 para NVGFramebuffer** (`include/nvgd_display.h`, `src/nvgd_fb.c`): `nvg_display_mem_bar1(dev, mem, &phys, &len)` y `nvg_display_mem_bar1_put(dev, mem)`. Es lo que hace nvidia-drm en Linux (`__nv_drm_gem_nvkms_map`): `mapMemory(NVKMS_KAPI_MAPPING_TYPE_USER)` con el cliente RM de NVKMS. El RM sin modificar (`os.c`, `osMapPciMemoryAreaUser`) devuelve la dirección de bus de la ventana BAR1, porque el cliente de NVKMS es de kernel y no tiene fichero, así que no se registra contexto de mmap. No hace falta ninguna búsqueda nueva en NVGRM. Reglas tomadas de nvidia-drm y KAPI: solo vidmem; en GPU con memoria coherente, solo si es contigua; mientras exista el mapeo se mantiene el bloqueo de GC6 (KAPI lo exige a los mapeos USER). Varias llamadas sobre la misma memoria comparten un mapeo con contador de referencias, para no gastar BAR1 (sin ReBAR la ventana puede ser de 256 MiB). La clave es (dispositivo, memoria, `hRmHandle`), así que una `NvKmsKapiMemory` liberada y reutilizada no coincide. Tabla de 16 mapeos vivos. Cada `NV_TRUE` necesita su `put`, y el último `put` va antes de `freeMemory`. Si al parar falta algún `put`, se registra en el log. `nvgd_stats.bar1_live` cuenta los mapeos vivos.
- **D-D12. Punteros por el nub para NVGFramebuffer.** OpenCore solo inyecta en el BootKC e IOGraphicsFamily solo está en el SystemKC (lo vio F1). Por eso NVGFramebuffer tiene que ir al auxKC desde /L/E. Ese auxKC se compila en el arranque normal, donde NVGDisplay no existe, así que NVGFramebuffer no puede enlazar sus símbolos. `NVGDisplayDevice` responde a `callPlatformFunction("nvgDisplayPointers", false, &p, 0, 0, 0)` con `struct nvgd_display_ptrs {abi=1; get_functions_table; mem_bar1; mem_bar1_put}`, la disposición que propuso el hilo F. Solo devuelve `kIOReturnSuccess` si el llamante pide `abi` 1; si NVKMS no arrancó, devuelve `kIOReturnNotReady`. Los símbolos se siguen exportando. Los punteros valen mientras el nub esté presente, porque el kext no puede descargarse con instancias vivas.
- **D-D13. NVKMS arranca en el primer `start` del nub, no en el `kmod start`.** Durante `kmod start` la carga de kexts está bloqueada, y un cuelgue ahí tumbó el primer arranque K1 (D-K23, visto por el hilo K1). `nvKmsModuleLoad` llama al RM, así que se ejecuta en el hilo de *matching* de `NVGDisplayDevice::start`, protegido por un `IOLock`. Se intenta una sola vez: si falla, se registra "NVKMS did not start" y los nubs no arrancan. El `kmod start` solo reserva el cerrojo, y el `kmod stop` para NVKMS si llegó a arrancar.
- **D-D14. Devolver la consola con la restauración oficial de NVKMS, sin NVGFramebuffer** (`src/nvgd_console.c`). En el primer arranque K1 la imagen del firmware se perdió al iniciar el RM. En Linux vuelve cuando nvidia-drm, que es un cliente KAPI, abre el dispositivo y suelta la propiedad del modeset: `ReleaseModesetOwnership` → `RestoreConsole` → `nvEvoRestoreConsole` pone en cada pantalla conectada la superficie de consola que el RM reservó a partir del framebuffer de arranque (`nv_get_screen_info`). Con `enableConsoleHotplugHandling`, que activa `allocateDevice`, NVKMS la vuelve a restaurar en cada conexión mientras nadie es dueño del dispositivo. NVGDisplay hace de ese cliente y nada más: `allocateDevice`, `grabOwnership`, `releaseOwnership`, y conserva el dispositivo. No elige modos ni crea superficies: el motor de pantalla es el de NVKMS, sin modificar. Lo hace en un hilo propio (`allocateDevice` abre la GPU y el RM la levanta, GSP incluido) que lanza el `start` del nub. Está activo por defecto; `nvgd_console=0` lo desactiva. El nub publica `nvg-console` (estado al arrancar) y el log dice qué paso falló. Un dueño posterior (NVGFramebuffer) toma y suelta la propiedad como siempre. Si no hay superficie de consola (el RM no reservó nada), NVKMS cae a la restauración del propio RM (libera y reasigna el canal *core*). Que haya imagen solo se da por bueno con una foto de la pantalla.

## Qué comprueba el arnés de host (77)

Con el **núcleo NVKMS real** enlazado, no con un sustituto:
- cola: orden, rechazo de un ítem ya en cola, `flush` que espera a un ítem que se reencola, `stop` que vacía la cola;
- temporizadores: inmediato (en el hilo de trabajo y con `nvkms_lock`), con retardo (nunca antes de tiempo), cancelado antes de disparar (no corre y se libera), *ref_ptr* (recibe el objeto; si el objeto se libera antes, se cancela), pool (256 sí, el 257 no, retardo no; se rellena), parada con un temporizador pendiente (sin fuga);
- *PM lock*: el camino `try` falla mientras la suspensión lo tiene;
- arranque del módulo: un RM de otra versión se rechaza con el mensaje de Linux; con un RM que no está (todas las llamadas devuelven `NV_ERR_NOT_SUPPORTED`) NVKMS pide su cliente raíz una vez, registra "Failed to initialize client", y la capa deshace todo (callbacks puestos y quitados, hilo parado, sin fugas);
- KAPI: la tabla de 620.70.06 se entrega completa y otra versión se rechaza;
- cliente de consola (13), con dobles de las cuatro llamadas KAPI (sin RM, sin GPU y sin la restauración de NVKMS): orden `allocateDevice` → `grabOwnership` → `releaseOwnership` en el hilo de consola; un segundo `start` del nub no repite nada; si falla `allocateDevice` no se llama a `grab`; si falla `grab` no se llama a `release` y el paso queda en el log; la parada libera los dispositivos; apagado antes del arranque y después de la parada;
- punteros del nub (3): ABI distinta rechazada, ABI 1 devuelve las tres funciones, NULL rechazado;
- `nvg_display_mem_bar1` (23): la contabilidad de la tabla, con dobles de las cuatro llamadas KAPI que hace (`mapMemory`, `unmapMemory` y el bloqueo de GC6). No hay RM ni GPU detrás, y ninguna dirección es BAR1 real. Se comprueba: rechazo antes de arrancar, después de parar y con argumentos NULL; sysmem; GPU coherente con memoria no contigua; mapeo USER con su tamaño; mapeo compartido y su contador; el último `put` desmapea y suelta el GC6; memoria reutilizada; rechazo del RM sin dejar nada retenido; fallo del GC6 que deshace el mapeo; tabla llena (16); `put` desconocido; `put` que falta al parar.

`test_modeset.c` (19) en el arnés de NVGRM: versión, `op` = RMAPI del RM, pila NULL, callbacks, enumeración de la GPU probada (id, PCI, IOPCIDevice), `open_gpu` arranca la GPU y cuenta el cliente externo, `reset_aware`, cierres equilibrados, ganchos de probe/remove.

## Pendiente

- **D1, tramo 2: hecho (D-D11).** NVGFramebuffer ya hace el `put` antes de `freeMemory` (PR #29, 3fbc7a5). La dirección real solo se verá en D2.
- **D2 (física, dentro de la ventana K1, USB).** Preparado; nada se ha cargado todavía.
  - **Construcción en el Mac:** `kernel/display/build_kext.sh OGKM_TREE NVGRM_OUT OUT`. Enlaza `NVGDisplay.kext` (núcleo D0 + capa D1 + `kmod_info`), igual que K1 con `XnuNvgRM.kext`. Comprueba sin cargar nada: los tres exports que enlaza NVGFramebuffer; que cada símbolo indefinido lo resuelvan los KPI de Apple o los exports de `XnuNvgRM`; que no haya instrucciones FPU/SSE; los marcos de pila; y `kextutil -n -t` con NVGRM como dependencia. NVGRM tiene que estar construido desde un árbol con `nvxnu_modeset.c` (este PR) para exportar `nvidia_get_rm_ops`.
  - **Memoria USB:** el perfil K1 de `kernel/k1/k1_usb.sh` añade `NVGDisplay.kext` en *Kernel > Add* después de `XnuNvgRM.kext` (lo hace el hilo K1). Con NVGFramebuffer nativo detrás, cuando el hilo F lo tenga.
  - **Escalera, en el menor número de arranques:** (a) K1 solo (NVGRM, pantalla GOP); (b) K1 + NVGDisplay: NVKMS carga y aparece el nub; (c) + NVGFramebuffer nativo: pantallas y conectores (comparar con el oráculo DCB: 3 DP + 1 HDMI, issue #189 de nvdriver), EDID, *modeset* a la resolución nativa con superficie en VRAM, `nvg_display_mem_bar1` dentro de la BAR1 de la 5050, y vblank. Si (a) pasa en la misma ventana, (b) y (c) pueden ir en un solo arranque: el log separa cada capa.
  - **Lectura:** `kernel/display/d2-check.sh TAG`, como usuario y en solo lectura. Recoge kexts, ioreg de los nubs, todas las líneas `nvidia-modeset:`/`NVGDisplay`/`NVGFB:` del arranque y un resumen D2.0–D2.5. Se repite en el arranque normal posterior para comprobar la recuperación. Si el resultado es una imagen, solo cuenta con una foto de la pantalla.
  - **Recuperación:** arrancar sin la memoria USB; el disco interno no se toca.

## Riesgos conocidos

- La GB207 nunca ha pasado por NVKMS sobre XNU; nvdriver tampoco la ha probado en hardware (su escritorio con NVKMS oficial es en GA102).
- Si el contexto real de los *callbacks* del RM en NVGRM resulta ser de interrupción primaria, el pool sigue sirviendo (no reserva), pero hay que medirlo en K1.
- Liberar el objeto de *callback* de vblank (NVOS61) mientras corre: el RM oficial lo serializa; la carrera que CodeRabbit marcó en nvdriver era de su RM propio. Se vigila en D2.
