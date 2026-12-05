# K1. Primer arranque con NVGRM propio

**Parte de:** [K0-estudio-port.md](K0-estudio-port.md) · **Fecha:** 2026-12-04 · **Autorización:** Isaac, 2026-12-04 06:10Z
("primer arranque experimental con NVGRM propio, exclusivamente desde una configuración USB separada y recuperable").
**Estado:** preparado en la nube. Kext, adaptador RMT, escalera y perfiles del stick escritos y probados en el host;
**nada se ha cargado todavía y ninguna función de NVGRM está validada físicamente.**

NVGRM es el RM de NVIDIA 620.70.06 sin modificar (D-K1, D-K16) más la capa XNU (D-K17, D-K19): el IOService
`XnuNvgRM` y su user client `XnuNvgRMT`. K1 es su primera carga, en la RTX 5050 del Mac, desde el stick USB de OpenCore
(NVUVMEXP, el de las pruebas UVM), sin tocar el arranque normal.

## 1. Lo que no cambia

- El disco interno, su EFI y su OpenCore, `/Library/Extensions` y las colecciones de kexts no se tocan. NVGRM entra
  solo por `Kernel → Add` del stick.
- **La recuperación es arrancar sin el stick** (o elegir la entrada interna en el menú del firmware). El OpenCore del stick
  borra y reescribe `boot-args` en cada arranque (`NVRAM → Delete`); `k1_usb.sh` se niega a tocar un stick que no lo haga,
  así que los argumentos de K1 nunca se quedan en la NVRAM para el arranque normal.
- El stick no se reformatea: cambian `EFI/OC/config.plist` (con copia de seguridad en el stick y en
  `~/nullmoth-claude/k1/stick-backups/`) y el kext del perfil en `EFI/OC/Kexts/`.
- No se simula nada: ni GPU, ni RM, ni fences. No se quita ninguna validación. No se tocan las librerías de NVIDIA ni
  WindowServer.

## 2. D-K21. Una sola dueña de la GPU, y nunca durante el arranque

Dos controladores no pueden reclamar la RTX 5050 a la vez. Reglas, todas comprobadas en el código:

| Pieza | Comportamiento en K1 |
|---|---|
| boot-arg `xnvg=1` | sin él NVGRM es inerte: el módulo no arranca y `probe()` rechaza la GPU. Cualquier otro valor también es inerte |
| boot-arg `-nvoff` | NVGRM se niega a hacer match sin él. Con él, NVRM, NVRMFB, NVAccel y NVRMAGDC del fork se apartan (su `start` lo comprueba) y su guardia `nullmoth-nv-starts` no cuenta |
| `-nmdrmoff` | NMDRM tampoco arranca |
| `IOProbeScore` 3000 | por encima de NVRM (1000) y del NVRMUVMExp del stick (2000), que además va desactivado en el perfil |
| apertura exclusiva del PCI | si otro (NVRMBootFB, IONDRV) ya tiene el dispositivo abierto, `start()` falla, deja la miga `probe-busy` y no toca la GPU |
| `NVreg_GpuInitOnProbe` | con `xnvg=1` se fuerza a FORCE_OFF: el RM **no** inicializa la GPU al hacer match. GSP arranca en la primera apertura de la GPU desde un proceso (escalón L2), con el sistema ya arrancado, SSH disponible y el firmware legible |

El bootguard de NullMoth (`/Library/NullMoth/bootguard.sh`) sin driver NVIDIA en marcha solo limpia
`nullmoth-nv-starts` y escribe en su registro; no reinicia nada salvo con `debug.nvaccelfb=1`, que en K1 no existe.

Consecuencia: en el arranque K1 la pantalla queda en la consola EFI/GOP (o NVRMBootFB) y WindowServer sin aceleración.
Es lo esperado. La imagen física con NVGRM es NVGDisplay + NVGFramebuffer, después de K1.

## 3. D-K20. Firmware GSP desde disco

K0e pedía el firmware como recurso del kext (`OSKextRequestResource`). Un kext inyectado por OpenCore no tiene bundle en
disco que el demonio de kexts pueda leer, y `gsp_ga10x.bin` más `ucodes_ga10x.bin` pesan 74 MB. Así que:

- Directorio fijo: `/Library/Application Support/xnu-nvg/firmware/620.70.06/`, como `/lib/firmware/nvidia/<versión>/`
  en Linux.
- Solo los cuatro ficheros que trae el paquete de NVIDIA 620.70.06 (`NVIDIA-Linux-x86_64-620.70.06.run`, sha256
  `29118e3a…afd4b1`), cada uno con su tamaño y SHA-1 exactos antes de que el RM vea un byte. Blackwell (GB20X) usa
  `gsp_ga10x.bin` y `ucodes_ga10x.bin`. La GPU verifica la firma de lo que arranca; esta comprobación solo garantiza que
  el fichero es el de NVIDIA de esta versión y está entero.
- Otros nombres (`gsp_log_*`, `bindata_image`) no están en el paquete: la respuesta es "no hay fichero", como
  `request_firmware` en Linux, sin tocar el disco.
- La lectura va en un hilo de kernel propio con credenciales del kernel (`vnode_open` con `O_NOFOLLOW`, solo ficheros
  regulares, trozos de 1 MiB, límite 120 s), así que un proceso con sandbox no puede hacerla fallar. Nunca desde contexto
  atómico.
- `kernel/k1/install_firmware.sh` (con sudo, lo ejecuta Isaac una vez) copia los ficheros desde el `.run` o desde una
  carpeta, comprobando los mismos tamaños y sumas. El repositorio no lleva el firmware.

| fichero | bytes | sha1 |
|---|---|---|
| gsp_ga10x.bin | 18 266 264 | 6af82922e1a09b7dc4a8ce4c321fbb9d2f81894b |
| gsp_tu10x.bin | 16 692 112 | e16ff38dd2f9db6958b02dea4582dc5dff9b21cc |
| ucodes_ga10x.bin | 56 128 512 | 62e74fcdd2c22765993a36a796cec536eb2eed4b |
| ucodes_tu10x.bin | 12 532 480 | 5ccef0d210a2cdc1f1a1becb3ff50dbad19c332b |

## 4. Diagnóstico persistente

- **Migas del kernel** (`nvxnu_kpi_crumb`): `module`, `probe`, `probe-ok`/`probe-busy`/`probe-failed`, `gpu-init`,
  `fw-read`, `fw-ok`/`fw-missing`/`fw-mismatch`, `gpu-init-ok`/`gpu-init-failed`, `gpu-stop`. Cada una va a `IOLog`
  ("XnuNvgRM: K1 crumb"), a la propiedad `xnvg-crumb` del servicio y, con `xnvgcrumb=1`, a la variable NVRAM
  `xnvg-crumb` con sincronización inmediata: tras un pánico, el arranque normal siguiente lee el último paso con
  `nvram xnvg-crumb`.
- **Diario de usuario:** `k1ladder` y `k1-run.sh` escriben `BEGIN`/`END` de cada paso y hacen `fsync`/`sync` antes de
  empezarlo. Un cuelgue deja el paso en disco.
- **Pánicos:** `-v keepsyms=1 debug=0x100` (arranque detallado, símbolos, el pánico queda en pantalla). El informe
  queda en `/Library/Logs/DiagnosticReports/` y `k1-run.sh after` lo recoge.
- **SSH:** activar "Inicio de sesión remoto" en Ajustes del Sistema → General → Compartir **antes** de la sesión. El
  volumen de datos es el mismo en los dos arranques, así que el ajuste vale también para el arranque K1. Si K1 deja la
  pantalla sin imagen, los resultados se recogen por SSH.

## 5. Escalera K1

Orden de Isaac: RM, GSP, RMT, VRAM, DMA, Vulkan offscreen, y después AIR→NVVM y CUDA. Cada escalón solo si el anterior
pasó. Todo como usuario, nunca root.

| Escalón | Qué | Herramienta |
|---|---|---|
| L1 RM | conexión de control (sin arrancar la GPU): versión RMT, `CHECK_VERSION_STR` = 620.70.06, `CARD_INFO`, cliente raíz, `GPU_GET_PROBED_IDS` | `k1ladder` |
| L2 GSP | primera apertura de la GPU: `rm_init_adapter`, arranque de GSP con el firmware del disco; `REGISTER_FD`, device y subdevice, nombre, `GSP_GET_FEATURES`, ids adjuntos | `k1ladder` |
| L3 RMT | índice de cliente, espera de evento (debe agotar el tiempo sin eventos), caps tras el arranque | `k1ladder` |
| L4 VRAM | `FB_GET_INFO_V2`; 64 MiB de VRAM mapeados por BAR1, patrón escrito y leído por la CPU, MB/s, liberación | `k1ladder` |
| L5 DMA | 64 KiB de memoria de sistema del RM (páginas mapeadas para DMA por la capa), ida y vuelta por la CPU | `k1ladder` |
| R6 runtime | las sondas RM del runtime (vfd + adaptador xnvg-v1): raíz, jerarquía, capacidades, memoria, mapeos, DMA | `nvrm_*_probe.py` |
| R7 GPU | canales GPFIFO, una entrega, una copia por la GPU en memoria de sistema y otra a VRAM: DMA real hecho por la GPU | `nvrm_gpfifo_probe.py`, `nvrm_channel_control_probe.py` |
| R8 Vulkan | ICD de NVIDIA sobre NVGRM: device, memoria coherente, un relleno de 4 KiB | `elf_first_exec.py --fill-probe` |

AIR→NVVM (MetalTest / `s145/air2nvvm-run.sh`) y CUDA van en una sesión posterior, con NVGRM ya estable.

### Adaptador RMT xnvg-v1

`native/rmt_xnvg.c` implementa la misma tabla `struct rmt_adapter` que fable-v0 sobre `XnuNvgRMT` (selectores 0 caps,
1 escape RM, 2 índice de cliente, 3 espera de evento, 4 mapa, 5 desmapa). `native/nvrm_backend.c` elige xnvg-v1 cuando hay
exactamente un servicio `XnuNvgRM` (solo en el arranque K1) y fable-v0 en otro caso, así que vfd, las sondas y el ICD
funcionan igual sobre los dos kernels. La misma lista blanca de escapes (`rmt_ioctls[]`) filtra antes de llegar al kernel.
Lo que NVGRM aún no ofrece (compartición de superficies del fork, fences de NVAccel) queda en NULL; no se emula.

## 6. Sesión física agrupada (para el coordinador)

Preparación en el arranque normal, sin cargar nada:

```sh
kernel/k1/build_kext.sh ~/nullmoth-claude/deps/ogkm620 ~/nullmoth-claude/k1/build      # "K1 BUILD PASS"
kernel/k1/k1-run.sh prepare                                                            # "K1 PREPARE PASS"
sudo kernel/k1/install_firmware.sh /ruta/NVIDIA-Linux-x86_64-620.70.06.run             # una vez (Isaac)
kernel/k1/k1_usb.sh status                                                             # stick montado
```

Tres arranques, Isaac presente para elegir el stick en el menú del firmware:

1. **F1** (NVGFramebuffer, hilo propio): `kernel/k1/k1_usb.sh f1 <salida de nvgfb/build_kext.sh bridge>`, arrancar del
   stick, recogida por SSH según `kernel/nvgfb/docs/NVGFB-00-diseno.md` §6.
2. **K1**: `kernel/k1/k1_usb.sh k1 ~/nullmoth-claude/k1/build`, arrancar del stick, `kernel/k1/k1-run.sh k1 TAG`
   (por SSH o en la consola). Se puede parar antes con `k1-run.sh k1 TAG L2`, por ejemplo.
3. **Normal**: arrancar sin el stick, `kernel/k1/k1-run.sh after TAG`: comprueba que no hay `XnuNvgRM`, que NVRM vuelve,
   la guardia de NullMoth, la última miga y los pánicos. Al terminar, `kernel/k1/k1_usb.sh uvm` deja el stick como estaba.

Perfiles del stick (`kernel/k1/k1_usb.sh`):

| perfil | Kernel → Add | boot-args |
|---|---|---|
| uvm | como lo dejó `uvm_exp_usb.sh` | los guardados en el primer cambio |
| k1 | `XnuNvgRM.kext` (+ `NVGDisplay.kext` con `--display`; NVGFramebuffer no puede ir por el stick: va al auxKC con `kernel/nvgfb/mac/aux_nvgfb.sh`, ver §8) | guardados − `nvfb=1 nvaccel=1 nvfbheads=4 nvfbhidpi=1` + `-v keepsyms=1 debug=0x100 -nvoff -nmdrmoff xnvg=1 xnvgcrumb=1` |
| f1 | solo `NVGFramebufferBridge.kext` | guardados − `nvfb=1 nvaccel=1 nvfbheads=4 nvfbhidpi=1` + `-v keepsyms=1 nvgfb=1` (sin `-nvoff`) |

## 7. Después de K1

- NVGDisplay (PR #27, fusionado en esta rama): `nvxnu_modeset_probe` tras `rm_notify_gpu_addition` y
  `nvxnu_modeset_remove` antes de tomar el bloqueo de dispositivos, donde `nv-pci.c` llama a `nvidia_modeset_probe` y
  `nvidia_modeset_remove`. Son no-ops mientras NVGDisplay no registre sus callbacks, así que el escalón (a) no cambia.
  `build_kext.sh` comprueba que `nvidia_get_rm_ops` y las 31 `nvxnu_kpi_*` de `nvgdisplay-layer-needs-macho.txt` se
  exportan. Escalera de NVGDisplay en la misma ventana: (a) K1 solo; (b) `k1_usb.sh k1 BUILD --display OUT_D` (K1 +
  NVGDisplay: NVKMS carga y aparece el nub; lectura con `kernel/display/d2-check.sh TAG`); (c) además
  `--nvgfb OUT_F` (NVGFramebuffer nativo). (b) y (c) solo si (a) pasa. En el Mac: OUT_D = `~/nullmoth-claude/k1/display-out` (D2 BUILD PASS contra `~/nullmoth-claude/k1/build2`). Tras (b)/(c), `kernel/display/d2-check.sh TAG` como usuario en ese arranque y otra vez en el arranque normal siguiente; los resultados (`kernel/display/runs/TAG/`) van al hilo de NVGDisplay.
- NVGAccelerator (PR #28, §7 de su diseño): operaciones RM de cliente de kernel exportadas a otros kexts, consultas de
  propiedad (índice RMT → tarea, cliente RM → tarea) y conexiones RMT abiertas por el acelerador para procesos con
  sandbox, con los selectores 0-5 de XnuNvgRMT. No hace match junto a NVRM ni antes de que XnuNvgRM esté publicado.
- De la auditoría de nvdriver: la prueba de recuperación de canal (RC) solo desde el USB; oráculo de conectores de la
  5050 (3 DP + 1 HDMI); `RmProfilingAdminOnly` es decisión de Isaac.

## 8. Sesión física del 2026-12-04 (07:04Z–)

- **F1 (puente por OpenCore), dos intentos:** OpenCore no inyectó `NVGFramebufferBridge.kext` ("Prelinked injection ... Invalid
  Parameter"): depende de IOGraphicsFamily, que solo está en SystemKernelExtensions.kc y no en el BootKC donde inyecta
  OpenCore. Ningún kext que enlace IOFramebuffer puede ir por `Kernel → Add`. El Mac no se colgó: el NVRM del fork subió
  GSP, publicó el nub y nadie lo tomó; WindowServer arrancó sin pantalla. Sin pánico. F1b instala el puente en el auxKC
  y usa `k1_usb.sh f1 --aux` (el stick no inyecta ningún kext NVIDIA, solo los boot-args, con `nvgfbpattern=1`).
- **Efecto en el arranque normal siguiente:** el guardián de arranque del fork (`nullmoth-nv-starts`) contó los dos F1 sin
  pantalla y el tercer arranque salió con su driver apagado (NVRMBootFB, sin aceleración); se borró solo y el siguiente
  arranque normal lo recupera. Un F1 sin pantalla vuelve a contar; K1 (`-nvoff`) no cuenta.
- **boot-args:** el OpenCore interno escribe los suyos en cada arranque (comprobado: tras F1, `kern.bootargs` = los del
  disco interno, sin `-v` ni `nvgfb=1`), así que los del stick no se quedan en el arranque normal.
- `revert to snapshot` en el log de APFS es normal en este sistema (sale también en arranques normales anteriores).
- **K1, primer intento (07:31Z):** OpenCore arrancó con XnuNvgRM inyectado; tras "PCI configuration end" no salió ninguna
  línea más de drivers y el arranque acabó en la señal de prohibido esperando `boot-uuid-media` (no apareció el disco
  de arranque). Sin pánico. Hipótesis principal: `rm_init_rm` se ejecutaba en la rutina de arranque del kext, que corre
  con el bloqueo del sistema de kexts tomado; cualquier espera ahí detiene la carga de todos los kexts siguientes,
  incluidos los de almacenamiento. Corrección (D-K22): la rutina del kext solo mira la puerta; el módulo y la sonda del
  dispositivo corren en un hilo propio que lanza `XnuNvgRM::start`, con migas antes y después de cada paso
  (`module-begin`, `module`, `probe`, `probe-ok`), y el servicio se publica solo al terminar. Un bloqueo del RM ya no
  puede impedir el arranque.


### D-K23. memset y memcpy son del kernel (bisección del 2026-12-04, 07:40Z–08:30Z)

Tras D-K22 el arranque K1 seguía parándose en "Still waiting for root device". Bisección desde el stick, un reinicio por
prueba: kext inerte (xnvg=0, AMFI apagado) se cuelga igual; boot-args de K1 sin ningún kext NVIDIA (`--nokext`) llega al
escritorio; kext sin firma ad hoc se cuelga igual. Con `kextlog=0x7E` (`k1_usb.sh ... --with "kextlog=0x7E"`) la carga de
com.theformidable.xnu-nvg.NVGRM llega a "calling module start function", registra XnuNvgRM y XnuNvgRMT y nunca dice
"is now started".

Causa: `gcc_helper.c` de NVIDIA (arch/nvalloc/unix) define `memset` y `memcpy` como saltos a `os_mem_set` y
`os_mem_copy`, y la capa XNU implementa esas dos con `__builtin_memset`/`__builtin_memcpy`, que el compilador emite como
llamadas a `memset`/`memcpy`. Enlazado en el kext, `memset` se resuelve dentro del propio kext: memset → os_mem_set →
memset, un bucle de saltos sin crecimiento de pila, sin pánico. La primera llamada de `nvxnu_kext_start` (la puerta)
pone a cero un búfer con memset, así que el kmod start nunca vuelve, la carga de kexts queda bloqueada y el driver NVMe
no llega a cargar. Explica los intentos 1 a 6.

Corrección: `build_kext.sh` no enlaza `gcc_helper.o` (libkern exporta memset y memcpy) y añade el chequeo "globals also
defined by the kernel": falla si el kext define algún global que también define el kernel (lista fija del runtime C más
`/System/Library/Kernels/kernel` o `KERNEL_BIN` cuando existen), salvo `_kmod_info`. Con -export_dynamic NVGDisplay
también se enlazaba contra esos memset/memcpy, así que se recompila contra el XnuNvgRM nuevo.

### D-K24. Tabla nvgRmPointers para NVGAccelerator (A3, puntos 0, 1 y 3)

NVGAccelerator vive en el auxKC y no puede enlazar contra XnuNvgRM. Pide la tabla `include/nvg_rm_ptrs.h` con
`callPlatformFunction("nvgRmPointers", false, &tabla, 0, 0, 0)` al servicio XnuNvgRM, igual que NVGFramebuffer pide
`nvgDisplayPointers` al nub de NVGDisplay (D-D12). ABI 1, con versión y tamaño: otra ABI da kIOReturnUnsupported, una
tabla menor kIOReturnBadArgument y, sin GPU sondeada, kIOReturnNotReady.

- `get_rm_ops`: las mismas rm ops que recibe NVKMS (`nvidia_get_rm_ops`); su `op` es `rm_kernel_rmapi_op`, la RMAPI de
  kernel del RM (alloc, free, control, dup, map y unmap sobre clientes de kernel, en el hilo del llamante).
- `client_owner(hClient)` y `conn_owner(conn)`: la conexión RMT, el task (solo como identidad) y el pid. La capa anota
  los clientes raíz (NV01_ROOT, NV01_ROOT_NON_PRIV, NV01_ROOT_CLIENT) que cada conexión crea con NV_ESC_RM_ALLOC con
  éxito y los olvida con el NV_ESC_RM_FREE del propio cliente. Hasta 32 por conexión; pasado eso la respuesta es
  -E2BIG, nunca un "no encontrado" falso.
- `set_close_hook`: un único gancho, llamado en el hilo que cierra la conexión (cierre o muerte del proceso) antes de que
  el RM limpie sus clientes; solo debe encolar. Quitarlo espera a una llamada en curso.

Arnés host (ASan/UBSan): conformidad 462/462 (25 comprobaciones nuevas en test_rmt.c). Los puntos 2 (export/import con
token opaco) y 4 (open_rmt_for_task) quedan para después de validar K1 y K1+NVGDisplay.

## 9. Primer arranque K1 completo (2026-12-04, build5)

- El arranque llega al escritorio con XnuNvgRM inyectado: módulo RM iniciado, GPU sondeada ("ready"), NVRM del fork
  ausente. **L1 PASS**: versión 620.70.06, card-info 10de:2d83, cliente raíz 0xc1d00001, BAR0 0xf8000000 (64 MiB), BAR1
  0x840000000 (64 MiB).
- **L2 (03:45:56–57, 1,1 s):** `kgspInitRm` devolvió NV_OK, es decir, **el GSP-RM arrancó con nuestra capa** por primera
  vez; después falló `RmInitX86Emu` (osinit.c), porque x86emu mapea el área de datos de la BIOS (dirección física 0,
  cacheada) y `os_map_kernel_space` rechazaba la dirección 0. Linux devuelve PAGE_OFFSET; corregido en 150e752 (solo se
  rechaza 0 sin caché, como Linux).
- **Pantalla congelada (03:45:57):** el framebuffer de firmware (GOP en BAR1+0) deja de verse en cuanto el GSP-RM toma la
  GPU, igual que el parpadeo en negro del fork antes del escritorio. Hasta que NVGDisplay tome la pantalla, todo arranque
  K1 pierde la imagen en L2; la sesión remota sigue funcionando.
- **Hallazgos de la exploración (bloques A–H, `runs/k1-try7/explore`):** los stubs ACPI (rsdp, _DSM, _DOD) no son
  fatales; tres aperturas repetidas no pierden objetos IOKit (ioclasscount estable); "iovaspaceDestruct_IMPL: 1 left-over
  mappings" en la ruta de fallo (a vigilar); CPU_INFO decía 0 MHz; IOServiceClose esperaba al timeout de un event wait.

### D-K25. Tras arrancar el GSP, un fallo deja WPR2 arriba

`RmShutdownAdapter` descarga el GSP-RM (`kgspUnloadRm`) solo desde `gpuStateDestroy`, que existe después de
`RmInitNvDevice`. Si `RmInitAdapter` falla entre `kgspInitRm` y ese punto (x86emu, NvHal), WPR2 queda arriba y toda
apertura posterior en ese arranque falla en `_kgspBootGspRm` con "unexpected WPR2 already up" hasta reiniciar. Linux se
comporta igual: solo resetea la función cuando el RM lo pide (`NV_FLAG_TRIGGER_FLR`, solo GB10B/GB10C en 620.70.06).

Capa: `os_pci_trigger_flr` es real (`nvxnu_kpi_pci_flr`: capacidad PCIe con FLR, espera a transacciones pendientes,
Initiate FLR, 100 ms, espera a que el espacio de configuración responda hasta 1 s, `saveDeviceState`/`restoreDeviceState`
alrededor) y `trigger_flr_if_requested` la llama como nv.c. Solo en K1, `xnvgflr=1`
(`k1_usb.sh ... --with "xnvgflr=1"`) pide además un FLR tras cada `rm_init_adapter` fallido, para que la siguiente
apertura encuentre la GPU reseteada sin reiniciar. Sin validar físicamente: que el FLR de la GB207 baje WPR2 es lo que
hay que comprobar (si no, el siguiente paso es un reset del bus secundario desde el puente).

### D-K26. Correcciones de la exploración

- `nvxnu_kpi_tsc_frequency_hz`: `machdep.tsc.frequency` vale 0 en el kernel de este Mac; se mide rdtsc contra
  `mach_absolute_time` durante 50 ms una vez y se guarda (CPU_INFO dejaba 0 MHz).
- Cierre RMT: `XnuNvgRMT::clientClose` marca la conexión como cerrándose, despierta a los hilos en event wait (vuelven
  con 1, "interrumpido", y desde entonces cualquier espera vuelve al momento) y solo después espera `busy == 0`. Antes, un
  hilo del mismo proceso en event wait retenía el cierre hasta su timeout.
- `nvxnu_kpi_spin_sleep_timeout` acota el timeout a un día antes de `nanoseconds_to_absolutetime` (desbordamiento).

Arnés host (ASan/UBSan): conformidad 474/474.


## 10. Segundo arranque K1 (2026-12-04 15:40Z, build7 + display-out8 + NVGAControl)

El Mac arrancó hasta loginwindow sin pánico, pero el monitor se quedó sin señal a los ~19 s. Los tres kexts nuestros
cargaron. El hilo de consola de NVGDisplay (D-D14) abrió la GPU a las 15:41:18, antes de montar la raíz ("rootvnode is
not set"). El RM no pudo leer `gsp_ga10x.bin` ni `ucodes_ga10x.bin` (errno 2), y `RmInitAdapter` falló en 2111
(firmware), antes de arrancar el GSP. Con `xnvgflr=1`, ese fallo disparó el FLR (IOPCIFamily: saveDeviceState,
kConfigOpPaused, 100 ms, restore). El FLR reseteó el motor de pantalla que mostraba el framebuffer de firmware:
"sin señal". El GSP no llegó a arrancar, así que WPR2 seguía abajo y el FLR no hacía falta.

### D-K27. El FLR solo tras un GSP que pudo arrancar; la apertura espera al volumen del firmware

- `trigger_flr` por `xnvgflr=1` solo si en ese intento `nv_get_firmware` entregó al RM el GSP y los ucodes
  (`gsp_fw_given`, que se pone con los ucodes, la segunda petición de `RmFetchGspRmImages`). Un fallo anterior
  (firmware, x86emu antes del GSP…) ya no resetea la GPU ni apaga la consola de firmware.
- Durante los primeros 300 s de arranque (`nvxnu_kpi_booting`), `start_device` espera, fuera de todo lock del RM, a
  que `NVXNU_FW_DIR/gsp_ga10x.bin` se pueda abrir (`nvxnu_kpi_file_stat`, en el hilo lector, sin leer el fichero), y
  comprueba cada 500 ms. Linux tiene la misma ventana (request_firmware antes de la raíz) y la cubre con el initramfs.
  Migas `fw-wait` y `fw-wait-done`. Pasada la ventana, o con el fichero presente, no espera nada.

Arnés host: conformidad 479/479.

## 11. Tercer arranque K1 (2026-12-04 15:56Z y 16:00Z, build8 + display-out9 + NVGAControl)

D-K27 funcionó: la apertura esperó 5,5 s al volumen de datos y leyó los dos firmwares. **El GSP-RM arrancó durante el
arranque del sistema** (kgspInitRm devolvió OK) y la pantalla pasó a negro en ese momento. Aproximadamente 1 s después,
`RmInitX86EmuState` falló otra vez con "x86emu can't map phys addr 0x00000" (0x32:0xffff:2256). Con el firmware ya
entregado, `xnvgflr=1` hizo el FLR. El sistema llegó a loginwindow a ciegas, sin pánico.

### D-K28. La dirección física 0 como copia privada

150e752 dejó de rechazar la dirección 0 en caché, pero IOKit no puede describirla: `getPhysicalSegment` toma la
dirección 0 como "sin segmento", así que un `IOMemoryDescriptor` que empieza en 0 nunca se mapea. El arnés host no lo
veía porque su stub mapea cualquier cosa. Ahora `nvxnu_kpi_map_range(0, size, WB)` (hasta 64 KiB) devuelve una copia
privada leída con `ml_phys_read_byte_64` (kpi.unsupported, declarada), y `nvxnu_kpi_unmap` la libera. x86emu lee el
área de datos real de la BIOS. Lo que escribe se queda en la copia; en Linux llegaría a la RAM, que macOS no vuelve a
leer como datos de BIOS.

## 12. Cuarto arranque K1 (2026-12-04 16:32Z, build9 + display-out11 + NVGAControl)

D-K28 funcionó. La espera del volumen duró 2017 ms, se leyó el firmware, arrancó el GSP-RM y **x86emu pasó**. Después,
el RM siguió hasta `memacctOneTimeSetup` y `kdispSetupAcpiEdid` (stub de `nv_acpi_ddc_method`). No apareció ningún
"RmInitAdapter failed", Xid, assert ni FLR. El sistema llegó a loginwindow y siguió vivo dos minutos, con la pantalla
negra. Lo más probable es que `rm_init_adapter` terminara bien, pero no se puede confirmar: los crumbs y el anillo
nvg-log de NVGDisplay solo viven en el IORegistry del arranque. La app de Claude no puede abrirse en un arranque sin
imagen, así que nadie los leyó.

### D-K29. Instantáneas automáticas de un arranque K1

`kernel/k1/autodump/install.sh install` (con sudo, una vez, desde el arranque normal) instala un LaunchDaemon de solo
lectura. En cada arranque sin `xnvg=1` sale al momento. En un arranque K1 guarda en
`/Users/Shared/xnvg-k1dump/<hora de arranque>/t45`, `t120` y `t300`: ioreg de XnuNvgRM (crumbs, xnvg-state),
NVGDisplayDevice (nvg-log, nvg-console, nvg-rm-calls, nvg-bar1-live), NVGAControl, framebuffers y pantallas, las
variables xnvg de la NVRAM y el log del kernel filtrado. No abre la GPU, no carga nada y no escribe en la NVRAM. Se
quita con `install.sh remove`.

### D-K30. Qué consola le damos al RM

El RM solo conserva la imagen de la consola GOP a través de BAR1 si `nv_get_screen_info` devuelve una consola cuyo
inicio es exactamente la base de BAR1 (`osinit.c`, `bPreserveBar1ConsoleEnabled = fbBaseAddress == nv->fb->cpu_address`).
Si devuelve BAR2+16M o nada, BAR1 queda entera como espacio virtual y lo que escriba el sistema en la dirección de la
consola deja de llegar a la pantalla. La línea del RM que lo confirma ("preserving console BAR1 mapping") es de nivel
INFO y no sale en un build de producción, así que la capa registra ella misma la respuesta, una vez por GPU y a nivel de
error: `NVRM: console: phys … WxH pitch …; BAR1 … BAR2 …: <veredicto>`, más la miga `console`. El autodump la recoge
con el resto de líneas NVRM. En el Mac aún hay que comprobar que `PE_Video.v_baseAddr` (vía `getConsoleInfo`) es la
dirección física de BAR1 (0x840000000 en la 5050) cuando el RM pregunta.

## 13. Quinto arranque K1 (2026-12-04 16:47Z, build9 + display-out11 + NVGAControl)

Por primera vez `rm_init_adapter` terminó bien: miga `12 gpu-init-ok`, estado `ready`, sin Xid ni FLR, y la sesión
remota funcionó dentro del arranque. NVKMS abrió la GPU y falló en `__nvPushTestPushBuffer` ("Failed to initialize
DMA"): su canal no consumió un NOP en 10 s y devolvió la consola sin modeset, así que la pantalla siguió negra. La
escalera en vivo (L1–L5) dio la causa probable: BAR1 mide **64 MiB** (0x840000000) y, con 16 MiB de VRAM mapeados por
BAR1, todas las lecturas devuelven **0xbad0ac00** y las escrituras se pierden; con 64 MiB el RM ni siquiera encuentra
espacio virtual en BAR1. USERD y el doorbell de NVKMS van por BAR1, por eso el canal no avanza. El OpenCore del stick
tiene `Booter > Quirks > ResizeAppleGpuBars = 0` (los BAR al mínimo que admite la tarjeta, 64 MiB). El driver de
NullMoth, la única configuración probada en esta tarjeta, agranda BAR1 a 8 GiB antes de arrancar la GPU.

### D-K31. Tamaño de BAR1

- La capa registra en cada sonda, a nivel de error, el BAR1 y lo que dice la capacidad Resizable BAR (tamaño en vigor
  y tamaños que ofrece), más la miga `bar1-mb`. Solo lee.
- `k1_usb.sh k1 … --applebars N` cambia `ResizeAppleGpuBars` en el stick (-1: el tamaño del firmware; N: como mucho
  2^N MiB). `uvm` devuelve el valor anterior. El primer intento es `--applebars -1`, para que macOS vea BAR1 tal como
  lo deja el firmware.
- Si eso no basta (BIOS sin Resizable BAR), el siguiente paso es que NVGRM redimensione BAR1 él mismo con esa
  capacidad, antes de iniciar el RM, como hace `nv_resize_pcie_bars()` en Linux.

### D-K32. NVGRM redimensiona y coloca BAR1

El firmware deja BAR1 en 64 MiB (la capacidad ReBAR de la 5050, en 0x134, ofrece de 64 MiB a 8 GiB: máscara 0x3fc0)
y macOS lo mantiene ahí, debajo de la pantalla de arranque. En el arranque normal, NullMoth lo agranda a 8 GiB y lo
mueve a 0x7c00000000, con BAR3 en 0x7e00000000 y la ventana prefetchable del root port alrededor (su log del
2026-12-04 16:35Z; la ventana de 64 bits del host bridge llega a 0x7fffffffff). Linux haría lo mismo con
`nv_resize_pcie_bars()` y el núcleo PCI. En macOS nadie lo hace, así que lo hace la capa, escrito desde la
especificación PCIe:

- Solo con `xnvgbar1=<base>` en un arranque K1 (`k1_usb.sh … --with "xnvgbar1=0x7c00000000"`).
- En la sonda, antes de mapear nada: con la decodificación de memoria apagada, tamaño de BAR1 al mayor que ofrece la
  tarjeta hasta 8 GiB, BAR1 a `base`, cada otro BAR prefetchable de 64 bits detrás (alineado a su tamaño) y la
  ventana prefetchable del puente de arriba alrededor de ellos. Luego se comprueba la lectura; si no se aplicó, se
  vuelve a escribir todo lo anterior.
- Se niega sin escribir nada si: no hay puente tipo 1 arriba, BAR1 no es redimensionable de 64 bits prefetchable,
  `base` no está alineada o no está por encima de 4 GiB, el rango pasa de los bits de dirección de la CPU, otro
  dispositivo PCI tiene memoria en el rango nuevo o en la ventana vieja del puente.
- Tras un FLR (xnvgflr) se vuelven a escribir el tamaño y las direcciones.
- La consola GOP queda fuera de BAR1 (como en NullMoth): lo que macOS siga escribiendo en 0x840000000 ya no llega a la
  tarjeta. D-K30 lo registrará como "not this GPU's console".
- Migas `bar1-placed` / `bar1-left` y líneas `NVRM: BAR1 placement…` en el log.
- La consola GOP no se mueve con la ventana: su memoria de vídeo sigue en el mismo desplazamiento. `nv_get_screen_info`
  traduce la dirección de la consola (antigua BAR1 + d) a la nueva BAR1 + d, así el RM la reconoce como suya
  (NV_IS_CONSOLE_MAPPED), conserva su mapeo al principio de BAR1 y NVKMS tiene superficie de consola (vtFb) para
  RestoreConsole. Sin esto, mover BAR1 dejaría a NVGDisplay sin consola que devolver.

## 14. Sexto arranque K1 (2026-12-04 17:40Z, build12 + display-out12 + NVGAControl, xnvgbar1=0x7c00000000)

Datos: autodump `20261204T174054Z` (t45, t120), log hasta 12:44:18 hora local y el informe de pánico, en el Mac en
`~/nullmoth-claude/k1/runs/k1-boot6-dump/`.

- D-K32 funcionó: `BAR1 placement: 64 MiB at 0x840000000 -> 8192 MiB at 0x7c00000000; bridge window
  0x840000000-0x845ffffff -> 0x7c00000000-0x7e01ffffff`, `Resizable BAR set to 8192 MiB`. El RM terminó
  (`15 gpu-init-ok`, estado `ready`) y NVKMS abrió el dispositivo **sin** "Failed to initialize DMA". Detectó el
  monitor (display 0x100 en el conector 0x1, EDID de 256 B, 1920x1080 a 60 Hz).
- La consola de texto se congeló a los 2 ms de cargar NVGRM, justo al mover BAR1 (lo esperado: el kernel seguía
  escribiendo en 0x840000000).
- La pantalla siguió negra porque `getConsoleInfo` da `v_baseAddr = 0x840000001`: en x86 los dos bits bajos son
  indicadores (bit 0: dirección física). D-K32 la tradujo a 0x7c00000001, que no es la base de BAR1, así que el RM
  no reservó la consola y NVKMS informó `vtFb base 0x0 size 0`.
- A los 278 s WindowServer provocó un pánico en `IOFramebuffer::open + 0x56b`: `getProvider()` devolvió NULL y open
  lo usa para `setProperty("AAPL,gray-value", …)`. Es un IOFramebuffer publicado sin proveedor o ya desconectado. En
  ese arranque cargaron del auxKC del disco el NVRMFB de NullMoth ("driver off - firmware framebuffer … in BAR1 lights
  the screen", sobre la dirección vieja) y NVGFramebuffer ("holding VGA's framebuffer category"); el log se corta
  antes del pánico y no dice cuál fue.
- El texto "Boot args:" del informe de pánico se corta en 255 bytes; `kern.bootargs` del autodump tiene los
  boot-args completos. No es un límite del kernel.

### D-K34. La consola sigue a BAR1

- `nv_get_screen_info` quita los dos bits indicadores (`& ~3`, como `initialize_screen`) antes de comparar con BAR1.
- Tras mover BAR1, la capa avisa a la plataforma de la nueva dirección de la consola con
  `IOPlatformExpert::setConsoleInfo(…, kPEBaseAddressChange)`, como hace IOPCIFamily cuando reubica el dispositivo
  de la consola: la consola del kernel vuelve a escribir en la misma memoria de vídeo a través de la BAR1 nueva, y
  quien lea después la información de consola (el RM, los framebuffers) recibe una dirección que la tarjeta
  decodifica. Línea `NVRM: boot console moved with BAR1` y miga `console-follow`. `xnvgcons=0` lo desactiva.
- La traducción de D-K32 se queda como respaldo si la plataforma lo rechaza.

### D-K35. IODeviceMemory sigue a los BAR movidos

En el sexto arranque, el probe del NVRMBootFB de NullMoth encontró la consola "in BAR1" en 0x840000000 después del
traslado: la lista IODeviceMemory del IOPCIDevice seguía con el BAR1 viejo de 64 MiB. Es lo que leen los
framebuffers y la propia `nvxnu_kpi_pci_info`. Tras colocar BAR1, la capa sustituye la entrada de cada BAR movido
(etiqueta = registro del BAR, como IOPCIFamily) por el rango nuevo y reemplaza la lista con `setDeviceMemory`, como
hace el NVRM de NullMoth en el arranque normal (`IODeviceMemory` BAR1 0x7c00000000, 8 GiB).

## 15. Séptimo arranque K1 (2026-12-04 ~18:08Z, build13: D-K34 + D-K35)

Dos intentos. El texto verboso se detuvo en la carga de IONVMeFamily (el momento en que carga NVGRM y mueve BAR1),
con una línea repetida a medias al pie de la pantalla; luego pantalla negra y el equipo se reinició solo (arrancó
Windows, la opción por defecto del firmware). No hubo pantalla de pánico (debug=0x100). Lo nuevo frente al sexto,
que pasó de ese punto, es D-K34 (la consola del kernel pasa a la BAR1 nueva con `kPEBaseAddressChange`) y D-K35
(IODeviceMemory). Interruptores para aislarlo sin recompilar: `xnvgcons=0` (D-K34) y `xnvgdevmem=0` (D-K35); la
máscara de los bits indicadores y la traducción de D-K32 siguen activas con ambos.

### D-K36. Consola silenciada tras mover BAR1 (por defecto)

Sin rastro en disco (ni pánico en NVRAM, ni log, ni autodump): reinicio duro. En AMD, una transacción PCIe fallida
hacia la GPU puede acabar en un reinicio inmediato de la plataforma, y D-K34 hacía que la consola verbosa leyera y
escribiera en la BAR1 nueva mientras el RM y la GSP ponen en marcha la tarjeta. NullMoth hace lo contrario en este
mismo Mac: tras colocar BAR1 silencia la consola (`setConsoleInfo(NULL, kPEDisableScreen)`) hasta que el framebuffer
toma la pantalla. `xnvgcons` elige ahora: 1 (por defecto) silenciarla como NullMoth; 2 moverla a la BAR1 nueva
(D-K34, el séptimo arranque); 0 dejarla escribir en la dirección vieja, que nadie decodifica (el sexto). En 0 y 1 la
información de consola de la plataforma conserva la dirección vieja y `nv_get_screen_info` la traduce (D-K32).

## 16. Octavo arranque K1 (2026-12-04 13:17 hora local, build13 con xnvgcons=0)

Igual que el séptimo: OpenCore entregó el control al kernel (EXITBS:START 13:17:33) y no quedó nada del arranque en
el log, ni pánico, ni migas, ni autodump. Reinicio duro. Mover la consola (D-K34) no era la causa, o no la única.
Frente al sexto (build12, sin reinicio) quedan dos cambios de build13: D-K35 (IODeviceMemory) y la máscara de los
bits de la consola, con la que el RM ahora sí reconoce la consola en la base de BAR1 y toma el camino que conserva
su mapeo BAR1 (`bPreserveBar1ConsoleEnabled`), que en el sexto no se activó.

### D-K37. Interruptor para la consola del RM

`xnvgrmcons=0` hace que `nv_get_screen_info` no dé consola al RM (como en el sexto en la práctica). Con
`xnvgdevmem=0` (D-K35) y `xnvgcons=0` (consola del kernel sin tocar), un arranque con los tres reproduce el sexto;
quitando uno cada vez se aísla la causa.

## 17. Noveno y décimo arranque K1 (build12, 13:26, 13:35 y 13:50 hora local)

- 9a/9b (`nvgfb=7`): arranque completo, BAR1 8 GiB, RM `ready`, NVKMS, NVGFramebuffer publicado con proveedor. Pantalla
  negra por `nvgfbwait`: WindowServer no pudo mapear el framebuffer (0xe00002c2) y CoreDisplay abortó en bucle. logd
  cayó por su vigilante: el hilo de matching de la GPU pasaba segundos escribiendo en la consola verbosa, que apuntaba
  a la dirección vieja de BAR1 (cada acceso a una dirección que nadie decodifica es lentísimo). D-K36 lo evita.
- 10 (`nvgfb=5`, sin kextlog): **primer arranque K1 hasta el escritorio con el driver propio**. NVGFB encendió la
  cabeza 0 a 1920x1080 con el patrón, WindowServer abrió el framebuffer (cambió a 800x600) y la sesión de usuario
  arrancó; la sesión remota funcionó dentro. El monitor siguió negro (en estudio con el hilo de NVGFramebuffer:
  apertura que cambia de base con el modo, energía no registrada, modo 0 inicial, EDID no publicado).

### D-K38. Número de CPU estable dentro de rm_isr

El décimo arranque registró nueve veces `pThreadNode->cpuNum == osGetCurrentProcessorNumber()` (thread_state.c:962):
el RM guarda el estado de hilo de su ISR sin cerrojo por número de CPU, y Linux llama a `rm_isr` en IRQ dura, fijo a
una CPU. Aquí `rm_isr` corre en el hilo del work loop de la GPU (D-K13), que XNU puede migrar entre la entrada y la
salida, y el estado guardado en una CPU se buscaba luego en otra. Dentro de `rm_isr`, `os_get_cpu_number` devuelve
ahora la ranura ISR del hilo: estable durante toda la llamada y única entre los hilos que están dentro de `rm_isr` a
la vez, como lo es una CPU en Linux.

## 18. Décimo (continuación) y undécimo arranque K1: primera imagen y escalera completa

- 10, monitor: el menú del monitor decía 800x600 a 60 Hz por HDMI con retroiluminación. El modo, la SOR y el enlace
  HDMI funcionaban con nuestro RM y lo escaneado era negro, patrón incluido. Causa (hilo NVGFramebuffer, 19a6499):
  NVGFB mandaba `olutFpNormScale = 0` en cada modeset, la KAPI lo pasa siempre y `HEAD_SET_OLUT_FP_NORM_SCALE`
  multiplicaba cada píxel por cero.
- 10, escalera (`k1-boot10-ladder`): L1–L5 y R6 PASS. R7 falló en la segunda pasada de una ida y vuelta de 1 MiB
  de VRAM ya creados los canales; R6 pasa la misma secuencia. En el undécimo no se reprodujo: las dos pasadas usan
  la misma dirección BAR1 (0x7c00a00000 = BAR1 + 10 MiB, ec0bc40 la registra). Queda como intermitente.
- 11 (14:18 hora local, build12 + display-out13 + NVGFramebuffer 19a6499 en el auxKC, `nvgfb=5`): **primera imagen
  con la pila propia** (NVGRM + NVKMS en NVGDisplay + NVGFramebuffer). La sonda de escaneo relee por un mapeo nuevo
  de la apertura BAR1 lo que dibujó (got == want) y cuenta 30 vblanks en 500 ms. WindowServer eligió 800x600 porque
  IODisplay no leía el EDID (arreglado en 7f90fd8, pendiente de instalar).
- 11, escalera: **`K1 RUN PASS up to R8`** (`k1-boot11-r8b`), 0 Xid, el escritorio siguió en pantalla.
  - R7: un release de semáforo (39 µs), dos copias en memoria del sistema (16 KiB) y cuatro copias a VRAM (32 KiB),
    ejecutadas por la GPU y verificadas.
  - R8: el ICD Vulkan 620.70.06 (cinco módulos) crea el dispositivo en la RTX 5050 (Vulkan 1.4.357, heap de VRAM de
    8546942976 bytes), asigna memoria HOST_VISIBLE | HOST_COHERENT y la GPU rellena 4 KiB: 1024/1024 palabras.
  - Dos fallos nuestros por el camino: `nvg_vfd_submit_probe` dejaba rc en el EBADF de `find()` y nunca llamaba a
    `submit_one` en un envío sin copia (42f80e2), y a R8 le faltaban `--full-closure --rm-query --rm-roots`
    (7e3bf38). R8 necesita entradas locales que no están en git (vendor-local/, los inventarios .json, el runtime
    TLS); k1-run.sh las comprueba antes y `prepare` compila el runtime TLS.

## 19. Duodécimo arranque K1: UVM, CUDA y la pantalla nativa (2026-12-04 15:01 hora local)

Kext XnuNvgRM `k1uvm-u4` (rama claude/nvgrm-uvm-u4 db7e3d4, con `--uvm`: nvidia-uvm 620.70.06 sobre ukc dentro de
NVGRM; sha256 84b82c58…), NVGDisplay display-out14 (byte a byte igual que display-out13), NVGAControl y
NVGFramebuffer 7f90fd8 en el auxKC. Boot-args del undécimo más `xnvgcons=0 xnvgdevmem=0 xnvgrmcons=0`: primer
arranque físico del código posterior a build12 (D-K34..D-K38) y no hubo reinicio. La GPU quedó lista en 9,7 s (25,1 s
en el undécimo).

- Pantalla: IODisplay lee el EDID (MSI MP242L, 26 modos); macOS la toma como pantalla principal a 1920x1080.
  WindowServer elige 84,9 Hz por su cuenta (el nativo del EDID lleva la marca por defecto). El escritorio se ve plano y
  gris porque aún no hay acelerador (NVGAccelerator): WindowServer dibuja por CPU y sin transparencias. "Unable to find
  display pipe" sale 5 veces al abrir y luego no más.
- Escalera (`k1-boot12-ladder`): **`K1 RUN PASS up to R8`** con el kernel nuevo. El contador de Xid daba 2 falsos
  positivos: las propias órdenes `log show` con "Xid" en el predicado (187fa53 las excluye).
- UVM (`uvmprobe`, U4-SECUENCIA): U1 servicio XnuNvgUVM ABI 1, U2 apertura y SET_FD, U3 UVM_INITIALIZE, U4
  PAGEABLE_MEM_ACCESS y U5 UVM_REGISTER_GPU / UNREGISTER_GPU: todos ret 0, rmStatus 0x0. **nvidia-uvm registra la RTX
  5050 sobre NVGRM.**
- CUDA (cuda-gate stage149-nvgrm 5c8e05b, `s148/k1-cuinit.sh`): k1cu2 rc 0. libcuda abre /dev/nvidia-uvm,
  REGISTER_GPU y REGISTER_GPU_VASPACE rc 0, y **el primer kernel PTX corre en la GPU sin NullMoth** (1024/1024).
  k1rt1 (fases 3479) rc 0: ray query, NVX PTX, NGX_INIT, DLSS SR, DLAA, RR, FG y MFG PASS en la sonda (UltraQuality no
  disponible, igual que con el fork).
- Ningún Xid ni assert de NVIDIA. WindowServer igual de principio a fin. Los printf del kext (RM, ukc, nvidia-uvm) no
  llegan al log unificado en este arranque: hará falta un anillo publicado en ioreg, como el nvg-log de NVGDisplay.

## 20. Duodécimo arranque K1 (continuación): latencia, reloj, DLSS y el coste de reservar memoria

Mismo arranque y mismo kext que §19. Todo sin sudo, desde la sesión del Mac, con 0 Xid y WindowServer 205→205 en
todas las rondas.

- **Latencia de eventos.** Los ~10 ms fijos por submit eran un evento perdido en el adaptador de usuario xnvg-v1: la
  espera del kernel consumía el aviso y vfd volvía a muestrear tarde. El arreglo está en el runtime (4be7345, e503ac1,
  contador por conexión en native/rmt_xnvg.c) y no toca el kext. lat12b: p90 10,17 → 0,037 ms, sin timeouts.
- **Reloj (DVFS).** k1perf (99f39c4) lee P-state, relojes y la utilización que ve el GSP. Con la sonda NGX recreando
  recursos en cada evaluación, la GPU estaba ocupada un ~25 % (gr) y quedaba en P5, que es lo correcto. Con la
  reutilización de recursos de la sonda (01a44c3), gr ~57 % y la GPU sube sola a P0 (gpc ~2925–2955 MHz, dram 10001)
  sin PERF_BOOST. Al acabar vuelve a P8.
- **DLSS en P0 frente a NullMoth (k1sus3).** GPU: SR 1,51 ms (stick 1,36), RR 3,17 (3,30), FG 2x 2,45 (2,71). p50
  del fence: SR 3,90, RR 5,56, FG 4,93 ms. Están a la par; la diferencia que quedaba estaba en la sonda.
- **Coste del RM por llamada (k1alloc, b03c4cb).** Desde un proceso nativo, sin ICD: control de CPU 7 µs, control del
  GSP ~151 µs p50, VRAM alloc ~19 µs y free ~21–26 µs, memoria de sistema alloc ~170 µs/MiB y free ~41 µs/MiB.
- **Coste de vkAllocateMemory (k1sus5, k1sus6).** Con NVG_SLOW_US (63344de, 6eb7600; `slow=N` en k1-cuinit.sh) cada
  ioctl o mapeo lento queda registrado con su petición y sus pasos. Una evaluación DLSS SR reserva 6 objetos en ~25 ms.
  Las 4 imágenes device-local cuestan menos de 0,3 ms cada una. Casi todo el resto se va en mapear a la CPU las dos
  reservas host-visible (16 y 4 MiB). El escape de mapeo del RM tarda ~20 µs; el mapeo en la tarea (IOKit, selector 4
  de XnuNvgRM) tarda ~0,72 ms por MiB, lineal, ~2,8 µs por página: 11 ms para 16 MiB. Desmapear cuesta ~0,16 ms/MiB.

### D-K39. La memoria de sistema se mapea en la tarea por su propio búfer

mapRM mapeaba las páginas de sistema de una reserva como un IOMemoryDescriptor físico de rangos. Al mapear, IOKit llena
su device pager página a página (populateDevicePager), y después la tarea entra en cada página por fallo. Además
NVXNU_MAP_MAX_RANGES (4096) dejaba fuera cualquier reserva de más de 16 MiB de páginas dispersas, un tamaño habitual en
juegos. aa5d208: una reserva de nv_alloc_pages en una sola pieza (contigua, o una tira discontinua de páginas de 4 KiB)
se mapea por su IOBufferMemoryDescriptor, que está cableado y preparado desde que se crea. createMappingInTask mapea
entonces su objeto de VM con kIOMapPrefault y el modo de caché de la reserva, sea cual sea el tamaño. Linux mapea las
mismas páginas (nvidia_mmap_sysmem). Las reservas en varias piezas (páginas mayores de 4 KiB) siguen con rangos. Si el
mapeo por búfer falla, mapRM lo dice en el log y vuelve a los rangos (nvxnu_rmt_map_ranges); el primer mapeo por búfer
de cada arranque también se anota una vez. Pruebas de host: 542/542 sobre la rama del 13.º.

Para el 13.º arranque, la rama claude/nvgrm-k1-13 (e1f1e0c) es claude/nvgrm-uvm-u4 (dc68379) más aa5d208. El kext es
`k1uvm-map` (K1 BUILD PASS, sha256 87b25c0d…), y `k1uvm-log` queda de respaldo. La prueba es k1sus7, comparada con
k1sus6, y la secuencia completa está en /mnt/project-files/k1-boot13/SECUENCIA.md.

- **CUDA (rondas del hilo CUDA en este arranque).** cuDevicePrimaryCtxRetain avanza pero sigue en 304. Pasan la clase
  0x40, el TSG con un espacio de direcciones por subcontexto, NV0000_CTRL_CLIENT_GET_ADDR_SPACE_TYPE con MAP_FIXED, y
  el mapeo a CPU con MAP_FIXED de la VIDMEM de 2 MiB (alias de BAR1 dentro de la reserva del guest), junto con su
  registro en UVM. El rechazo actual es una reserva de 41 MiB de memoria de sistema write-combined, no contigua y sin
  mapa a CPU (clase 0x3e, attr 0x5a000000), que el heap todavía no admite.
- **NVGAccelerator A3m** (fecca83, sin KPI privados) se instaló en el auxKC para el 13.º.

## 21. Decimotercer arranque K1 (2026-12-04 17:44 hora local, k1uvm-map + NVGFramebuffer + NVGAccelerator A3m)

Kext `k1uvm-map` (§20, D-K39) desde el stick, con NVGFramebuffer y NVGAccelerator A3m en el auxKC. Todas las rondas
sin sudo desde la sesión del Mac, con 0 Xid y WindowServer 205 estable de principio a fin.

- **Escalera.** K1 RUN PASS hasta R8 (1024/1024). La GPU estuvo lista a los 29,6 s: 26,8 s de ellos esperando a que
  el volumen de /Library/Application Support/xnu-nvg/firmware/620.70.06/ fuera legible (D-K27).
- **Mapeo por búfer (D-K39), k1sus7 frente a k1sus6.** Mapear 16 MiB: 11,7 → 0,57 ms; 8 MiB: 5,7 → 0,30 ms;
  desmapear 16 MiB: 2,55 → 0,45 ms; primera escritura de la CPU ~3 veces más rápida. DLSS sin reutilizar recursos,
  per_eval: SR 54,8 → 38,4 ms, RR 81,8 → 68,3 ms, FG 68,9 → 55,7 ms. 0 MISMATCH.
- **UVM.** U6 PASS sobre el kext nuevo; xnvg-log con nvidia_uvm.uvm_debug_prints=1 desde boot-args.
- **CUDA.** La reserva 0x3e de 41 MiB ya se crea (attr devuelto 0x4a800000: WC, no contigua, PCI, 4 KiB). El siguiente
  rechazo es su mapeo NVOS33 MAP_FIXED|RESERVE_ON_UNMAP (rc 22 en nvg_vfd_map_prepare): libcuda lo pide con hDevice =
  el Device (el parent de la reserva), no el Subdevice, y el runtime solo aceptaba el Subdevice. Lo sigue el hilo CUDA.
- **NVGFramebuffer.** 26 modos; el id 1 es el preferido del EDID (1920x1080 a 60,000 Hz, clock 148500) y el arranque
  enciende en él. Después WindowServer elige 84,905 Hz y mueve allí la marca de modo por defecto (lo hace el lado de
  usuario; el kext la pone en el preferido). Dos 640x480 casi iguales salían duplicados: corregido en claude/nvgfb-f3.
- **Metal sobre NVGAccelerator.** No se ejecutó: la prueba dependía del plugin y del traductor del fork.
- **Coste de crear memoria de sistema por modo de caché (k1alloc 9761a2c, p50, µs).**

  | paso | 64 KiB | 4 MiB | 16 MiB |
  |---|---|---|---|
  | vid alloc | 21 | 20 | 20 |
  | sys alloc (WB) | 37 | 824 | 3001 |
  | syswc alloc (WC) | 56 | 1595 | 7319 |
  | sysuc alloc (UC) | 5474 | 411482 | 1662087 |
  | sys / syswc / sysuc free | 28 / 27 / 35 | 231 / 188 / 315 | 699 / 711 / 3189 |

  La memoria sin caché cuesta ~0,4 ms por página de 4 KiB, lineal; la write-combined, ~2,4 veces la cacheada.

### D-K40. La memoria de sistema llega a cero de XNU y se busca su dirección física por tramos

nv_alloc_pages ponía a cero cada pieza con memset a través de su mapeo del kernel, que ya tiene el modo de caché de la
reserva. En memoria sin caché, rep stos no tiene ruta rápida y escribe byte a byte en el bus: ~0,4 ms por página, que
es justo lo que mide sysuc_*. Pero IOBufferMemoryDescriptor ya entrega cada búfer cableado a cero, escrito por el mapeo
write-back antes de que initWithOptions le ponga el modo de caché (xnu, initWithPhysicalMask:
IOKernelAllocateWithPhysicalRestrict y kernel_memory_allocate con KMA_ZERO, iopa_alloc y bzero, IOMalloc con Z_ZERO),
y el pmap vacía las líneas de una página al volverla no cacheable. Linux hace lo mismo: __GFP_ZERO al reservar y
después set_memory_uc/wc. Ahora nvxnu_kpi_mem_alloc promete memoria a cero y la capa ya no la vuelve a escribir.

Además, nv_alloc_pages pedía la dirección física página a página con getPhysicalSegment, que en cada llamada recorre
la lista de páginas hasta el final del tramo físicamente contiguo: n²/2 pasos para un tramo de n páginas. Ahora
nvxnu_kpi_mem_phys_run devuelve también la longitud del tramo y se pregunta una vez por tramo. nvxnu_kpi_mem_phys
sigue igual para ukc. Pruebas de host 517/517 (tramos simulados de 3 páginas: una búsqueda por tramo y la dirección de
cada página).

Esperado en el próximo arranque, con k1alloc: sysuc y syswc cerca de sys, y sys algo por debajo de los ~3 ms de 16 MiB.
