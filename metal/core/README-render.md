# NVGMetal, paquete 2: render

Pipelines de render, estado de profundidad y stencil, pases de render y el encoder de render de Metal sobre el Vulkan
1.3 del driver propietario (dynamic rendering, synchronization2 y estado dinámico extendido). Los shaders los compila
`nvg_shader_render_pipeline` (AIR → NVVM → S3) contra el layout gráfico fijo del integrador.

## Qué ofrece

| pieza | fichero | qué hace |
|---|---|---|
| núcleo | `metal/core/nvg_render.{h,c}`, `nvg_render_fmt.{h,c}` | pipelines con variantes, depth-stencil como datos, pases, encoder, draws directos, indexados, instanciados e indirectos |
| frontal | `metal/frontal/NVGMTLRender.{h,m}` | `newRenderPipelineStateWithDescriptor:` (y sus variantes con opciones y asíncronas), `newDepthStencilStateWithDescriptor:`, `renderCommandEncoderWithDescriptor:`, la clase `NVGMTLRenderCommandEncoder` |
| pruebas | `metal/core/test_pkg_render.sh`, `test_render.c`, `testdata/render_*.{vert,frag}` | lavapipe + ASan/UBSan + capa de validación con validación de sincronización; 11 grupos, 607 comprobaciones píxel a píxel |
| sonda GPU | `metal/frontal/tools/nvgmetal_render.{m,metal}` | triángulo con y sin blending y cubo con profundidad y culling, a textura, cada píxel comprobado en la CPU |
| sonda GPU de composición | `metal/frontal/tools/nvgmetal_composite.{m,metal}` | lo que pide el compositor de Core Animation: targets IOSurface y Private en BGRA8, RGBA16F y BGR10A2, Load/Clear/DontCare, 5 modos de blend premultiplicado, scissor y viewport por draw, 1024 draws por pase, capas con textura por draw; mide la codificación por draw |
| coste CPU | `metal/core/bench_render.sh` | `test_render.c` con -O2 y 7 repeticiones: ns por draw codificando como Core Animation |

### Pipelines

- El `MTLRenderPipelineDescriptor` se comprueba contra las reglas de Metal y del dispositivo (formatos de
  `nvg_format_table.h`, medidos en la RTX 5050). El callback de construcción añade las etapas: en NVGMetal,
  `nvg_shader_render_pipeline` bajo `NVGMTLCompileLock` (el mismo candado que el cómputo). Las claves de estado de la
  GLVC salen del mismo descriptor (`struct nvg_render_state`, `nvg_glvc_state.h`).
- Lo que Vulkan hornea y Metal pone en el encoder son variantes del pipeline (como mucho 12): clase de topología
  (cuando Metal dice Unspecified), modo de relleno y modo de clip de profundidad. La variante por defecto se construye
  al crear el pipeline, así que un pipeline que el compilador rechaza falla en `newRenderPipelineState...` y no en su
  primer draw.
- Atributos de vértice por la entrada de vértices de Vulkan: location = índice del atributo de Metal (air2nvvm lee la
  ranura 19 + location) y binding = índice de `[[buffer(n)]]`.

### Encoder

- Estado dinámico de Vulkan 1.3 para todo lo que Metal pone en el encoder: viewport (altura negativa: el clip space de
  Metal tiene y hacia arriba), scissor, cull, winding, depth bias (con clamp si el dispositivo tiene
  `depthBiasClamp`), blend color, referencias de stencil, todo el depth-stencil, topología y primitive restart
  (activo en strips indexados, como Metal).
- Cada segmento del pase se graba en un command buffer secundario. Todo lo que usa (attachments, buffers de vértices,
  índices y shaders, tablas, texturas y lo declarado por los ganchos de argumentos, `useResource`, buffers indirectos)
  se deduplica, y al cerrar el segmento `nvg_cmd_point` graba las barreras en el primario **antes** de
  `vkCmdBeginRendering`. Ninguna transición de layout cae dentro del pase. `memoryBarrier` y `textureBarrier` cierran el
  segmento. La carga se aplica al primero y el store y el resolve al último.
- Texturas y samplers los enlaza el paquete de texturas por su gancho de argumentos (categoría
  `NVGMTLRenderCommandEncoder (Textures)` en `NVGMTLTextures.m`). Este paquete pregunta a los ganchos en cada draw y
  para ambas etapas, y llama a `nvg_cmd_args_encoder_end` en `endEncoding`.
- Los draws indirectos los graba el paquete de argumentos (`nvg_args_draw_indirect` /
  `nvg_args_draw_indexed_indirect`) en el secundario que da `nvg_render_prepare_draw`. Sin `nvg_args.c` enlazado, unas
  definiciones débiles hacen fallar el command buffer con el motivo.
- `setVertexBytes`/`setFragmentBytes` van a la memoria de subida del command buffer. También sirven de vertex buffer.
- Los bindings que el secundario ya tiene no se graban otra vez (`reuse-own/nvmtl_draw_cache.h`). Con 64 draws del mismo
  estado salen 2 sets de argumentos y unos 190 binds ahorrados (`t_many`).
- Coste CPU por draw (WindowServer compone con cientos de draws a 60–120 Hz). El estado dinámico va por grupos
  (viewport, scissor, raster, blend color, depth-stencil, referencias de stencil) y solo se graba el grupo que cambió;
  un scissor o viewport igual al actual no ensucia nada. El set de una etapa con texturas o samplers de los ganchos se
  reutiliza mientras la firma de lo enlazado (sampler, vista, layout; buffer, offset, rango) no cambie, y no se vuelve
  a enlazar si es el mismo. En el frontal, `setRenderPipelineState:`/`setDepthStencilState:` con el objeto ya puesto no
  hacen nada (el encoder lo retiene, así que el puntero no se reutiliza). Medido en lavapipe con `bench_render.sh`
  (pipeline de tres + setVertexBytes + setFragmentBytes + scissor por draw): de 837 a ~510 ns por draw, y con una
  textura enlazada de 9,4 µs (un set nuevo por draw) a ~500 ns (12 sets para 2000 draws). En GPU lo mide la sonda
  `nvgmetal_composite` (secciones `many` y `layers`).

## Qué rechaza (falla visible, nunca se emula)

| qué | motivo |
|---|---|
| blend independiente, dual source, relleno Lines, depth clamp, depth bias clamp, alpha to one, step rate de instancia distinto de 1 | solo si el dispositivo no tiene la feature (`nvg_device_caps`); si la tiene, se usa |
| varios viewports o scissors | aún no implementado |
| funciones de paso de teselación (`PerPatch`, `PerPatchControlPoint`) | sin teselación |
| visibility result buffer (`setVisibilityResultMode`) | sin occlusion queries aún |
| texturas de profundidad y stencil distintas | Vulkan renderiza profundidad y stencil desde una imagen |
| resolve de profundidad o stencil con filtro distinto de Sample0, resolve de formatos enteros | no medido |
| formatos de vértice de 3 componentes de 8 o 16 bits | las features de vertex buffer del driver para ellos no están leídas |
| memoria tile (tile size, imageblocks, threadgroup memory del pase), rasterization rate maps, posiciones de muestra programables, store action options | no soportado (ver `2508c38b:docs/historico/diseno/11-astc-sparse-tile.md`) |
| amplificación de vértices > 1, pipelines de malla y de tile, `parallelRenderCommandEncoder` | aún no |
| pipeline sin función de fragmento | `nvg_shader` construye vértice + fragmento: el fragmento da las salidas vivas y el gemelo |
| stride dinámico (`attributeStride`) | aún no |
| sample buffers de contadores en el pase | pendiente del paquete de sincronización |

## Pendiente de validación en GPU

- Todo el render sobre el ICD propietario: lavapipe valida el orden de barreras, el y-flip, el winding, la profundidad,
  el stencil, el MSAA, las variantes y el blending, pero no el compilador S3 ni la tabla 640 de las etapas gráficas. La
  sonda `nvgmetal_render` es la prueba: el triángulo usa una matriz en `setVertexBytes` (tabla del vértice) y un tinte
  en `setFragmentBytes` (tabla del fragmento). Si la tabla gráfica no llegase, el triángulo sale negro y la sonda lo
  dice.
- Rendimiento del secundario por segmento frente a grabar directamente en el primario.
- `per_sample` de `nvg_render_state` sale a 0 hasta que la reflexión de air2nvvm diga si el fragmento lee
  `sample_id` (las claves de la GLVC quedan en el lado conservador sin optimización de blend).
- Reflexión de pipelines (`MTLPipelineOptionBindingInfo`/`BufferTypeInfo`, síncrona y con completion handler):
  `vertexBindings`/`fragmentBindings` y `vertexArguments`/`fragmentArguments` (MTLArgument, que lee Asphalt 8+), con
  `bufferStructType` cuando air2nvvm da los miembros del struct (`"members"` de `--reflect`, recursivo). Si se pide y no
  se puede dar, el pipeline se rechaza con el motivo (nunca reflexión vacía). Sin probar todavía con AIR real de
  Asphalt: los miembros dependen de que air2nvvm los emita (rama de AIR→NVVM, 86f51b5).
- Fences (`updateFence`/`waitForFence`) y contadores en el encoder de render: los aporta el paquete de sincronización
  (`nvg_sync.h`). Hasta entonces no se responden y quedan en el log.

## Sonda GPU

```
OUT=$(mktemp -d)
metal/frontal/build_macos.sh "$OUT"
"$OUT/nvgmetal_render" "$OUT/NVGMetal.bundle" "$OUT/nvgmetal_render.metallib"
```

La de composición: `~/.../nvgmetal_composite ~/.../NVGMetal.bundle ~/.../nvgmetal_composite.metallib`, última línea
`NVGMETAL_COMPOSITE PASS n/n`; cada target sale como `FORMATO-surface`/`FORMATO-private` con PASS o FAIL, así que un
fallo de import de IOSurface se distingue de uno de render.

La última línea es `NVGMETAL_RENDER PASS n/n` o `FAIL` con lo que falló. Necesita el paquete de texturas (targets y
blit de lectura). Solo se ejecuta en una ventana GPU que agenda el integrador.

## Framebuffer fetch (`[[color(n)]]`) por copias

air2nvvm lowera `[[color(n)]]` a una lectura de textura (`texelFetch` capa 0 en `FragCoord`) en el slot de fragmento
`fetchBase + n`, donde `fetchBase` es el primer slot libre tras las texturas del shader; la reflexión lo da en
`fetch_mask`/`fetch_slot[]` (`nvg_shader_function_info`). El frontal los pasa en `nvg_render_pipeline_desc`. Antes de cada
draw de un pipeline con `fetch_mask`, `nvg_render_prepare_draw` termina el segmento (el primero aplica su clear), copia
cada adjunto leído a una textura privada de scratch (`nvg_blit_copy_texture`) y la liga al slot (`nvg_stage_set_texture`).
Límites: sobrescribe el binding de la app en ese slot; sin multimuestreo (se rechaza con el motivo); sin GPU validado.
Prueba: `test_pkg_fetch.sh` (lavapipe).
