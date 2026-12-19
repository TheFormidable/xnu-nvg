# Auditoría completa frente al driver de referencia (15-dic-2026)

Pedido de Isaac (15-dic 01:15Z): comparar todo lo actual con la referencia y dejar **una sola lista de lo que falta por
arreglar** para tener el driver completo. Esta lista sustituye como índice a las de `PENDIENTES.md`, `TANDA-FUNCIONAL.md`,
`RECHAZOS.md` y `PARIDAD-PORCENTAJE.md`: cada fila dice si ya estaba en alguna (columna "Ya en") para no duplicar trabajo.

**Referencia comparada (solo como guía, licencia PolyForm-Noncommercial: no se copia código):**
- rama antigua del fork de Isaac, commit `7ae653d` (3.0.20), y
- `main` de la referencia original, commit `680aeb0` (3.4.1 + "Unreleased", 14-dic-2026). Es **más nueva** que la que
  usaban nuestros documentos (3.0.20): aporta 3.1, 3.2, 3.3, 3.4 y 3.4.1.

**Lo nuestro:** `claude/nvga-24H241` en `b09955b` (Sequoia 15.8.3, RTX 5050, Vulkan 620.70.06 propietario).

**Método.** (1) Todas las entradas de los CHANGELOG de ambas ramas (3.0 → 3.4.1, unas 420 entradas) y los documentos
`MAC-PARITY.md`, `WINDOWS-PARITY.md`, `TROUBLESHOOTING.md`; (2) diff de selectores Objective-C del plugin de referencia
(859) contra nuestro frontal (657); (3) diff de familias de intrínsecos AIR de su traductor (660) contra `air2nvvm.cpp`;
(4) diff de interruptores, atributos de IOFramebuffer y métodos de `nvrm-fb.cpp` contra `NVGFramebuffer.cpp`; (5) todas
las cadenas de rechazo de `metal/frontal` y `metal/core`. Cada fila se comprobó con `grep` en nuestro árbol; lo que no se
pudo confirmar sin GPU dice "verificar".

Leyenda. **Prio**: P0 = rompe apps o el escritorio hoy; P1 = función que usan apps/juegos comunes; P2 = paridad completa;
P3 = largo plazo. **K1**: sí = solo se cierra en un arranque; nube = se puede hacer y probar sin GPU.
Nombres: RMP=NVGRM, FBR=NVGFramebuffer, ACC=NVGA, MTL=NVGMetal, AIR=air2nvvm.

---

## Resumen: lo que más pesa (en orden de ataque)

| # | Fallo | Por qué primero | Fila |
|---|---|---|---|
| 1 | Un fallo de GPU (Xid) mata para siempre el dispositivo Metal del proceso (y WindowServer → cierre de sesión) | La referencia recupera el canal y el command buffer acaba con error; nosotros marcamos la cola `lost` sin vuelta | M1 |
| 2 | Selectores públicos de macOS 15 que devuelven nil o se pierden en la red de reenvío | Apps de Sequoia los llaman sin comprobar: `newResidencySetWithDescriptor`, `newSharedTextureHandle`, `functionHandleWithFunction:` | M2–M6 |
| 3 | Intrínsecos AIR sin traducir que usan juegos y frameworks: `calculate_lod`, interpolación por función, `stencil` de salida, `simdgroup_matrix` (MPS/Core ML), atómicos de textura, `raster_order_group`, `barycentric_coord` | Cada uno rechaza el pipeline entero | S1–S9 |
| 4 | `presentedTime` = 0 y sin `addPresentScheduledHandler` en drawables propios | Ritmo de cuadros de juegos y CA | M20 |
| 5 | Codificación de vídeo por VideoToolbox (Screen Sharing, FaceTime, OBS, AirPlay) | No registramos codificadores; la referencia sí | V1 |
| 6 | Pantalla: arranque a la tasa preferida, reintento al despertar, monitor conectado tras arrancar sin ninguno, DSC, latch del flip a ≥143 Hz | Casos que dejan la pantalla negra o en 60 Hz | F1–F6 |
| 7 | Vulkan para apps de terceros (manifiesto ICD + `VK_EXT_metal_surface`) | Minecraft, MPV, juegos Vulkan/MoltenVK no usan nuestro ICD | G5 |

---

## K1 15-dic: resultado contra esta lista

Tanda final (`build/siguiente`, rama a 8b971860), `k1-results/tanda-20261215-005607/checks.txt`: **56 PASS, 16 FAIL, 8 SKIP,
0 Xid**, WindowServer estable. Isaac confirmó a ojo la rotación (F, paridad "Rotación y DSR") y el vídeo de Angry Birds sin
negro (M39, e9c2899). GL de NVIDIA en todo el sistema (G1): NVGGL publicado, perfil compatibility y Firefox GPU Helper PASS.
Validado por primera vez en la tarjeta: BAR1 automático, PCIe, HDR leer, DPMS, captura (A4, falta OBS/Zoom), desalojo con
`NVG_PAGEABLE=1`, ICB por CPU 6/6 (M12), args 25/25, M5–M9, M14, M15, M17, M22, M26, M35, M38, S3, S4, S7, vídeo VT 59/59.

Lo que falló (cada uno a su fila; al cerrarlo, marcar la fila con el commit):

| Comprobación | Resultado | Fila |
|---|---|---|
| Gamma (LUT) | `gamma-commits` 0 → 0 tras Night Shift. Causa (17-dic, research/display-pipe-gamma): en NVIDIA CoreDisplay toma la gamma de IOPresentment, y AGDC 0x711 tipo 2 no tenía respuesta («plane with no gamma»). NVGA 0.6.46 la anuncia (1024 entradas, 16 bits) y aplica la post-gamma del pipe con setGammaTable de NVGFB; 0.6.49 con rango [0, 1] fijo y sin aplicar tablas oscuras. **VALIDADO** reinicio7 (k1-results/gamma-reinicio7-20261217-1900: PASS, 18/18 tablas, 0 bad; Isaac: colores y Night Shift bien) | paridad FBR "Gamma", F12 |
| Cola de bloques VRAM y borrado por CE | `ce-state` ausente en ioreg | paridad FBR |
| PerformanceStatistics | sin "Device Utilization %" (`tools/tanda/35-acc-perf.sh` lo diagnostica) | paridad ACC |
| ROG | `rog`: 3584 téxeles mal | S6 |
| Amplificación | 4096 píxeles mal (slice 1) | M10 |
| `audit.metal` | 3/10: `a_bary`/`a_interp` sin función de vértice en la sonda | S10 |
| RT | `NVGMETAL_RT` 15/16 | M36 |
| mesh-object | ~~command buffer en estado 5 (error)~~ PASS ronda 54 (ddf42e81); mesh-object-tg PASS ronda 56 | M11 |
| texturas / caps | Memoryless creada cuando debía rechazarse; MSAA 2x sin bordes multimuestra (136/137) | M37. **19-dic**: FUNCTION_POINTERS_RENDER on (tools/tanda/sondas/vftrender.m: tablas de vertex y fragment, 0/8192, k1-results/vftrender-20261219-1749); solo queda ICB_GPU (M12 fase 2) |
| Ajedrez | ~~18 informes `Chess-*.ips` con el GL de NVIDIA~~ arreglado 1230739 (límite de NV_MEMORY_MAPPER), 0 informes desde reinicio7 | G1/G2 (hilo GL) |
| CUDA | **Hecho 18-dic** (ox9): libcuda 620.70.06 sobre NVGRM+UVM, contexto, `cuMemAlloc`, kernel sm_120 verificado por CPU; OptiX con RT cores, caché en disco y denoiser. Prueba: `tools/tanda/70-cuda.sh DIR optix`. Abierto: la librería retiene el contexto primario tras el denoiser (INFO) | CUDA |
| ASPM L1 | el puerto superior no admite L1 | R8 (hardware, nada que hacer) |

SKIP: canal sin fallo que recuperar (R2), apagado (R1), VRR, audio HDMI sin puerto publicado, multi-head, multi-GPU,
nv12 plano 1 (faltaba la sonda en `build/final`), rotación automática (la confirmó Isaac a ojo).

## RMP (NVGRM)

| ID | Qué falta | Referencia | Nuestro estado | Prio | K1 | Ya en |
|---|---|---|---|---|---|---|
| R1 | Detach/apagado colgado ("stalling for detach") sin causa | 2.9: GPU en reposo y BAR devuelta al firmware al apagar; 3.0: cierre acotado del camino de interrupciones | `nvxnu_device_shutdown` deshace BAR1/PAT/ASPM; T11 (42ad68a2) sin validar; falta `spindump` en el cuelgue | P1 | sí | PENDIENTES 5, T11 · 42ad68a2 (planos al reaper, sin copia si huérfana); validar en K1 |
| R2 | Recuperación de canal tras Xid (RC recovery) visible a NVGA/MTL | 3.0: "A GPU fault on one channel no longer ends the application's Metal device" | El RM propietario hace RC; nuestra capa no avisa a NVGMetal ni reabre (ver M1) | P0 | sí | **Hecho 19-dic** con M1: la cola perdida pasa a B5, que reabre el dispositivo sobre el canal nuevo que da el RM; validado en GPU (3cc73081) |
| R3 | Contadores de Xid y bugchecks del RM publicados (`xnvg-xid-count`, último Xid) | 3.0 `debug.nvrm_xid_count`, `nvrm_bugchecks` | Solo `nvga_ctl_all` los cuenta leyendo el log | P2 | nube | **Hecho 15-dic**: `xnvg-xid` (count, last, last-uptime-ns) en XnuNvgRM; `host/test_lograte.c` |
| R4 | Límite de líneas de log del kernel (p. ej. 200/s con recuento de descartes) | 3.2 `nvrm_lograte.h`, `-nvaccelverbose` | Sin límite en NVGRM/NVGA/NVGFB | P2 | nube | **Hecho 15-dic**: 200 líneas/s a IOLog, Xid nunca se descarta, resto en `xnvg-log` (`nvxnu_lograte.h`) |
| R5 | Llamada GSP atascada: fallar en el primer timeout en vez de retener el sistema | 2.9 | Sin revisar en nuestra capa (`os_*` de espera del RM) — verificar | P2 | nube | pendiente: lo gestiona el RM propietario (timeout GSP); revisar con log K1 |
| R6 | Seguridad: mapear BAR0/BAR completa y ver detalles de la tarjeta solo root/WindowServer; tope de páginas fijadas por proceso; `IOSurface` import cookies aleatorias; tabla de tokens que crece | 3.2/3.3 `nvrm_root_owner.h`, `nvrmpincap`, `nvrmbarmap` | RMT abierto a cualquier proceso (como `/dev/nvidiactl`), argumento ≤16 KiB ya; el resto sin auditar | P2 | nube | Hecho 18-dic: mapeos de BAR/registros y privilegios los decide el RM propietario (os_is_administrator/os_check_access con el uid, como en Linux); tope duro de páginas fijadas de usuario a 3/4 de la RAM salvo root y WindowServer (uid 88), como la referencia (os_lock_user_pages, conformidad 602/0); IOSurface: NVGA busca la superficie con IOSurfaceRoot::lookupSurface(id, tarea del que llama) (nvga_surf.cpp), así que decide IOSurface.kext si el proceso puede abrirla. Falta compilar XnuNvgRM en el Mac (reinicio) |
| R7 | Bus mastering apagado hasta que arranca el RM | 2.9 | `nvxnu_pci.c` lo toca en apagado; al probe — verificar | P3 | nube | 8a82fa68 |
| R8 | ASPM: el puerto superior no admite L1; PCIe a x8 8 GT/s | — (BIOS/ranura) | Leído en K1 13-dic | P3 | sí | PENDIENTES · hardware (BIOS/ranura), no hay código que hacer |
| R9 | DMA/IOMMU con AMD-Vi | 3.0 (VT-d) | Sin IOMMU en AMD; la capa ya usa `nv_dma_map_alloc` | P3 | sí | PENDIENTES 5 · pendiente: sin IOMMU en el Ryzen; nada que validar |

## FBR (NVGFramebuffer)

| ID | Qué falta | Referencia | Nuestro estado | Prio | K1 | Ya en |
|---|---|---|---|---|---|---|
| F1 | Arrancar en la tasa preferida del monitor (>60 Hz) y `nvgfbhz=N` | 3.2 `nvrmfb_start_rate.h`, `nvfbhz` | Sin código | P1 | nube+sí | 8e75d41e (por defecto la más rápida en la trama nativa; nvgfbhz=0 apaga, =N tope) |
| F2 | Reintento de encendido al despertar (250 ms–2 s, hasta 8 veces) si la pila de pantalla aún está reanudando | 3.2/3.0.5 `wakeRetry` | Sueño validado (#266) pero sin reintento | P1 | nube | aaa86c71 |
| F3 | Monitor conectado después de arrancar sin ninguno; arranque sin monitor que vuelve a mirar (6×3 s) | 2.9/3.2 `nvfbbootretry`, `hotplugKick` | Hotplug con un solo monitor; T8 sin validar | P1 | sí | T8 · 3819cb8a |
| F4 | DSC/ancho de banda: decir a macOS los modos que necesitan compresión (negro/parpadeo a 100–240 Hz) y DSC según el conector | 1.14/2.9 | Sin código (NVKMS decide, pero no publicamos límites de timing) | P1 | sí | pendiente: necesita modos >100 Hz en un monitor que pida DSC (el MP242L no) |
| F5 | Latch del flip diferido a ≥143 Hz (se perdía medio cuadro) | 3.2 `debug.nvrmfb_flip_latch_auto` | Sin código | P2 | sí | pendiente: solo ≥143 Hz; el MP242L llega a 100 |
| F6 | Rango de timing publicado con 10 bpc cuando hay HDR10/30 bits, y republicarlo al llegar el EDID; `kConnectionColorDepthsSupported`/`ColorModesSupported`/`ControllerColorDepth` | 3.2, `nvfb10bit`, `nvfbbpc` | No respondemos esos atributos de conexión; HDR solo opt-in | P2 | sí | pendiente: depende de HDR validado en K1 |
| F7 | HiDPI ofrecido sobre la trama completa del panel, no sobre el modo del firmware; `scale-resolutions` de 16 B en macOS 26 | 3.2 `nvrmfb_scaled_desktop.h`, `nvfbhidpi` | Solo rotación usa tamaños escalados | P2 | sí | pendiente K1: scale-resolutions con rotación (#281) aún sin foto |
| F8 | Reserva de scanout según tamaño de BAR1 y nº de monitores | 3.2 `nvrmfb_scanout_reserve.h` | Fija | P3 | nube | pendiente: un solo monitor, reserva fija suficiente |
| F9 | Monitor que manda un EDID provisional 1920x1080 al despertar: la memoria de scanout no debe depender de la primera identificación | 3.0 | Sin código | P2 | sí | pendiente K1: necesita el EDID provisional real |
| F10 | Dos monitores iguales con ubicaciones de registro distintas (perfiles de color separados) | 2.9 | Un solo cabezal probado | P2 | sí | pendiente: dos monitores |
| F11 | Multi-head real (2+ monitores), surround | `nvfbheads`, `nvfbsurround` | 0,5 (solo HDMI) | P2 | sí | PARIDAD-PORCENTAJE · pendiente: dos monitores |
| F12 | Gamma de la ventana de inicio de sesión antes del login | 2.9 | Gamma solo tras WS | P3 | sí | pendiente K1 |
| F13 | Controles de color: profundidad, formato (RGB/4:2:2/4:4:4), rango, vibrance; YUV 4:2:0 para 4K por adaptador DP→HDMI | 2.9 `nvfbbpc/format/range/vib` | Sin código | P3 | sí | pendiente K1 |
| F14 | DDC/CI (brillo y entrada del monitor) con bus I2C publicado con el id de interfaz que pide macOS | 3.2 `nvrm_ddc.cpp`, `publishDdcBus` | "No lo expone la KAPI" — la referencia lo hace por el RM (I2C del RM), no por NVKMS: **revisar la conclusión** | P2 | sí | PENDIENTES 1 · pendiente K1 (I2C por NVKMS) |
| F15 | Tasas derivadas (mitad/cuarto) para paneles ≥240 Hz | 2.9/3.2 `nvfbderived` | Sin código (MP242L no lo necesita) | P3 | — | no aplica al MP242L |
| F16 | DSR por escalador del cabezal (aprende el límite) | `nvfbdsr`, `probeScalerLimit` | NVKMS rechazó 1,5x/2x; la referencia aprende el límite desde 1,095 | P3 | sí | PARIDAD-100 · retirado (#264): NVKMS rechaza el escalador |
| F17 | Mantener el cuadro en pantalla al cambiar de modo (`nvfbkeepfront`), sondeo de hotplug para tarjetas sin evento | 2.9 | Sin código | P3 | sí | 5262c8df (espera del flip antes del modeset); keepfront pendiente |
| F18 | Un modeset fallido en el arranque no mata el framebuffer; espera acotada en cambios de modo | 2.9 | #261/#263 arreglan el negro; espera acotada — verificar | P2 | sí | 3819cb8a (+ #261/#263) |
| F19 | Pantalla de DPMS apagada de verdad (no imagen congelada) | 1.14 | DPMS sin validar | P2 | sí | PENDIENTES 1 · pendiente K1 |
| F20 | Rotación 90/270 | `kIOScaleCanRotate` + timings | #265 hecho, confirmación visual pendiente | P2 | sí | T9 · 9c759ba2, 4d8b7c75, 2be98b41 (validado en driver 0646, falta foto) |

## ACC (NVGA)

| ID | Qué falta | Referencia | Nuestro estado | Prio | K1 | Ya en |
|---|---|---|---|---|---|---|
| A1 | Page-off sin el cerrojo del acelerador (capturas de pantalla leídas por CPU: Firefox, OBS, Zoom) | 3.0.20 `nvPoCopyUnlocked` | Page-off bajo `fam_lock` | P1 | sí | parcial: 42ad68a2 quita la copia en el cierre. 18-dic: diseño docs/A1-pageoff-sin-cerrojo.md; núcleo en dos fases (nvga_pageoff_begin/copy/end, test_nvga_core), cerrojo recursivo propio del copy engine (nvga_rm_sys lock/unlock) y kext (NVGA 0.6.50) hechos; apagado por defecto, boot-arg nvgapounlocked=1 lo enciende hasta validarlo en K1. Medida K1: tools/tanda/38-acc-captura.sh |
| A2 | WindowServer no sube superficies cuyas páginas son todas cero mientras se comparte pantalla | 3.0.1 | Sin código | P2 | nube | pendiente K1 (compartir pantalla) |
| A3 | Marcar cada plano de superficie una vez por commit, no por textura/pasada (vídeo) | 2.9/3.0 | Hecho | P2 | sí | **Hecho** (revisado 18-dic): `collect()` de nvg_present.c junta los planos escritos de cada command buffer en `nvg_present_record` (máscara por superficie), así que cada plano recibe un HOLD y un SURF_DIRTY por commit, sea cual sea el número de texturas o pasadas |
| A4 | Captura / screen sharing medida (ScreenCaptureKit, Meet, Discord) | 3.0 | Sin medir | P1 | sí | PARIDAD-PORCENTAJE · prueba lista: tools/tanda/38-acc-captura.sh (5 s de screencapture, page-offs y su copia más larga) |
| A5 | Xid 69 de Control Center / SecurityAgent | — | Abierto, #217 sin validar | P1 | sí | PENDIENTES 0.5 · pendiente K1 (#217); prueba lista: abrir Centro de control una vez y tools/tanda/38-acc-captura.sh (Xid 69 del arranque) |
| A6 | Desalojo de residencia | `res2_evict` | Adaptador `NVG_PAGEABLE=1`, falta reserva de VA | P2 | sí | PARIDAD · pendiente K1 (reserva de VA) |
| A7 | `NVAccelSurfaceWait` y contadores de espera del cerrojo (diagnóstico de tirones) | 3.0 | Sin código | P3 | nube | da0f5955 (ioreg nvga-lock-waits) |
| A8 | Multi-GPU (una tarjeta por proceso) | `nvmultigpu=1` | gpusel solo host | P3 | sí | PARIDAD · pendiente: una sola GPU |

## MTL (NVGMetal): API y rechazos

| ID | Qué falta | Referencia | Nuestro estado | Prio | K1 | Ya en |
|---|---|---|---|---|---|---|
| M1 | **Pérdida de dispositivo**: tras `VK_ERROR_DEVICE_LOST` la cola queda `lost` para siempre; recrear `VkDevice`/cola y completar los CB afectados con `MTLCommandBufferErrorDeviceRemoved` (o `PageFault`) con causa en el log | 2.9/3.0 (`nvmtl_loss.h`, recuperación en el plugin) | `nvg_queue.c` `pq->lost = 1` sin vuelta; "reconstrucción transparente pospuesta" (decisión 3-dic) | P0 | nube+sí | **Paso 1 hecho (15-dic, sin compilar en Mac)**: tras la pérdida se siguen creando CB y acaban con `MTLCommandBufferErrorDeviceRemoved` (antes nil → WS abortaba); falta recrear el dispositivo. **Hecho 19-dic**: B5 recrea el VkDevice y la cola tras la pérdida (captura de direcciones + OPAQUE_FD), por defecto en las apps de NVIDIA desde ee2e803 (`NVG_RECOVER=0` apaga; WindowServer solo con `=1`); en GPU, rebuild_core_probe 22/0 con 0 Xid en reinicio13 (k1-results/recover-reinicio13-*, 3cc73081) |
| M2 | `newResidencySetWithDescriptor:` y `MTLResidencySet` (macOS 15, residencia implícita) + `useResidencySet(s)`/`addResidencySet` en cola y CB | `NVMTLDevice.m` (objeto que guarda asignaciones) | No existe: cae en la red de reenvío y devuelve nil | P0 | nube | **Hecho 15-dic** (`NVGMTLResidency.m`, sin compilar en Mac): conjunto real, cola y CB, fija las texturas al commit |
| M3 | `sampleTimestamps:gpuTimestamp:` y `counterSets`/muestreo de timestamps real | `NVMTLDevice.m` | `sampleTimestamps` no existe | P1 | nube | **No es fallo**: `sampleTimestamps:gpuTimestamp:` ya existe (`NVGMTLSync.m`); falso positivo del grep |
| M4 | `newSharedTextureHandle` / `newSharedTextureWithHandle:` (texturas entre procesos) | sí | Devuelve nil | P1 | nube+sí | **Hecho 15-dic** (sin compilar en Mac): textura sobre IOSurface + handle `initWithIOSurface:label:` |
| M5 | Funciones visibles y tablas (`functionHandleWithFunction:`, `newVisibleFunctionTable`, `set*VisibleFunctionTable`), `supportsFunctionPointers` | sí (2.7-2.8) | Hecho (este commit): ids = 1 + posición entre linkedFunctions.functions y binaryFunctions (como la referencia), air2nvvm_link los enlaza y numera, switch por llamada; tablas como buffer (también en argument buffers), CompileToBinary y binaryFunctions aceptadas, additional binary functions rehacen el pipeline; claim FUNCTION_POINTERS pending; GPU pendiente (sonda vft) | P1 | nube+sí | claims |
| M6 | Bibliotecas dinámicas (`newDynamicLibrary`, `MTLLibraryTypeDynamic`, `preloadedLibraries`) y binary functions | sí | Hecho (este commit): newDynamicLibrary/WithURL, serializeToURL, preloadedLibraries y MTLCompileOptions.libraries; enlace estático por pipeline (air2nvvm_link, tablas air.dyld_* fuera), claim DYNAMIC_LIBRARIES pending; binary functions siguen con M5; GPU pendiente (sonda dylib) | P2 | nube | — Ronda 16: la sonda abortaba sin la función del usuario; d47e7a64 la deja informar (GPU pendiente, ronda 17).. **Validado en GPU** (reinicio8, 40-air: dylib preloaded 0 of 256 wrong; k1-results/reinicio8-post-20261217-210637) |
| M7 | Strides de atributo dinámicos (`setVertexBuffer:offset:attributeStride:atIndex:`, `setVertexBytes:…attributeStride:`, en kernel e ICB) | sí | Rechazados | P1 | nube | **Hecho 15-dic** (9236583d): strides dinámicos en render (VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE); kernel stage-in e ICB siguen rechazados |
| M8 | Stage-in en compute (`stageInputDescriptor`, `setStageInRegion`) | 2.9 | Hecho 59aa75a5 (--stage-in: formatos no empaquetados, step Constant/ThreadPositionInGrid/Indexed, stepRate); GPU pendiente | P2 | nube | — Ronda 16: la reflexión lo rechazaba sin descriptor; arreglado d47e7a64 (GPU pendiente).. **Validado en GPU** (reinicio8, 40-air: stagein-dyn 0 of 2048 wrong; k1-results/reinicio8-post-20261217-210637) |
| M9 | Posiciones de muestra programables (`setSamplePositions`, `MTLStoreActionOptionCustomSamplePositions`) | sí | Solo las estándar | P2 | nube | **Hecho 15-dic** (bd8a069d): VK_EXT_sample_locations; claim SAMPLE_POSITIONS pendiente de GPU |
| M10 | Amplificación de vértices (`supportsVertexAmplificationCount` >1, `setVertexAmplificationCount`) | `nvmtl_multiview.h` | Hecho f78d25ca (pase multiview: vista i → slice i, viewport 0, como la referencia; índice de vista c[0][4] medido en CPU); claim pending; GPU pendiente (sonda amplification, oráculo omv) | P2 | nube | — Ronda 16: la vista 1 salía con el índice 0. El driver usa sreg 11 y las claves GLVC multiviewInShaderViewInstancing/multiviewMask (oráculo omv): d47e7a64 + 97878bf8, una posición por vista en el compilador de CPU (GPU pendiente).. **Validado en GPU** (reinicio8, 40-air: amplification 0 of 8192 pixels wrong; k1-results/reinicio8-post-20261217-210637) |
| M11 | Funciones object de Metal 3 y draws de malla indirectos; mesh en ICB | sí | Solo mesh+fragment con `NVG_MESH=1` | P1 | sí | **Parcial 15-dic** (c0fcc220…33b9b152): mesh con recursos (buffers, texturas, heap, escrituras) validado en GPU con `NVG_MESH=1`; draws de malla indirectos (de688020, vkCmdDrawMeshTasksIndirectEXT; sonda mesh-resources indirecta) y mesh en ICB (este commit); object **validado en GPU 16-dic** (ronda 54, ddf42e81: la tabla del task va por las palabras push 10-11, por un fallo del driver con UBO dinámicos en task+mesh; mesh-object y 7/7 variantes object PASS, sin Xid). Memoria threadgroup del object **validada en GPU** (ronda 56: aa2766c2 + 34ac0c39, el bloque va a la zona ISBE del task como hace el ICD; mesh-object-tg PASS). Funciones enlazadas en mesh 6fb025de (compila en el Mac). Pendiente: texturas en object, object en ICB 17-dic (ronda 64, GPU): funciones object en draws de malla de ICB (ad5d4753+5d30d95a, mesh-object-icb) y texturas/samplers en funciones object (71576e40, mesh-object-tex): el driver NVIDIA da a la etapa task los descriptores del set 0 del mesh, así que los del object se escriben también ahí en los índices libres; si mesh y object usan el mismo índice, gana el del mesh. |
| M12 | ICB codificados por GPU y estado raster en ICB (`setCullMode`, `setDepthBias`, `setDepthClipMode`, `setTriangleFillMode`, depth-stencil) | sí (opt-in, rangos escritos por GPU 2.9) | Estado raster en ICB hecho (este commit: depth-stencil, bias, clip, cull, winding, fill por comando, el del encoder vuelve después; sonda icb raster); ICB codificados por GPU siguen pendientes (fase 2: DGC + air2nvvm) | P2 | sí | C7 **19-dic, ICB de render codificados por kernel hechos y validados en GPU** (icbgpu 16/16, k1-results/icbgpu-20261219-1831): air2nvvm traduce los intrínsecos a registros (nvg_icb_gpu.h), nvg_icb_gather los convierte en draws indirectos por pipeline candidata, tipo e indexado, y con inheritBuffers NO cada comando dibuja con sus propios buffers (tablas por comando; la referencia usa los del encoder). Pendiente: ICB de compute codificados por kernel (el tamaño de threadgroup solo está en la GPU y cada tamaño es una variante del pipeline) y rangos leídos por la GPU; por eso ICB_GPU sigue sin anunciar |
| M13 | Texturas dispersas (`MTLHeapTypeSparse`, `updateTextureMapping(s)`, `sparseTileSize*`) | `nvmtl_sparse_map.h` | Binds existen, cola sin `vkQueueBindSparse`; `sparseTileSizeInBytes` = 0 | P2 | nube+sí | claims. **Paridad** (18-dic): la referencia también las tiene apagadas por defecto (NVMTL_SPARSE_TEXTURES=1; sin ella sparseTileSizeInBytes 0 y newHeap sparse nil), igual que nosotros |
| M14 | Tile shading / imageblocks emulados (`dispatchThreadsPerTile`, `setTile*`, `setImageblockWidth`, `setThreadgroupMemoryLength:offset:`) | sí (emulación por compute, `nvmtl_tile_on`) | Rechazados ("necesitan memoria tile") | P3 | nube | RECHAZOS **Aplazado por Isaac 19-dic** (tarjeta, hilo "Superar el Metal de la referencia"): la referencia lo trae apagado (`NVMTL_TILE_SHADING=1`, función tile → compute sobre los adjuntos partiendo el pase) y también rechaza imageblocks explícitos en kernels como los de QuartzCore; 0 usos en apps reales en 24 h (solo ws_gpu/airpipes). |
| M15 | Memoryless (como Private) | lo acepta | Rechazado | P2 | nube | **Hecho 15-dic** (2e8a0a17): Memoryless se crea como Private |
| M16 | `newBufferWithBytes` con almacenamiento Private | sí | Devuelve nil — verificar contra Apple | P1 | nube | **Hecho 15-dic** (sin compilar en Mac): copia por buffer Shared + blit esperado |
| M17 | Texturas 4:2:2 (`GBGR422`/`BGRG422`) por defecto (vistas previas de cámara, Photo Booth) | 3.0 `nvmtl_yuv422.h` | Formatos en la tabla; uso real sin verificar | P1 | sí | **Hecho 15-dic** (decc045): RGBA8 de muestras + bytes empaquetados, por CPU como la referencia (test_textures y422). IOSurface '2vuy'/'yuvs': 6793396 + 8613976f (seed, lock de lectura y decodificación antes de cada uso). GPU (k1-results/m17-2049): yuv422.m 240/241 y IOSurface, nearest/linear 0,0000, también tras reescribir |
| M18 | Contadores (counter sample buffers con timestamps de etapa) | sí; MTL4 counter heaps | Parcial | P2 | nube | Hecho (paridad, 18-dic): igual que la referencia en macOS 15, solo el conjunto Timestamp en Draw/Dispatch/Blit; los counter heaps de MTL4 son de macOS 26 |
| M19 | `MTLSharedEvent` en proceso y `newSharedEventHandle` entre procesos en GPU | PASS | Claims pending | P1 | sí | claims **Paridad 19-dic**: los MTLSharedEvent son de Metal.framework (`NVGMTLSync.m` hereda `newSharedEvent`/`newSharedEventWithHandle:`), así que `newSharedEventHandle` lo da Apple; la referencia devuelve nil en ambos. 0 apariciones en 24 h de uso real. Falta solo el claim en GPU. |
| M20 | `presentedTime` real y `addPresentScheduledHandler:` en drawables propios; `presentAfterMinimumDuration`/`presentAtTime` | 3.0 | `presentedTime` = 0 | P1 | sí | C11. Parcial: drawable propio con `addPresentScheduledHandler:` recibe manejador vacío (fe7aa18, compila en el Mac); `presentedTime` de CAMetalDrawable lo pone CA con la respuesta de presentación de la pantalla (NVGA/NVGFB), pendiente **Paridad 19-dic**: en la referencia tampoco lo pone el driver (encola present/presentAtTime al terminar el CB; la marca la pone Core Animation). Nuestra ventana CAMetalLayer da `presentedTime > 0` ≥ 90 % (k1-results/leak-fix-20261212). |
| M21 | Mapas de tasa de rasterización | devuelve nil (igual) | Igual que la referencia | — | — | — |
| M22 | `setPrimitiveRestartEnabled`, `setProvokingVertexMode` (stubs) | sí | Stubs | P2 | nube | **Hecho 15-dic** (1db48e49): restart real; provoking: solo primer vértice (último se registra una vez) |
| M23 | Copia de buffer a imagen multisample: rechazo con nombre | 3.0 | `nvg_texture_blit.c` — verificar que no llega a Vulkan | P3 | nube | No es fallo: nvg_texture_blit.c rechaza con nombre la copia buffer↔multisample antes de Vulkan |
| M24 | Apps compiladas con SDK < 11 (versión "10.16") y dispositivo rechazado sin cerrar la app | 3.0 `nvmtl_osver*` | Sin código — verificar | P2 | nube | No aplica: la referencia falsea la versión del sistema por perfil de app (norma: nada por app) |
| M25 | Apps que cargan muchas clases ObjC (Mensajes) no deben caer por recorrer la lista de clases | 3.4 (#708) | Comprobado: `nvg_name_missing_selectors` solo recorre las clases de nuestra imagen (`objc_copyClassNamesForImage`): no aplica | — | — | — |
| M26 | ANGLE con Metal en todo Chromium/Electron/CEF detectado por el contenido del bundle | Unreleased (14-dic) | 8fe12a5 hace `disableMetalOnNvidia` en todo proceso: equivalente, validar en Brave | P1 | sí | WEBGL. **Equivalente** (8fe12a5, sin lista de apps; Firefox OK en 0648); validar Brave con el lote C4 en la tanda final |
| M27 | Calentamiento de shaders: traducir en segundo plano las bibliotecas nuevas, dos hilos para WS, el hilo principal de WS no espera variantes no empezadas; caché de WS persistente entre reinicios | 2.9/3.0.2/3.2 `nvmtl_pretranslate.h` | Caché S3/pipelines por app; sin pretraducción ni hilos | P1 | nube | Hecho 18-dic (867a94d, validado en GPU): los kernels de cada biblioteca nueva se traducen y compilan en segundo plano (QoS utility, primera variante 32x1x1, a la caché de pipelines; live NVG_PRETRANSLATE=0). Sonda pretrans: 16 pipelines 490 ms en frío frente a 175 ms tras el segundo plano (2,8x); lo que queda es crear el VkPipeline, que hace el driver. Vértice/fragmento siguen por recetas (D1): dependen del estado del pipeline |
| M28 | Subidas de textura asíncronas (`replaceRegion`) fuera de WS; reciclado de texturas; espera por evento (no sondeo 50 µs) | 3.0.1/3.0.6 `nvmtl_tex_upload.h` | Hecho (18-dic, validado en GPU: upasync PASS, 49,6 frente a 105,4 µs por replaceRegion de 256 KiB, 0 Xid) | P2 | nube | `replaceRegion` fuera de WindowServer (≤16 MiB) ya no espera: copia a una de 4 ranuras de staging y se envía en la cola de texturas; los command buffers y getBytes posteriores van detrás (misma cola física). WS sigue esperando, como la referencia. Apagar: live NVG_TEX_UPLOAD_ASYNC=0. Los SYNC-HAZARD del intento previo eran falsos: la capa 1.3.275 no ve esperas de host en timeline (con 1.4.321, 0; CI usa tools/ci/vvl_reciente.sh). VUID-04611 = fallo de la capa (lista mutable por número de binding). Sonda GPU: tools/tanda/sondas/upasync.m (tanda 50).
| M29 | Buffer Shared escrito por GPU: copia de trabajo en VRAM | `nvmtl_shared_wc.h` (186x) | Toda la VRAM es host-visible (tipo 4): verificar dónde vive un Shared | P2 | sí | Verificado: Shared = memoria de sistema cacheada (nvg_device.c type_shared); copia de trabajo en VRAM pendiente (optimización) |
| M30 | Liberar una textura solo cuando ningún CB en vuelo la usa (grace) | 3.0 | Pins por CB (#185) — verificar en liberación | P2 | nube | **No es fallo** (revisado 18-dic): `nvg_texture_destroy` → `unref` difiere `release_now` con `nvg_dev_defer_fn` hasta que la GPU termina lo enviado (sin memoria: `DeviceWaitIdle`), y los encoders fijan la textura en su CB (`nvg_tex_pin`) |
| M31 | Paso a GPU de "hilos que esperan > 1 ms duermen en la finalización" | 3.0 | Sin medir | P3 | sí | — **Hecho 19-dic (GPU, reinicio13)**: con command buffers de 7 ms, waitUntilCompleted gasta un 6,2 % de CPU y addCompletedHandler un 6,6 %: el hilo duerme (tools/medicion/bench_eventos, k1-results/m31-e1-20261219-1722) |
| M32 | Límite de FPS por app, profundidad de cola (baja latencia), perfiles por app genéricos, tamaño máximo de caché de shaders | 2.9 `nvmtl_fps_limit.h`, `NVMTL_GSUB_INFLIGHT`, `NVMTL_SPVCACHE_MAX_MB` | Sin código | P3 | nube | Límite de FPS hecho 18-dic: NVG_FPS_LIMIT en env.txt ("60" o "App=60,*=0"; WindowServer y sistema exentos), espera en presentDrawable (metal/core/nvg_fps_limit.h, test 15/0; sonda fpslimit). Cola/perfiles/caché: el driver decide |
| M33 | Game Mode (prioridad GPU del juego en primer plano) | 2.9 `nvmtl_game_priority.h` (opt-in) | Hecho (18-dic): con NVG_GAME_GPU_PRIORITY=1 un juego (Info.plist: LSSupportsGameMode o categoría de juegos) pide al driver una cola de prioridad alta con VK_KHR_global_priority; el driver decide qué significa en la GPU. =all sube cualquier proceso salvo WindowServer. Si el driver responde NOT_PERMITTED, el dispositivo se crea sin ella. `metal/core/nvg_game_priority.h`, test_game_priority 12/0; test_device con =all limpio en lavapipe. No bajamos a los procesos de fondo (la referencia lo hace en su propia capa RM). | P3 | sí | **Validado 19-dic en GPU** (tools/tanda/sondas/gameprio.m, k1-results/gameprio-20261219-1736): el driver 620.70.06 ofrece en todas las familias solo MEDIUM y responde VK_ERROR_NOT_PERMITTED a HIGH/REALTIME en un proceso sin privilegio, como en Linux sin CAP_SYS_NICE; NVGMetal crea entonces la cola normal y lo dice en una línea (bf99796). Dar el privilegio sería falsearlo: lo decide el driver. |
| M34 | Metal 4 (cola, CB, encoders, compilador, counter heaps) | completo | Solo allocator y argument table; **no aplica en Sequoia** | P3 | — | PENDIENTES 3.2 |
| M35 | MetalFX: espacial aborta (`computeFunction must not be nil`), temporal y DLSS | DLSS por defecto en Blackwell | Pausa (Isaac) pero el aborto de MetalFX espacial tumba apps | P1 | sí | C8. **Espacial hecho 15-dic** (8e292c5c): `newLibraryWithURL:` con URL sin esquema y `newComputePipelineStateWithDescriptor:error:`; sonda mfxrun PASS en GPU (dif. máx. 0,0099 frente a bilineal). Temporal y DLSS siguen en pausa |
| M36 | Ray tracing en GPU, funciones de intersección, estructuras en heap/argument buffers | parcial | Pausa (Isaac) | P3 | sí | Repaso 15-dic: los rayos fallan en GPU; siguiente paso pb51 --rq con NVGMETAL_RAYTRACING=1 |
| M37 | Familias/claims pendientes: ARGBUF Tier2, SAMPLES_2/8, barycentrics, ROG, `recommendedMaxWorkingSetSize` | YES | pending | P1 | sí | C3 15-dic: BARYCENTRICS on (este commit, ronda 12); ROG, SAMPLE_POSITIONS, DYNAMIC_LIBRARIES, VERTEX_AMPLIFICATION y FUNCTION_POINTERS pasan a on con su ronda de GPU; repaso 15-dic: revisar todas las familias de supportsFamily que la referencia da como YES **19-dic**: SAMPLES_2, SAMPLES_8, VERTEX_AMPLIFICATION, SAMPLE_POSITIONS y DYNAMIC_LIBRARIES pasan a on con las pruebas de píxeles de final42 (k1-results/final42-20261219-001303). ARGBUF_TIER2 y FAMILY_METAL3 también on con MetalTest en GPU (argument_buffer_texture_sampler y mesh_shader PASS, k1-results/m37-20261219-154831; Metal3 solo donde el dispositivo tiene mesh+task, o sea, no en WindowServer). Quedan FUNCTION_POINTERS_RENDER (MetalTest no tiene prueba de tabla en render) e ICB_GPU (fase 2 sin implementar). |
| M38 | Selectores CoreImage SPI de iconservicesagent; MPS con textura nil (mediaanalysisd) | 1.14 (doble liberación en mediaanalysisd) | Red SPI-STUB registra, sin responder | P1 | sí | PENDIENTES 3.2 **Sin fallo en uso real 19-dic**: 24 h de log (arranque 18-dic 21:40): iconservicesagent 0 líneas de rechazo o stub, mediaanalysisd solo 6 líneas de "pipeline recipes" sin rechazos. |
| M39 | Fallos visuales abiertos del 14-dic: parpadeo global (C1), app de Claude en blanco (C2), texturas sobre buffer con pitch no alineado (C9) | — | Arreglos sin confirmar | P0 | sí | C1, C2, C9. C1: 450aed5 + NVGA 0.6.40 instalados (0652) y Angry Birds **sigue parpadeando** (Isaac, 22:33Z); 15-dic: `NVG_P3_GEN=0` en env.txt con cierre de sesión no tuvo efecto comprobable (cerrar sesión no aplica cambios; solo el reinicio). Por eso los dos interruptores pasan a **en vivo** (metal/core/nvg_live.h): en la tanda final, `tools/tanda_final.sh parpadeo a|b|ab|off` los cambia en menos de 1 s sin cerrar sesión, WindowServer incluido. Sospechosos por fecha (el parpadeo no estaba en la tanda 0638 y volvió en 0648/0650): a = generación P3 (f4aa6f7, ed042b9, 450aed5); b = señales tras P3 (8fa2dea, abbf357). **15-dic 05:06Z RESUELTO (Isaac lo ve bien)**: el negro del vídeo de Angry Birds era otra cosa. Dos texturas del mismo plano IOSurface en el mismo proceso (la conversión de VT escribe y Unity lee por CVMetalTextureCache) son dos VkImage que el tracker no relaciona. e9c2899 pone una barrera global antes de un command buffer que usa un plano con una escritura propia en vuelo (NVG_ALIAS_BARRIER=0 en vivo la quita). Probado en la app sin reiniciar (bundle nvgmetal-alias e471534c). En WindowServer, el parpadeo global puede tener la misma causa: entra en la próxima tanda. **17-dic CONFIRMADO por Isaac**: con reinicio3-usb/final14 (B2, NVGA 0.6.44) el vídeo de Apple Arcade de Angry Birds ya no parpadea. C2: 5077b9a + `NVG_CRASH_LOG=1`. **17-dic RESUELTO**: en K1 reinicio2-usb la app de Claude se ve completa (captura Shift+Cmd+3 de Isaac), proceso GPU sin caídas (k1-results/c2-20261217). C9: 8f3cd55, 0 rechazos S3 y WS por la ruta de copia (s3-refused-1733) |
| M40 | Mesh sigue opt-in (`NVG_MESH=1`): la referencia lo da por defecto | sí | Mesh con recursos, indirecto e ICB validados en GPU con `NVG_MESH=1` | P1 | sí | **Hecho 19-dic**: object pasó en GPU (M11), mesh por defecto en las apps como la teselación (`NVG_MESH=0` apaga; WindowServer sigue sin él). Recuperación tras Xid (B5) también por defecto en las apps (`NVG_RECOVER=0` apaga) |
| M41 | Paginador propio de VRAM (`nvg_pager.h`) frente a la paginación del driver de NVIDIA (`NVG_PAGEABLE`) | n/a | Paginación del driver por defecto en apps (14-dic); paginador propio sigue en el código | P2 | K1 | Repaso 15-dic: retirarlo si un K1 de uso largo con el pageable de NVIDIA no da fallos (ADAPTADORES.md) |
| M42 | El interlock de fragmento de NVIDIA (VK_EXT_fragment_shader_interlock, pixel ordered) no serializa en nuestra pila | n/a (la referencia responde NO a areRasterOrderGroupsSupported) | Ronda 25 (fsi_baseline, Vulkan desde SPIR-V sin NVGMetal): con interlock 3584-4096 de 4096 píxeles pierden incrementos (8 instancias), sin él todos | P2 | K1 | Hipótesis (15-dic): la sonda, no el driver. img_fsi/buf_fsi no llevan `coherent`, y los fallos son múltiplos exactos de 256 (baldosas de 16x16 enteras bien): el store se queda en un L1 no coherente y el fragmento siguiente, en otro SM, lee el valor viejo. Variantes img_fsic/buf_fsic (con `coherent`) añadidas; FSI PASS solo cuenta esas. **En curso: hilo «Superar el Metal de la referencia» (19-dic).** Si pasan en K1 (`fsi-run.sh`), M42 se cierra y S6 debe emitir accesos coherentes (.relaxed.gpu/volatile) dentro del grupo ROG. ROG sigue sin anunciar |

## AIR → NVVM (shaders)

Familias de intrínsecos que el traductor de la referencia maneja y `air2nvvm.cpp` no nombra (comprobado con `grep`).
Cada una rechaza el pipeline entero.

| ID | Qué falta | Quién lo usa | Prio | K1 | Estado |
|---|---|---|---|---|---|
| S1 | `air.calculate_clamped_lod_texture_*` / `calculate_unclamped_lod_*` | Juegos (selección de mip manual), CoreImage | P1 | nube | Hecho 3831407a (TMML, igual que el oráculo) |
| S2 | Interpolación por función (`interpolant<T>`: `air.interpolate_center/centroid/sample/offset_*`) | Juegos, WoW (centro → lectura simple, 3.2) | P1 | nube | Hecho 3831407a (IPA center/centroid/offset/sample) |
| S3 | `air.stencil` (stencil export) y su caída a ruta sin export si no se puede | Juegos (#193) | P1 | nube | Hecho ebfa0173 (sin export en NVIDIA: pases por bit como la referencia; exacto con Always+Replace sin blending); GPU OK ronda 13, 0/4096 |
| S4 | `air.simdgroup_matrix_8x8_*` (load/store/mul-acc/init) sobre cooperative matrix | MPS, Core ML, llama.cpp-Metal | P1 | nube | Hecho 68faf8fa/ccbd556f (matriz entera por hilo; correcto, lento); GPU OK ronda 14, 0/64 |
| S5 | Atómicos de textura (`air.atomic_fetch_*_texture_*`) y `air.fence_texture` | Metal 3.1, juegos modernos | P1 | nube | Hecho 3831407a (SUATOM, fence → membar) |
| S6 | `air.raster_order_group` (fragment shader interlock) | ROG; `AIR2NVVM-PORCENTAJE.md` lo da por traducido y no aparece en el código: **corregir el documento** | P2 | nube | Traducido b70a22b1 (begin/end.psi, fsiMode como NVIDIA); estado medido con oráculo ofsi (+0x018=1) y admitido 15afd80b; ronda 15 pedía el opcode 0x985 (ST [R+UR]), añadido c928edb9; GPU pendiente (ronda 16) Ronda 16: en GPU el ticket es ATOMG [R+UR] 0x9a8, contado como store; 97878bf8 (GPU pendiente). Rondas 23-25: NVuc y estado S3 iguales a los del driver; el propio driver tampoco serializa (M42), así que ROG queda sin anunciar como en la referencia. |
| S7 | `air.barycentric_coord` en fragment | barycentrics (claim pending) | P2 | nube | Hecho c913c308 (igual que NVIDIA en CPU); GPU OK ronda 12, 0/4096 |
| S8 | `air.get_sample_position` | MSAA personalizado | P3 | nube | Hecho 3831407a |
| S9 | Atómicos threadgroup float/64 bits y `atomic.global.add.f32`/`max.u.i64` | Compute moderno | P2 | nube | Hecho 3831407a (REDG F32 / MAX.64) |
| S10 | Arreglos de traductor de la referencia a comprobar con nuestro corpus: valor guardado en una estructura local y leído en un helper (kernels RT de VFX: imagen de usuario del bloqueo de pantalla, 3.1), lecturas anchas no alineadas partidas (3.1), operando extra de atómicos AIR 2.9, tablas de samplers de ámbito de programa, samplers elegidos por condición/índice, arrays de samplers, textura en un campo de objeto local, texturas pasadas por entero de 64 bits (WebGPU), lectura LLVM de bibliotecas de una en una (Photoshop) | Lista de 2.9–3.2 | P1 | nube | Pendiente audit3 no compilaba (tabla de samplers fuera de constant): 97878bf8. CPU: los 5 kernels de audit3 llegan a NVuc (tabla de samplers constant, sampler elegido por select, array<sampler, n> indexado, cmpxchg i32 de Metal 3.2 = valor leído): este commit. **Hecho** (19-dic): tools/tanda/sondas/s10val.m compara en GPU los 7 kernels de audit3 con la CPU (struct, lecturas anchas a 4 B no alineadas a 16, atómicos, tabla y array de samplers, textura en campo, textura por gpuResourceID): 7/7 PASS (k1-results/s10val-20261219-1734, ba213c90). Una lectura a +1 B no es Metal válido (Apple la marca align 4). air2nvvm lee el módulo entero, así que la lectura de una en una de Photoshop no aplica |
| S11 | Imageblocks/tile (`air.imageblock*`, `get_imageblock_*`) | Juegos iOS portados | P3 | nube | Pendiente |

## Vídeo (VideoToolbox)

| ID | Qué falta | Referencia | Nuestro estado | Prio | K1 | Ya en |
|---|---|---|---|---|---|---|
| V1 | **Codificadores** H.264/HEVC (y AV1) registrados en VideoToolbox (`VTRegisterVideoEncoderWithInfo`) | 2.9, NVENC | `nvg_venc.c` existe (host), nunca registrado | P1 | sí | **Hecho 15-dic** (9b80d246, dcc9a02a): vtplugin/NVGVideoEncoder.c sobre nvg_venc, registrado desde NVGMetal (no en VTDecoderXPCService); nvg_vtenc.c (parámetros, AVCC/HVCC, av1C igual que el muxer MP4 de FFmpeg). K1 (gpu/vtenc.m): H.264 720p 106 fps 51,7 dB, HEVC 55,4 dB, AV1 48,5 dB, HEVC 10 bits, VBR 4 Mbit/s y 1080p PASS (k1-results/vtenc-2038) |
| V2 | Respuestas de `MaxDecoderPixelRate` / `MaxEncoderPixelRate` (Screen Sharing alto rendimiento) y `EnableLowLatencyRateControl` | 2.9 | Sin código | P2 | nube | **Hecho 15-dic** (9b80d246): MaxDecoderPixelRate 3840x2160x60 y MaxEncoderPixelRate 1920x1080x60 (NVGVIDEO_MAX_*_PIXEL_RATE), EnableLowLatencyRateControl en la lista de selección del codificador. Leído por VT en K1; Screen Sharing sin probar |
| V3 | Fotograma clave sin la marca "not sync" (escritorio remoto) | 3.2 (#388) | Sin código (va con V1) | P2 | nube | **Hecho 15-dic** (9b80d246): NotSync=false en el clave y true + DependsOnOthers en el resto; K1: 0 claves con NotSync |
| V4 | Decodificación en VTDecoderXPCService (Safari, Chromium con sandbox, QuickTime delegado) | sí | T12 listo sin probar en GPU | P1 | sí | **Hecho 14-dic** (133f6b2): constructor de NVGMTLVideo.m registra en VTDecoderXPCService (nvgvtxpc=0 lo apaga); K1: registro visto en el log del servicio (vmmap confirma el bundle). Safari/Chromium con sandbox sin medir |
| V5 | Decodificación en GPU de H.264/HEVC/AV1/VP9 de NVGVideo | sí | Solo host + Angry Birds en proceso | P1 | sí | **Hecho 12-dic** (#231 247e3d0, #247, #250 609f4aa): 24/24 clips bit-exactos en la RTX 5050 y 30/30 vía VT (H.264/HEVC/AV1/VP9); 561ab64 arregla el gris del primer GOP de QuickTime (0 % gris en K1) |
| V6 | Retener 8 imágenes emitidas en procesos de Firefox; descriptores en el sandbox de Firefox | 3.0.5 (#487) | Sin código | P2 | sí | **Hecho 15-dic** (6e40b477): NVGVIDEO_HOLD=0..16, 8 por defecto en plugin-container. Descriptores: no aplica (nuestro runtime no abre /dev/null). Sin probar en Firefox |
| V7 | Salida IOSurface sin copia (plano 1 de nv12) | sí | Arreglado 0.6.31 sin K1 | P2 | sí | **Hecho 12-dic** (#238, NVGA 0.6.31): arranque 12-dic 20:17Z, plano perdido 0/10 en 4 tamaños, NVGVideoDecode=Yes |
| V8 | Fuzzing de parsers HEVC/H.264/AV1 (flujos hostiles) | 2.9 | Sin fuzzing | P2 | nube | **Hecho 15-dic** (6e40b477): metal/video/fuzz_parsers.c en test_video.sh con ASan/UBSan; halló y arregló sub_layers=7 en VPS/SPS de HEVC (100k x 6 semillas PASS) |
| V9 | IOSurface protegida (vídeo DRM) publicada en GPU | 3.0.5 | Sin código | P3 | sí | **Hecho 15-dic** (6e40b477): sin mapeo de CPU (IOSurfaceGetBaseAddress NULL) va por su VRAM, con el rango comprobado por la concesión de NVGA; por la ruta de CPU el registro la nombra como protegida (test_present). Sin vídeo DRM real que probar |

## OpenGL, WebGL y Vulkan para apps

| ID | Qué falta | Referencia | Nuestro estado | Prio | K1 | Ya en |
|---|---|---|---|---|---|---|
| G1 | GL propietario en todo el sistema (contextos de frameworks, CGLTexImageIOSurface2D, Firefox) | Zink + GL sobre Metal | **Validado en GPU 18-dic** (final24): contextos sin ventana de la app (2ac9980), CGLTexImageIOSurface2D reenlazado (2ac9980), extensiones APPLE (3454e20, 1019d019). Ajedrez sin caídas (1230739, 6 NV_MEMORY_MAPPER por contexto) y Firefox: proceso GPU estable con solo las extensiones cuyas funciones exporta OpenGL.framework (222bf2f) y WebGL 1/2 «4.1.0 NVIDIA 620.70.06» con API de EGL por hilo (ec93517c). 60-gl 6/6 PASS. Los contextos de frameworks del sistema siguen con Apple a propósito | P0 | sí | C13 |
| G2 | GL: Retina, 59 entradas sin servir, MSAA, coste del present (3,4 ms) | — | **Validado en GPU 17-dic** salvo Retina 2x: MSAA del framebuffer 0 PASS (a3b79c8; sonda msaa, 4 muestras, core y compatibility; c0ee2f75); entradas servidas 3454e20 + 1019d019 (ATI stencil, BindBufferOffset, EXT_debug_marker sobre KHR_debug), quedan 25 sin equivalente NVIDIA; tamaño de respaldo exacto probado a escala 1 (sonda retina; la pantalla no tiene modo HiDPI) | P1 | sí | gl-apps |
| G3 | GL de Apple sobre NVGMetal (respaldo): flush sin salto de hilo, CB baratos, esperas por evento, reciclado de texturas, caché de binds | 3.0.6 | **Medido en GPU 18-dic** (final27, tools/tanda/61-gl-respaldo.sh, k1-results/g3-20261217-212152): el GL de Apple («2.1 Metal - 89.4») dibuja bien en las 6 configuraciones, 1,525 ms/cuadro frente a 0,769 de NVIDIA; casi todo es glFinish (580 µs frente a 10). Los interruptores de d6b8559 no cambian el cuadro (<1 %, ruido): solo NVG_GL_FAST_FLUSH baja glFlush de 69 a 37 µs. Lo que queda está en la espera de glFinish | P2 | sí | — |
| G4 | WebGL en Brave (VSBM) | ANGLE Metal | **Validado en GPU 18-dic** (reinicio8 + final33, research/webgl/vsbm/cdp_check.py, k1-results/g4-20261218-013731): WebGL 1 y 2 «ANGLE (NVIDIA, ANGLE Metal Renderer: NVIDIA GeForce RTX 5050)», VSBM dibuja el Mandelbulb en color a ~35 cuadros/s (173 en 5 s), 58 % de píxeles no negros en la captura, sin informes de caída. Causas arregladas: `--fc` por etapa, 9107a6c (base_instance), 5325154+8b76fb9d (get_num_samples), efd7abbf (0xe19) | P1 | sí | C4 |
| G5 | **Vulkan para apps de terceros**: manifiesto ICD instalable + `VK_EXT_metal_surface` (presentación en `CAMetalLayer`) | 2.9 `vulkan-for-apps.sh` | Sin manifiesto ni `metal_surface` | P1 | nube+sí | Código hecho (native/wsi/nvg_vkapps.m, tools/vulkan-apps.sh; copia por CPU como la referencia, solo FIFO); **GPU 16-dic**: vkapps_probe 10/10 (6 y 60 cuadros, color exacto en la capa, 0 Xid) tras 864f369b (la tabla de envoltorios no llevaba el prefijo vk); 17-dic: loader de Khronos 1.4.370 + vulkaninfo (RTX 5050, NVIDIA_PROPRIETARY 620.70.06) y vkcube (WSI metal, 300–2000 cuadros ~100 fps, rc=0, 0 Xid) sobre libnvg_vkapps; **18-dic imagen confirmada** (e4ef5a1f, tools/vkapps_cube.sh, k1-results/g5-20261218-014351): los cuadros 120 y 150 que recibe la capa muestran el cubo texturizado con el logo y girando (814 colores, 19,8 % de píxeles cambian), rc=0; **G5b 18-dic, VALIDADO en GPU 07:47Z** (Minecraft 26.4.1 con «NVIDIA 620.70.06», terreno visible; tras 570830d, VA tipada DEPTH al RM): apps que traen su propio MoltenVK (LWJGL/Minecraft, SDL, ports) → native/wsi/nvg_vkredirect.c (DYLD_INSERT_LIBRARIES por LaunchAgent, intercepta dlopen de libMoltenVK/MoltenVK.framework y entrega el loader de Khronos con solo nuestro ICD; OFF/EXCLUDE), tools/build_vkloader.sh, tools/vulkan-apps.sh lo instala todo; la referencia solo registra el manifiesto |
| G6 | Safari WebGL/WebGPU | software (igual) | Descartado (sandbox/SSV) | — | — | WEBGL |

## Audio HDMI/DP

| ID | Qué falta | Referencia | Nuestro estado | Prio | K1 |
|---|---|---|---|---|---|
| U1 | Sonido real por HDMI/DP (pin HDA ↔ conector, ELD) | Apple HDA en 15 + mapa de pines | Núcleo y publicación hechos, nunca oído | P1 | sí · pendiente K1 (audio HDMI) |
| U2 | Un monitor externo sin ELD: tomar el pin que informa pantalla | 3.3 | Sin código | P2 | sí · pendiente K1 |
| U3 | Volumen y silencio de audio de pantalla | `nmhdavol=1` | Sin código | P3 | sí · pendiente K1 |

## Energía, herramientas y estabilidad

| ID | Qué falta | Referencia | Nuestro estado | Prio | K1 |
|---|---|---|---|---|---|
| E1 | Boost por ráfagas de trabajo (no toda la vida de la app) | 2.9/3.0.1 | DVFS ok; boost bajo carga sin medir | P2 | sí · pendiente: medir en K1 **Medido 19-dic (reinicio13, k1-results/m31-e1-20261219-1722)**: en reposo P8 (~280 MHz, 12 W); con una ráfaga sube a P0 en ≤1 s (2940 MHz, 56 W); al acabar baja a P5 en 2 s y a P8 en 8 s. El boost lo decide el RM de NVIDIA por ráfagas, como en la referencia |
| E2 | Lector tipo `nvidia-smi` (potencia, relojes, temperatura, pstate, ventilador) sobre `libnvg_nvml` | `nvmtl-smi` | NVML propio sin herramienta | P3 | nube · 4667b506 (tools/nvg-smi) · **Hecho 19-dic**: `tools/medicion/nvg_gpu.c` (NVML de NVIDIA: potencia/límite, relojes, P-state, ventilador, PCIe, VRAM/BAR1, procesos; k1-results/medicion-20261219, también k1-results/e2-nvgsmi, 0 Xid); `tools/nvg-smi` lo llama |
| E3 | Guardia de arranque: apagar el driver tras un arranque fallido (contador persistente) | 2.9 | K1 desde USB lo sustituye | P3 | — |
| E4 | Lecturas de utilización lentas pausan el muestreo (apagado colgado) | 3.0 | Hecho (11-dic) | — | — |

---

## Rechazos en ejecución (K1 15-dic, todos los procesos)

Fuente: `k1-results/rechazos-1215/` (log unificado de un arranque entero, 662 mensajes distintos) y `k1-results/tanda-20261215-005607/`.
Solo se cuentan los nuestros; los de Apple (AutoAsset, widgets, powerd) no aplican.

| ID | Rechazo | Cuántos | Causa | Estado |
|---|---|---|---|---|
| X1 | `NVG_VM_MMAP_REFUSED` flags=0x62 (MAP_32BIT) 0xdbf00 RW y 0x2000 RWX | 2 por proceso | El filtro general tiraba el bit 0x40, incluso en la rama JIT; y en Darwin los 4 GB bajos son `__PAGEZERO` | **Hecho** 0dd2f1c: ENOMEM como Linux, que es lo que hace el llamador cuando no le cabe. En GPU (sonda de cómputo 0651b): 0 MMAP_REFUSED |
| X2 | `NVG_VM_MMAP_REFUSED` flags=0x32 (MAP_FIXED PROT_NONE) | 20 en CUDA | libcuda vuelve a reservar un rango que ya es suyo; además, con MAP_ANON el fd 0 se rechazaba | **Hecho** 0dd2f1c: se acepta MAP_FIXED anónimo dentro de rangos del propio guest y se ignora el fd con MAP_ANON |
| X3 | Textura A8 sobre búfer: «rows of 128 bytes, not 64» / «memory does not fit», sin ruta de copia | 343 en WindowServer (texto) | Ninguna ruta de present daba VkFormat a A8 | **Hecho** b5aabcc: A8 = R8 en P1, P2, P3 y vista de búfer. test_present 432/0. Falta verlo en pantalla |
| X4 | ioctl 0xc0384627 (NVOS02) de clase 0x3e (NV01_MEMORY_SYSTEM), flags 0x2010/0x1010, 4 KiB, con map_fd | 4–6 por proceso Metal | Solo se admitían las clases 0x3f/0x40 | **Hecho** (CPU, falta GPU): como el shim del propio RM (`_rmAllocMemorySystem`): NVOS02 nativo con MAPPING=NO_MAP y sin fd (la conversión de flags la hace NVIDIA) + NVOS33 del mismo objeto en el map_fd por la ruta de mapeo persistente; pMemory = desplazamiento de mmap. `nvg_vfd_alloc_system_memory`, fixture RM_WORKER_SYSTEM_MEMORY |
| X5 | CONTROL 0x20810107 BINAPI (2 B) | 1 por proceso | Control privado conocido (STAGE-144) | **Hecho** (CPU): NV2081 de menos de 4 B al RM sobre el BINAPI traducido (`worker_binapi_query`) |
| X6 | CONTROL 0x1f0 SYSTEM_GET_FEATURES, 0x13a P2P_CAPS_MATRIX, 0x2080019f SKYLINE, 0x208001a3 FABRIC_PROBE, 0x2080182b C2C_INFO, 0x20810108 | 1 cada uno, en CUDA | No están en la lista de solo salida | Hilo CUDA: candidatos para el 801 de cuDevicePrimaryCtxRetain |
| X7 | CONTROL 0x2080110b FIFO_DISABLE_CHANNELS | 2 por dispositivo | Lleva handles dentro que hay que traducir | **Hecho** (CPU, local tras final2): pares (cliente, canal) propios traducidos a RM, `worker_fifo_disable` |
| X8 | AGDC 0x711 (6508 B) y 0x2001 (4 B) | 15 + 2 en el kernel | 0x711 tipo 2 (gamma) respondido en NVGA 0.6.46; el resto de tipos y 0x2001 siguen sin respuesta | Hilo paridad |
| X9 | `loginwindow`: «refusing to host the vendor closure as root» | 1 | Isaac 17-dic (B6): root solo para procesos de plataforma de Apple (CS_PLATFORM_BINARY + CS_VALID, ejecutable en /System o /usr del volumen sellado; native/nvg_root.h) en cargador, backend RM y RMT | Hecho en código; GPU pendiente (loginwindow tras el reinicio) |

## No aplica (con motivo)

- Kits de macOS 10.7–14, Kepler/Maxwell/Pascal/Volta, AMD (GCN, RDNA, APUs), Intel (HD/Xe/Rocket Lake), portátiles
  híbridos, retroiluminación eDP/teclado, RTD3, TGP/NVPCF/GPS: otro hardware.
- Metal 4 y todo `MTL4*`: solo macOS 26; el Mac está en Sequoia 15.8.3 (se retoma si pasa a Tahoe).
- Zink/NVK/NAK (present-ahead, ZCULL, NAK_STATS, subdata staging, memoria de comandos sin caché de GPU, `map_memory_placed`):
  contratos de NVK; nuestro Vulkan y GL son los propietarios de NVIDIA, que ya resuelven esto.
- `fence_table`/`evwait` del kext de la referencia: contrato con NVK; equivalentes propios (holds/eventos de NVGA).
- Instalador, 1401, NMTrust/AMFIAnchor, firma, IA local (llama.cpp/CUDA sobre NVK), traductor ARM, ipa2mac, Continuity.
- CUDA: la referencia no lo ofrece sobre RM propio; el nuestro funciona en la GPU desde el 18-dic (CUDA y OptiX, `k1-results/ox9`).

## Errores encontrados en nuestros documentos

- `AIR2NVVM-PORCENTAJE.md` da "Raster order groups" como traducido (1/1); `air2nvvm.cpp` no contiene `raster_order_group`.
- `PARIDAD-REFERENCIA.md` y `TANDA-FUNCIONAL.md` comparan con 3.0.20; la referencia vigente es 3.4.1+ (este documento).
- `PENDIENTES.md` §1: "DDC/I2C no lo expone la KAPI de NVKMS"; la referencia lo hace por el RM (`nvrm_ddc.cpp`).
- `PARIDAD-PORCENTAJE.md` cuenta NVG-MTL al 92 % de código; con M1–M20 y S1–S11 abiertos la cifra real es menor
  (recalcular `tools/paridad_pct.py` añadiendo estas filas).

## Cómo seguir

Orden propuesto (todo en `claude/nvga-24H241`, sin ramas sueltas): **M1 + R2**, **M2–M4, M16** (nube, rápidos),
**S1–S5 + S10** (nube con el compilador NVIDIA), **M5, M7, M11, M27**, **V1–V3**, **F1–F4**, **G5**; lo marcado K1 se junta
en la siguiente tanda con `tools/k1_todo.sh`. Al cerrar una fila, marcarla aquí con el commit.


## Rechazos estáticos de libnvg_abi frente al RM (15-dic, hilo «Quitar rechazos de libnvg_abi frente al RM»)

89 sitios `NVG*_REFUSED`. El kext no filtra nada (solo tamaños de escape): todas las listas blancas están en native/. A = el RM real lo acepta y aquí se rechaza por perfil; B = validación real (handles ajenos, punteros, seguridad); C = diagnóstico o no RM.

| Fila | Sitio | Rechazo | Estado |
|---|---|---|---|
| R1 | vfd.c `fb_index_allowed` | FB_INFO_V2 fuera de lista corta | **Hecho**: cota `<=0x44` (FB_INFO_INDEX_MAX del RM) |
| R2 | vfd.c subdevice_query `default` / guest_entry NVG_CONTROL_REFUSED | controles fuera de lista | **Hecho** (CPU): `generic_control` al RM con el objeto traducido (`handle_native`) y copia acotada; fuera OS_UNIX 0x3d (fds) y 0x2080220a (watchdog duro) |
| R3 | NVG_ALLOC64_REFUSED (`nvg_vfd_root_alloc`) | clases fuera de lista | **Hecho** (CPU): `nvg_vfd_generic_alloc` con padre traducido, tabla `generic[]` y poda tras cada free; fuera raíces, eventos y memoria |
| R4 | NVG_TSG/CHANNEL/CTXSHARE/CUDA_RESERVE (vaspace) | hVASpace secundaria (`xva`) | **Hecho** TSG y CTXSHARE (`va_native_for`; la VA no se libera con ellos vivos). CHANNEL y reservas virtuales en VA secundaria **hecho ea52840** (cada reserva guarda su VA; el anillo se busca en la VA del canal). CUDA_RESERVE es perfil CUDA |
| R5 | NVG_CHANNEL_REFUSED flags/engine, NVG_ICD_CHANNEL `unreviewed_parameter` | flags NVOS04 y campos internos | A: pasar flags (el RM tira lo privilegiado), campos internos a 0 | **Se queda** (17-dic): los bits fuera de 0x794000d0 son de privilegio (PRIVILEGED, VPR/CC, USERD fijo, SKIP_SCRUBBER, VGPU, SKIP_CTXBUFFER) y el RM solo los niega a quien no es admin; con loginwindow (root) usando el driver (B6), nuestro filtro es la validación real. Igual los descriptores físicos internos. |
| R6 | NVG_ICD_ENGINE_REFUSED | clase fuera de `worker_engine_slot`, canal sin bind | A | Hecho 18-dic: mapeos de BAR/registros y privilegios los decide el RM propietario (os_is_administrator/os_check_access con el uid, como en Linux); tope duro de páginas fijadas de usuario a 3/4 de la RAM salvo root y WindowServer (uid 88), como la referencia (os_lock_user_pages, conformidad 602/0); IOSurface: NVGA busca la superficie con IOSurfaceRoot::lookupSurface(id, tarea del que llama) (nvga_surf.cpp), así que decide IOSurface.kext si el proceso puede abrirla. Falta compilar XnuNvgRM en el Mac (reinicio) |
| R7 | NVG_MAP_PREPARE_REFUSED | offset≠0, heaps sin `.mapping` | A: offset en `nvg_persistent_map`, `.mapping` a todo heap físico propio | **Hecho** d0d4458: ventana con offset alineado a 4 KiB dentro del heap (NVOS33 offset), heap entero de nuevo tras el unmap. `.mapping` a físicos genéricos ya en R8. |
| R8 | NVG_HEAP_REFUSED / HEAP_EXTRA / HEAP32 | huellas exactas, functions ≠2/3/27 | A: functions 5 y 18 por `heap_query`; campos extra al RM | **Hecho (físicos con handle propio) 1cb9703**; functions 5/18 al RM **102efb9** |
| R9 | NVG_OSDESC_REFUSED `profile` | flags/attr/tamaño | A (lo de `not_mapped`/`facade_mapping` es B) | **Hecho** 3bdc95d: otros flags/attr al RM; siguen fuera VIRTUAL/BEGIN_END/SPARSE/FIXED y descriptores que no son VA (pin de memoria física). |
| R10 | NVG_WORKER_DMA_PROFILE / SPARSE_UNMAP | offset/kind/flags de NVOS46/NVOS47 | A: lista de binds por VA | **Hecho** 3bdc95d: un bind por VA, que puede ser parcial (offset, longitud, DMA_OFFSET_FIXED); el anillo del canal solo en binds enteros. Varios binds por VA no sparse **102efb9** (EBUSY solo si se solapan con uno nuestro). |
| R11 | GRMGR_FS, GPU_ATOMICS, GID_INFO, CONTROL_INFO_LIST, ENCODER_CONTROL, ADDR_SPACE_FLAGS, BUS_INFO `_CLEAR`, ICD_TOKEN(_INDEX), TSG_SCHEDULE, ICD_SEMAPHORE, ZCULL_BIND(95), PREEMPTION_MODE(95), EVENT_NOTIFICATION, MAPPER_OP, VA_SECOND, EXPORT_FD osdesc, PERF_BOOST | entradas que el RM valida | A: copiar el campo al buffer local y dejar decidir al RM | **Hecho GRMGR_FS, GPU_ATOMICS, GID_INFO aa891df; INFO 0x20808159 y NVENC 7b02713; resto 22cecbc** (ADDR_SPACE flags, ENCODER 0x20808163, TOKEN(_INDEX), LG sector, SEMAPHORE notify, TSG_SCHEDULE vacío, SCHEDULE enable>1, FIFO channel list). Se quedan: SCHEDULE de canal sin bind (R6), BUS_INFO `_CLEAR` 0x20–0x23/0x28–0x2b (borra contadores PCIe compartidos) |
| B | REGISTER_PROOF, UVM_VA, UVM_HANDLE, IMPORT_FD, OS_EVENT_*, RM_EVENT_FILE, EVENT_TRIGGER_FIFO (hEvent=0 toca otros clientes), GPU_MMAP_FIXED, VM_MMAP, RM_CLEANUP, GETTID | — | se quedan |
| C | EXTENDED_INDEX y LCE_SHIM (= comprobación del RM), logs de FREE/DMA/OS_EVENT, NVG_E_REFUSED (nvg_ngi), FORK_EXEC/OPTIONAL/UNWIND, NVGA_FBREG_ROLLBACK | — | no aplica |

Orden: R2+R3 (lo que más desbloquea), R4, R7, R8, resto.

## Topes y tablas fijas propias (17-dic, hilo «Rechazar solo lo que rechaza la referencia»)

Norma de Isaac (17-dic 20:50Z): **rechazar solo lo que rechaza la referencia**. La referencia no tiene capa entre el
código de NVIDIA y el RM (sus tablas son las del RM: 32768 clientes, 8192 mapeos en el kext), ni tabla de VRAM en su
acelerador. Barrido: ~220 `#define *_MAX/LIMIT` en kernel/, native/, metal/, gl/; se quitan los que rechazan algo que la
referencia o Linux aceptan; se quedan los límites de especificación (códecs, Metal, ELD), los de Linux (1024 descriptores,
poll > RLIMIT_NOFILE) y los del ABI del RM (NVG_ATTACH_FD_MAX 32, 4096 operaciones de NV00FE).

| Fila | Sitio | Antes | Ahora | Commit |
|---|---|---|---|---|
| T1 | vfd.c canales/eventos/notificadores/semáforos/mappers/TSG/genéricos/VA secundarias por cliente RM | 32/512/64/16/32/8/64/2, lleno = ENOSPC | tabla al primer uso con tope muy por encima del RM (4096–65536), bucles hasta la marca alta | dd52adf |
| T2 | vfd.c subcontextos por TSG, semáforos por canal, motores por canal | 4/16/16 | 64 (VEIDs del RM)/64/32 | dd52adf |
| T3 | vfd.c objetos, descriptores, clientes por descriptor | 8192/128/8 | 131072/65536/64, marca alta | dd52adf |
| T4 | vfd.c FIFO_GET_CHANNELLIST | count ≤ 32, si no 95 | sin tope; count 0 o listas nulas = INVALID_ARGUMENT como el RM | dd52adf |
| T5 | vfd.c registros UVM, mapeos retirados | 64/1024 | 65536, marca alta | dd52adf |
| T6 | native mapeos VM, mutex/cond/rwlock, semáforos | 4096 | 65536 (vm.max_map_count), marca alta | 9e5dcd9 |
| T7 | native eventfd, sockets, iovec, fds por mensaje, iconv | 64/64/64/16/128 | 1024/1024/1024 (UIO_MAXIOV)/253 (SCM_MAX_FD)/4096 | 9e5dcd9 |
| T8 | NVGMetal variantes de pipeline (kernel 16, render 12, tamaños de malla 12) | VK_ERROR_TOO_MANY_OBJECTS | crecen | 657cc3e |
| T9 | NVGMetal pools de consultas RT | 8 → falla el command buffer | crecen | 657cc3e |
| T10 | NVGGL contextos, texturas IOSurface | 64 REFUSED / 256 kCGLBadAlloc | 4096/65536, marca alta | 657cc3e |
| T11 | XnuNvgRM clientes seguidos por conexión | 32 (E2BIG en client_owner) | 1024, lista del aviso de cierre en el heap | e59dd72 (reinicio) |
| T12 | XnuNvgRM mapeo de memoria de sistema dispersa | 16 MiB (ERANGE) | 4 GiB, lista a la medida | e59dd72 (reinicio) |
| T13 | NVGA tabla de VRAM, semáforos | 1024/256 (INSUFFICIENT_RESOURCES) | 8192/2048, marca alta | e59dd72 (reinicio) |
| T14 | NVGA holds y grants por plano | 8/8 (LIMIT → command buffer rechazado) | 32/16 | e59dd72 (reinicio) |
| T15 | NVGDisplay framebuffers mapeados | 16 | 64 | e59dd72 (reinicio) |
| T16 | libnvg_abi sparse binds (Cmd+Tab Angry Birds) | 256 | tabla dinámica | cc27494 (otro hilo) |
| T17 | NVGA tope de 2 GiB de VRAM | 2 GiB | el RM decide | 4e018a5 (otro hilo) |

Se quedan (igual que la referencia o Linux): R5/R6 privilegio de canal, root solo procesos de Apple (B6), fence holds de
NVGMetal 16 (no rechaza: al desbordar se envían todas las señales), cachés con expulsión (present P1/P3, fc_refusal,
recetas), límites de códec (DPB, SPS/PPS), MAX_BYTES_ARG 4096 y 31 buffers (límites de Metal).
R4, R8, R10 y R11 cerrados (22cecbc, 102efb9, ea52840); validados en GPU con final19 (93c030ec): tanda 52/0/3, compute 63/63, 0 NVG_*_REFUSED (k1-results/final19-20261217-175752).

## Pendientes de las auditorías del 17-dic (kext por kext y rendimiento/arquitectura), cruzado el 19-dic

Pedido de Isaac (19-dic 08:00Z): de las dos auditorías del 17-dic, quedarse con lo que aún se puede tomar. Cruzado con
`claude/nvga-24H241` en `bf50d05` por `grep`, sin GPU. **Descartado por hecho:** mesh y recuperación por defecto
(ee2e803), gamma por pipe (0.6.46–0.6.49), filas de 128 B (0.6.43), NVML y CUDA (ox38), FIFO/IMMEDIATE/MAILBOX (G5),
selectores de macOS 15 (M2–M6), R1–R4 y R6–R11 de libnvg_abi, B2 AMFI, B6 root, M28, M32/M33, opcode desconocido
(9b405ef), pánico UVM. **No nos deja por detrás** (la referencia hace lo mismo): `newSharedEventHandle` nil,
`presentedTime` puesto por CA, ROG sin anunciar, imageblocks explícitos en kernels.

Prio como arriba. **Dónde**: nube = se hace y prueba sin GPU; K1 = necesita la tarjeta.

### Rendimiento (runtime de usuario: la mayor ganancia)

| ID | Qué | Archivo | Prio | Dónde |
|---|---|---|---|---|
| PA1 | Mutex/cond/rwlock de Linux pasan por un candado global `registry` y búsqueda lineal; mutex normal creado como ERRORCHECK. Puntero nativo en los 40 B del objeto Linux, `PTHREAD_MUTEX_NORMAL` | `native/pthread_bridge.c:21,81,93`, `native/sem_bridge.c` | P1 | **Hecho** (mutex/cond/rwlock): tabla hash por dirección con 64 candados por cubo, refs/held atómicos, tipo 0 = NORMAL como glibc; 8 hilos sobre 2000 mutex vivos: 3411 → 83 ns por par lock/unlock en la nube. `sem_bridge.c` también por hash con lista libre (19-dic). Falta medir en GPU |
| PA2 | `vfd.c`: `fprintf` en el camino correcto (173 llamadas) y anillo con `vsnprintf` en cada ioctl. Registrar solo fallos con presupuesto, anillo con interruptor | `native/vfd.c`, `native/nvg_note.h`, `native/guest_entry.c` | P1 | **Hecho** (anillo): sin candado global al escribir, la línea del ioctl guarda sus números y solo se formatea al volcar; `fprintf` formatea una vez. 4 hilos: 328 → 79 ns por nota. Se conservan todas las líneas (diagnóstico intacto). `NVG_MAPPER_SUBMIT_NATIVE` ya se escribe fuera del candado de `vfd.c` |
| PA3 | Compilación de shaders en serie: un mutex por proceso para AIR→NVVM→S3→VkPipeline; `usleep(1000)` tras cada receta calentada; sin guardar el binario final | `metal/frontal/NVGMTLResources.m:24`, `NVGMTLPipelineCache.m:113` | P1 | **Hecho, por defecto en las apps** (final47: tanda 54/1/3, el FAIL era la suposición 2x de la sonda M27, ya 1,5x; WindowServer solo con `NVG_COMPILE_PARALLEL=1`, `=0` apaga): candado de lectura/escritura (la recuperación lo toma sola), el contexto S3 guarda caché de claves y dispositivo bajo su propio mutex y el motivo del rechazo es por hilo; `maximumConcurrentCompilationTaskCount` 2 (todos los núcleos si la app lo pide). air2nvvm con 8 hilos da lo mismo que solo (`test_threads`, en `check_air2nvvm_lib.sh`). El compilador de NVIDIA sigue en serie (su propio candado). Falta: K1 con WindowServer en =1; el `usleep(1000)` del calentamiento se queda (cede el paso a la app); caché del binario final pendiente |
| PA4 | Commit de WS recorre todas las IOSurface ≥5 veces; `wait_foreign_writers` sondea con `nanosleep`. Recorrer solo lo usado (tabla de riesgos) y esperar en GPU o con un selector de NVGA que duerma en el kernel | `metal/core/nvg_present.c:1232-1290,1991` | P1 | K1 primero: medir con `sample` de WS. Revisado el 19-dic: el filtro por superficie es una búsqueda hash en la tabla de riesgos (barata) y las pasadas dependen unas de otras (P2 marca escrito lo que luego retiene `collect`); recorrer solo lo usado pide un mapa rid→superficie mantenido en 6 altas, 4 bajas y el rebind de B5. No se toca sin medir. Prueba en la nube: `metal/core/test_pkg_present.sh` (lavapipe, 462/0) Medido el 19-dic (k1-results/medicion-pa4-20261219, 7d0c488): el commit en sí cuesta poco (`wait_foreign_writers` 0 muestras); el 57 % del hilo principal es la subida síncrona en NVGA de cada IOSurface escrita por CPU (~7,4 MiB y ~5,4 ms cada una, 19-230/s): espera al copy engine 57 %, bcopy a staging 20 %, `be_client_of_task` 14 %, cableado 8 %. Hecho en NVGA 0.6.53: un grant a un cliente que el plano ya comparte con esa misma tarea no vuelve a preguntar el dueño (no comparte nada nuevo). También en 0.6.53, como la referencia (su copy engine lee las páginas de la IOSurface y guarda la importación mientras la superficie conserva sus páginas): el kext cablea el plano y lista sus páginas; el RM las registra como descriptor del SO (NV01_MEMORY_SYSTEM_OS_DESCRIPTOR, tipo OS_SGT_PTR, que solo aceptan los clientes de kernel; NVGRM implementa ahora nv_dma_import_sgt/nv_register_sgt con `struct nvg_sgt`); se mapean en el VA del CE y el page-on/off es una copia del CE sin staging ni bcopy. Se guardan hasta 256 MiB (LRU) y se sueltan al retirar el plano o al cerrar. Si el RM no las acepta, vuelve a staging; `nvgahost=0` lo apaga. Tests: test_nvga_ce 3444/0, conformance de NVGRM 613/0. Pendiente: compilar en el Mac, reiniciar (NVGRM + NVGA) y medir `nvga-copy-stats` page-on-ms. Queda la espera del CE en el hilo de WS (como en la referencia) |
| PA5 | **(en curso: hilo «Completar CUDA al 100 %», bloque PA5+PA6+PC11)** Candado global de `vfd.c` retenido durante IOKit, fds en lineal, 11 tablas por alloc. Candado por fd, índice+generación, hash de handles (va con PA1: una tabla genérica O(1), F1) | `native/vfd.c` | P2 | nube |
| PA6 | **(en curso: hilo «Completar CUDA al 100 %», bloque PA5+PA6+PC11)** Handles del ICD directos al RM (`hObjectNew` = handle invitado, como Linux) y quitar las tablas de traducción | `native/vfd.c` (`handle_native`, `va_native_for`) | P2 | nube + K1 **Parcial 19-dic** (e346af5c): las 18 altas de vfd que corresponden a un objeto del invitado piden ese mismo handle al RM (hObjectNew, como Linux), así que nombre nativo = nombre del invitado. Host 204 PASS; GPU 46-mtl-rechazos 22/0/0 y 50-mtl-sondas 17/0/0, 0 Xid, ningún 0x33 (k1-results/pa6-handles). Falta: quitar las tablas de traducción (`handle_native` pasa a ser la identidad) |
| PA7 | Vídeo síncrono: `WaitForFences` por imagen, copia GPU→staging→CPU fila a fila, `QueueWaitIdle` al cambiar parámetros. Decodificar sobre la IOSurface del CVPixelBuffer, varias imágenes en vuelo | `metal/video/nvg_video.c:419,743` | P2 | nube + K1 |
| PA8 | Variantes de pipeline creadas al dibujar (relleno, depth clamp, posiciones de muestra, topología) con mutex y búsqueda lineal por draw. Usar estado dinámico del driver y guardar la última clave en el encoder | `metal/core/nvg_render.c:567` | P2 | nube (verificar que S3 lo acepta) | **Parcial (hilo Actualizar documentación)**: el encoder recuerda la última variante (clave + generación B5), así que un draw con el mismo estado no toma el mutex ni busca. test_render 9100/0 y 9234/0 (mesh), fetch, icb y tess PASS. Queda libre el estado dinámico del driver (relleno, depth clamp, topología), que necesita verificar S3 en el Mac.
| PA9 | `metal_math` se reparsea en cada shader y el módulo pasa por bitcode | `research/nvvm_graphics/air2nvvm/air2nvvm.cpp` | P2 | **Hecho**: carga perezosa (`getLazyBitcodeModule`), solo se leen las funciones que el enlace necesita. Shader con matemáticas: 3,8 → 3,1 ms por traducción (−20 %), 124 casos idénticos byte a byte al anterior. Parsear una vez por proceso no cabe: cada traducción tiene su propio LLVMContext (PA3) |
| PA10 | `IOSleep(1)` en bucle en kext NVGA; `fam_lock_for` sin uso | `kernel/accel/kext/nvga_present.cpp`, `nvga_layout.cpp`, `nvga_surf.cpp` | P3 | nube (reinicio)  **Hecho en código** (sin compilar en el Mac todavía; va en el próximo reinicio): `ps_setup` duerme en un IOLock creado una sola vez en vez de girar con `IOSleep(1)`, y se borran `fam_lock_for` y `family_lock_for`, que no se usaban. Se quedan dos esperas a propósito: la de `layout_allows` (una vez al arrancar, acotada a 5 s, es la salida si el primero se atasca) y la de `po_pause` (pausa entre trozos del page-off). Los tests de host de NVGA pasan |

### Estabilidad y funciones (kext por kext)

| ID | Qué | Archivo | Prio | Dónde |
|---|---|---|---|---|
| PB1 | Xid real para validar la recuperación (B5 G1) y la del canal en el RM | `metal/core/nvg_device.c`, `docs/B5-RECONSTRUIR.md` | P0 | K1 |
| PB2 | Xid 69 de Centro de Control / SecurityAgent (A5) sin causa | `tools/tanda/38-acc-captura.sh` | P1 | K1 | **No se reproduce (revisado por el hilo Actualizar documentación)**: la comprobación «Xid 69 (A5, Control Center / SecurityAgent)» da PASS con 0 Xid en reinicio12 y reinicio13, y reinicio10 a reinicio13 tuvieron 0 Xid en total. Sigue sin causa conocida: si vuelve a salir, la tanda lo detecta.
| PB3 | Page-off sin `fam_lock` (A1), diseño escrito | `docs/A1-pageoff-sin-cerrojo.md`, `kernel/accel/kext/` | P1 | nube + K1 | **Código hecho (NVGA 0.6.50, a08d6259)**: núcleo en dos fases, cerrojo propio del copy engine y kext. Va apagado por defecto y `nvgapounlocked=1` lo enciende. Falta un K1 con ese boot-arg (38-acc-captura y una sesión larga con capturas) para dejarlo encendido por defecto.
| PB4 | Uso de la GPU en Monitor de Actividad: código en `nvga_fam_perf_core.c`, falta ver `Device Utilization %` en ioreg | `kernel/accel/kext/nvga_fam_perf_core.c` | P1 | K1 (verificar) | **Hecho (verificado en K1, reinicio13)**: `PerformanceStatistics` publica `Device Utilization %` y la prueba 35-acc-perf da PASS (`utilization=ok rm-status=0x0`, `k1-results/reinicio13-post-20261219-162641/tanda/35-acc-perf/out.txt`).
| PB5 | Campos privados de IOAcceleratorFamily2 en 24H241 "por confirmar" (bloquea Tahoe) | `kernel/accel/kext/nvga_fam_fbreg.cpp` | P1 | nube (KDK) |
| PB6 | SPI CoreImage de iconservicesagent y MPS con textura nil de mediaanalysisd (M38): solo se registran | `metal/frontal/NVGMTLProtocolGaps.m` | P1 | nube + K1 | **Parcial (hilo Actualizar documentación)**: los dos SPI que aparecen en los registros de K1 ya responden como la referencia. `-[MTLTexture swizzleKey]` da los 4 canales empaquetados (identidad 0x05040302), cuando antes daba 0. `-[MTLFunction importedLibraries]` da nil. Sin compilar en el Mac. Queda libre el MPS con textura nil de mediaanalysisd, que necesita un registro de K1.
| PB7 | Casos "not measured yet" de air2nvvm (texturas sin read_write, `texturecube_array`, LOD/bias en ejecución, scans SIMD, barycentrics centroid/sample, stage-in en kernels, `intersect()` con tablas) y volcado de pipelines rechazados en ejecución (MoltenVK, ANGLE, Unity, CoreImage) para repetirlos en la nube | `research/nvvm_graphics/air2nvvm/air2nvvm.cpp` (195 `fail(`) | P1 | nube + K1 |
| PB8 | Tile shading / imageblocks (M14): `dispatchThreadsPerTile:` rechazado; la referencia lo tiene opt-in por compute. Isaac lo dejó para después (19-dic 06:09Z) | `metal/frontal/NVGMTLProtocolGaps.m:245` | P2 | nube |
| PB9 | Ritmo de cuadros (M20): `presentAfterMinimumDuration`/`presentAtTime` reales | `metal/frontal/NVGMTLPresent.m:854` | P2 | K1 |
| PB10 | Traducción por adelantado de bibliotecas nuevas y caché de WS persistente (M27) | `metal/shader/`, `NVGMTLPipelineCache.m` | P1 | nube | **Hecho** (revisado por el hilo Actualizar documentación): M27 traduce en segundo plano los kernels de cada biblioteca nueva (867a94d, validado en GPU). Las recetas D1 (`recipes.nvgrc` en la caché del usuario) persisten entre reinicios y también sirven a WindowServer: el 15-dic dio 216 de 216 listas en 1290 ms (`k1-results/rechazos-1215/raw.txt`).
| PB11 | Audio HDMI/DP nunca oído (U1): el puerto no se publica | `kernel/audio/` | P1 | K1 | **Revisado (hilo Actualizar documentación)**: el puerto sí se publica. En reinicio13, `nvg-audio-ports` = 1 y `nvg-audio` = HDMI con un ELD de 36 B y 1 SAD (MSI MP242L). La tanda daba SKIP porque `num` de `lib-ioreg.sh` no leía las propiedades de primer nivel (`"clave" = valor`); ya está arreglado. Falta que Isaac lo oiga: elegir la salida HDMI en Sonido y reproducir algo.
| PB12 | Gamma/F1–F3 escritos (tasa preferida, reintento al despertar, monitor tras arrancar sin ninguno), sin K1 | `kernel/nvgfb/` | P1 | K1 |
| PB13 | DDC/CI (F14) y buses I2C del RM: `nv_i2c_add_adapter` = NULL, sin `doI2CRequest` | `kernel/xnu/src/nvxnu_platform.c:149`, `kernel/nvgfb/` | P2 | nube + K1 |
| PB14 | Atributos de color (`kConnectionColorDepthsSupported`, `ColorModesSupported`, 10 bpc) sin responder | `kernel/nvgfb/` | P2 | nube + K1 | **Hecho en código (nube)**: NVGFB responde como la referencia (RGB, 8 bpc en conexión y controlador; acepta los set; lo demás va a `IOFramebuffer`). El 10 bpc no se anuncia: la referencia tampoco y la salida es X8R8G8B8. Falta K1 (entra en el próximo reinicio).
| PB15 | `ce-state` de la cola de VRAM: verificar que `nvga-ce-state` sale en ioreg | `kernel/accel/control/NVGAControl.cpp:339` | P2 | K1 | **Hecho (verificado en K1, reinicio13, por otra vía)**: `nvga-ce-state` solo lo publica NVGAControl, el kext de prueba del CE, que no se instala. El CE de NVGAccelerator se ve en `nvga-copy-stats`: 4949 page-on (22.633 MiB) y 174 page-off sin ningún fallo, y 0 errores de borrado en el arranque (`tanda/20-fbr/fbr-ce.txt`).
| PB16 | Detach y apagado de XnuNvgRM se cuelgan (R1): falta spindump | `kernel/xnu/` | P1 | K1 |
| PB17 | Interrupciones en hilo (`IOInterruptEventSource`) en vez de filtro: latencia de vblank/flip | `kernel/xnu/kpi/nvxnu_kpi_iokit.cpp` | P2 | nube + K1 |
| PB18 | Temporizadores de NVKMS con retardo ≠ 0 se rechazan (hoy todos piden 0) | `kernel/display/xnu/src/nvgd_os.c:823` | P2 | nube  **Hecho** (nube): cada temporizador del pool trae su temporizador de la KPI desde que se crea el pool, así un temporizador con ref_ptr y retardo se arma desde el contexto del RM como en Linux (lo cancela que el objeto se libere; al parar el módulo se suelta). Test de host NVGD 91/91 (`kernel/display/xnu/host/run_host.sh`; incluye el test de T15 al día). Compilar el kext en el Mac en el próximo reinicio |
| PB19 | DisplayPort y dos monitores sin probar; DSC (F4), HiDPI escalado | `kernel/nvgfb/`, `kernel/display/` | P2 | K1 |
| PB20 | RTD3/GC6 (`nv_indicate_idle` no soportado), ACPI `_DSM/_ROM`; tabla de opcodes solo sm_120 | `kernel/xnu/src/nvxnu_platform.c:97-100` | P3 | — |

### Limpieza y arquitectura (una sola ruta por función)

| ID | Qué | Archivo | Prio |
|---|---|---|---|
| PC1 | IOSurface: dejar solo P1 en VRAM, P3 donde NVGA no retiene el plano, quitar P2 | `metal/core/nvg_present.c` | P2 |
| PC2 | Quitar `vfd.c` reglas copiadas del RM (69 `worker_*`, índice de token, copy/OFA) y dejar lista por escape+tamaño | `native/vfd.c`, `native/rmt_table.c` | P2 **Parcial 19-dic** (233e91cd, Isaac 22:57Z «adelante»): 14 controles sin estado van al RM después de comprobar escape y tamaño. En GPU: 50-mtl-sondas 17/0, 46-mtl-rechazos 21/1 (el FAIL es M12 icb, la sonda espera gpuResourceID 0 y ya no aplica), nvg-gpu bien, 1544 controles genéricos todos con status 0 y 0 Xid (k1-results/pc2-controles). De paso se arregló que el filtro OS_UNIX tomaba cualquier categoría 0x3d. Quedan en vfd los controles con estado (listas de clases y motores, canales, eventos, semáforos, mappers, TSG, zcull, boost) y los que traducen handles o punteros anidados (van con PA6 paso 2) |
| PC3 | Un solo GL acelerado (el de NVIDIA) y quitar Zink; presentar la IOSurface sin blit extra | `gl/zink/`, `gl/gld/nvggl/nvggl_nvidia.c` | P2 |
| PC4 | Borrar `legacy-v0` **Hecho 19-dic** (15ec8312; host 204 PASS, RMT 21/25/18) | `native/rmt_legacy.c`, `include/rmt_abi.h` | P3 |
| PC5 | Retirar paginador/puerta de VRAM opt-in (`NVG_PAGER`, `NVG_SYSMEM`) tras un K1 largo | `metal/core/nvg_pager.h`, `nvg_texture.c:1580` | P3 |
| PC6 | Capas Linux del kernel duplicadas (`nvxnu`, `ukc`, NVKMS) sobre unas mismas primitivas | `kernel/xnu/src/nvxnu_sync.c`, `kernel/uvm/ukc/src/` | P3 |
| PC7 | Repetidos: cliente RM (`esc`, `rm_alloc`…), `nvga_sys`, `now_ns`/`slurp`/`log_once`; cabecera idéntica `nvg_rm_ptrs.h` en dos sitios | `kernel/k1/`, `kernel/accel/`, `metal/` | P3  **Parcial**: `nvg_rm_ptrs.h` queda en un solo sitio (`kernel/xnu/include`; el de `kernel/accel/rm` solo la incluye). Pasan los tests de host de NVGA (núcleo y RM, este con las cabeceras 620.70.06). Cliente RM de las sondas en uno solo: `kernel/k1/k1rm.h` (4cda4523, 19-dic; k1alloc, k1ladder, k1perf y uvmprobe; `kernel/k1/test_k1rm.sh` PASS; compiladas en el Mac con -Werror). Sigue libre: `nvga_sys`, `now_ns`/`slurp`/`log_once` |
| PC8 | Traductor y S3 de producción viven en `research/` → `shader/` | `research/nvvm_graphics/air2nvvm`, `pb` | P3 |
| PC9 | `k1-results/` pesa 952 MB en el árbol: sacar a otro repo o releases | `k1-results/` | P3 |
| PC10 | 104 interruptores `getenv("NVG_…")`: una tabla única, borrar opt-in con sustituto | `native/inproc/nvg_loader.c`, `metal/core/nvg_device.c` | P3 |
| PC11 | Partir `vfd.c` (7.212 líneas) y `air2nvvm.cpp` por fases; pruebas a `native/tests/`, 38 `.py` de la raíz a `tools/` | `native/`, raíz | P3 **Parcial 19-dic** (ecabf967): `vfd.c` partido por fases en `native/vfd/` (controles, altas, mapeos, memoria, genéricos; misma unidad de compilación, preprocesado idéntico, host 204 PASS). Sin hacer: `air2nvvm.cpp` (hilo AIR), mover pruebas y los 38 `.py` (los importan scripts y el Mac por su ruta) |

Orden sugerido: PA1+PA2 (cortos, nube) → PA3 → PA4+PC1 → PB7/PB10 → PA5/PA6/PC2 → resto. Lo de K1 espera a que Isaac
libere la GPU.
