# Lo que falta frente al driver de referencia (28-dic-2026)

Lista única de lo abierto. Las filas cerradas, con sus pruebas, se retiraron el 25 y el 28-dic: están en el historial de git
(`git show 2508c38b:docs/AUDITORIA-REFERENCIA.md`). Lo que este PC no permite probar es **no verificado**.

**Prio**: P0 rompe apps o el escritorio; P1 función común; P2 paridad completa; P3 largo plazo. **K1**: sí = solo se cierra en
un arranque; nube = sin GPU. RMP=NVGRM, FBR=NVGFramebuffer, ACC=NVGA, MTL=NVGMetal, AIR=air2nvvm. Las fechas dentro de cada
fila son de cuando se midió.

## RMP (NVGRM)

| ID | Qué falta | Referencia | Nuestro estado | Prio | K1 | Ya en |
|---|---|---|---|---|---|---|
| R1 | Detach/apagado colgado ("stalling for detach") sin causa | 2.9: GPU en reposo y BAR devuelta al firmware al apagar; 3.0: cierre acotado del camino de interrupciones | `nvxnu_device_shutdown` deshace BAR1/PAT/ASPM; T11 (42ad68a2) sin validar; falta `spindump` en el cuelgue | P1 | sí | PENDIENTES 5, T11 · 42ad68a2 (planos al reaper, sin copia si huérfana); validar en K1 |
| R5 | Llamada GSP atascada: fallar en el primer timeout en vez de retener el sistema | 2.9 | Sin revisar en nuestra capa (`os_*` de espera del RM) — verificar | P2 | nube | pendiente: lo gestiona el RM propietario (timeout GSP); revisar con log K1 |
| R8 | ASPM: el puerto superior no admite L1; PCIe a x8 8 GT/s | — (BIOS/ranura) | Leído en K1 13-dic | P3 | sí | PENDIENTES · hardware (BIOS/ranura), no hay código que hacer |
| R9 | DMA/IOMMU con AMD-Vi | 3.0 (VT-d) | Sin IOMMU en AMD; la capa ya usa `nv_dma_map_alloc` | P3 | sí | PENDIENTES 5 · pendiente: sin IOMMU en el Ryzen; nada que validar |

## FBR (NVGFramebuffer)

| ID | Qué falta | Referencia | Nuestro estado | Prio | K1 | Ya en |
|---|---|---|---|---|---|---|
| F3 | Monitor conectado después de arrancar sin ninguno; arranque sin monitor que vuelve a mirar (6×3 s) | 2.9/3.2 `nvfbbootretry`, `hotplugKick` | Hotplug con un solo monitor; T8 sin validar | P1 | sí | T8 · 3819cb8a |
| F4 | DSC/ancho de banda: decir a macOS los modos que necesitan compresión (negro/parpadeo a 100–240 Hz) y DSC según el conector | 1.14/2.9 | Sin código (NVKMS decide, pero no publicamos límites de timing) | P1 | sí | pendiente: necesita modos >100 Hz en un monitor que pida DSC (el MP242L no) **25-dic:** no verificado: este PC no permite probarlo. |
| F5 | Latch del flip diferido a ≥143 Hz (se perdía medio cuadro) | 3.2 `debug.nvrmfb_flip_latch_auto` | Sin código | P2 | sí | pendiente: solo ≥143 Hz; el MP242L llega a 100 **25-dic:** no verificado: este PC no permite probarlo. |
| F7 | HiDPI ofrecido sobre la trama completa del panel, no sobre el modo del firmware; `scale-resolutions` de 16 B en macOS 26 | 3.2 `nvrmfb_scaled_desktop.h`, `nvfbhidpi` | Solo rotación usa tamaños escalados | P2 | sí | hecho en código, sin probar en GPU: `nvgfbhidpi=1` (apagado); parche `kernel/display/patches/615-viewport-scaling.patch` sobre una copia de `nvkms-kapi.c` (OGKM sin tocar); escritorios de 1x a 2x la trama nativa. Falta ver si CoreDisplay los propone solo. NVGDisplay enlazado con el parche: D2 BUILD PASS y KEXT_UNDEF PASS (22-dic) **25-dic:** HiDPI no testeado: el monitor MP242L no lo permite (no verificado). |
| F8 | Reserva de scanout según tamaño de BAR1 y nº de monitores | 3.2 `nvrmfb_scanout_reserve.h` | Fija | P3 | nube | pendiente: un solo monitor, reserva fija suficiente |
| F9 | Monitor que manda un EDID provisional 1920x1080 al despertar: la memoria de scanout no debe depender de la primera identificación | 3.0 | Sin código | P2 | sí | pendiente K1: necesita el EDID provisional real |
| F10 | Dos monitores iguales con ubicaciones de registro distintas (perfiles de color separados) | 2.9 | Un solo cabezal probado | P2 | sí | pendiente: dos monitores **25-dic:** no verificado: hace falta otro monitor. |
| F11 | Multi-head real (2+ monitores), surround | `nvfbheads`, `nvfbsurround` | 0,5 (solo HDMI) | P2 | sí | PARIDAD-PORCENTAJE · pendiente: dos monitores **25-dic:** no verificado: hace falta otro monitor. |
| F12 | Gamma de la ventana de inicio de sesión antes del login | 2.9 | Gamma solo tras WS | P3 | sí | cubierto por el código: la gamma está activa por defecto y el inicio de sesión lo dibuja WindowServer; falta verlo en pantalla |
| F13 | Controles de color: profundidad, formato (RGB/4:2:2/4:4:4), rango, vibrance; YUV 4:2:0 para 4K por adaptador DP→HDMI | 2.9 `nvfbbpc/format/range/vib` | Sin código | P3 | sí | hecho en código (host 525/525), sin probar en GPU: `nvgfbbpc`, `nvgfbformat`, `nvgfbvib`; el rango completo/limitado pide parchear la KAPI |
| F14 | DDC/CI (brillo y entrada del monitor) con bus I2C publicado con el id de interfaz que pide macOS | 3.2 `nvrm_ddc.cpp`, `publishDdcBus` | "No lo expone la KAPI" — la referencia lo hace por el RM (I2C del RM), no por NVKMS: **revisar la conclusión** | P2 | sí | PENDIENTES 1 · pendiente K1 (I2C por NVKMS) **24-dic:** el brillo por DDC/CI respondió una vez por HDMI en reinicio24 (un monitor; sin DisplayPort ni apps de terceros; la relectura dio el valor anterior). |
| F17 | Mantener el cuadro en pantalla al cambiar de modo (`nvfbkeepfront`), sondeo de hotplug para tarjetas sin evento | 2.9 | Sin código | P3 | sí | 5262c8df (espera del flip antes del modeset); keepfront pendiente |
| F20 | Rotación 90/270 | `kIOScaleCanRotate` + timings | #265 hecho, confirmación visual pendiente | P2 | sí | T9 · 9c759ba2, 4d8b7c75, 2be98b41 (validado en driver 0646, falta foto) |

## ACC (NVGA)

| ID | Qué falta | Referencia | Nuestro estado | Prio | K1 | Ya en |
|---|---|---|---|---|---|---|
| A1 | Page-off sin el cerrojo del acelerador (capturas de pantalla leídas por CPU: Firefox, OBS, Zoom) | 3.0.20 `nvPoCopyUnlocked` | Page-off bajo `fam_lock` | P1 | sí | parcial: 42ad68a2 quita la copia en el cierre. 18-dic: diseño docs/A1-pageoff-sin-cerrojo.md; núcleo en dos fases (nvga_pageoff_begin/copy/end, test_nvga_core), cerrojo recursivo propio del copy engine (nvga_rm_sys lock/unlock) y kext (NVGA 0.6.50) hechos; apagado por defecto, boot-arg nvgapounlocked=1 lo enciende hasta validarlo en K1. Medida K1: tools/tanda/38-acc-captura.sh |
| A2 | WindowServer no sube superficies cuyas páginas son todas cero mientras se comparte pantalla | 3.0.1 | Sin código | P2 | nube | pendiente K1 (compartir pantalla) |
| A6 | Desalojo de residencia | `res2_evict` | Adaptador `NVG_PAGEABLE=1`, falta reserva de VA | P2 | sí | PARIDAD · pendiente K1 (reserva de VA) |
| A8 | Multi-GPU (una tarjeta por proceso) | `nvmultigpu=1` | gpusel solo host | P3 | sí | PARIDAD · pendiente: una sola GPU **25-dic:** no verificado: hace falta otra tarjeta. |

## MTL (NVGMetal): API y rechazos

| ID | Qué falta | Referencia | Nuestro estado | Prio | K1 | Ya en |
|---|---|---|---|---|---|---|
| M11 | Funciones object de Metal 3 y draws de malla indirectos; mesh en ICB | sí | Solo mesh+fragment con `NVG_MESH=1` | P1 | sí | **Parcial 15-dic** (c0fcc220…33b9b152): mesh con recursos (buffers, texturas, heap, escrituras) validado en GPU con `NVG_MESH=1`; draws de malla indirectos (de688020, vkCmdDrawMeshTasksIndirectEXT; sonda mesh-resources indirecta) y mesh en ICB (este commit); object **validado en GPU 16-dic** (ronda 54, ddf42e81: la tabla del task va por las palabras push 10-11, por un fallo del driver con UBO dinámicos en task+mesh; mesh-object y 7/7 variantes object PASS, sin Xid). Memoria threadgroup del object **validada en GPU** (ronda 56: aa2766c2 + 34ac0c39, el bloque va a la zona ISBE del task como hace el ICD; mesh-object-tg PASS). Funciones enlazadas en mesh 6fb025de (compila en el Mac). Pendiente: texturas en object, object en ICB 17-dic (ronda 64, GPU): funciones object en draws de malla de ICB (ad5d4753+5d30d95a, mesh-object-icb) y texturas/samplers en funciones object (71576e40, mesh-object-tex): el driver NVIDIA da a la etapa task los descriptores del set 0 del mesh, así que los del object se escriben también ahí en los índices libres; si mesh y object usan el mismo índice, gana el del mesh. **Cerrada 21-dic** (18f5bf5): las ranuras del object van espejadas al final de cada banda (air2nvvm --slot-mirror y nvg_args_object_mirror), así cada etapa lee la suya. En GPU con 620.85.02, mesh-object-tex y mesh-object-tex-both 0 mal, NVGMETAL_RENDER 322/322, 0 Xid (k1-results/m11mirror-20261221). |
| M13 | Texturas dispersas (`MTLHeapTypeSparse`, `updateTextureMapping(s)`, `sparseTileSize*`) | `nvmtl_sparse_map.h` | Binds existen, cola sin `vkQueueBindSparse`; `sparseTileSizeInBytes` = 0 | P2 | nube+sí | claims. **Paridad** (18-dic): la referencia también las tiene apagadas por defecto (NVMTL_SPARSE_TEXTURES=1; sin ella sparseTileSizeInBytes 0 y newHeap sparse nil), igual que nosotros |
| M14 | Tile shading / imageblocks emulados (`dispatchThreadsPerTile`, `setTile*`, `setImageblockWidth`, `setThreadgroupMemoryLength:offset:`) | sí (emulación por compute, `nvmtl_tile_on`) | Hecho: función tile → compute sobre los adjuntos (air2nvvm `--tile`, `nvg_render_tile_*`, `NVGMTLTile.m`); `supportsTileShaders` sigue NO | P3 | nube | RECHAZOS **22-dic:** validado en GPU sin instalar (`nvgmetal_tile` PASS en BGRA8 y sRGB, render 322/322, compute 63/63, 0 Xid). MSAA 2x/4x/8x validado (2x arreglado el 25-dic en d08efbcd: `nvgmetal_tile` 6/6 con bundle sin instalar) (`nvgmetal_tile` 5/5, 0 Xid; va en el build posterior a reinicio17). Fuera: MSAA en formatos sin storage (sRGB), imageblocks explícitos y memoria tile de threadgroup. |
| M20 | `presentedTime` real y `addPresentScheduledHandler:` en drawables propios; `presentAfterMinimumDuration`/`presentAtTime` | 3.0 | `presentedTime` = 0 | P1 | sí | C11. Parcial: drawable propio con `addPresentScheduledHandler:` recibe manejador vacío (fe7aa18, compila en el Mac); `presentedTime` de CAMetalDrawable lo pone CA con la respuesta de presentación de la pantalla (NVGA/NVGFB), pendiente **Paridad 19-dic**: en la referencia tampoco lo pone el driver (encola present/presentAtTime al terminar el CB; la marca la pone Core Animation). Nuestra ventana CAMetalLayer da `presentedTime > 0` ≥ 90 % (k1-results/leak-fix-20261212). |
| M29 | Buffer Shared escrito por GPU: copia de trabajo en VRAM | `nvmtl_shared_wc.h` (186x) | Toda la VRAM es host-visible (tipo 4): verificar dónde vive un Shared | P2 | sí | Verificado: Shared = memoria de sistema cacheada (nvg_device.c type_shared); copia de trabajo en VRAM pendiente (optimización) |
| M35 | MetalFX: espacial aborta (`computeFunction must not be nil`), temporal y DLSS | DLSS por defecto en Blackwell | Pausa (Isaac) pero el aborto de MetalFX espacial tumba apps | P1 | sí | C8. **Espacial hecho 15-dic** (8e292c5c): `newLibraryWithURL:` con URL sin esquema y `newComputePipelineStateWithDescriptor:error:`; sonda mfxrun PASS en GPU (dif. máx. 0,0099 frente a bilineal). Temporal y DLSS siguen en pausa **24-dic:** DLSS SR/DLAA pasan en sondas (22-dic). No Man's Sky con MetalFX espacial no entra al mundo en reinicio24; arreglo 19dd6615 sin probar. |

## AIR → NVVM (shaders)

| ID | Qué falta | Quién lo usa | Prio | K1 | Estado |
|---|---|---|---|---|---|
| S11 | Imageblocks/tile (`air.imageblock*`, `get_imageblock_*`) | Juegos iOS portados, MPS Lanczos | P3 | nube | Hecho en kernels (imageblock.cpp: celdas en memoria de threadgroup, escala k·tptg+tid como la referencia; `test_imageblock.sh`; llega a NVuc con el compilador de NVIDIA 620.85.02 en la nube). Sin `write_imageblock_slice_to_texture`. No validado físicamente: sonda `mpslanczos` de la tanda 50 |

## Vídeo (VideoToolbox)

| ID | Qué falta | Referencia | Nuestro estado | Prio | K1 | Ya en |
|---|---|---|---|---|---|---|

## OpenGL, WebGL y Vulkan para apps

| ID | Qué falta | Referencia | Nuestro estado | Prio | K1 | Ya en |
|---|---|---|---|---|---|---|
| G2 | GL: Retina, 59 entradas sin servir, MSAA, coste del present (3,4 ms) | — | **Validado en GPU 17-dic** salvo Retina 2x: MSAA del framebuffer 0 PASS (a3b79c8; sonda msaa, 4 muestras, core y compatibility; c0ee2f75); entradas servidas 3454e20 + 1019d019 (ATI stencil, BindBufferOffset, EXT_debug_marker sobre KHR_debug), quedan 25 sin equivalente NVIDIA; tamaño de respaldo exacto probado a escala 1 (sonda retina; la pantalla no tiene modo HiDPI) | P1 | sí | gl-apps |
| G3 | GL de Apple sobre NVGMetal (respaldo): flush sin salto de hilo, CB baratos, esperas por evento, reciclado de texturas, caché de binds | 3.0.6 | **Medido en GPU 18-dic** (final27, tools/tanda/61-gl-respaldo.sh, k1-results/g3-20261217-212152): el GL de Apple («2.1 Metal - 89.4») dibuja bien en las 6 configuraciones, 1,525 ms/cuadro frente a 0,769 de NVIDIA; casi todo es glFinish (580 µs frente a 10). Los interruptores de d6b8559 no cambian el cuadro (<1 %, ruido): solo NVG_GL_FAST_FLUSH baja glFlush de 69 a 37 µs. Lo que queda está en la espera de glFinish | P2 | sí | — |

## Audio HDMI/DP

El candidato de macOS 26 usa VoodooHDA en lugar de NMHDA; U2 y U3 hay que repetirlos con él.

| ID | Qué falta | Referencia | Nuestro estado | Prio | K1 |
|---|---|---|---|---|---|
| U2 | Un monitor externo sin ELD: tomar el pin que informa pantalla | 3.3 | Sin código | P2 | sí · pendiente K1 **24-dic:** sin probar; U1 ya no lo bloquea. |
| U3 | Volumen y silencio de audio de pantalla | `nmhdavol=1` | Sin código | P3 | sí · pendiente K1 **24-dic:** sin probar; U1 ya no lo bloquea. |

## Energía, herramientas y estabilidad

| ID | Qué falta | Referencia | Nuestro estado | Prio | K1 |
|---|---|---|---|---|---|
| E3 | Guardia de arranque: apagar el driver tras un arranque fallido (contador persistente) | 2.9 | K1 desde USB lo sustituye | P3 | — |

## Pendientes de las auditorías del 17-dic (kext por kext y rendimiento/arquitectura), cruzado el 19-dic

| ID | Qué | Archivo | Prio |
|---|---|---|---|
| PA5 | **Parcial (20-dic):** Candado global de `vfd.c` retenido durante IOKit, fds en lineal, 11 tablas por alloc. Candado por fd, índice+generación, hash de handles (va con PA1: una tabla genérica O(1), F1) — hecho: medición de esperas/retenciones (native/lock_wait.h), llamadas al RM sin candado de vfd con objeto fijado (refs++) en controles genéricos, perf_boost, heap extra (NVG_HEAP_PENDING) alta de canal 0xca6f, TSG 0xa06c (−82 %) y objetos de motor 0x902d (k1-results/pa5-paso5) y VA 0x90f1 (k1-results/pa5-paso6), todas fuera del candado. **20-dic (`improve/r14-p0-p1`, `ed343c3c`/`5ed8d9fc`):** `guest_fd.c` suelta también el candado global antes de `alloc_*`, `index`, `register`, `os_event`, `alloc_event`, `numa_info`, `map_*` y `export`/`import` (`test_abi_runtime.sh` PASS en macOS). GPU 0 Xid: espera total 2,81 s → 1,04 s (paso 3), root_alloc 745 → 456 ms (paso 4), 0xca6f fuera del candado (k1-results/pa5-paso4). 21-22 dic (pasos 7-11, k1-results/pa5-paso7..11, 0 Xid): bajas de canal (−72 %), evento, heap extra (−96 %), surface_refresh e import_fd/IOSurface fuera del candado; espera vfd −72 % frente al paso 9, guest_fd −83 %. Falta (opcional): event_poll y consultas cortas, candado por fd e índice+generación | `native/vfd.c` | P2 | nube |
| PA8 | Variantes de pipeline creadas al dibujar (relleno, depth clamp, posiciones de muestra, topología) con mutex y búsqueda lineal por draw. Usar estado dinámico del driver y guardar la última clave en el encoder | `metal/core/nvg_render.c:567` | P2 | nube (verificar que S3 lo acepta) | **Parcial (hilo Actualizar documentación)**: el encoder recuerda la última variante (clave + generación B5), así que un draw con el mismo estado no toma el mutex ni busca. test_render 9100/0 y 9234/0 (mesh), fetch, icb y tess PASS. **Hecho 22-dic** (a9a83e20, cd449b2e): relleno y depth clamp como estado dinámico del driver (VK_EXT_extended_dynamic_state3; la topología ya lo era), ya no son variantes. GPU 620.85.02: sonda fillclamp PASS idéntica con y sin (NVG_DYN_FILL_CLAMP=0), 50 17/0, 46 23/0, 0 Xid (k1-results/pa8-dyn).
| PB3 | Page-off sin `fam_lock` (A1), diseño escrito | `docs/A1-pageoff-sin-cerrojo.md`, `kernel/accel/kext/` | P1 | nube + K1 | **Código hecho (NVGA 0.6.50, a08d6259)**: núcleo en dos fases, cerrojo propio del copy engine y kext. Va apagado por defecto y `nvgapounlocked=1` lo enciende. Falta un K1 con ese boot-arg (38-acc-captura y una sesión larga con capturas) para dejarlo encendido por defecto.
| PB5 | Campos privados de IOAcceleratorFamily2 en 24H241 «por confirmar»; la puerta que compara la tabla está en la rama del candidato | `kernel/accel/kext/nvga_fam_fbreg.cpp` | P2 | nube (KDK) |
| PB7 | Casos "not measured yet" de air2nvvm (texturas sin read_write, `texturecube_array`, LOD/bias en ejecución, scans SIMD, barycentrics centroid/sample, stage-in en kernels, `intersect()` con tablas) y volcado de pipelines rechazados en ejecución (MoltenVK, ANGLE, Unity, CoreImage) para repetirlos en la nube | `shader/nvvm_graphics/air2nvvm/src/` (195 `fail(`) | P1 | nube + K1  **Parte hecha 21-dic (c288b8c2), validada en GPU:** texturecube_array se lee y escribe como 2D array de caras (capa slice*6+cara). Un cube o cube array muestreado (sin read_write) se lee muestreando el centro del texel con un sampler nearest, igual que la referencia, porque tex.load sobre sus caras da 0. cubeval 4/4 (tools/tanda/sondas/cubeval.m), s10val PASS, 50-mtl-sondas sin regresiones, 0 Xid. Barycentrics centroid/sample se leen en el centro, como la referencia (d1f949a9). Si la elección entre nivel y bias llega como valor en ejecución, se hacen las dos muestras y se elige con un select (comprobado en la nube con micro.air modificado: dos tex.fetch y un select). Los scans SIMD exclusivos que se rechazan (min/max/and) no existen en MSL. Stage-in en kernels: ya se aceptan los formatos empaquetados 40/41/42 (Int1010102Normalized, UInt1010102Normalized, UChar4Normalized_BGRA); en la nube traducen con audit2 m_stagein. Stage-in FloatRG11B10/RGB9E5 (e4d29444): los cinco formatos empaquetados validados en GPU valor a valor (pb7val, bundle de prueba), y barycentric en el centro suma 1. El volcado de rechazos ya existía y ahora tira los más viejos al llegar a 512 (649ed400). **21-dic (0b61be04 y siguiente):** arrays de buffers (`array_ref<void> buffers` de MPSNDArray: la tabla L..L+N-1 como array privado que SROA deshace), funciones [[visible]] llamadas por `NAME.MTL_VISIBLE_FN_REF` y la textura nula guardada en un campo que nada lee; antes ndArrayConvolution2D daba Xid 13 (se pasaba el buffer 0 como tabla). Validado en GPU con AIR a mano (tools/tanda/sondas/bufarr.m, bufarr-air/): array solo, + [[visible]] enlazada, + bucle con threadgroup 2304 B y barreras, 256/256 y 0 Xid. **Rechazo temporal:** array de buffers en un kernel que llama funciones cosidas (`!air.signature`, los DAG de MPSGraph) — la conv2D de MPSGraph daba ceros sin Xid; instrumentado en GPU (4 pasadas, 0 Xid): las stores se ejecutan, las lecturas de entrada y de threadgroup y el producto splat×vector del bucle son correctos; falta aislar la acumulación. MPSGraph vuelve a fallar con error en vez de dar ceros. Quedan: esa acumulación, intersect() con tablas y «nvg_s3_compile 4» en los Winograd de MPS (mediaanalysisd) 22-dic: intersect() con tablas lo cubre M36 (hilo de Metal). Textura elegida con select entre una y la nula: traduce (f4e098ca) y pasa en GPU (pb7val PASS con a68235ce). Winograd A14 (llvm.agx2 matmad, 88b916bf) y arrays de buffers (0b61be04) hechos; MPSGraph conv2D (ndArrayConvolution2D) daba ceros: bisección del IR traducido en GPU (22-dic, 0 Xid) — el culpable es el phi de salida del bucle que junta los dos acumuladores float4 con el cero de la guarda que salta el bucle (`phi [acc, salida], [zeroinitializer, guarda]`); sin ese camino, sin contracción (sin FFMA) o con ese phi por memoria privada volátil sale bien. Arreglo general en air2nvvm: un phi de vector float que junta un valor de dentro de un bucle con una constante pasa por una ranura privada volátil. Validado en GPU: Winograd 15/15 (con la conv de MPSGraph), accout PASS; rechazo temporal b2fcbdd1 retirado. Caso propio tools/tanda/sondas/accout.{metal,m} (misma forma; NVIDIA no lo compila igual y pasa con y sin el arreglo) **22-dic:** atómicos sobre texturas read_write de argument buffers traducidos (fixtures/argbuf_texatomic.ll; SUATOM.D.2D en el NVuc, sin probar en GPU). **Validado en GPU (22-dic, 3073d4e2):** faltaba anunciar MTLTextureUsageShaderAtomic en R32Uint/R32Sint (la textura salía nil); directa y argument buffer PASS. |
| PB16 | Detach y apagado de XnuNvgRM se cuelgan (R1): falta spindump | `kernel/xnu/` | P1 | K1 |
| PB19 | DisplayPort y dos monitores sin probar; DSC (F4), HiDPI escalado | `kernel/nvgfb/`, `kernel/display/` | P2 | K1 |
| PB20 | RTD3/GC6 (`nv_indicate_idle` no soportado), ACPI `_DSM/_ROM`; tabla de opcodes solo sm_120 | `kernel/xnu/src/nvxnu_platform.c:97-100` | P3 | — |
| PC3 | Un solo GL acelerado (el de NVIDIA) y quitar Zink; presentar la IOSurface sin blit extra | `gl/zink/`, `gl/gld/nvggl/nvggl_nvidia.c` | P2 | **Parcial (22-dic):** Zink y sus sondas quitados (0c5035d9). Queda presentar la IOSurface sin el blit extra. **23-dic:** programado (c84b4e34, `NVGGL_LAYER=1`, apagado), compila en macOS; no validado físicamente.
| PC6 | Capas Linux del kernel duplicadas (`nvxnu`, `ukc`, NVKMS) sobre unas mismas primitivas | `kernel/xnu/src/nvxnu_sync.c`, `kernel/uvm/ukc/src/` | P3 | **Sin cambios (22-dic):** ya comparten primitivas: `ukc` y la capa NVKMS (`nvgd_os.c`) se apoyan en `nvxnu_kpi_*`; `nvxnu_sync.c` implementa la interfaz `os_*` de NVIDIA y `ukc_sync.c` la de Linux, contratos distintos que no se pueden fundir.
| PC7 | Repetidos: cliente RM (`esc`, `rm_alloc`…), `nvga_sys`, `now_ns`/`slurp`/`log_once`; cabecera idéntica `nvg_rm_ptrs.h` en dos sitios | `kernel/k1/`, `kernel/accel/`, `metal/` | P3  **Parcial**: `nvg_rm_ptrs.h` queda en un solo sitio (`kernel/xnu/include`; el de `kernel/accel/rm` solo la incluye). Pasan los tests de host de NVGA (núcleo y RM, este con las cabeceras 620.70.06). Cliente RM de las sondas en uno solo: `kernel/k1/k1rm.h` (4cda4523, 19-dic; k1alloc, k1ladder, k1perf y uvmprobe; `kernel/k1/test_k1rm.sh` PASS; compiladas en el Mac con -Werror). Sigue libre: `nvga_sys`, `now_ns`/`slurp`/`log_once` |
| PC9 | `k1-results/` pesa 952 MB en el árbol: sacar a otro repo o releases | `k1-results/` | P3 | **Hecho en parte (22-dic):** quitadas 255 carpetas que nada citaba (d6de726c); el árbol pasa de 1,4 GB a 625 MB. **24-dic:** `k1-results/` pesa hoy unos 324 MB. |
| PC10 | 104 interruptores `getenv("NVG_…")`: una tabla única, borrar opt-in con sustituto | `native/inproc/nvg_loader.c`, `metal/core/nvg_device.c` | P3 **Parcial 22-dic**: tabla en docs/INTERRUPTORES.md (108); borrar opt-in cambia comportamiento, sin hacer. |

## Peticiones sin respuesta

| # | Qué | Estado |
|---|---|---|
| X8 | AGDC `0x711` (tipos distintos del 2, gamma) y `0x2001` | sin respuesta |

## No aplica (con motivo)

- Kits de macOS 10.7–14, Kepler/Maxwell/Pascal/Volta, AMD (GCN, RDNA, APUs), Intel (HD/Xe/Rocket Lake), portátiles
  híbridos, retroiluminación eDP/teclado, RTD3, TGP/NVPCF/GPS: otro hardware.
- Metal 4 (`MTL4*`): solo macOS 26; su estado está en [METAL4.md](METAL4.md).
- Zink/NVK/NAK (present-ahead, ZCULL, NAK_STATS, subdata staging, memoria de comandos sin caché de GPU, `map_memory_placed`):
  contratos de NVK; nuestro Vulkan y GL son los propietarios de NVIDIA, que ya resuelven esto.
- `fence_table`/`evwait` del kext de la referencia: contrato con NVK; equivalentes propios (holds/eventos de NVGA).
- Instalador, 1401, NMTrust/AMFIAnchor, firma, IA local (llama.cpp/CUDA sobre NVK), traductor ARM, ipa2mac, Continuity.
- CUDA: la referencia no lo ofrece sobre RM propio; el nuestro funciona en la GPU desde el 18-dic (CUDA y OptiX, `k1-results/ox9`).
