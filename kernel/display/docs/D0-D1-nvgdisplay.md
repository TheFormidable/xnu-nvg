# NVGDisplay D0–D1: el NVKMS oficial de NVIDIA 620.70.06 sobre XNU

**Fecha:** 2026-12-04 · **Estado:** D0 y D1 hechos en la nube (compilación Mach-O y arnés de host). **No se ha cargado nada.** Nada de esto se declara operativo hasta la validación física (D2, en la ventana K1 con USB).

**Objetivo (Isaac, 2026-12-04 06:10Z):** portar el NVKMS oficial de NVIDIA 620.70.06 a XNU conservando su núcleo sin modificaciones y escribiendo solo la capa de integración. Primero la RTX 5050 (GB207) con una pantalla.

## Resultado

| fase | qué | resultado |
|---|---|---|
| D0 | `src/nvidia-modeset` + `src/common/displayport` + kapi + nvidia-3d/push/headsurface, **sin modificar**, como Mach-O de kernel x86_64 (`d0/build_nvkms_macho.sh`) | **225 unidades C/C++ + 5 blobs de shaders, 0 fallos.** Quedan **61 símbolos indefinidos**: 59 `nvkms_*` de `nvidia-modeset-os-interface.h` + `__bzero` y `memcpy` (del kernel). Ningún símbolo de C++ en tiempo de ejecución: la librería DP trae su propio `operator new/delete`. |
| D1 | capa XNU (`xnu/src/nvgd_os.c`, `xnu/src/nvgd_q.c`) | Define **las 59** `nvkms_*`. Al núcleo solo le faltan `__bzero` y `memcpy`. La capa pide a NVGRM 31 `nvxnu_kpi_*` y `nvidia_get_rm_ops`, más `nvgd_kpi_yield` propio (`xnu/build_display.sh`). |
| D1 | frontera RM en NVGRM (`kernel/xnu/src/nvxnu_modeset.c`) | Puerto de `nv-modeset-interface.c` + `nvidia_dev_get/put`. Compila como Mach-O con las banderas del RM. |
| D1 | arnés de host del display (`xnu/host/run_host.sh`) | **El núcleo NVKMS real** compilado para el host + la capa + el KPI de pthreads de NVGRM: **61/61** con ASan/UBSan/LSan, 5 repeticiones sin fallos ni fugas (38 de D1 + 23 de `nvg_display_mem_bar1`). |
| Mac | SDK 26.5, cf61f09 | D0: 225 fuentes, 230 objetos, 0 fallos, 61 indefinidos. D1: las 4 unidades (incluido el lado XNU `nvgd_kpi_xnu.c` y `nvgd_service.cpp`) compilan sin fallos; al núcleo solo le faltan `__bzero` y `memcpy`. |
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

## Qué comprueba el arnés de host (61)

Con el **núcleo NVKMS real** enlazado, no con un sustituto:
- cola: orden, rechazo de un ítem ya en cola, `flush` que espera a un ítem que se reencola, `stop` que vacía la cola;
- temporizadores: inmediato (en el hilo de trabajo y con `nvkms_lock`), con retardo (nunca antes de tiempo), cancelado antes de disparar (no corre y se libera), *ref_ptr* (recibe el objeto; si el objeto se libera antes, se cancela), pool (256 sí, el 257 no, retardo no; se rellena), parada con un temporizador pendiente (sin fuga);
- *PM lock*: el camino `try` falla mientras la suspensión lo tiene;
- arranque del módulo: un RM de otra versión se rechaza con el mensaje de Linux; con un RM que no está (todas las llamadas devuelven `NV_ERR_NOT_SUPPORTED`) NVKMS pide su cliente raíz una vez, registra "Failed to initialize client", y la capa deshace todo (callbacks puestos y quitados, hilo parado, sin fugas);
- KAPI: la tabla de 620.70.06 se entrega completa y otra versión se rechaza;
- `nvg_display_mem_bar1` (23): la contabilidad de la tabla, con dobles de las cuatro llamadas KAPI que hace (`mapMemory`, `unmapMemory` y el bloqueo de GC6). No hay RM ni GPU detrás, y ninguna dirección es BAR1 real. Se comprueba: rechazo antes de arrancar, después de parar y con argumentos NULL; sysmem; GPU coherente con memoria no contigua; mapeo USER con su tamaño; mapeo compartido y su contador; el último `put` desmapea y suelta el GC6; memoria reutilizada; rechazo del RM sin dejar nada retenido; fallo del GC6 que deshace el mapeo; tabla llena (16); `put` desconocido; `put` que falta al parar.

`test_modeset.c` (19) en el arnés de NVGRM: versión, `op` = RMAPI del RM, pila NULL, callbacks, enumeración de la GPU probada (id, PCI, IOPCIDevice), `open_gpu` arranca la GPU y cuenta el cliente externo, `reset_aware`, cierres equilibrados, ganchos de probe/remove.

## Pendiente

- **D1, tramo 2: hecho (D-D11).** Falta que NVGFramebuffer llame a `nvg_display_mem_bar1_put` antes de `freeMemory` y cambie su declaración por `nvgd_display.h`. La dirección real solo se verá en D2.
- **D2 (física, dentro de la ventana K1, USB):** cargar NVGDisplay después de NVGRM; comprobar en el log que NVKMS carga, `enumerateGpus` ve la 5050, conectores (comparar con el oráculo DCB: 3 DP + 1 HDMI, issue #189 de nvdriver), EDID, *modeset* a la resolución nativa con una superficie en VRAM, vblank, y `nvg_display_mem_bar1` de la superficie de *scanout* (dirección dentro de BAR1 de la 5050, según `lspci`/ioreg). Recuperación: arranque normal intacto.

## Riesgos conocidos

- La GB207 nunca ha pasado por NVKMS sobre XNU; nvdriver tampoco la ha probado en hardware (su escritorio con NVKMS oficial es en GA102).
- Si el contexto real de los *callbacks* del RM en NVGRM resulta ser de interrupción primaria, el pool sigue sirviendo (no reserva), pero hay que medirlo en K1.
- Liberar el objeto de *callback* de vblank (NVOS61) mientras corre: el RM oficial lo serializa; la carrera que CodeRabbit marcó en nvdriver era de su RM propio. Se vigila en D2.
