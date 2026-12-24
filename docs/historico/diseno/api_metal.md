# API Metal de los binarios de los juegos

> **Histórico** (archivado el 24-dic-2026, antes en `metal/docs/juegos/datos/api_metal.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).
Salida de `macho_metal.py` (selectores de `__objc_selrefs` resueltos) cruzada con el mapa del SDK (`sdk_metal_map.py`). Ambiguo: el selector también lo declara un framework que no es Metal.
- `angry:AngryBirdsReloaded`: sin API Metal (ninguna clase, función C ni selector solo de Metal; 0 selectores ambiguos).
- `angry:AppleCoreNativeMac`: sin API Metal (ninguna clase, función C ni selector solo de Metal; 5 selectores ambiguos).
- `angry:CloudKitBridgeMac`: sin API Metal (ninguna clase, función C ni selector solo de Metal; 3 selectores ambiguos).
- `angry:FairPlayBundleWrapper`: sin API Metal (ninguna clase, función C ni selector solo de Metal; 0 selectores ambiguos).
- `angry:GameControllerWrapperMac`: sin API Metal (ninguna clase, función C ni selector solo de Metal; 2 selectores ambiguos).
- `angry:GameKitWrapper`: sin API Metal (ninguna clase, función C ni selector solo de Metal; 13 selectores ambiguos).

## angry:UnityPlayer.dylib
- arm64: 1006 selectores referenciados (sin resolver 0), 255 Metal + 53 ambiguos; 22 clases importadas; funciones C MTLCopyAllDevices, MTLCreateSystemDefaultDevice
- x86_64: 1020 selectores referenciados (sin resolver 0), 256 Metal + 54 ambiguos; 22 clases importadas; funciones C MTLCopyAllDevices, MTLCreateSystemDefaultDevice
- solo arm64: nada; solo x86_64: presentDrawable:
- clases importadas: CAMetalLayer, MTLAttributeDescriptor, MTLBufferLayoutDescriptor, MTLCaptureManager, MTLCompileOptions, MTLComputePipelineDescriptor, MTLDepthStencilDescriptor, MTLFunctionConstantValues, MTLHeapDescriptor, MTLRenderPassColorAttachmentDescriptor, MTLRenderPassDepthAttachmentDescriptor, MTLRenderPassDescriptor, MTLRenderPassStencilAttachmentDescriptor, MTLRenderPipelineColorAttachmentDescriptor, MTLRenderPipelineDescriptor, MTLSamplerDescriptor, MTLStageInputOutputDescriptor, MTLStencilDescriptor, MTLTextureDescriptor, MTLVertexAttributeDescriptor, MTLVertexBufferLayoutDescriptor, MTLVertexDescriptor
- nombres de tipo Metal en cadenas (NSClassFromString, @protocol): MTLBlitCommandEncoder, MTLCaptureDescriptor, MTLCommandBufferDescriptor, MTLCommandEncoder, MTLComputeCommandEncoder, MTLCounterSampleBufferDescriptor, MTLRasterizationRateLayerDescriptor, MTLRasterizationRateMapDescriptor, MTLRenderCommandEncoder, MTLRenderPassSampleBufferAttachmentDescriptor, MTLResource, MTLTexture
- 142 nombres de método Metal en __objc_methname que no están en __objc_selrefs (métodos que el binario implementa en clases propias que adoptan protocolos Metal, no llamadas)

| protocolo/clase del SDK (dueño probable) | selectores no ambiguos que usa |
|---|---|
| protocolo:MTLRenderCommandEncoder | 36 |
| protocolo:MTLDevice | 35 |
| clase:MTLTextureDescriptor | 19 |
| clase:MTLRenderPipelineDescriptor | 18 |
| protocolo:MTLComputeCommandEncoder | 15 |
| protocolo:MTLCommandBuffer | 13 |
| protocolo:MTLTexture | 12 |
| protocolo:MTLBlitCommandEncoder | 11 |
| clase:MTLRenderPassAttachmentDescriptor | 10 |
| clase:MTLRenderPassDescriptor | 9 |
| clase:MTLRenderPipelineColorAttachmentDescriptor | 9 |
| clase:MTLHeapDescriptor | 7 |
| clase:CAMetalLayer | 7 |
| clase:MTLStencilDescriptor | 7 |
| protocolo:MTLResource | 6 |
| clase:MTLSamplerDescriptor | 6 |
| clase:MTLCaptureManager | 5 |
| clase:MTLCompileOptions | 5 |
| clase:MTLCounterSampleBufferDescriptor | 5 |
| clase:MTLStageInputOutputDescriptor | 4 |
| protocolo:MTLHeap | 4 |
| clase:MTLComputePipelineDescriptor | 4 |
| protocolo:MTLFunction | 4 |
| clase:MTLDepthStencilDescriptor | 4 |
| clase:MTLAttribute | 3 |
| clase:MTLVertexAttribute | 3 |
| protocolo:MTLRasterizationRateMap | 3 |
| protocolo:MTLCommandEncoder | 3 |
| clase:MTLBufferLayoutDescriptor | 3 |
| clase:MTLVertexBufferLayoutDescriptor | 3 |
| protocolo:MTLCommandQueue | 2 |
| protocolo:MTLBuffer | 2 |
| clase:MTLVertexDescriptor | 2 |
| protocolo:MTLLibrary | 2 |
| clase:MTLRasterizationRateLayerDescriptor | 2 |
| clase:MTLCaptureDescriptor | 2 |
| protocolo:MTLResourceStateCommandEncoder | 2 |
| protocolo:MTLCommandBufferEncoderInfo | 1 |
| protocolo:MTLDrawable | 1 |
| protocolo:MTLParallelRenderCommandEncoder | 1 |
| protocolo:MTLCounterSampleBuffer | 1 |
| clase:MTLAttributeDescriptor | 1 |
| clase:MTLVertexAttributeDescriptor | 1 |
| clase:MTLRenderPassColorAttachmentDescriptor | 1 |
| clase:MTLRenderPassDepthAttachmentDescriptor | 1 |
| clase:MTLRenderPassStencilAttachmentDescriptor | 1 |
| clase:MTLFunctionConstantValues | 1 |
| clase:MTLCommandBufferDescriptor | 1 |
| clase:MTLRenderPassSampleBufferAttachmentDescriptor | 1 |
- `angry:lib_burst_generated`: sin API Metal (ninguna clase, función C ni selector solo de Metal; 0 selectores ambiguos).
- `angry:libmonobdwgc`: sin API Metal (ninguna clase, función C ni selector solo de Metal; 0 selectores ambiguos).

## asphalt:Asphalt8
- arm64: 755 selectores referenciados (sin resolver 0), 107 Metal + 36 ambiguos; 17 clases importadas; funciones C MTLCreateSystemDefaultDevice
- x86_64: 627 selectores referenciados (sin resolver 0), 109 Metal + 33 ambiguos; 17 clases importadas; funciones C MTLCreateSystemDefaultDevice
- solo arm64: nada; solo x86_64: presentDrawable:, startCaptureWithDevice:
- clases importadas: CAMetalLayer, MTLCaptureDescriptor, MTLCaptureManager, MTLCompileOptions, MTLDepthStencilDescriptor, MTLRenderPassColorAttachmentDescriptor, MTLRenderPassDepthAttachmentDescriptor, MTLRenderPassDescriptor, MTLRenderPassStencilAttachmentDescriptor, MTLRenderPipelineColorAttachmentDescriptor, MTLRenderPipelineDescriptor, MTLSamplerDescriptor, MTLStencilDescriptor, MTLTextureDescriptor, MTLVertexAttributeDescriptor, MTLVertexBufferLayoutDescriptor, MTLVertexDescriptor

| protocolo/clase del SDK (dueño probable) | selectores no ambiguos que usa |
|---|---|
| protocolo:MTLRenderCommandEncoder | 16 |
| protocolo:MTLCommandBuffer | 8 |
| protocolo:MTLDevice | 8 |
| clase:MTLRenderPipelineColorAttachmentDescriptor | 8 |
| clase:MTLSamplerDescriptor | 8 |
| clase:MTLRenderPipelineDescriptor | 7 |
| clase:MTLTextureDescriptor | 7 |
| clase:MTLCaptureManager | 6 |
| clase:MTLStencilDescriptor | 6 |
| clase:MTLRenderPassDescriptor | 4 |
| clase:CAMetalLayer | 4 |
| clase:MTLDepthStencilDescriptor | 4 |
| protocolo:MTLCommandEncoder | 3 |
| protocolo:MTLTexture | 3 |
| clase:MTLRenderPassAttachmentDescriptor | 3 |
| clase:MTLVertexBufferLayoutDescriptor | 3 |
| clase:MTLArgument | 2 |
| protocolo:MTLBufferBinding | 2 |
| clase:MTLRenderPipelineReflection | 2 |
| protocolo:MTLHeap | 2 |
| clase:MTLCaptureDescriptor | 2 |
| protocolo:MTLCommandQueue | 1 |
| clase:MTKView | 1 |
| clase:MTLVertexDescriptor | 1 |
| clase:MTLStructType | 1 |
| protocolo:MTLLibrary | 1 |
| clase:MTLVertexAttributeDescriptor | 1 |
| clase:MTLRenderPassColorAttachmentDescriptor | 1 |
| clase:MTLRenderPassDepthAttachmentDescriptor | 1 |
| clase:MTLRenderPassStencilAttachmentDescriptor | 1 |
| protocolo:MTLBlitCommandEncoder | 1 |
