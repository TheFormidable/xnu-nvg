# P9: qué le falta a NVGMetal para Asphalt 8+ y Angry Birds Reloaded

> **Histórico** (archivado el 24-dic-2026, antes en `metal/docs/juegos/HUECOS.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

Fecha: 2026-12-05. Base: `claude/nvgmetal-m3` en 00350a9 (con Render, Texturas, Sync, Presentación, Argumentos y
Capacidades ya fusionados). Los datos del juego están en [`docs/historico/diseno/RESUMEN.md`](RESUMEN.md). Se sacaron en el Mac
solo con CPU y lectura, sin abrir los juegos. El cruce con el frontal lo hacen dos scripts:
`metal/tools/juegos/nvgmetal_selectores.py` (qué define el frontal) y `metal/tools/juegos/cruce_nvgmetal.py`
(juego × frontal → [`datos/huecos.tsv`](../../../metal/docs/juegos/datos/huecos.tsv)).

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

1. **Reflexión de render (P5 + P2 + AIR→NVVM), BLOQUEANTE.** Asphalt crea cada pipeline con
   `newRenderPipelineStateWithDescriptor:options:reflection:error:` y lee `vertexArguments`, `fragmentArguments`,
   `bufferStructType`, `members` y `bufferDataSize`. Es la forma de Jet de saber dónde escribir cada uniforme por
   nombre. Hoy `NVGMTLRender.m` devuelve `*reflection = nil` y lo anota en el log ("reflection was asked for and is
   not available yet"). Con nil, el juego no encuentra sus uniformes: en el mejor caso dibuja con constantes a cero,
   y en el peor se cae. Angry Birds no lo usa, así que la prueba de humo no lo cubre.

   Qué trae el AIR ([`docs/historico/diseno/reflexion.md`](reflexion.md)): todo lo necesario.
   - De los 324 shaders, 321 tienen un buffer. Siempre es `cb` (`ConstantBuffer`), en el espacio constant y de solo
     lectura. Va en el índice 2 en vertex y en el 0 en fragment.
   - Ese buffer mide de 4 a 4 896 B, con 1 a 31 miembros: float, float2/3/4, float4x4, int y arrays de float3/float4.
   - Lo trae siempre con `air.struct_type_info` (offset, talla, longitud de array, tipo y nombre de cada miembro). No
     hay structs anidados ni argument buffers.

   Qué falta:
   - **AIR→NVVM**: la reflexión `arguments` de air2nvvm ya da índice, acceso, tipo, espacio, talla y alineación de
     cada argumento de vertex/fragment, pero solo lista miembros para argument buffers. Tiene que listarlos también
     para un `air.buffer` normal con `struct_type_info`.
   - **P5**: construir `MTLRenderPipelineReflection` con `MTLArgument`/`MTLStructType`/`MTLStructMember` (y el
     `MTLBinding` moderno) a partir de esa reflexión, como ya hace con la de cómputo (`nvg_reflect`, PR #62).
     `MTLRenderPipelineReflection` es una clase de Apple: hay que medir en el Mac cómo se construye sin SPI nueva o, si
     hace falta, con qué inicializador privado (censo SPI).
2. **Presentación por CAMetalLayer (P4 + NVGA A4/A5).** `nextDrawable`, `setDrawableSize:`, `setFramebufferOnly:`,
   `presentDrawable:` y `presentDrawable:afterMinimumDuration:`. El frontal tiene los métodos, pero los drawables de
   CAMetalLayer sobre nuestro dispositivo necesitan las superficies de NVGA ≥ A4 2b. Es la sonda `nvgmetal_present`,
   pendiente de un K1 con ese NVGA. `afterMinimumDuration` delega en el drawable desde el scheduled handler: hay que
   medir que el ritmo sea el pedido.
3. **MSL compilado en marcha (P7).** `newLibraryWithSource:options:error:` pasa por el compilador de Apple (la base
   `MTLIOAccelDevice`) y luego por `libraryDataContents`. Las bibliotecas de Asphalt se compilaron con fast math,
   denormales desactivados y framebuffer fetch activado. Queda por comprobar en el Mac que esa ruta funciona sobre
   NVGMTLDevice con las opciones de Asphalt (solo CPU) y cuánto tarda: Asphalt compila 300 o más funciones al cargar,
   y hasta que entre la caché de pipelines por app de P7 (PR #78) cada arranque las recompila todas por air2nvvm y
   el compilador de NVIDIA.
4. **Layout gráfico medido (integrador + AIR→NVVM).** Los pipelines de render se rechazan sin
   `Resources/graphics-layout` (00350a9). Lo que el layout fijo tiene que cubrir para Asphalt:
   - vertex: buffer 2 y hasta 7 atributos (locations 0 a 6: float2/3/4 y uint4), con hasta 8 salidas float/half;
   - fragment: buffer 0, texturas y samplers 0 a 5 (2D y cubo en el 3 y el 4, con el sampler en el mismo índice que
     su textura) y un único `color(0)` half4.

   No lee ningún color attachment (no hay framebuffer fetch real, aunque se compiló con la opción). Angry Birds pide
   hasta 6 buffers en vertex (índices 0 a 5, uno en espacio device), hasta 4 texturas (una 3D) y `clear_fs` con 8
   render targets.
5. **Compilador de NVIDIA sobre los 324 shaders (AIR→NVVM).** `--classify` dice que air2nvvm los traduce todos. Falta
   pasarlos por `--glvc` y por el compilador propietario en CPU, como se hizo con WindowServer (246/271). Usan muestreo
   2D y cubo, f16 (`mix`, `pow`, `rsqrt`, `clamp` en half), `fast_*` y `discard_fragment`. Son metallibs derivados
   de la caché del usuario, guardados fuera del repo en el archivo local del laboratorio anterior (ruta no disponible).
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
| **AIR→NVVM** | 26 fragment `xlatMtlMain` rechazados: "expected integer metadata" | Unity 6 escribe `[[color(rp_output_remap_mask & 15)]]`: el índice de `air.render_target` es la global `@__metal_implicit_attr_int_expr_0`, que rellena un `air.static_init` desde la function constant `rp_output_remap_mask` (uint, índice 1). Con `--fc rp_output_remap_mask=0` o `=15` falla igual: el lector de salidas llama a `mdint` sobre el operando antes de mirar las constantes. air2nvvm tiene que plegar ese inicializador con el valor de `--fc` y luego leer la metadata. **Es el bloqueo principal de Angry Birds**: sin él no dibuja nada salvo el borrado. |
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

### Estado tras el paquete "Angry Birds" (rama `claude/nvgmetal-angrybirds`)

Todos los métodos de la tabla anterior que son del driver están ya hechos o se rechazan con su motivo. Nada se ha
probado aún en la GPU; las partes de nvg-core tienen pruebas de host en lavapipe con validación y syncval.

| hueco | ahora |
|---|---|
| `parallelRenderCommandEncoderWithDescriptor:`, `renderCommandEncoder` | Hecho (`NVGMTLParallelRender.m`). Cada sub-encoder graba sus llamadas en el hilo de la app (copia los arrays y bytes de sus punteros) y el `endEncoding` del parallel las reproduce en orden de creación en un único render encoder, cada una desde el estado por defecto (`nvg_render_reset_state`). Un solo pase en la GPU. Lo que no es paralelo es la grabación en Vulkan, que ocurre en el hilo que cierra el parallel. |
| `updateFence:afterStages:`, `waitForFence:beforeStages:`, `sampleCountersInBuffer:…` (render) | Hecho. Los draws previos cierran su segmento (`nvg_render_break`), la barrera o el timestamp van al command buffer primario y el pase sigue con sus attachments cargados. `supportsCounterSampling:` dice SÍ también a AtDrawBoundary. |
| `errorState` (`MTLCommandBufferEncoderInfo`) | Hecho con `MTLCommandBufferErrorOptionEncoderExecutionStatus`: una info por encoder (label, signposts). Faulted = el encoder donde se registró el error; con un error de codificación los anteriores son Completed y los posteriores Completed o Pending (Pending si el error de nvg-core cortó la grabación); con un error del driver, Unknown en todos (no se sabe en qué encoder ocurrió). |
| `registryID`, `architecture`, `supportsFeatureSet:` | Hecho. `registryID` = entrada del IORegistry del puerto del acelerador (si el puerto no lo es, responde la base); `architecture.name` = `deviceName` del driver (NVIDIA no da un identificador de arquitectura y no se inventa); `supportsFeatureSet:` = la familia o el tier en que se convirtió cada conjunto de macOS (`nvg_caps_supports_feature_set`), hoy NO en todos hasta validar Mac2 en la GPU. |
| `newTextureWithDescriptor:offset:bytesPerRow:` | Ya funcionaba en `MTLBuffer` normales; ahora también en buffers no-copy (imagen creada para memoria HOST_ALLOCATION). Si el driver pone otro pitch de fila, se rechaza con el pitch que pone. |
| teselado | Rechazado con motivo: `drawPatches…`/`drawIndexedPatches…` (4 variantes) fallan el command buffer; una función de vértice post-teselado (`patchType`) rechaza el pipeline. `setTessellationFactorBuffer…`/`Scale:` son estado que Metal deja fijar sin dibujar parches: no fallan, se registran una vez en el log. |
| ¿lo usa Angry Birds? | No en su ruta normal, con lo que se ha podido ver: los selectores de teselado están enlazados en UnityPlayer.dylib (código genérico del motor), pero la caché de shaders de una partida real (29-nov) tiene 47 funciones, 20 vertex y 27 fragment, ninguna post-teselado (sin metadata `air.patch` en `reflexion.json`) y ningún kernel, y el teselado de Unity en Metal necesita las dos cosas (un kernel que escribe los factores y una función de vértice de parche). Pendiente para cerrarlo del todo: buscar `[[patch(` / `patch_control_point` en los 72 MSL de `data.unity3d`, que siguen comprimidos con LZ4 dentro de cada Shader. Si apareciera en la ruta normal, el teselado real sobre el Vulkan propietario sería el paquete siguiente. |
| rasterization rate maps | `supportsRasterizationRateMapWithLayerCount:` NO y `newRasterizationRateMapWithDescriptor:` nil con motivo: nunca existe un mapa, así que `copyParameterDataToBuffer:offset:`, `parameterBufferSizeAndAlign` y `physicalSizeForLayer:` no se alcanzan. |
| sparse | `sparseTileSizeInBytes` 0 y tamaños de tile 0; `resourceStateCommandEncoder(WithDescriptor:)` nil y command buffer en error con motivo, así que `updateTextureMapping(s)` no se alcanzan. |
| stage-in de cómputo | `setStageInRegion:` y `setStageInRegionWithIndirectBuffer:…` fallan el command buffer; un `stageInputDescriptor` con atributos rechaza el pipeline. |
| `present` (MTLDrawable) | Sigue siendo de QuartzCore (el drawable de CAMetalLayer), no un método de NVGMetal: depende de P4 + NVGA. |

## Orden recomendado

1. AIR→NVVM: miembros de `struct_type_info` también para `air.buffer` normales en la reflexión `arguments` (la
   necesita Asphalt), y plegar `air.static_init` con function constants (desbloquea los 26 fragment de Angry Birds).
2. P5 + P2: `MTLRenderPipelineReflection` real en `newRenderPipelineStateWithDescriptor:options:reflection:error:`.
3. Compilar en CPU, por el compilador de NVIDIA, los 324 shaders de Asphalt y los 47 de Angry Birds (Mac o nube).
4. P4 con NVGA ≥ A4 2b: `nvgmetal_present`, y luego Angry Birds de humo en K1.
5. Hecho en el paquete "Angry Birds": fences y contadores en el render encoder, `registryID`, `supportsFeatureSet:`,
   rechazo explícito de teselado y el parallel encoder con `renderCommandEncoder`.
6. P7 (PR #78): caché de pipelines por app, para que Asphalt no recompile 300 o más pipelines en cada arranque.

## Cómo se rehace

```
python3 -I metal/tools/juegos/nvgmetal_selectores.py metal/frontal > metal/docs/juegos/datos/nvgmetal-selectores.json
python3 -I metal/tools/juegos/cruce_nvgmetal.py metal/docs/juegos/datos/api_metal_selectores.tsv \
    metal/docs/juegos/datos/nvgmetal-selectores.json metal/docs/juegos/datos
```

Hay que volver a correrlo cada vez que un paquete añada métodos al frontal. `nvgmetal_selectores.py` es un analizador
de texto: cuenta como "rechaza" el método cuyo cuerpo solo da un motivo sin llamar a nvg-core.
