# Pendientes de xnu-nvg (inventario único, actualizado 14-dic 2026)

**Lista única de fallos frente a la referencia (15-dic): [AUDITORIA-REFERENCIA.md](../AUDITORIA-REFERENCIA.md).**

Rama `claude/nvga-24H241` (Sequoia 15.8.3 / 24H241). Recopilado de: memoria del proyecto, `docs/PARIDAD-REFERENCIA.md`, `docs/K1-PLAN.md`,
`docs/historico/PLAN-ESCRITORIO.md`, `docs/historico/ESTADO-MAIN.md`, PRs abiertos, `TODO(...)` del código y **todos los hilos del proyecto, resueltos incluidos**.
Es un inventario, no un plan: solo lectura del código. Nada de esto está validado en GPU salvo lo marcado "K1 OK".

**Plan de pruebas en K1 para todo esto: [K1-PLAN.md](../K1-PLAN.md)** (compilación, instalación, boot-args, pruebas B1–B11, recogida con `tools/k1_collect.sh` y vuelta atrás). Cómo funciona la pila, cómo se construye y cómo se arranca: [README](README.md).

Leyenda. **Prio**: P0 = impide un escritorio usable hoy; P1 = siguiente tras P0; P2 = paridad/funciones; P3 = largo plazo.
**K1**: sí = exige un arranque físico (hardware); nube = se puede avanzar sin Mac/GPU; Mac = compilar/leer en el Mac sin GPU.
Nombres: RMP=NVGRM, DSP=NVGDisplay, FBR=NVGFramebuffer, ACC=NVGAccelerator (NVGA), MTL=NVGMetal, AIR=air2nvvm.

## Dónde estamos

Último K1 completo: K1 diario del 13-dic 21:35 (ver la sección siguiente y README §1). Validado: escritorio acelerado estable, MetalTest 41/0, 0 Xid en uso normal, Hz, rotación, sueño por defecto, BAR1 automático, GL de NVIDIA en Ajedrez.
**K1 14-dic (tanda 0638): Angry Birds Reloaded jugable a pantalla completa** (se ve, vídeo sin parpadeo, estrellas; confirmado por Isaac). Arreglos generales: S3 `0xc0a`/`0x998`, tabla de planos dinámica (NVGA 0.6.37), re-subida de IOSurfaces escritas por CPU (0.6.38), `setBytes` 0 B, vista de plano en otro formato, exp2/log2 en vertex. Detalle en README §1.
**K1 14-dic noche (tanda 0648 + NVGMetal 0650):** Vista Previa, QuickTime (vídeo y barra), pantalla de carga, rotación, Ajedrez, Launchpad y WebGL en Firefox, OK. Detalle en README §1.
Abiertos: **parpadeo del vídeo de Apple Arcade al entrar a Angry Birds** (volvió con la 0648; en estudio con `NVG_P3_GEN=0` y `NVGVIDEO_OWN_POOL=0`); **WebGL en Brave** (vsbm; 0650 lleva `--fc` por etapa y 8f3cd55, sin confirmar); imagen GOP en el primer scanout (`nvgbootshot=1`, sin validar); `mesh_shader` (mesh render pipelines); Xid 13 en Problem Reporter tras la caída antigua de Vista Previa; NVG_CONTROL_REFUSED 0x2080110b (536 B) del juego. Reparto: [TANDA-FUNCIONAL.md](TANDA-FUNCIONAL.md) y [AUDITORIA-VISUAL.md](AUDITORIA-VISUAL.md).

## Auditoría 14-dic (uso diario)

Hecho en la nube: sueño por defecto (`xnvgpm=0` apaga; validado K1 13-dic), `tools/k1_diario.sh` = un comando para todo lo que falta en hardware, sonda `tools/iosa` del pitch de IOSurface.
Estado 14-dic 02:30Z: pila del K1 diario compilada e instalada (NVGA 0.6.34 con el diagnóstico de pantalla completa #272, NVGMetal con #249/#270/#271/#274, NVGRM con pool atómico #274, sueño por defecto #275); el K1 está en curso. Falta (todo K1, por `k1_diario.sh`): #274 (fetch sin copias, pageable, pool atómico), #271 vídeo, #270 GL en todas las apps, Launchpad, Xid 69, uso largo 0 Xid, BAR1 automático, ASPM, HDR (rechazo limpio), rotación a ojo, spindump del apagado, 4 cuelgues Xid 109 de ws_gpu.
Pitch 128 B (mayor cuello de P3): la capa Vulkan ya da el pitch explícito (`VK_EXT_image_drm_format_modifier`) y aun así el driver pide filas de 128 B, así que la salida es que IOSurface reparta 128 B. `iosa` dice si IOSurface conserva un pitch de 128 B pedido y de dónde saca su alineación; con eso se decide el adaptador. Angry Birds a pantalla completa: hilo propio. 620.85.02: existe, no ahora.

## K1 diario 13-dic 21:35 (hora de Bogotá; resultados en la rama local k1-diario del Mac, `k1-results/diario-20261213-213538`)

- **OK en la tarjeta:** MetalTest 41/0 (micro 12/0, escena PASS); WindowServer el mismo pid todo el arranque (0 caídas); Launchpad ×3 y Centro de Control ×3 con 0 Xid; Hz 85→60→85 sin negro; rotación 90/0; **sueño por defecto** (despierta, WS responde, sin Xid); **BAR1 automático** (`_CRS` → 0x7c00000000, 8 GiB): ya no hace falta `xnvgbar1`; fetch sin copias (`NVG_FETCH_LOCAL=1`) y `NVG_PAGEABLE=1` con los mismos resultados que la base (19/0 antes de MetalFX).
- **GL de NVIDIA (#270):** Ajedrez lo sirve NVIDIA (916/975 entradas, ~1,6 ms/cuadro). 276 `NVG_VM_MMAP_REFUSED` de 0x2000 B prot=7 (páginas de código del GL): ahora se dan como `MAP_JIT` (`native/fd_vm_bridge.c`, `NVG_VM_EXEC=0` las vuelve a negar). `MAP_32BIT` sigue negado (el driver reintenta sin él).
- **Vídeo (#271):** QuickTime decodifica por Apple (VTDecoderXPCService no carga el decodificador NVG; el registro es por proceso). 14-dic: Angry Birds decodifica por NVGVideo en su proceso y se ve bien con NVGA 0.6.38; el gris del primer segundo de QuickTime era la misma falta de re-subida de superficies escritas por CPU.
- **Pitch 128 B:** IOSurface conserva un pitch de 128 B pedido, pero la alineación por defecto (64) la da el kernel de Apple (IOSurface.kext, tabla de límites de IOSurfaceRootUserClient), no un plist ni el framework. No se puede cambiar sin tocar Apple. Sonda ws-req (mismo K1): el driver exige filas múltiplo de 128 B **también con el modificador DRM explícito** (BGRA8 200 px: 800 y 832 rechazados, 896 ok; igual en BGR10A2, RGBA16F y RG8). Conclusión: las superficies de WindowServer cuyo ancho no da 128 B seguirán por P3. Lo que queda es abaratar P3 (copia por GPU por región sucia, menos relecturas), no evitarla. **17-dic (NVGA 0.6.43, ABI 1.6): superado.** El driver no acepta filas de 64 B en la imagen, pero la VRAM es de NVGA: la reserva con filas de 128 B (`desc.vram_pitch`) y convierte las filas al copiar entre páginas y VRAM. NVGMetal (P1/P2) y el GL de NVIDIA leen el pitch en SURF_STATE (64 B). Los búferes sobre esos planos (`newBufferWithIOSurface`) se rechazan, como en la referencia.
- **ws_gpu:** `CoreImage fbs_slice_trilinear` cuelga la GPU (Xid 109 CTX SWITCH TIMEOUT), igual que el 12-dic. Los 2 Xid del arranque son de ahí.
- **MetalTest rc=134:** abortaba MetalFX (`computeFunction must not be nil`); `k1_rendimiento.sh` ya lo excluye como `k1_todo.sh`.
- ASPM: el puerto superior no admite L1. PCIe x8 8 GT/s (la tarjeta admite x16 32): revisar ranura/BIOS. El MP242L anuncia HDR10 en el EDID (nvgfbhdr=1 podría emitirlo).
- Memory corpses de openAndSavePanelService y DockHelper (límite de memoria) justo tras un mmap de 0xdbf00 con MAP_32BIT negado: por mirar.

## 0. Problemas vivos hoy (los trabaja el hilo "Integrar trabajo de ChatGPT en main")

| # | Problema | Estado | Prio | K1 |
|---|---|---|---|---|
| 0.1 | Apps no refrescan menús/contenido hasta cerrar y reabrir (chat de Claude no se actualiza al responder o escribir) | **ARREGLADO en el K1 del 11-dic 20:50Z** (NVGFB 0.1.10: vblank siempre que haya manejador, como la referencia; NVGMetal `k1plan2`: ruta CPU por defecto para pitch no alineado). Se deja B3 como regresión. Historia del análisis: **arreglo candidato 11-dic (nube):** la ruta P3 (último escalón, copia por CPU) decidía releer solo por la *semilla* de la IOSurface, que solo cambia con escrituras de CPU; una escritura de GPU de la app (hold retirado o `SURF_DIRTY`) deja la semilla igual y NVGA lo marca como "solo VRAM válida". Ahora P3 también relee en ese caso (el bloqueo de CPU hace el page-off y el siguiente uso se salta); la referencia hace lo mismo con una generación VRAM además de la semilla. P2 (copia GPU) ya copiaba en cada command buffer, no está afectada. Falta confirmar en K1 que WS usa P3 para esas ventanas (log `by the CPU route`). Limitación: un page-off de un tercero entre dos usos ocultaría una escritura (NVGA no tiene contador de generación). Antes: Sospecha: ruta de copia (P3) de WS para ventanas pequeñas sin import directo; la copia solo se relee si cambia el contador de la superficie. Falta la hora exacta de un caso para cruzar con el log. Quizá lo explique 0.4 (cada caída de WS reinicia con estado a medias) | P0 | sí (log) |
| 0.2 | Escritorio "se siente lento" / sin sensación de aceleración | Sin medir (Isaac: "lo miramos luego"); ~30 page-on/s bajados con NVGA 0.6.24/0.6.26; PAT WC (B10) validado 12-dic (subida 3,5→6,3 GB/s, escena 156→174 FPS); P3 directo (GPU copia de las páginas de la superficie) por defecto. 14-dic (nube): fetch `[[color(n)]]` sin copias (`NVG_FETCH_LOCAL=1`, falta K1) y pool atómico de NVGRM que crece. Falta medir D5 en la RTX. Sigue el límite real de P3: el driver pone pitch de 128 B y las IOSurfaces de WS vienen a 64 B, así que casi todas van por P3. Candidatos: copia por CPU de P3, WS que cae/reinicia, coste de CPU por command buffer (D5 #133 sin medir en RTX) | P0 | sí |
| 0.3 | Pantalla negra / cuelgue de WindowServer al cambiar la tasa de refresco | **ARREGLADO**: negro (NVGFB 0.1.8) y cuelgue en `finishTransactionQueue` (NVGA 0.6.27–0.6.29, K1 11-dic 22:45; ver K1-PLAN). Mantener B4 como regresión. Antes: sin causa. Hay que ver el modeset en NVGFB/DSP con el log del momento (nvgfb-flips, display-out). Salida de emergencia conocida: desenchufar HDMI | P0 | sí |
| 0.4 | Launchpad tumba WindowServer | Arreglo subido (0c3e1a4: la tabla del *hazard tracker* local crecía y dejaba punteros colgados; ASan lo reproducía). **Sin confirmar en GPU** (pendiente `nvgmetal_install.sh install` y probar) | P0 | sí |
| 0.5 | Xid 69 aislado del Centro de Control (a los 28 s del arranque) | Visto 1 vez. Antes: SecurityAgent daba 8 Xid 69 (clase ce97, método 0x26c, dato 4). Sin causa; posible efecto visual que falta | P1 | sí |
| 0.6 | "A WindowServer le falla un shader" (efecto visual) | Sin identificar cuál; en el último arranque no falló. 258/258 funciones compilan en CPU, pero eso no prueba GPU | P1 | sí |
| 0.7 | WindowServer: la tesela inferior derecha de una capa 1920x1080 no se crea (`newTiledTexture` 896x56, offset 7868416) | La imagen lineal pide `bytesPerRow*alto` = 430080 B y el buffer deja 425984 B (la última fila solo necesita su ancho). Era 1 de 8 antes del arreglo del modo de almacenamiento (K1 12-dic). En el mismo arranque: 2 `RM_MAP_MEMORY_DMA` 0x1f (`gpu_vaspace.c:1801`) al importar IOSurfaces de 2,6 MB; el import salió bien después | P2 | sí |

## 1. NVG-FBR (NVGFramebuffer)

| Pendiente | Detalle | Prio | K1 |
|---|---|---|---|
| Validar gamma/VRR/cursor/HDR-read | `nvgfbgamma=1`; lecturas ioreg y pruebas B5/B6 de `docs/K1-PLAN.md`. El MP242L es SDR y sin VRR (`nvgfbvrr` ya no hace falta) | P1 | sí |
| Notificador KAPI de NVKMS nunca se lee FINISHED | No bloquea (el evento FLIP_OCCURRED es el testigo). Pregunta de coherencia/mapeo de sysmem entre RMP y DSP | P3 | sí |
| DPMS-off sin validar en tarjeta | | P2 | sí |
| Emitir HDR | Solo se lee la capacidad (`nvg-hdr`). Falta superficie FP16/PQ y atributo IOGraphics; monitor SDR → no validable aquí | P3 | sí |
| Rotación, DSR, surround, multi-head, sueño/despertar | Sin código | P2 | sí |
| Cola de bloques VRAM por clase y borrado por copy engine | Hueco frente a la referencia | P3 | sí |
| DDC/I2C y retroiluminación | No los expone la KAPI de NVKMS (no aplica a este monitor) | — | — |
| Hotplug/EDID con otros monitores | Solo validado con el MSI MP242L | P2 | sí |

## 2. NVG-ACC (NVGAccelerator / NVGA)

| Pendiente | Detalle | Prio | K1 |
|---|---|---|---|
| Rutas tras AGDC: validar 0.6.18–0.6.20 al 100 % | La imagen llega, pero falta medir `pipe-transactions`, done-ok y 0 Xid en uso largo | P0 | sí |
| `NVGA_CAP_RMT` y enganchar pixconv/shapeSurface (P7) | Tras validar la apertura RMT por NVGA; PR #100 (RMP `nvgRmNewClient`) sigue **borrador contra main** | P1 | sí |
| nv12 plano 1 (una caché por IOSurface, §9.4) | Bloquea vídeo con copia cero; no bloquea escritorio | P1 | nube+sí |
| Perf bad-ring: valores reales de tracker/count del RM | Pendiente | P2 | sí |
| TODO(spec 08 §1) fbreg: campos de la display machine | Resuelto en §11.9 para 25G342/24G517; confirmar offsets en 24H241 con el K1 | P2 | sí |
| TODO T4 (A8 §12.5): comprobar elección de A8 en K1 | Sin hacer | P2 | sí |
| Desalojo de residencia (res2_evict_hook) | Hueco frente a la referencia; hace falta el registro de uso de MTL (4.3) | P2 | sí |
| Multi-GPU | Sin probar (solo 1 GPU) | P3 | sí |
| Pruebas de PerformanceStatistics (spec 08) | Sin hacer | P3 | sí |
| 2.º bind del mismo plano/proceso lo rechaza NVGA | Limita la ruta P2 (copia GPU) | P2 | nube |

## 3. NVG-MTL (NVGMetal)

### 3.1 Presentación / WindowServer (D1)
| Pendiente | Detalle | Prio | K1 |
|---|---|---|---|
| **VRAM -2 en WS** | Arreglos subidos (a6618bb recoger+reintentar; d5985e6 SPILLED + reserva 29 %; #178 P3 devuelve inactivas). Falta confirmar que ya no sale -2; si sale con la caché vacía, falta desalojo por residencia | P0 | sí |
| IOSurface imports rechazados | pitch 64 B vs 128 B del driver (77 rechazos, SecurityAgent BGR10A2); 0x80000002 si la reserva supera 2×. Cubierto por copia P2/P3, pero pierde rendimiento (ver 0.1/0.2). Solución real: modificador DRM con pitch explícito (#139 mide) | P1 | sí |
| `presentedTime` = 0 en los handlers | CA no marca el frame como mostrado; cruzar con flips/vsync de NVGFB | P1 | sí |
| ~~P2 crea una imagen por envoltorio (agota VRAM)~~ **Hecho** (`p2_find` en `nvg_present.c`: la imagen de la ruta de copia se comparte por superficie/plano/pitch y la caché libera las inactivas; `test_present`) | Hecho | nube |
| Compilar ObjC (NVGMTLPresent.m, frontal) en el Mac | La nube no compila ObjC; todo cambio de frontal "sin compilar" hasta pasar por el Mac | P1 | Mac |
| Sonda `nvgmetal_present` (formats, xproc) en GPU | xproc 5/5 en GPU hecho (15.º); formatos/ventana en el estado actual sin repetir | P2 | sí |

### 3.2 Selectores/SPI y caídas fuera de WS
| Pendiente | Detalle | Prio | K1 |
|---|---|---|---|
| iconservicesagent (×6): selector no implementado de CoreImage `CI::DAGPrecompiledKernels` | Red de reenvío SPI-STUB (30b2e75) ya no aborta y registra; falta leer en el log qué selectores faltan y responderlos | P1 | sí |
| mediaanalysisd: MPS recibe textura nil | Por import rechazado; mitigado por P3. MPSImage validación sin confirmar | P2 | sí |
| DockHelper `realloc` abort | `NVG_GUEST_HEAP_FATAL` (#158 sigue abierto contra m3; el símbolo ya está en el árbol). Sin confirmar en K1 | P1 | sí |
| Bits de `MTLFPConfig` (hoy 0) | Sin medir; SPI x10 responden pero no validados en GPU | P2 | sí |
| Capacidades honestas | Common1/Common2/BC/Tier2/MSAA/ARGBUF_TIER2/ICB_GPU esperan su primera ventana GPU para pasar a ON. Mac2 necesita Common3→ICB. Metal3 NO (falta `VK_EXT_mesh_shader`). ASTC nunca. Un juego puede descartar un device sin familia Mac | P2 | sí |
| Metal 4 | **No aplica a este objetivo**: `MTL4*` existe solo en macOS 26 y el Mac está en Sequoia 15.8.3 (24H241); queda lo hecho (`MTL4CommandAllocator`/`ArgumentTable`), sin anunciar. Se retoma si el objetivo pasa a Tahoe | P3 | — |

### 3.3 Registro de uso y paginador de VRAM (en curso hoy)
| Pendiente | Detalle | Prio | K1 |
|---|---|---|---|
| ~~Registro de uso por textura (grabado/en vuelo)~~ **Hecho** (#185: pins por command buffer `nvg_cb_pin`, migración asíncrona en `nvg_texture.c`; opt-in `NVG_PAGER=1`, `test_pkg_pager.sh`) | Hecho | nube |
| Migración VRAM↔sistema con reescritura de descriptores | Enganchada en #185 (opt-in `NVG_PAGER=1`; con `pageable_device_local_memory` del driver, #187, es solo respaldo); falta medirla en GPU | P1 | sí |
| Puerta suave de VRAM (`NVG_VRAM_GATE=1`) | Hecha, apagada; no activar en WS en el primer K1 | P2 | sí |

### 3.4 Sincronización (D6) y render
| Pendiente | Detalle | Prio | K1 |
|---|---|---|---|
| Sección "apple" de `nvgmetal_sync` (MTLSharedEvent) en GPU | Sin ejecutar | P2 | sí |
| Objeto RM que exporta el timeline OPAQUE_FD (NVGA_HOLD_ARM_FD); ¿SET_VALUE dispara el waiter de NVKMS sobre el import del semáforo? | Abierto | P2 | sí |
| `signalEvent/waitForEvent` de MTL4 | Sin anunciar | P3 | nube |
| Pitch/ICB, mesh nativo, argument buffers Tier2, sparse/tile/ASTC | Diseñado; parte sin validar en GPU (`xnu-nvg-astc-sparse-tile`, malla nativa) | P2 | sí |
| Paquetes del juego: Asphalt 8+ y Angry Birds | **Angry Birds K1 OK 14-dic** (pantalla completa, vídeo, estrellas). Asphalt 8+ sin ejecutar | P2 | sí |
| Caché de pipelines por app / MTLBinaryArchive | Hecho en host; sin medir en GPU | P3 | sí |
| ~~`test_render.c:1006` (UChar3, visibility_buffer UBSan)~~ **Hecho**: `test_render` 8743 checks, 0 fallos, sin errores de UBSan/ASan (12-dic, `test_core.sh` rc=0) | Hecho | nube |
- **MetalTest en K1: estado actual 2 FAIL (`math_precision`, `tessellation_quad`)**; los otros tres pasan desde el K1 11-dic 22:45. Primera pasada (11-dic, k1-results/metaltest-20261211): 17 PASS, 5 FAIL, 4 no soportadas, y metalfx_spatial aborta el proceso.
  - **K1 11-dic 22:45 (NVGA 0.6.29, NVGFB 0.1.11, k1-results/metaltest-20261211-224309)**: PASS int64_math, dispatch_nonuniform_shapes (bigGrid troceado), texture_buffer_offsets (texel buffers en GPU, `NVG_TEXEL_BUFFER=1`); FAIL math_precision (opcode 0xe2a = DSETP con operando uniforme, nvdisasm: ahora admitido, junto con F2F.F64.F32 0xd10, UPOPC 0x2bf y ATOMG.CAS 0x3a9 de un segundo corpus de 200 formas; sin validar en GPU) y tessellation_quad (`step function 4` = perPatchControlPoint, sin runtime de teselación).
  - math_precision: opcode 0x310 = F2F (f32↔f64), nombrado por nvdisasm 13.5.37 sobre palabras de ptxas; se añaden además PRMT, IMNMX, FCHK, ATOMS, UMOV, MUFU (inmediato), SHFL, REDG (clase 2), FLO, POPC y DMUL (reducción de sinf/cosf/tanf) a `nvg_s3_opclass.h`. Falta K1 para confirmar que no aparece otro opcode (el error ahora imprime la palabra de 128 bits).
  - int64_math (K1 11-dic 17:37): el NVuc volcado (3 1 69 23 55 83 58 57 33, stage 5) llama con CALL.REL a tres subrutinas (división/resto de 64 bits de libdevice); las secciones 23/55/58/83 ya se admiten en compute (nvg_s3_blob.c). Sin validar en GPU: el estado de un compute con CALL.REL se compara con el export del driver en el próximo oráculo.
  - metalfx_spatial: MetalFX recibe `nil` de `newFunctionWithName:` o de la biblioteca y Apple aborta (aserción en `setComputeFunction:`); ahora cada fallo se registra (biblioteca rechazada, función ausente o de tipo no leído). Causa sin determinar hasta el K1.
  - dispatch_nonuniform_shapes: **resuelto en código** (sin validar en GPU). Las tres pasadas del K1 11-dic 17:37 fallan igual en `index 8928: got 0 expected 8929`, que no es de las regiones: es `bigGrid` de la misma prueba (2 x 70000 grupos, `checkU(..., i + 1)`); 8928 = 2 x 4464 y 4464 = 70000 - 65536: el hardware toma la dimensión y en 16 bits. `dispatch()` ahora parte cada región en tajadas de `maxComputeWorkGroupCount` con su `group_base`/`thread_base` (nvg_device.c; prueba 2b de test_device con 2 x 70000 grupos). El dispatch indirecto con y > 65535 escrito por la GPU no se parte. La instrumentación `NVG_REGION_DEBUG`/`region_probe` se quitó.
  - texture_buffer_offsets: pb47 (K1 11-dic 17:37) midió que con `VK_EXT_mutable_descriptor_type` en 32+n ({SAMPLED_IMAGE, UNIFORM_TEXEL_BUFFER}) y 480+n ({STORAGE_IMAGE, STORAGE_TEXEL_BUFFER}) las **huellas del layout no cambian** (compute 0d2611a5200dfc98, gráficos 539be6755f7e8500): las reglas medidas siguen valiendo; solo 65 reglas de 5 contextos nuevos se añadieron a rules.txt (compute y gráficos). Con bandas texel nuevas (256+n/320+n) la huella cambia y habría que remedir todo: descartado. **Runtime hecho** (sin validar en GPU, opt-in `NVG_TEXEL_BUFFER=1`; `tools/k1_metaltest.sh` lo activa): layout mutable y piscinas mutables en nvg_device.c, `NVG_TEX_BUFFER` con `VkBufferView` (nvg_texture.c `texel_buffer_new`), uso texel en todos los buffers, escritura `pTexelBufferView` por binding en el hook de texturas, hazards con el rid del buffer; prueba `test_pkg_texel.sh` (lavapipe, un kernel lee un buffer y escribe otro). Falta comprobar en GPU que el record de air2nvvm para `texture_buffer` en 32+n/480+n coincide (no por banda), `newTextureWithDescriptor:offset:bytesPerRow:` en NVGMTLTextures.m y comprobar que air2nvvm emite el record de buffer en 32+n/480+n.
  - tessellation_quad: **estados medidos (K1 11-dic 22:45, pb48 con 20 pipelines)**, ya en `nvg_s3_state_tess_control/eval` y probados contra los 40 exports (`test_s3_state.c`): control (stage 6, clave slot 3): +0x004=4, +0x008=0x202, +0x00c=0x901 (+0x2dc=5 si carga de memoria global); evaluación (stage 7, slot 4): +0x004 por dominio (triángulos 4, quads 7, isolíneas 0x8e7a), +0x008 por espaciado (equal 0x202, impar 0x8e7b, par 0x8e7c), +0x00c por sentido (horario 0x900, antihorario 0x901), +0x010=1 en modo punto; patch/varyings/puntos de salida no cambian palabras. Secciones: las del vertex (45 53 54 55 58 83). **Runtime, 12-dic**: hecho en el núcleo (#198 layout ancho opt-in `NVG_TESSELLATION=1` y oráculos pb50/pb51; #199 `drawPatches`, pipeline PATCH_LIST, `perPatchControlPoint` = tasa por vértice, factores half y escala por push, rechazos de pow2/por instancia/patchStart≠0/patchIndexBuffer/perPatch; `test_tess` en lavapipe). **Falta** (necesita los datos de pb50/pb51 y GPU): reglas del layout ancho, TCS y VS de paso generados por air2nvvm (el TCS convierte los half de Metal y escribe los niveles Vulkan; la post-tess vertex function ya sale como etapa 7), `nvg_s3_tess_pipeline` de 4 etapas con claves donadas por contenido, y las ediciones del frontal ObjC (sin compilar en la nube).

## 4. NVG-AIR (AIR → NVVM → S3)

| Pendiente | Detalle | Prio | K1 |
|---|---|---|---|
| Las 258 funciones de WS compilan en CPU: **ninguna probada en GPU en 24H241** | Medir con `ws_pipelines` en K1 + sondas de pipeline | P1 | sí |
| Tablas de saltos (secciones 0x10/4624) en compute y vertex | Solo fragment; compute cambia palabras sin atribuir | P2 | sí (nvdisasm nube) |
| Constantes de función de estructura/array | Metal solo admite constantes escalares y vectoriales (`[[function_constant(n)]]` sobre struct/array no compila en Apple), así que el rechazo es correcto; sin trabajo pendiente | — | — |
| ~~Atómicos de threadgroup: solo add/sub/load/store~~ **Hecho 12-dic** con pb49 (K1 22:45, 52 shaders, memoria compartida y buffer dan las mismas palabras, resultado usado o ignorado da la misma llamada): xchg 0, add 1, and 3, or 5, xor 6, max con signo 7, min con signo 8, max sin signo 9, min sin signo 10, cas 14 (palabra = op<<16\|1; en cas el 2.º argumento es el valor nuevo y el 4.º el de comparación). air2nvvm los emite (`check_tg_atomics.sh`, fixture `tg_atomics_ops.ll`); tabla en `results/620.70.06-sm120/dialect/pb49-atomic-op-words.txt`. Float y 64 bits en compartida siguen rechazados (sin medir); ops 2 y 4 sin ver. Falta validar en GPU | Hecho | K1 |
| Fetch `[[color(n)]]` por copias (#180) | Sin MSAA; sobrescribe el binding de la app en ese slot; sin GPU | P2 | sí |
| 13 `tile_*` (imageblock) pasan por gemelos no-tile | Wrapper compute de la referencia solo haría falta para juegos; sin decidir | P3 | — |
| Blend premultiplicado desde pb44; spills en fragment grandes | Vigilar | P3 | sí |
| Precisión ULP (#20/#176): `metal_math` | Fusionado, host OK, sin GPU en 24H241. PR #20 queda abierto como borrador (superado). Decisión de Isaac: Metal estricto por defecto, aproximado experimental por app | P2 | sí |
| `static_init air.convert.f.f32.u.i1` (VT) y FC sin definir = 0 | Visto en el 29.º; confirmar corregido | P2 | sí |

## 5. NVG-RMP (NVGRM)

| Pendiente | Detalle | Prio | K1 |
|---|---|---|---|
| **Cuelgue en detach de XnuNvgRM** ("stalling for detach"), también al apagar | Sin spindump nunca: hay que correr `sudo spindump -notarget 10` en el próximo cuelgue. Informe: `/mnt/project-files/shutdown-stall-1528-disco-fork.txt` (IOServiceTerminateThread, sin frames xnu-nvg). Causa probable en el close de XnuNvgRMT (#100 `nvgRmNewClient`) | P0 | sí |
| Pánico `IODeviceMemory::metaClass` (arreglado 73f264f); auditado, ningún otro `metaClass` por cast | Confirmar tras arranques largos | P2 | sí |
| 18 desmontajes sucios APFS en 13 h | Isaac pidió dejarlo; el riesgo son los apagados forzados con pantalla negra y pánicos (los dos de 01:19/01:21 corregidos en 0.6.14). **Mínimos reinicios**. Sin IOMMU en AMD: un fallo de driver podría escribir fuera | P2 | — |
| ASPM L1 (plan hecho, sin enganchar), RTD3 (exige `_PR3`, portátil), PAT write-combining (por defecto desde el 12-dic; `nvgpatwc=0` apaga) | Leer `xnvg-pat` / `xnvg-pcie` primero | P2 | sí |
| BAR1 de 64 MiB bajo K1 | Rendimiento de subida; PAT/ReBAR | P2 | sí |
| `fence_table`/`evwait`/`chan_note`/`dma` de la referencia | No aplican (contrato con NVK); equivalentes propios | — | — |
| Suspend/resume, reset, fault recovery físicos | Sin probar | P2 | sí |
| Política BAR1 grande arranque/apagado, DMA/IOMMU | Hueco | P3 | sí |

## 6. NVG-DSP (NVGDisplay / NVKMS port)

| Pendiente | Detalle | Prio | K1 |
|---|---|---|---|
| Coherencia de sysmem del notificador (ver 1) | | P3 | sí |
| Modos con la tasa de refresco (0.3) | NVKMS 620.70.06 sin modificar; sólo capa XNU | P0 | sí |
| Multi-head/hotplug con otros conectores | Solo HDMI→MP242L probado | P2 | sí |

## 7. Vulkan ICD, runtime y K1

| Pendiente | Detalle | Prio | K1 |
|---|---|---|---|
| Preflight real del ICD con `--with-real-icd` | Se detuvo por falta de `XnuNvgRM` en macOS normal; solo corre bajo K1 | P2 | sí |
| Loader Vulkan/lavapipe/validación en la CI y en el Mac | Muchos tests se saltan en macOS sin loader | P2 | Mac |
| 1,1 KB retenidos por ciclo de VkDevice en eglcore | Causa desconocida (hilo 3D) | P3 | sí |
| `xid` de SM/ZCULL; ZCULL sin prueba | | P3 | sí |
| ~~`test_present_xproc` falla~~ **Arreglado 11-dic**: no era Mesa, la prueba seguía la semántica antigua (c09a739: un escritor atascado ya no rechaza el command buffer, se lee tal cual y no se espera de nuevo). Prueba actualizada (39 checks) | Hecho | nube |
| ~~CI roja heredada (`test_render`, `ctl cpulock`)~~ **Arreglado 11-dic**: `test_render` tropezaba con el único peligro syncval intencionado (textura muestreada que es el attachment, GENERAL); `test_pkg_render.sh` lo admite. `test_core.sh`, accel/audio/gpusel/rm/ctl/nvgfb pasan en local (CI por confirmar tras el push) | Hecho | nube |
| Un `git push` a una rama sin prefijo `claude/` crea rama basura (`nvga-24H241`) | No se pudo borrar | P3 | — |

## 8. Pruebas de K1 planeadas (un solo arranque)

Lista y comandos: `docs/K1-PLAN.md` (fase B). Norma de Isaac: mínimos reinicios (APFS), exprimir los logs y atacar el máximo de problemas por arranque.
Pendiente de validar en ese arranque: gamma, cursor HW (0.1.7), VRR (no aplica), `nvg-hdr`, `xnvg-pat`, `xnvg-pcie`, puerta VRAM, `pace-*` (ver 2 y 5).

## 9. OpenGL (NVGGL, Zink) — hilo bloqueado a la espera de K1

| Pendiente | Detalle | Prio | K1 |
|---|---|---|---|
| GL1b/GL2 (Zink dibujando) | Esperan K1; Mesa 25.3.6 + Zink compila sin parches pero en darwin no hay libGL sin GLX/EGL: GL1 debe llamar al state tracker directamente | P2 | sí |
| GL3b: 968/975 miembros nombrados, 7 sin nombre | Política "todo o nada" por contexto; offsets privados GLEngine re-medir | P2 | Mac |
| Caps GL (limits y 5 structs de features sin medir) | `nvg_caps_dump` en K1 | P2 | sí |
| Nada de GL se anuncia hasta evidencia en GPU | | — | — |

## 10. Vídeo (NVGVideo / VideoToolbox) — hilo bloqueado

| Pendiente | Detalle | Prio | K1 |
|---|---|---|---|
| Ejecutar decode H.264/HEVC/AV1/VP9 en la RTX | Todo sin GPU; comparar framemd5; supuestos por confirmar en `metal/video/README.md` | P1 | sí |
| Registro VideoToolbox (plugin) | Obstáculo: sandbox de VTDecoderXPCService solo abre user clients de Apple (+system-graphics). Sonda K1: en proceso / servicio aparte / registro en cliente. Falta 2.º censo (factoría y tabla de métodos de un decodificador Apple) y que NVGA publique `NVGVideoDecode` | P1 | sí |
| Salida IOSurface sin copia (hoy parte del vídeo copia por CPU) | Límite NVGA nv12 plano 1 (2) | P2 | sí |
| Codificación: B-frames, multi-tesela, capas; registro VT del encode | `test_venc` es un doble, no produce flujo real | P2 | sí |
| 4:2:2/4:4:4, PAFF | Pendiente | P3 | — |
| VP9/AV1 en RTX 50: limitación indicada por la referencia | Verificar | P3 | sí |

## 11. Audio HDMI/DP y selección de GPU

| Pendiente | Detalle | Prio | K1 |
|---|---|---|---|
| Sonido real por HDMI/DP, pines HDA, mapa conector→pin, volumen | Núcleos y publicación hechos (PR #167); nada compilado de los kexts en Mac | P1 | sí+Mac |
| Selección de GPU con 2+ GPUs; enchufar a `isHeadless`/`isLowPower`/`IOFBDependentID` | Solo lectura (`nvga-gpusel`) | P3 | sí |
| Compilar NVGFB/`nvga_gpusel.cpp` y conformidad NVGRM del PR #167 | Hilo dijo "Mac inaccesible" | P1 | Mac |

## 12. Ray tracing (PR #169), DLSS/NGX, CUDA, Metal 4, HDR

| Pendiente | Detalle | Prio | K1 |
|---|---|---|---|
| RT en GPU (`NVGMETAL_RAYTRACING=1`): supuestos AS==buffer, winding, buffers CPU-visibles | Probado solo en lavapipe (607 checks). `air.intersect.*` ya medido (ABI nv_rq_*, #171, CI roja). Faltan kernel de conversión de instancias y GPU. **En pausa por Isaac** | P3 | sí |
| DLSS/MetalFX→NGX: SR funciona físicamente (ngx2a, stage149) | No repetido en esta rama; FG/MFG sin validar; no anunciar | P3 | sí |
| NGX: `LaunchNGXUpdater` hace pipe+fork+execvp en cada Init | Fuga de 2 fds corregida (#39); `__NV_SIGNED_LOAD_CHECK=none` no usar | P3 | — |
| CUDA/UVM: U4/U5/U6 PASS (12.º K1); U2 nube (#36, #45) | **En pausa** (foco escritorio+gaming). CUDA no es objetivo; sólo UVM mínimo | P3 | sí |
| NVML propio (`libnvg_nvml`) | Lecturas bajo carga, boost y ventiladores sin validar | P3 | sí |

## 13. Navegadores y apps

| Pendiente | Detalle | Prio | K1 |
|---|---|---|---|
| Safari no usa la GPU por su sandbox | Mismo problema que la referencia; sin ruta | P2 | sí |
| Firefox/Chromium/WebGL/WebGPU: matriz de apps sin hacer | | P2 | sí |
| Screen sharing / captura de WS (Firefox/OBS/Zoom): latencia sin medir | | P2 | sí |
| App de Claude/Electron no refresca (ver 0.1) | | P0 | sí |
| Juego Metal real (Asphalt 8+, Angry Birds Reloaded) | **Angry Birds Reloaded jugable (K1 14-dic)**; Asphalt 8+ pendiente; benchmark ~150 FPS honestos (metal3) | P2 | sí |
| WebGL (VSBM, cznull.com/tests/vsbm): **Firefox OK (K1 14-dic noche)**; Brave sigue fallando | Diagnosticado 14-dic (docs/historico/WEBGL.md): Chromium/Brave, tmpfile vetado por el sandbox (6214e14) y ANGLE apaga Metal en NVIDIA (8fe12a5), en tanda 0641 sin validar; Safari, sandbox veta mapear código de /Library/GPUBundles, `metal/install/nvgmetal_safari.sh` opt-in sin probar | P1 | sí |

## 14. Ramas y PRs

- Rama de trabajo e integradora: `claude/nvga-24H241`. `main` (39d51150) va muy por detrás: se lleva 24H241 a main cuando Isaac valide la paridad.
- Integrado y listo para borrar (12-dic): todas las ramas salvo la de trabajo; qué entró de cada una en [RAMAS-INTEGRADAS.md](RAMAS-INTEGRADAS.md) (incluida la pila CUDA/NGX, #194). Lo ejecuta Isaac: `sh tools/borrar_ramas_restantes.sh` (lease por SHA). Al borrar ramas se cierran los PR #20, #30, #100, #113, #158 y #163, cuyo contenido ya está dentro. Las 159 borradas el 11-dic y sus SHA: [docs/historico/RAMAS-BORRADAS.md](RAMAS-BORRADAS.md).
- Un `git push` a una rama sin prefijo `claude/` crea una rama basura que no se puede borrar desde la nube.

## 15. Procesos y entorno (para no repetir)

- El Mac: compilar solo con Remote Control; ObjC y kexts **no se compilan en la nube**. Los comandos instalan desde `/Users/ike/xnu-nvg`; `restore` existe para NVGMetal, NVGA y NVGFB (volver a `nvgfb-015` si 017 deja negro).
- Boot-args K1 mínimos: `-v xnvg=1` (más `xnvgbar1=0x7c00000000`; ver K1-PLAN). Stick con `k1uvm-acc` (RMP #100); con `k1uvm-zero` WS no tiene ICD.
- Reglas permanentes: nunca simular GPU/RM/fences/extensiones; no quitar validaciones; no parchear libs NVIDIA; no copiar código de la referencia (PolyForm NC), solo guía de comportamiento.
- `lldb` en el K1 abre ventana de admin: no usarlo. No relanzar con `relogin` para F4: WS no reinicia.
- Sin credenciales GitHub en el Mac: push desde la nube o Isaac.
- Cifras de paridad (RMP ~90, FBR ~85, ACC ~72, MTL ~76) son estimaciones estructurales, no validación.

## 16. Hilos resueltos y qué dejaron colgado

| Hilo (resuelto) | Pendiente que dejó |
|---|---|
| Primer arranque con NVGRM propio | Detach XnuNvgRMT (5), Xid 69 SecurityAgent/Control Center (0.5), FC sin definir (4), `k1uvm-acc` obligatorio |
| Reemplazar NVRMFB con NVGFramebuffer | Notificador sin FINISHED (1), DPMS-off, HDR, rotación, multi-head |
| Reemplazar NVAccel con NVGAccelerator / Reescribir NVAccel en sala limpia | RMT en NVGA (2), nv12 plano 1, perf bad-ring, multi-GPU, residencia |
| Sincronizar apps con WindowServer / Presentar WS sobre NVG-MTL / Preparar WS sobre NVGMetal | presentedTime 0, VRAM -2 (3.1), imports rechazados, apps que no refrescan (0.1) |
| Arreglar la caída de DockHelper | #158 sin confirmar en K1 |
| Anunciar capacidades honestas | Todos los claims "pendientes de GPU" (3.2) |
| Implementar texturas/samplers/heaps | Filas compactas de `newTextureWithBytesNoCopy` sin verificar en GPU; PR #113 |
| Implementar ray tracing | RT en GPU, kernel de instancias |
| Añadir AV1/VP9 y codificación | Encode real sin GPU |
| Añadir audio HDMI y selección de GPU | Sonido real, 2 GPUs |
| Analizar precisión ULP | #20 abierto, GPU en 24H241 |
| Incorporar CUDA, RT y DLSS / Analizar libcuda / Integrar UVM | Todo en pausa |
| Diseñar ASTC, sparse y tile | ASTC no soportado; sparse/tile sin GPU |
| Llevar lo estable a main | main atrasado respecto a 24H241 |
| Cerrar la fuga del actualizador de NGX | Hecho (#39) |
| Validar MetalTest en el driver propietario | Solo diagnóstico, sin plugin de la referencia |
| Auditar nvdriver / Redactar informes / Instalar NVGMetal en GPUBundles | Sin pendientes propios |

## 17. Boot-args y normas vigentes (11–12-dic)

- Norma 11-dic 21:26Z: adaptar, no reimplementar ([ADAPTADORES.md](../ADAPTADORES.md)); candidatos a sustituir = fetch por copias → `VK_KHR_dynamic_rendering_local_read` y paginador propio → `pageable_device_local_memory` (el segundo ya cableado y apagado: `NVG_PAGEABLE=1`, falta la reserva de VA que el K1 dirá).
- Norma 12-dic 03:31Z: lo que escribimos nosotros (Claude) en el driver de referencia se puede usar directamente; lo de la referencia sigue siendo solo guía (PolyForm-NC). Distinguir por autoría antes de traer código.
- **Boot-args reducidos**: `xnvg>=1` enciende NVGA/NVGAccelerator/NVGFB; `nvgfbearly`, `nvgahold` y `nvgadesk` son por defecto (`=0` los apaga). Validado y por defecto desde el K1 del 12-dic: `nvgpatwc` (B10; `=0` apaga; subida 3,5→6,3 GB/s, CB vacío 94→77 µs, escena 156→174 FPS). Opt-in hasta validarse en K1: `nvgfbgamma` (B5), `nvgace`, `NVG_VRAM_GATE`, `NVG_PAGER`, `NVG_PAGEABLE`, `NVG_TEXEL_BUFFER`.
- **Reserva del 29 %** (copiada de la referencia): sustituida por el gestor de memoria unificado (#186, bajo demanda, pool de ≤2 bloques); `NVG_WS_RESERVE_MB` sigue como único override.
