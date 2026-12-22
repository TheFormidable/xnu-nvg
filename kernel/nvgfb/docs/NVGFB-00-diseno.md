# NVGFramebuffer: diseño y fases (reemplazo de NVRMFB y NVRMAGDC)

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../../README.md) y lo que falta en [PENDIENTES](../../../docs/PENDIENTES.md).

**Configuración vigente:** solo el target independiente sobre NVGDisplay. El puente F1 y las referencias a la referencia que
aparecen más abajo son parte del registro histórico; no se compilan, prueban ni se usan como dependencias de producción.

**Estado:** F0 (código y pruebas de host). **Nada de este documento está validado físicamente.**
**Fecha:** 2026-12-04 · **Base:** `stage145-metal-proprietary` · **Licencia del código:** Apache-2.0

## 1. Qué es

NVGFramebuffer es para macOS lo que `nvidia-drm` es para Linux: un **cliente de NVKMS** a través del
`nvkms-kapi.h` oficial de la versión seleccionada (objetivo actual 620.85.02), **sin modificar**. El último baseline probado físicamente sigue siendo 620.70.06. El motor de pantalla no se reimplementa:

| capa | quién | qué hace |
|---|---|---|
| GSP-RM 620.85.02 (objetivo) | NVGRM (hilo "Primer arranque") | lee la VBIOS, interpreta el **DCB** (conectores, OR, enlaces), controla el hardware |
| NVKMS 620.85.02 sin cambios (objetivo) | NVGDisplay (hilo "Portar NVKMS") | conectores por `NV0073_*`, EDID por AUX/DDC, *link training* DP/HDMI, validación de modos, vblank, *flips* |
| **NVGFramebuffer** | este hilo | `IOFramebuffer`: elige pantalla, cabezal y modo, reserva el scanout en VRAM, se lo da a WindowServer, entrega vblank, hotplug, EDID y DPMS a IOGraphics |
| NVGAccelerator | hilo "Reemplazar NVAccel" | IOAccelerator + IOSurface; hará *flip* de superficies al scanout (F3) |

Así lo hace también la referencia: `NVRMFB` es un `IOFramebuffer` sobre la tabla KAPI de su NVKMS (`kapiInit`,
`submitConfig`, `flipToMemory` en `kexts/NVRMFB/fb/nvrm-fb.cpp`). NVGFramebuffer se escribe desde cero, sin copiar
código de la referencia (PolyForm NC), y sin sus parches a NVKMS.

Los objetivos de Isaac y dónde se cumplen:

| objetivo | dónde se resuelve | fase |
|---|---|---|
| conectores por VBIOS DCB | GSP-RM + NVKMS (`getDisplays`, `getConnectorInfo`); oráculo DCB propio sobre un volcado de VBIOS para comprobarlo | F1 / F1b |
| EDID y resolución nativa | NVKMS lee y analiza el EDID; `nvgfb_modes_finish` elige el modo preferido del EDID | F1 |
| HDMI y DisplayPort | NVKMS (link training, FRL, DSC); NVGFramebuffer solo elige | F1 (uno), F2 (ambos) |
| scanout desde VRAM | `allocateMemory(SCANOUT, vidmem, pitch, sin caché de pantalla)` + `createSurface` | F1 |
| vblank | `registerVblankIntrCallback` (interrupción RG line real, sin temporizadores) | F1 |
| page flipping | `applyModeSetConfig` solo con la superficie del plano primario + evento `FLIP_OCCURRED` | F1 (doble búfer), F3 (IOSurface) |
| hotplug | eventos `DPY_CHANGED` / `DYNAMIC_DPY_CONNECTED` → reenumerar → interrupción de conexión de IOFramebuffer | F1 |
| altas frecuencias | todo modo válido de NVKMS se ofrece con su refresco exacto (mHz); el nativo de 144/165 Hz se arranca tal cual | F1 |
| VRR, HDR, multimonitor | `vrrEnabled`, `hdrInfoFrame`/`olut`, un `IOFramebuffer` por cabezal | F4+ |

## 2. Contrato con NVGDisplay (acordado con ese hilo el 2026-12-04)

1. **Interfaz = `nvkms-kapi.h` del OGKM seleccionado, sin cambios (620.85.02 objetivo).** NVGDisplay define `nvKmsKapiGetFunctionsTable` (como
   `nvidia-modeset-linux.c`: comprueba `versionString` y llama a `nvKmsKapiGetFunctionsTableInternal`).
   NVGFramebuffer **no** enlaza contra NVGDisplay: pide `{abi, get_functions_table, mem_bar1, mem_bar1_put}` al nub
   con `callPlatformFunction("nvgDisplayPointers")` (PR #27, 1ad8fb5, D-D12), porque vive en el auxKC, que se
   construye en el arranque normal, donde NVGDisplay no existe. Los punteros valen mientras está enganchado al nub.
2. **Nub por GPU `NVGDisplayDevice`**, hijo de `XnuNvgRM`, con `nvg-gpu-id`, `nvg-kapi-version = NV_VERSION_STRING` (620.85.02 en el target actual) y
   `nvg-display-abi = 1`. NVGFramebuffer hace *match* con `IOProviderClass = NVGDisplayDevice`.
3. **Glue fuera del núcleo NVKMS:** `nvg_display_mem_bar1(dev, mem, &phys, &len)` da el rango físico BAR1 de una
   asignación de vidmem (WindowServer necesita un `IODeviceMemory`). Como nvidia-drm, NVGDisplay hace
   `mapMemory(USER)` con el cliente RM de NVKMS y mantiene el bloqueo de GC6 mientras vive el mapeo; las llamadas
   sobre la misma memoria comparten un mapeo con contador (16 vivos como máximo). Cada `NV_TRUE` exige un
   `nvg_display_mem_bar1_put(dev, mem)`, el último antes de `freeMemory` (PR #27, `nvgd_display.h`).
   NVGFramebuffer guarda una referencia por apertura publicada y la suelta en `releaseAperture()` antes de
   `nvgfb_light` (que reasigna los búferes) y antes de `nvgfb_close`. Falla con sysmem, memoria no contigua en GPU
   coherente, rechazo del RM o tabla llena. Solo desde hilo, nunca desde un callback de KAPI.
   Más adelante: I2C/DDC (brillo/DDC-CI). Audio HDMI/DP: `publishAudio()` deriva el ELD del EDID de NVKMS por conector (`kernel/audio/docs/AUDIO-00-diseno.md`); el hardware lo programa el RM.
4. **Contextos:** `eventCallback` llega en el hilo de trabajo de NVKMS, contexto de proceso, **sin** el lock global;
   el callback de vblank llega en ese hilo **con** el lock tomado (no se puede llamar a KAPI desde él). Ninguno llega
   en un filtro de interrupción. NVGFramebuffer solo cuenta y hace `thread_call_enter` desde ambos.
5. **Consola:** NVGRM rellena `vtFbBaseAddress/vtFbSize` con el GOP (PE_Video); NVGFramebuffer llama a
   `framebufferConsoleDisabled` cuando su scanout ya está en pantalla.

Lo que **no** usamos de la referencia y por qué no hace falta:

| parche de la referencia | sustituto sin tocar NVKMS |
|---|---|
| `610-display-completion` (`getFlipPendingStatus`, que el header declara pero el OGKM actual no implementa en la tabla) | evento `NVKMS_EVENT_TYPE_FLIP_OCCURRED`, como `nvidia-drm` |
| `620-color-range` | `colorFormat`/`colorBpc` oficiales; rango de color: pendiente (F4), sin parche |
| `615-viewport-scaling` (HiDPI escalado) | F2: escalar en NVGFramebuffer con el escalador del cabezal solo si KAPI oficial lo permite; si no, modos HiDPI a tamaño nativo (decisión pendiente, ver §7) |
| `620-yuv420-hw` | F4 (HDMI 4K60 por adaptador); no afecta a la RTX 5050 por DP |

## 3. Estructura del código (`kernel/nvgfb/`)

| fichero | qué |
|---|---|
| `include/nvgfb_core.h`, `src/nvgfb_core.c` | núcleo portable en C, sin IOKit: tabla KAPI, apertura del dispositivo, enumeración y diff de hotplug, lista de modos (orden, nativo, deduplicado, sin entrelazados), búferes de scanout, peticiones de mode set / flip / DPMS al estilo de `nvidia-drm` (CSC identidad, plano primario opaco 1:1, capas extra apagadas explícitamente), contabilidad de *flips*, bloques de EDID, conversión a `IODetailedTimingInformationV2` |
| `src/NVGFramebuffer.cpp` | subclase de `IOFramebuffer`: work loop + command gate, callbacks KAPI, apertura BAR1, modos, DPMS, EDID/DDC, interrupciones VBL y de conexión |
| `include/nvgfb_provider.h` | de dónde sale la tabla KAPI: NVGDisplay (objetivo) o el puente de la referencia (validación) |
| `kext/Info.plist.in`, `src/nvgfb_kmod.c`, `build_kext.sh` | bundle del kext (solo en el Mac; compila y enlaza, no instala ni carga) |
| `host/run_host_tests.sh`, `host/test_core.c` | pruebas de host con ASan/UBSan contra las cabeceras oficiales (y contra la de la referencia) |

Las peticiones KAPI (~17 KB por `RequestedModeSetConfig`) viven en `struct nvgfb_dev` (IOMallocZero), nunca en la
pila del kernel.

## 4. Dos compilaciones, nunca mezcladas

| compilación | proveedor | cabecera KAPI | para qué |
|---|---|---|---|
| **target** | `NVGDisplayDevice` | oficial 620.85.02 (seleccionado) | el producto, sobre NVGRM + NVGDisplay |
| **bridge** | `NVRMDisplay` (NVRM de la referencia) | copia de la oficial + solo el trozo de cabecera de `620-color-range.patch` | validar NVGFramebuffer en hardware **antes** de que NVGRM y NVGDisplay arranquen |

Medido en la nube (`host/run_host_tests.sh` con el árbol de la referencia): el NVKMS de la referencia usa
`NvKmsKapiHeadModeSetConfig` de 296 bytes frente a 288 en la oficial (`RequestedModeSetConfig` 16936 frente a
16904). Un kext compilado con la cabecera oficial y cargado sobre el NVKMS de la referencia le pasaría peticiones
desalineadas. Por eso el puente se compila con la cabecera de la referencia y el objetivo con la oficial.

## 5. Fases

| fase | contenido | validación |
|---|---|---|
| **F0** (este PR) | núcleo + IOFramebuffer + bundle + pruebas de host | nube: 83/83 con cada cabecera. **Sin compilar aún en el Mac** |
| **F1** puente | una pantalla, modo nativo, scanout en VRAM dibujado por CPU (WindowServer sin aceleración), vblank, hotplug, DPMS, EDID | física, entrada USB (§6) |
| F1b oráculo DCB | parser DCB 4.x propio (nube) sobre un volcado de la VBIOS de la RTX 5050; contrasta lo que NVKMS lista (DP-1..3 + HDMI-A-1 según #189) | nube + volcado de solo lectura |
| F1 objetivo | lo mismo sobre NVGRM + NVGDisplay | física, en la ventana K1 que ya agrupa el hilo de primer arranque |
| F2 | cambio de modo desde Preferencias, todos los refrescos (144/165 Hz), HDMI y DP en la misma tarjeta, gamma por OLUT, cursor por hardware | física |
| F3 | *flip* de IOSurfaces de NVGAccelerator al plano primario (API de kernel entre los dos kexts) | física, con NVGAccelerator |
| F4 | NVGAGDC (sustituto de NVRMAGDC, solo cuando haya acelerador), VRR, HDR, rango de color, multimonitor | física |

NVRMAGDC: la referencia lo crea solo cuando su acelerador arrancó; WindowServer lee el comando 0x980 para saber cuántas
tuberías de pantalla montar, y su propia guía dice que el escritorio funciona sin él. Por eso va en F4, detrás de
NVGAccelerator, y se escribirá a partir del comportamiento observado (censo), no del encabezado reconstruido de la referencia.

## 6. Prueba física agrupada F1 (puente), para el coordinador

Objetivo: primera imagen de NVGFramebuffer sobre la RTX 5050 sin NVRMFB. El arranque normal no cambia.

- **Dónde:** perfil "f1" del config.plist del stick USB (NVUVMEXP, sin reformatear), gestionado por
  `kernel/k1/k1_usb.sh` del hilo K1; el perfil solo cambia boot-args. **El kext no puede ir por `Kernel → Add`**:
  OpenCore inyecta en el BootKC y IOGraphicsFamily solo está en el SystemKC (los dos primeros intentos, 07:08Z–07:20Z
  del 2026-12-04, dieron `Prelinked injection NVGFramebufferBridge.kext - Invalid Parameter`, y sin pantalla
  NVRM subió su contador de arranques en NVRAM). Va al auxKC desde `/Library/Extensions` con `mac/aux_nvgfb.sh check|install <kext>` / `remove bridge|target`
  (aprobado por Isaac 07:28Z): construye primero una colección de prueba y comprueba que conserva todos los kexts
  actuales, guarda copia en `/Library/Application Support/xnu-nvg/`. En el arranque normal es inerte: sin `nvgfb=1` no
  arranca y NVRMFB (probe 1000) se queda el nub antes de que se pruebe el puente (900). El target tampoco enlaza
  contra NVGDisplay (punteros por el nub, `nvgDisplayPointers`) para poder vivir en el mismo auxKC.
  Sesión agrupada con K1: arranque 1 perfil f1, arranque 2 perfil K1 (que exige `-nvoff`), arranque 3 sin stick.
- **Nota histórica (2026-12-04):** el bloque siguiente describe un perfil experimental anterior a K1 y no es una receta vigente. El script `kernel/k1/k1_usb.sh` construye perfiles independientes y elimina los argumentos heredados de framebuffer/acelerador (`nvfb=1`, `nvaccel=1`, `nvfbheads=4`, `nvfbhidpi=1`); verificar siempre con `status` y el diagnóstico K1 antes de una prueba física. En aquel perfil los argumentos eran `keepsyms=1 nvfb=1 nvaccel=1 nvfbheads=4 -nvkmsnosmooth -amfipassbeta
  ipc_control_port_options=0 revpatch=sbvmm,cpuname nvfbhidpi=1 -v nvguvm.uvm_debug_prints=1`): quitar `nvfb=1`,
  `nvaccel=1`, `nvfbheads=4` y `nvfbhidpi=1`; añadir `nvgfb=1`. NVRMFB y NVAccel siguen cargando desde /L/E pero no
  arrancan sin su boot-arg (`start` lo comprueba); el puente solo usa el nub 0 de NVRMDisplay. Resumen: los normales **sin** `nvfb=1` (NVRMFB no arranca: su `start` lo exige) y **sin**
  `nvaccel=1` (sin acelerador de la referencia que dependa de NVRMFB), **más** `nvgfb=1`. NVRMBootFB no interviene
  (solo actúa con NVRM apagado). Prioridad de *match* 900 < 1000 de NVRMFB.
- **Sin SSH (intentos del 2026-12-04, 07:08Z–07:20Z):** la consola `-v` se queda en `bar1: placing BAR1 …`
  o a mitad de `boot screen`. Es lo esperado: NVRM de la referencia mueve la BAR1 y la consola del GOP deja de
  decodificarse (`nvrmConsoleLostByMove`), y nada se redibuja hasta que un framebuffer toma el control. Sin
  NVAccel, el *auto-go* de NVRM retiene el arranque (unos 20 s esperando heads y luego hasta settle + 120 s), así que
  hay que esperar al menos 3 minutos antes de dar el intento por colgado. Añadir **`nvgfbpattern=1`**: al encender,
  NVGFB pinta su scanout con un patrón (borde blanco, ocho barras de color y una rampa gris). Si el patrón se ve, el
  scanout de NVGFB está en pantalla aunque WindowServer no llegue; si todo queda negro o congelado, NVGFB no encendió.
- **SSH** activo antes de la prueba; recogida: `log show --predicate 'sender == "NVGFramebufferBridge"' --last boot`,
  `ioreg -l -w0 -c NVGFramebuffer`, `system_profiler SPDisplaysDataType`, foto de la pantalla.
- **Criterios (todos con evidencia):**
  1. `NVGFB: lit: ... 2560x1440 @ 165.000 Hz` (o el nativo real del monitor) y la imagen en el monitor.
  2. `system_profiler` muestra la resolución y el refresco nativos.
  3. Desconectar y reconectar el cable: líneas `hotplug:` y la imagen vuelve.
  4. Reposo de pantalla (`pmset displaysleepnow`) y despertar: `DPMS off/on`.
  5. `vblank callback on head N: registered` y contador creciente (propiedad de ioreg en F1).
- **Vuelta atrás:** elegir la entrada normal en OpenCore. Si la entrada USB no da imagen, SSH sigue disponible.

### 6b. Arranque K1 con el target (escalera c)

Datos de solo lectura del primer arranque K1 (2026-12-04): BAR1 de 64 MiB en 0x840000000 sin redimensionar, y el
framebuffer del firmware en BAR1 + 0 (1920x1080, rowbytes 8192). Ahora la imagen la publica NVRMBootFB, de la referencia,
porque con `-nvoff` la referencia entiende que su driver está apagado. Esa imagen se congela en cuanto el RM inicializa la
GPU. Si NVRMBootFB siguiera vivo, WindowServer escribiría por BAR1 + 0 en lo que el RM haya mapeado allí.

- **`NVGFramebufferClaim`** (solo en el target): personalidad sobre el IOPCIDevice NVIDIA, categoría `IOFramebuffer`,
  probe 35000, por encima de NVRMFBClaim (30000) y de NVRMBootFB (25000). Solo acepta con `nvgfb=1 xnvg=1 -nvoff`, y
  así reserva la categoría para que NVRMBootFB no arranque. No publica nada. En cualquier otro arranque `probe`
  declina. Consecuencia: el kext target se **carga** en todos los arranques para evaluar `probe`, aunque no cree
  ninguna instancia.
- La pantalla la toma NVGFB cuando NVKMS hace el modeset. No depende de que la GOP siga viva.
- **Boot-arg compacto `nvgfb=N`** (máscara: 1 arrancar, 2 esperar, 4 patrón; `nvgfb=7` equivale a `nvgfb=1 nvgfbwait=1 nvgfbpattern=1`, que se siguen aceptando). OpenCore corta los boot-args a 255 caracteres, y el sexto arranque K1 perdió `nvgfb` por ese corte.
- **`nvgfbwait=1`** (recomendado en K1): `enableController` no abre la GPU. El RM de K1 arranca el GSP en la primera
  apertura (D-K21), y sin esta opción esa primera apertura la haría NVKMS al arrancar WindowServer, antes de que
  la escalera tenga SSH. Con `nvgfbwait=1`, NVGFB no publica ningún IOFramebuffer (solo `IOService::start`) hasta
  `sysctl -w debug.nvgfb_open=1`. Ese sysctl solo existe con este boot-arg y se puede escribir sin root. Llama a
  `IOFramebuffer::start` (registro), y WindowServer abre el framebuffer por la ruta normal, que abre el dispositivo
  KAPI y enciende el modo nativo antes de que WindowServer mapee la apertura. Al leerlo devuelve 0 (esperando, o
  publicado sin abrir), 1 (abierto, oscuro) o 2 (encendido). Motivo (K1, noveno arranque): un IOFramebuffer
  registrado sin apertura hace fallar `MemoryMapFramebuffer` (0xe00002c2) y WindowServer aborta en
  `CGXMappedDisplayStart`. Y en el sexto, un `start` que fallaba tras `IOFramebuffer::start` dejó un framebuffer
  sin proveedor que WindowServer abrió (pánico en `IOFramebuffer::open`): nada puede fallar tras el registro.
- **Hotplug:** si NVGFB está oscuro (desconectado, o sin pantalla al abrir), cada evento de conexión vuelve a
  elegir pantalla y enciende su modo nativo.
- El scanout usa un único mapeo BAR1, el de la apertura, sin mapeo KERNEL de KAPI (`no_kernel_map`).

## 7. Decisiones abiertas

- **HiDPI escalado sin `615-viewport-scaling`:** con la KAPI oficial el plano primario a 1:1 no escala. Propuesta:
  en F2 probar en la RTX 5050 si `applyModeSetConfig` oficial acepta `srcWidth != dstWidth` en el plano primario.
  Si no, ofrecer solo modos HiDPI cuyo tamaño de escritorio sea el nativo. Se decidirá con datos.
- **Gamma:** F1 devuelve *unsupported* en vez de fingir que aplica una tabla. F2 la implementa con la OLUT de KAPI.

## 8. Reglas

No se simula nada: sin vblank por temporizador, sin gamma fingida, sin modos inventados (solo los que NVKMS da
por válidos). No se parchea NVKMS ni librerías NVIDIA. No se toca WindowServer. Nada se declara operativo sin la
prueba física correspondiente. Las pruebas de host usan un doble de prueba de KAPI y solo demuestran el uso correcto
de la interfaz.

## 9. F3: interfaz con NVGAccelerator (acordada el 2026-12-04, `include/nvgfb_export.h`)

- **Un solo `NvKmsKapiDevice` por GPU, el de NVGFramebuffer** (`nvgfb_kapi_device`, `nvgfb_kapi_table`).
  NVGAccelerator asigna con `allocateMemory` sobre ese device la VRAM de las IOSurfaces y pasa la
  `NvKmsKapiMemory` (sin `dupMemory`). `nvgfb_set_invalidate` le avisa antes de cerrar el device.
- **`nvgfb_flip(head, mem, w, h, pitch, formato, layout, sem, índice, valor, done, ctx)`**: plano primario 1:1,
  solo pitch-linear en v1 (decisión D-A6 de NVGAccelerator), un flip en vuelo por cabezal; la cola (FIFO con
  vsync, buzón sin vsync) la lleva NVGAccelerator. Las superficies KAPI se cachean por memoria y geometría (8).
- **Espera sin CPU**, como `nvidia-drm` (`nvidia-drm-modeset.c`): `tryInitDisplaySemaphore` de un índice del pool
  de NVKMS → `syncParams.semaphoreSpecified` en la capa → `registerSemaphoreSurfaceCallback` sobre la semaphore
  surface 0x00da del productor (índice, valor) → en el callback (diferido al work loop) `signalDisplaySemaphore`.
  El motor de pantalla espera en hardware. Si el productor ya llegó, se señala antes del commit.
- **Completado:** `done(ctx, head, vblank_ns, 0)` desde el work loop al llegar `FLIP_OCCURRED`; `status < 0` si se
  abandona (desconexión del monitor, cierre del device). Si NVKMS rechaza el flip, se deshacen las esperas y el
  error vuelve por el valor de retorno, sin `done`.
- Pruebas de host: 106/106 con cada cabecera (doble de KAPI). Sin validar físicamente: necesita NVGAccelerator.

## 10. Resultado físico (11.º y 12.º arranque K1, 2026-12-04)

- **11.º K1, 19a6499:** primera imagen de nuestra pila en el monitor (800x600 por HDMI; aún sin EDID). La pantalla
  negra con señal del 10.º era `olutFpNormScale = 0`: ahora cada modeset pone `NVKMS_OLUT_FP_NORM_SCALE_DEFAULT`.
- **12.º K1, 7f90fd8** (con NVGDisplay display-out14 y NVGRM k1uvm-u4): IODisplay lee el EDID del MSI MP242L
  (26 modos) y macOS toma la pantalla como principal a 1920x1080. WindowServer elige 84,9 Hz por su política; los
  cambios de modo a 60 y 99,65 Hz y a 720p funcionan; hotplug (apagar el monitor, desconectar el HDMI) confirmado a ojo
  por Isaac; vblank; 0 Xid. El escritorio se ve gris y plano porque aún no hay IOAccelerator.
- **13.º K1, 4963300:** arranca en el modo preferido del EDID (1080p a 60 Hz); la lista de 26 modos sale con el
  preferido primero.
- **Pendiente:** confirmar a ojo el reposo de pantalla; el flip de IOSurfaces (§9) necesita NVGAccelerator y no se ha
  ejercitado en la tarjeta.
