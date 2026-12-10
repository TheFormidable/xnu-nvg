# NVGMetal, paquete "argumentos"

Argument buffers, `useResource`/`useHeap`, trabajo indirecto, buffers no-copy y reflexión. Núcleo en C:
`metal/core/nvg_args.{h,c}`; frontal: `metal/frontal/NVGMTLArguments.{h,m}`; pruebas de host:
`metal/core/test_pkg_args.sh` (`test_args.c`, lavapipe + validación + sync validation, ASan/UBSan, sin fugas);
sonda GPU: `metal/frontal/tools/nvgmetal_args.{m,metal}`.

## Qué ofrece

| Metal | Cómo lo hace NVGMetal | Estado |
|---|---|---|
| Heap de set 2 (ABI v2) | Un `VkDescriptorSet` por dispositivo sobre `nvg_device_heap_layout`, pool `UPDATE_AFTER_BIND`; 5 bindings con los tamaños del ABI. El índice 0 de cada binding tiene un descriptor placeholder válido (imagen 1×1 RGBA8, texel buffer R32_UINT, sampler nearest) y nunca se asigna: 0 = sin recurso. Índices liberados se reutilizan cuando la GPU terminó lo enviado antes de liberarlos. | host |
| `gpuResourceID` de texturas y samplers | Índice del heap en los 32 bits bajos (air2nvvm lee 17 bits de textura y 11 de sampler; `--heap-index raw`, que `nvg_shader` ya pasa). Lo asigna el paquete de texturas con `nvg_args_heap_texture`/`_texel_buffer`/`_sampler`. | acordado con texturas |
| `MTLArgumentEncoder` | Layout por `MTLArgumentDescriptor` (`nvg_args_layout`: orden de índice, alineación natural, `float3` = 16 bytes, handles de 8 bytes, `constantBlockAlignment`) o por la reflexión de la función (`nvg_reflect_arg_layout`, offsets tal como los puso el compilador). Escribe `gpuAddress + offset`, `gpuResourceID` y constantes; nada se traduce al despachar. | host |
| `useResource`/`useResources`/`useHeap` | Usos del encoder hasta su fin, añadidos a cada punto de barrera por el hook `nvg_args_hook` del integrador (`bound`/`uses`); imágenes en `GENERAL`, todas sus mips y capas. | host |
| Despacho de cada dispatch/draw | El hook (`prepare`) enlaza el heap en set 2 antes de cada dispatch y draw. | host |
| `dispatchThreadgroupsWithIndirectBuffer` | `vkCmdDispatchIndirect`; palabras push con el bit 31 de air2nvvm (threads_per_grid = nctaid × tg, threadgroups_per_grid = nctaid). Uso del buffer indirecto en la barrera. | host |
| `drawPrimitives`/`drawIndexedPrimitives` indirectos | `nvg_args_draw_indirect`/`_indexed_indirect` para el paquete de render (`MTLDraw*IndirectArguments` = `VkDraw*IndirectCommand`; exige `drawIndirectFirstInstance`). | host |
| `newBufferWithBytesNoCopy` | `VK_EXT_external_memory_host`: las páginas de la app se importan (`VkImportMemoryHostPointerInfoEXT`) y el `VkBuffer` declara `HOST_ALLOCATION` (VUID 02985), registrado con `nvg_dev_buffer_register`. El deallocator de la app corre cuando la GPU terminó con el buffer. | host |
| Reflexión | `air2nvvm --reflect` (`"arguments"`, desde 8677801) → `nvg_reflect_parse`; en el frontal `MTLBinding` (`NVGMTLArgsBindings`, `NVGMTLArgsComputeReflection`) y `newArgumentEncoderWithBufferIndex:`/`newArgumentEncoderWithBufferBinding:`. | host (C) |

"host" = probado en lavapipe con validación; ninguna de estas capacidades se anuncia hasta pasar la sonda en la RTX.

## Lo que se rechaza (visible, nunca fingido)

- `argumentBuffersSupport` responde **Tier 1** hasta que `nvgmetal_args --tier2` pase en GPU; entonces se sube a Tier 2.
- Indirect command buffers (`newIndirectCommandBufferWithDescriptor` → nil; `executeCommandsInBuffer` → error del command buffer).
- Binary archives: paquete 7 (`metal/frontal/NVGMTLPipelineCache.m`, `metal/shader/README-pipeline-cache.md`); dynamic libraries (nil + error), function pointers y tablas de funciones (`supportsFunctionPointers` = NO; `setVisibleFunctionTable` → error).
- En argument buffers: pipelines, ICB, tablas de funciones, estructuras de aceleración, structs/arrays inline sin tamaño (en descriptores; la reflexión sí los ubica).
- `dispatchThreadsWithIndirectBuffer` (sus bordes solo se conocen en la GPU).
- No-copy sin la extensión, con puntero o longitud no alineados a `minImportedHostPointerAlignment`, o en Private.
- `useResource` de un objeto que NVGMetal no rastrea: el command buffer termina en error con el motivo.
- `MTLStructType`/`MTLPointerType` en la reflexión (Metal no permite construirlos): `bufferStructType` = nil.
- Constantes de función escalares y vectores de longitud fija: air2nvvm las pliega (`--fc idx=x:y:z:w`, o un valor para difundirlo a todos los elementos). Las constantes de estructura y arreglo se rechazan con error explícito.

## Contrato con los otros paquetes

- **Texturas**: `gpuResourceID._impl` = índice del heap (32 bits bajos); `- (uint64_t)nvgRid` en texturas y heaps
  (`NVGMTLTracked` en `NVGMTLArguments.h`), y en heaps opcional `nvgForEachRid:`.
- **Integrador**: `useResource`/`useResources`/`useHeap` del encoder de cómputo llaman a `NVGMTLArgsUseResource`/`NVGMTLArgsUseHeap`
  con `NVG_STAGE_COMPUTE_SHADER`; `-[NVGMTLFunction newArgumentEncoderWithBufferIndex:]` llama a `NVGMTLArgsFunctionEncoder`; los
  constructores de pipelines de cómputo con `MTLPipelineOptionBindingInfo`/`ArgumentInfo` guardan `NVGMTLArgsComputeReflection`.
- **Render**: lo mismo en su encoder con `NVGMTLArgsRenderStages(stages)`, `nvg_args_draw_indirect*` con `nvg_args_indirect_use` en su
  punto de barrera, `nvg_cmd_args_encoder_end` al cerrar, y `NVGMTLArgsBindings` para `MTLRenderPipelineReflection`.

## Pendiente de GPU

Sonda: `nvgmetal_args BUNDLE nvgmetal_args.metallib [SERVICE] [--tier2]` (lo construye `build_macos.sh`), y la misma con
`-` como BUNDLE para la referencia de Apple. Línea final `NVGMETAL_ARGS PASS n/n`. Solo en una ventana GPU acordada con el
coordinador; la parte de texturas necesita el paquete de texturas fusionado.
