# Cobertura funcional frente a Fable

Medición de cobertura por familias funcionales, con estado sustentado en el árbol de trabajo de `xnu-nvg` (`chatgpt/independence-stage1`) y comparación de solo lectura contra `TheFormidable/nvidia-macos-driver` rama `fable`, commit `7ae653dbff8efc919f5f09c115683eba42e2ce5b` (README release 2 / 3.0.20). La referencia declara una sola máquina de prueba: Ryzen 5 5500 + RTX 5050, macOS 26.7.3. Sus afirmaciones no son evidencia de xnu-nvg.

## Cómo leer la matriz

- **Código**: existe una ruta propia identificable en xnu-nvg. Esto no afirma compatibilidad completa.
- **Host/build**: hay compilación y/o pruebas CPU registradas en esta rama. No demuestra ejecución en la GPU.
- **Hardware**: solo se marca cuando existe una prueba física trazable de esta reconstrucción. Esta revisión no valida en K1 el escritorio completo del HEAD actual.
- Los recuentos de checks son aserciones de tests, no líneas cubiertas ni porcentaje de paridad. “Parcial” y “pendiente” significan que no se ha demostrado equivalencia funcional del fork.

## Matriz

| Familia anunciada por Fable | Cobertura propia en xnu-nvg | Evidencia y faltante concreto |
|---|---|---|
| Metal compute y escritorio | **Parcial — código + host; hardware no** | NVGMetal, AIR→NVVM→compilador NVIDIA y ejecución Vulkan propia están en `metal/`, `research/nvvm_graphics/` y `native/`. Host: núcleo Metal 3195 checks; build independiente completo. Sigue pendiente abrir pipelines y comprobar el escritorio/aceleración en K1. No hay Metal 4 equivalente completo. |
| Metal 4 (Fable reporta 161 definiciones de métodos en `NVMTLMetal4.m`) | **Parcial inicial — compilación; no anunciada** | xnu-nvg implementa `MTL4CommandAllocator` y `MTL4ArgumentTable`, sus factories, límites y setters de recursos/direcciones en `metal/frontal/NVGMTLMetal4.m`. La tabla aún no se consume desde un encoder MTL4. El bundle frontal compila sin warnings; 336.830 checks de capacidades mantienen `supportsFamily:Metal4` en `NO`. Faltan cola, command buffer, encoders y compiler; runtime Metal 4 sin validar. Las 161 son definiciones Objective-C de Fable, no un conteo validado de APIs públicas. |
| Texturas, render y sincronización Metal | **Parcial — código + host; hardware no** | Hay paquetes de texturas, render, heap/argument buffers, presentación y sync en `metal/core`, `metal/frontal` y `metal/docs`; parte de la suite host valida reglas/serialización. Persisten capacidades explícitamente rechazadas o condicionadas a sonda RTX: ICB, ciertas APIs de función, shared events y rutas de presentación/coherencia. |
| Constantes de función AIR | **Parcial; escalares y vectores fijos implementados y probados en AIR real** | `air2nvvm.cpp` pliega escalares y vectores fijos mediante `--fc`; estructuras y arreglos siguen rechazados. La prueba nueva compila AIR con Apple's Metal compiler y verifica que un vector ordenado, otro reordenado y el scalar splat producen GLVC distintos. Falta constatar la ruta de pipeline en GPU. |
| OpenGL acelerado con Zink/NVK | **Pendiente** | xnu-nvg excluye NVK/NAK de producción. Su OpenGL de Apple puede usar NVGMetal, pero eso no implementa la ruta Zink de Fable ni da compatibilidad de GL acelerado para apps. Habría que diseñar/probar una ruta propia compatible con el backend oficial; no se portará NVK/NAK. |
| Vulkan para aplicaciones | **Parcial — código/build; ejecución hardware no** | Runtime ICD propio sobre bibliotecas NVIDIA oficiales, sin MoltenVK/NVK. Hay cobertura de capacidades y pruebas CPU; pruebas del loader Vulkan se omiten en el host actual por falta de headers/loader. Faltan despacho físico y corpus de conformidad de apps. |
| Colas, fences, recuperación de canal y uploads asíncronos | **Parcial — código + host; hardware no** | NVGRM/NVGAccelerator/NVGMetal propios cubren colas, fences, buffers y varias reglas de recuperación. Harnesses host pasan, pero no prueban semáforos/fault recovery reales bajo carga de GPU ni equivalencia con los escenarios de Fable. |
| ZCULL y write-combining/PAT | **Parcial / hardware no** | Hay soporte/investigación en el runtime y medición de PAT en el roadmap; falta una prueba de ZCULL y una medición reproducible de upload/CPU en K1. |
| DLSS / MetalFX / Frame Generation | **Parcial — experimental** | Existe integración NGX/DLSS y pruebas históricas en otras configuraciones/stages; en esta reconstrucción independiente el puente MetalFX→NGX y la ruta RTX requieren validación. No se cuenta como paridad funcional hasta repetir en la rama y hardware objetivo. |
| Screen sharing, capturas de WindowServer y clientes CPU | **Parcial — código/host; E2E pendiente** | Hay ABI y código de superficies/captura en NVGAccelerator y módulos Metal propios, pero no se ha medido el bloqueo de WindowServer al leer capturas desde Firefox/OBS/Zoom. Falta la latencia y espera que el fork publica. |
| Monitoring, NVML y políticas de energía | **Parcial — código/host** | Hay `libnvg_nvml` y módulos de telemetría; app NVMetrics y controles de ventilador no son parte de xnu-nvg. Boost, sleep con VRAM retenida y caché GPU requieren pruebas por hardware; las herramientas de instalación/monitorización separadas de Fable no cuentan como código de driver. |
| Selección de GPU, GPU primaria automática y sistemas híbridos | **Parcial — núcleo + host (56 checks); hardware no** | `kernel/gpusel`: política de primaria (arranque, monitores, discreta, forzado `nvg_gpu=`), estabilidad con retención, recuperación sin monitor, peticiones y registro por proceso; NVGA publica el censo en `nvga-gpusel` (solo lectura). Falta probar con 2+ GPUs y enchufar la decisión a `isHeadless`/`isLowPower`/`IOFBDependentID` y a un registro real por proceso. Ver `kernel/gpusel/docs/GPUSEL-00-diseno.md`. |
| Audio HDMI/DisplayPort | **Parcial — código + host (59 checks + conformidad NVGRM); hardware no** | `kernel/audio`: EDID→ELD v2, puertos por conector publicados por NVGFB (`nvg-audio`), despertar de la función HDA desde el RM (`nv_audio_dynamic_power`). Falta K1: leer pines HDA, mapa conector→pin, sonido real por HDMI y DP, volumen. Ver `kernel/audio/docs/AUDIO-00-diseno.md`. |
| Ray tracing, consultas HWRT y curvas | **Sin paridad demostrada** | El compilador y backend no anuncian una ruta RTX de ray tracing como capacidad disponible. No hay una sonda de hardware ni corpus de consultas/curvas que permita atribuir esta función al runtime propio. En curso (opt-in `NVGMETAL_RAYTRACING=1`, `metal/core/README-rt.md`): estructuras de aceleración (build/refit/copy/compact) validadas en lavapipe; falta la GPU y la traducción de `air.intersect.*`. Curvas y movimiento se rechazan con motivo. |
| VideoToolbox encode/decode | **Pendiente de paridad demostrada** | Avance 10-dic: `metal/video/` (NVGVideo) decodifica H.264 y HEVC (8/10 bits, 4:2:0) sobre Vulkan Video del driver 620.70.06 con pruebas de host contra ffmpeg (parsers, DPB, backend contra un doble del driver). **Sin ejecutar en la GPU**. Avance 10-dic (hilo AV1/VP9/codificación, PR #175): decodificación AV1 y VP9 (parsers contra `ffmpeg trace_headers`, backend contra el doble) y codificación H.264/HEVC/AV1 IPPP (`nvg_venc`, doble del driver); ambas **sin ejecutar en la GPU**, con los supuestos por confirmar en `metal/video/README.md`. El registro en VideoToolbox y la salida IOSurface sin copia siguen pendientes. Antes: El proyecto documenta módulos de vídeo opcionales/runtime y dependencias Vulkan, pero no hay en esta medición una ruta VideoToolbox encode/decode integrada y validada en xnu-nvg. Debe tratarse como brecha hasta demostrar sesiones reales; VP9/AV1 de RTX 50 conserva la limitación indicada por Fable. |
| Firefox/Chromium, WebGL y WebGPU | **Parcial por backend; matriz de apps pendiente** | Metal/Vulkan propios pueden servir a clientes compatibles, pero no hay evidencia de que los procesos de navegador, sus sandboxes y WebGPU funcionen como en Fable. Safari requiere una ruta distinta y tampoco se declara acelerado aquí. |
| Instalación, selección de kit y soporte macOS 10.7–14 | **Fuera del alcance validado** | El árbol no aporta paridad demostrada con el empaquetador de una sola entrega ni con kits por versión. No se compilan ni arrancan aquí esas combinaciones de SDK/KDK; no se atribuye soporte por tener código legado. |
| Instalación, firma/AMFI y recuperación | **Fuera del alcance de esta reconstrucción** | xnu-nvg desarrolla componentes propios y no replica el instalador de Fable, su registro de aprobación de kexts ni el flujo opcional AMFIAnchor. Esta diferencia de distribución no equivale a una brecha de renderizado, pero impide afirmar paridad del producto completo. |
| NVMetrics, UI de monitorización y control de ventiladores | **Fuera del repositorio** | xnu-nvg contiene telemetría y `libnvg_nvml`; no incluye la aplicación NVMetrics ni afirma equivalencia de su UI, políticas o control experimental del ventilador. |
| CUDA | **Sin paridad; no se atribuye a Fable** | Fable declara expresamente que no ofrece CUDA. xnu-nvg tiene trabajo propio de CUDA/UVM en etapas separadas, pero no es requisito para igualar una función que Fable no ofrece. |

## Inventario por componente

El fork organiza sus funciones de producto en más componentes que las extensiones de kernel. Esta tabla evita equiparar “kext independiente” con una función de usuario: Metal, Zink y Vulkan son plugins/runtimes; NVMetrics es un producto compañero. Las etiquetas de estado se basan en fuentes localizadas en este checkout, no en nombres de carpetas.

| Componente del fork | Cobertura identificada en xnu-nvg | Validación que falta para paridad |
|---|---|---|
| NVRM / gestión de GPU | Implementación XNU/RM independiente, GSP, canales, memoria, DMA, interrupciones y recuperación con suites host | Arranque y carga sostenida en K1; fault recovery, reset y suspend/resume físicos |
| NVFramebuffer / display | `kernel/nvgfb` y `kernel/display`; pruebas host de modos, asignación, registro y hotplug | Conector/EDID/modos, cursor, backlight, DPMS, hotplug y audio en K1 (el audio tiene núcleo y publicación, ver arriba) |
| NVAccelerator | `kernel/accel` y `kernel/accel/rm`; ABI de superficies, colas y registro del framebuffer con harnesses host | WindowServer real, multi-head, screen sharing, IOSurface import/export y recuperación bajo carga |
| NVGMetal | `metal/core`, `metal/frontal`, shader compiler AIR→NVVM y probes compute/render/texture/presentation/sync | Ejecutar todos los probes sobre RTX 5050 y probar apps/WindowServer; MTL4 sigue como interfaz parcial y no anunciada |
| OpenGL/Zink | GL0 hecho en `gl/` (techo de reclamos medido y entrada Vulkan para Zink, pruebas de host); sin backend OpenGL de producción: no se incluye Mesa NVK/NAK. Diseño y fases en `gl/docs/00-diseno-gl-zink.md` | Decidir/implementar una traducción propia compatible con el backend oficial o registrar incompatibilidad; no portar NVK/NAK |
| Vulkan ICD | ICD y loader bridge propios sobre la ruta NVIDIA oficial, con pruebas de preflight y host | Loader Khronos presente, conformidad, swapchains y ejecución física de aplicaciones |
| NGX / DLSS / MetalFX | Trabajo experimental separado; no equivale todavía al servicio de escalado/interpolación que publica Fable | Integración RTX real, calidad, frame pacing, compatibilidad de versiones y consumo de VRAM |
| Vídeo / VideoToolbox | No se verificó un componente xnu-nvg equivalente en la ruta de producto activa | Decode/encode por hardware con clientes, sandbox, formatos y límites de la RTX probados |
| Telemetría / NVML / energía | `libnvg_nvml` y telemetría propia; sin equivalente de la app NVMetrics | Lecturas bajo carga, selección multi-GPU, boost, ventiladores y sleep/wake en el equipo objetivo |

La referencia es el README y el índice de documentación de Fable, leídos en `fable` (`README.md`, blob `69f7fbafd4d22c53ce262f649f8784a49bbc7dde`; `docs/README.md`, blob `460e64dba3d4878324e77bf9910b793bb6e5ef4e`) junto con el commit fijado al inicio. La tabla compara el alcance de producto anunciado; no implica que cada afirmación de Fable haya sido verificada independientemente.

## Avance 11-dic: huecos de los cuatro kext (hilo "Completar NVG-RMP, FBR, ACC y MTL")

Todo con código propio, usando el fork solo como guía de comportamiento. **Solo pruebas de host; nada probado en la GPU.** Lo que depende de hardware queda **apagado por defecto** hasta que un K1 lo ejecute.

| Kext | Hueco del fork cerrado | Dónde | Estado por defecto | Pruebas de host |
|---|---|---|---|---|
| NVG-FBR (NVGFramebuffer) | Gamma (LUT de salida, formato nvidia-drm, dos ranuras, un fallo conserva la anterior), cursor por hardware (plano A8R8G8B8 premultiplicado, mover = solo posición), VRR, escala de gamma por canal (CoreDisplay), suelo de reserva 4K y ajuste de EDID tardío | `kernel/nvgfb/src/nvgfb_gc.c`, `NVGFramebuffer.cpp` | gamma `nvgfbgamma=1`, cursor `nvgfbcursor=1`, VRR `nvgfbvrr=1`; escala de gamma siempre | `host/test_gc.c` 100 checks + 452 del núcleo |
| NVG-MTL (NVGMetal) | Puerta suave de VRAM: con `VK_EXT_memory_budget`, una imagen que no deje margen (1/16 del presupuesto, 64-512 MiB) va a memoria de sistema antes de que el driver la rechace | `metal/core/nvg_vramgate.h`, `nvg_device.c`, `nvg_texture.c` | apagada; `NVG_VRAM_GATE=1` | `test_vramgate.c` 18 checks |
| NVG-RMP (NVGRM) | Veredicto de la tabla PAT del CPU (¿el write-combining de BAR1 es real? las tablas "fix PAT" de AMD dejan la entrada 6 en UC-); publica `xnvg-pat`; `nvgpatwc=1` repone la entrada 6 a WC en todos los CPU | `kernel/xnu/include/nvxnu_pat.h`, `kpi/nvxnu_kpi_xnu.c` | solo lectura y registro; escribe con `nvgpatwc=1` | `host/test_pat.c` 25 checks |
| NVG-ACC (NVGA) | Ritmo de las lecturas RM de la telemetría: una lectura lenta (> 500 ms) pausa 20 s, tres seguidas la paran hasta el reinicio (un firmware sin respuesta ya no sujeta los cerrojos del RM ni frena el apagado) | `kernel/accel/kext/nvga_fam_perf_core.c` | activo | `test_nvga_fam_perf` 259 checks |

Segunda tanda (11-dic), igual criterio (código propio desde las especificaciones PCIe/CTA-861; solo host):

| Kext | Hueco cerrado | Dónde | Estado por defecto | Pruebas de host |
|---|---|---|---|---|
| NVG-RMP | Enlace PCIe negociado frente a lo que soporta la tarjeta (x16 en ranura x4, Gen1), plan de ASPM L1 (capacidades + latencia aceptada por la tarjeta), tamaño de BAR por sondeo y rango asignado por el firmware, estado de ReBAR, máquina de estados de RTD3 (suspender, `_OFF`; `_ON`, reanudar) | `kernel/xnu/include/nvxnu_pcie.h`, `nvxnu_rtd3.h`, `kpi/nvxnu_service.cpp` | `xnvg-pcie` solo lectura; ASPM y RTD3 **sin enganchar** (necesitan K1) | `host/test_pcie.c` 260 checks |
| NVG-FBR | Capacidad HDR del monitor desde su EDID (bloque CTA-861 HDR Static Metadata, colorimetría BT.2020, luminancias) y los metadatos del infoframe; publica `nvg-hdr` | `kernel/nvgfb/include/nvgfb_hdr.h`, `src/nvgfb_hdr.c`, `NVGFramebuffer.cpp` | solo lectura; **no se emite HDR** (IOGraphics no tiene atributo público; falta superficie FP16/PQ) | `host/test_hdr.c` 31 checks |
| NVG-MTL | Política del paginador de VRAM: qué imágenes residentes pasan a memoria de sistema (LRU, no en uso ni en vuelo, protección reciente, forzado) y espera sin bloqueo tras el desalojo | `metal/core/nvg_pager.h` | **sin enganchar**: falta la migración de la imagen y la reescritura de su ranura (ver el paginador cableado más abajo) | `test_pager.c` 17 checks |

Además, arreglos de build de host heredados: inicializadores designados en `block_refused` (gcc/clang con `-Werror`) y el doble `nvg_s3_nvuc_unknown_kind` de `test_shader_cache.c`. `test_present_xproc` falla igual sin estos cambios con Mesa 25.2 (no tocado).

**Paginador de VRAM cableado (11-dic, tanda 4, solo host, apagado por defecto: `NVG_PAGER=1`).** Registro de uso por textura en NVGMetal: cada command buffer *fija* (`nvg_cb_pin`, `nvg_queue.c`) las texturas que sus encoders declaran (blits, atributo de render y resolve, `nvg_stage_set_texture`, y cualquier handle del heap bindless por `nvg_args_use`) desde que se graba, aun sin enviar, hasta que completa, falla o se descarta (antes de que `nvg_pq_retired` lo pase). El paginador (`nvg_texture.c`, "VRAM pager") solo mueve una raíz con memoria propia, tiling óptimo, 1 muestra, color, sin vistas ni exportación, con `pins==0`, `refs==2` (dueño + paginador) y sin uso en vuelo; `pins` y `moving` se cruzan con orden secuencialmente consistente (o el paginador desiste, o el pin espera y toma los handles nuevos). El movimiento es asíncrono: copia en una cola propia del paginador (nunca bajo `xmu`: la prueba encontró así un interbloqueo con los accesos de CPU), el cambio de imagen/vistas/ranura del heap (`nvg_args_heap_update_texture`) y del mapa de rid lo hace el handler de completado, y lo viejo se libera por `nvg_dev_defer_fn` cuando retiran los commits anteriores; nunca espera a la GPU. Se dispara desde `alloc_retry` y la puerta suave. Solo VRAM → sistema (como el fork: res2 evict). Prueba: `test_pkg_pager.sh` (`test_texture_pager.c`, 130 checks con ASan/UBSan y validación + sync validation: mueve con y sin copia, conserva niveles, respeta pins y vistas, destruye durante el movimiento, 3 hilos leyendo mientras otro desaloja; lavapipe tiene un solo tipo de memoria, así que la prueba quita el flag DEVICE_LOCAL para hacer de "sistema"). No validado en GPU real.

**Lo que sigue faltando frente al fork** (por kext, ver las tablas de arriba): NVG-RMP: tabla de fences y espera de eventos del RM (`nvrm_fence_table`, `nvrm_evwait`), notas de canal, política de arranque/apagado de BAR1 grande, DMA/IOMMU, enganchar ASPM/RTD3 (portátiles, K1); NVG-FBR: cola de bloques de VRAM por clase y borrado por copy engine, emitir HDR, DDC/I2C y retroiluminación, rotación y modos DSR/surround, sueño/despertar; NVG-ACC: desalojo de residencia y multi-GPU; NVG-MTL: Metal 4 completo (cola, command buffer, encoders, compilador), constantes de función de estructura/array, RT en GPU.

**Aplicabilidad de lo que falta** (revisión de la tanda 3): la tabla de fences y la espera de eventos del fork son el contrato de su kext con NVK (excluido), y nuestra pila ya tiene su equivalente (holds y event machine de NVGA, semáforos de timeline de NVGMetal); RTD3 pide `_PR3` (portátiles); DDC/I2C y retroiluminación no los expone la KAPI de NVKMS. Lo que de verdad queda es: migración de imágenes (falta registrar el uso por command buffer), emitir HDR (falta superficie PQ y atributo de IOGraphics), rotación/DSR/surround, Metal 4 completo, RT en GPU y todo lo que necesita K1: lista y comandos en `docs/K1-PARIDAD.md`.

## Validación host de esta revisión

Ejecutado el 10 de diciembre de 2026 en Intel x86_64, macOS 15.8.3, con Xcode SDK 26.2, OGKM 620.70.06, Vulkan-Headers 1.4.370 y LLVM 20.1.8:

- `bash tools/build-independent.sh test`: **PASS** (ABI, TLS, RMT, S3, NVML, NGI refusals y AIR→NVVM fixtures).
- `bash kernel/nvgfb/host/run_host_tests.sh ...`: **PASS**, 452/452 checks del core.
- `bash kernel/accel/host/run_host.sh ...`: **PASS**; core 247, eventos 154, presentación 143, rectángulos 121.949, registro 172 y familias de píxeles/geometría/RMC/performance.
- `bash kernel/accel/rm/host/run_rm_host.sh ...`: **PASS**; RM 128, copy engine 3.405, VA map 34 y performance RM 114.
- `bash kernel/display/xnu/host/run_host.sh ...`: **PASS**, 86/86; runner y stand-in KPI adaptados a Darwin.
- `bash kernel/xnu/host/run_conformance.sh ...`: **PASS**, 545/545; UVM connection y RM client también pasan, este último 629/629.
- `bash kernel/uvm/ukc/host/run_ukc_host.sh ...`: **PASS**; runner usa timeout compatible con Darwin.
- `bash metal/core/test_core.sh`: **PASS**, core 3.195, ejecución 3.212 y contenedor metallib 835 checks; claims 33/33 y selectors 32/32.
- `bash tools/build-independent.sh test --with-real-icd`: compiló la fachada NVIDIA, pero el **preflight real se detuvo** porque falta el servicio `XnuNvgRM` del arranque K1 independiente. No creó un `VkDevice`, no envió trabajo GPU y no cargó ningún kext.

Los tests Vulkan que requieren loader/lavapipe, validación Khronos o `/usr/include/vulkan` se saltaron: este macOS tiene headers fijados en `vendor-local`, pero no el loader Vulkan de Linux que esos scripts comprueban. Todo PASS anterior a la enumeración real es de host/CPU y fixtures; no valida escritorio acelerado ni hardware RTX.

## Prioridad de cierre

1. En K1, cerrar la ruta de pantalla/Metal base: arranque alternativo, modo, render, presentación, fences, multi-head y recuperación; no tocar EFI ni cargar kext sin autorización separada.
2. Cerrar ejecución real del Vulkan ICD y ampliar el corpus de shaders, render y presentación.
3. Resolver la ruta OpenGL como diseño independiente compatible con el backend oficial o declarar la brecha; NVK/NAK no entra en producción.
4. Validar captura de WindowServer, NGX/MetalFX, telemetría/energía, audio y vídeo como flujos de extremo a extremo.
5. Completar el inventario selector por selector de Metal 4; los wrappers no anuncian la familia mientras no exista un camino de ejecución comprobable.
6. Separar compatibilidad por versión de macOS, GPU y tipo de máquina; no extrapolar el único host que Fable reporta.

La rama `fable` se mantiene como referencia de requisitos y evidencia publicada. No se incorpora su código, NullMoth, Mesa NVK ni NAK al runtime de producción.
