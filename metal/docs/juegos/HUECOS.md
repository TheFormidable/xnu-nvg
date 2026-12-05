# P9: qué le falta a NVGMetal para Asphalt 8+ y Angry Birds Reloaded

Fecha: 2026-12-05. Base: `claude/nvgmetal-m3` en 00350a9 (con Render, Texturas, Sync, Presentación, Argumentos y
Capacidades ya fusionados). Los datos del juego están en [`datos/RESUMEN.md`](datos/RESUMEN.md). Se sacaron en el Mac
solo con CPU y lectura, sin abrir los juegos. El cruce con el frontal lo hacen dos scripts:
`metal/tools/juegos/nvgmetal_selectores.py` (qué define el frontal) y `metal/tools/juegos/cruce_nvgmetal.py`
(juego × frontal → [`datos/huecos.tsv`](datos/huecos.tsv)).

**Ojo:** que el frontal defina un selector no significa que funcione. Nada de esto se ha ejecutado aún en la GPU, y
la cobertura de shaders es solo de `air2nvvm --classify`, sin pasar por el compilador de NVIDIA. "sí" en la tabla
significa que una clase NVGMTL define el método y que este no se limita a rechazar.

## Resumen

| | Asphalt 8+ (objetivo, motor Jet) | Angry Birds Reloaded (humo, Unity 6) |
|---|---|---|
| selectores del driver que usa (x86_64, sin ambiguos) | 39 | 147 |
| de ellos sin método en NVGMetal o que solo rechazan | **0** | **22** (más 2 ambiguos: `architecture` y `setTessellationFactorScale:`) |
| propiedades de clases de Apple que el driver tiene que honrar ("rasgos") | 70 | 109 |
| shaders vistos (caché de Metal del usuario) | 324: 163 vertex, 161 fragment | 47: 20 vertex, 27 fragment |
| air2nvvm `--classify` | **324/324** | **21/47** (26 fragment rechazados, un único motivo) |
| cómo llegan los shaders | MSL fuente (XML del juego) → `newLibraryWithSource:` | MSL dentro de `data.unity3d` → `newLibraryWithSource:` / `newLibraryWithData:` |

Asphalt usa una API Metal de estilo GLES: CAMetalLayer, MSL compilado en marcha, pipelines de render con reflexión,
samplers, depth-stencil y blit. No usa cómputo, heaps, argument buffers, dibujo indirecto ni teselado. Ningún método
que llama le falta a NVGMetal. Sus huecos son de comportamiento, y el primero es bloqueante.

Unity cubre mucho más (cómputo, heaps, fences, teselado, texturas dispersas, rasterization rate maps, contadores), pero
no prueba lo que más importa a Asphalt: la reflexión de render y `presentDrawable:afterMinimumDuration:`.

## Huecos de Asphalt 8+, por orden de bloqueo

1. **Reflexión de render (P5 + P2), BLOQUEANTE.** Asphalt crea cada pipeline con
   `newRenderPipelineStateWithDescriptor:options:reflection:error:` y lee `vertexArguments`, `fragmentArguments`,
   `bufferStructType`, `members` y `bufferDataSize`. Es la forma de Jet de saber dónde escribir cada uniforme por
   nombre. Hoy `NVGMTLRender.m` devuelve `*reflection = nil` y lo anota en el log ("reflection was asked for and is
   not available yet"). Con nil, el juego no encuentra sus uniformes: en el mejor caso dibuja con constantes a cero,
   y en el peor se cae. Hace falta:
   - en air2nvvm, reflexión de los argumentos de vertex y fragment: buffers con `air.struct_type_info`
     (miembros, offsets y tipos), texturas y samplers, con sus índices;
   - en P5, construir `MTLRenderPipelineReflection` con `MTLArgument`/`MTLStructType`, o el `MTLBinding` moderno,
     desde esa reflexión, igual que ya hace con la de cómputo (`nvg_reflect`, PR #62).
   Angry Birds no lo usa, así que la prueba de humo no lo cubre. Qué trae el AIR de Asphalt para construirla: ver
   [`datos/reflexion.md`](datos/reflexion.md).
2. **Presentación por CAMetalLayer (P4 + NVGA A4/A5).** `nextDrawable`, `setDrawableSize:`, `setFramebufferOnly:`,
   `presentDrawable:` y `presentDrawable:afterMinimumDuration:`. El frontal tiene los métodos, pero los drawables de
   CAMetalLayer sobre nuestro dispositivo necesitan las superficies de NVGA ≥ A4 2b. Es la sonda `nvgmetal_present`,
   pendiente de un K1 con ese NVGA. `afterMinimumDuration` delega en el drawable desde el scheduled handler: hay que
   medir que el ritmo sea el pedido.
3. **MSL compilado en marcha (P7).** `newLibraryWithSource:options:error:` pasa por el compilador de Apple (la base
   `MTLIOAccelDevice`) y luego por `libraryDataContents`. Las bibliotecas de Asphalt se compilaron con fast math,
   denormales desactivados y framebuffer fetch activado. Queda por comprobar en el Mac que esa ruta funciona sobre
   NVGMTLDevice con las opciones de Asphalt (solo CPU) y cuánto tarda: Asphalt compila 300 o más funciones al cargar,
   y sin caché S3 persistente (P7, `MTLBinaryArchive`/caché por app) cada arranque las recompila todas por air2nvvm y
   el compilador de NVIDIA.
4. **Layout gráfico medido (integrador + AIR→NVVM).** Los pipelines de render se rechazan sin
   `Resources/graphics-layout` (00350a9). Asphalt usa hasta N buffers, texturas y samplers por etapa (ver
   `datos/reflexion.md`), y el layout fijo tiene que cubrir esos índices.
5. **Compilador de NVIDIA sobre los 324 shaders (AIR→NVVM).** `--classify` dice que air2nvvm los traduce todos. Falta
   pasarlos por `--glvc` y por el compilador propietario en CPU, como se hizo con WindowServer (246/271). Usan muestreo
   2D y cubo, f16 (`mix`, `pow`, `rsqrt`, `clamp` en half), `fast_*` y `discard_fragment`. Son metallibs derivados
   de la caché del usuario, guardados en el Mac (`~/nullmoth-claude/p9-juegos/metallibs/`), y no pueden ir al repo.
6. **Samplers sin normalizar (P1).** Asphalt llama a `setNormalizedCoordinates:`. Si pasa NO, Vulkan exige el mismo
   filtro en min y mag, sin mips y con clamp. `nvg_sampler.c` rechaza con motivo lo demás. Es correcto, pero puede
   romper un pipeline del juego: hay que vigilar el log en la primera ejecución.
7. **Detalles que no bloquean:**
   - `synchronizeResource:` no hace nada. Es correcto porque Managed vive en memoria coherente y las texturas Managed
     se leen con una copia completada.
   - `MTLCaptureManager`/`startCaptureWithDevice:` solo entra en juego si se pide una captura.
   - `setResolveTexture:` (MSAA) ya está en el render pass.
   - `textureCubeDescriptor…` ya está en P1.

## Huecos de Angry Birds Reloaded, por paquete

Métodos que el juego llama y que NVGMetal no define (o que solo rechazan). Lista completa en `datos/huecos.tsv`
(columna `estado_nvgmetal`).

| paquete | selectores | nota |
|---|---|---|
| **AIR→NVVM** | 26 fragment `xlatMtlMain` rechazados: "expected integer metadata" | Unity 6 escribe `[[color(rp_output_remap_mask & 15)]]`: el índice de `air.render_target` es una global que rellena un `air.static_init` desde la function constant `rp_output_remap_mask` (uint, índice 1). air2nvvm tiene que plegar ese inicializador con el valor de `--fc` antes de leer la metadata de salida. **Es el bloqueo principal de Angry Birds**: sin él no dibuja nada que no sea el borrado. |
| P2 render | `drawPatches:patchStart:patchCount:patchIndexBuffer:patchIndexBufferOffset:instanceCount:baseInstance:`, `setTessellationFactorBuffer:offset:instanceStride:`, `setTessellationFactorScale:` | Teselado. Además el render no mira los campos de teselado del `MTLRenderPipelineDescriptor` (`setMaxTessellationFactor:`, `setTessellationFactorFormat:`, …): hoy los ignora en silencio y debería rechazar con motivo hasta soportarlos. Unity solo lo usa con shaders que teselan: medir si Angry Birds llega a usarlo. |
| P2 render | `parallelRenderCommandEncoderWithDescriptor:` (solo rechaza: el command buffer acaba en error) y `renderCommandEncoder` (MTLParallelRenderCommandEncoder) | Unity lo usa para grabar el pase en varios hilos. Hoy, si Unity lo pide, todo el command buffer falla. Puede implementarse como un render encoder secundario por sub-encoder, ya que render tiene secundarios por segmento. |
| P2 render | `copyParameterDataToBuffer:offset:`, `parameterBufferSizeAndAlign`, `physicalSizeForLayer:` (MTLRasterizationRateMap); `supportsRasterizationRateMapWithLayerCount:` (MTLDevice, P6) | Rasterization rate maps: el render pass los rechaza. Lo correcto es que `supportsRasterizationRateMapWithLayerCount:` responda NO (P6), y Unity no los pide. |
| P3 sincronización | `updateFence:afterStages:`, `waitForFence:beforeStages:` (render encoder) | Hay fences en cómputo y blit, pero no en el render encoder. |
| P3 sincronización | `sampleCountersInBuffer:atSampleIndex:withBarrier:` (render encoder), `errorState` (MTLCommandBufferEncoderInfo), `setCounterSet:` | Contadores en render; `encoderInfos` sin `errorState`. |
| P4 presentación | `present` (MTLDrawable) | Lo llama Unity directamente sobre el drawable de CAMetalLayer, que es de QuartzCore: depende de P4 + NVGA, no de un método nuestro. Además usa `setDisplaySyncEnabled:` y `setEDRMetadata:`. |
| P6 capacidades | `registryID`, `supportsFeatureSet:` (obsoleto, pero Unity lo llama), `architecture` (ambiguo) | Sin método, lo decide `MTLIOAccelDevice`. Hay que responder con datos reales, no dejarlo a la base. |
| P1 texturas | `newTextureWithDescriptor:offset:bytesPerRow:` sobre MTLBuffer | Solo rechaza. |
| sparse | `sparseTileSizeInBytes`, `sparseTileSizeWithTextureType:pixelFormat:sampleCount:`, `resourceStateCommandEncoder`, `updateTextureMapping(s):…` | Texturas dispersas (rama `claude/nvgmetal-core-sparse`). Unity los consulta solo si el dispositivo dice soportarlos: con `supportsFamily` honesto no deberían hacer falta. |
| integrador | `setStageInRegion:` (compute), `setStageInputDescriptor:` (MTLComputePipelineDescriptor) | Stage-in de cómputo. |

## Orden recomendado

1. AIR→NVVM: plegar `air.static_init` con function constants (desbloquea los 26 fragment de Angry Birds) y la
   reflexión de argumentos de vertex/fragment con `struct_type_info` (la necesita Asphalt).
2. P5 + P2: `MTLRenderPipelineReflection` real en `newRenderPipelineStateWithDescriptor:options:reflection:error:`.
3. Compilar en CPU, por el compilador de NVIDIA, los 324 shaders de Asphalt y los 47 de Angry Birds (Mac o nube).
4. P4 con NVGA ≥ A4 2b: `nvgmetal_present`, y luego Angry Birds de humo en K1.
5. P3: fences en el render encoder. P6: `registryID` y `supportsFeatureSet:`. P2: rechazo explícito de teselado y
   `renderCommandEncoder` del parallel encoder.
6. P7: caché S3 persistente por app, para que Asphalt no recompile 300 o más pipelines en cada arranque.

## Cómo se rehace

```
python3 -I metal/tools/juegos/nvgmetal_selectores.py metal/frontal > metal/docs/juegos/datos/nvgmetal-selectores.json
python3 -I metal/tools/juegos/cruce_nvgmetal.py metal/docs/juegos/datos/api_metal_selectores.tsv \
    metal/docs/juegos/datos/nvgmetal-selectores.json metal/docs/juegos/datos
```

Hay que volver a correrlo cada vez que un paquete añada métodos al frontal. `nvgmetal_selectores.py` es un analizador
de texto: cuenta como "rechaza" el método cuyo cuerpo solo da un motivo sin llamar a nvg-core.
