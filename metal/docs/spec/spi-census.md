# Especificación de comportamiento del frontal de NVGMetal (censo SPI)

**Versión:** 1 (2026-12-03), solo MetalTest. **Fuente:** `spi-census-MetalTest.json` en esta carpeta: mensajes que recibieron las clases del plugin mientras corría MetalTest `--tests-only --seed 7` con el plugin del fork en modo propietario (45 PASS). El análisis está en [../10-censo-spi-y-capacidades-mac.md](../10-censo-spi-y-capacidades-mac.md).

**Cómo se usa:** cada selector de este documento es algo que Metal o una app pidió de verdad. NVGMetal lo implementa a partir de la semántica que se indica, no del código del fork. La columna "prueba" dice qué lo verifica. Un selector que llegue a NVGMetal y no esté aquí se registra siempre, y en `NVG_STRICT=1` es un fallo visible ([01](../01-contrato-metal.md) §2.2).

## 1. Estructura de clases

| objeto | base | motivo |
|---|---|---|
| dispositivo | `MTLIOAccelDevice` (y por debajo `_MTLDevice`) | Metal lo crea con `initWithAcceleratorPort:` y le delega 241 selectores que ya implementa Apple (225 de `_MTLDevice` y 16 de `MTLIOAccelDevice`) |
| todos los demás | `NSObject` + protocolo público (`MTLBuffer`, `MTLTexture`, `MTLCommandQueue`...) | el censo no muestra ningún método de Apple heredado fuera del dispositivo |

Pendiente: confirmar con CAMetalLayer (drawables e IOSurface), MPS, Core Image y MetalFX en apps reales. Si alguno exige una base privada para texturas o buffers, se añade aquí con su prueba.

## 2. Selectores privados del dispositivo

**a) Los implementa NVGMetal.** Apple los consulta y no los ofrece.

| selector | semántica | fuente del valor en NVGMetal | prueba |
|---|---|---|---|
| `initWithAcceleratorPort:` | inicializador designado; recibe el puerto IOKit del acelerador. Llama a `[super initWithAcceleratorPort:]` y abre el runtime NGI. Si NGI falla, devuelve `nil` y Metal no lista el dispositivo; nunca devuelve un dispositivo a medias | `nvg_runtime_open` | MetalTest `report`: dispositivo presente con backend `nvidia-proprietary` |
| `featureProfile` | perfil de límites que `_MTLDevice` usa para rellenar sus tablas (`initLimits`) | constante del perfil Mac2 discreto; el valor y su efecto en `maxTextureWidth2D`, `maxComputeTextures` y `maxComputeBuffers` se fijan con una prueba que compara el registro de `initLimits` | prueba nueva `limits_profile` |
| `targetDeviceArchitecture` | objeto `MTLTargetDeviceArchitecture` que describe la GPU de destino para compilar archivos binarios | se construye con la clase de Apple si existe; si no existe, `nil` | `binary_archive` |
| `maxComputeThreadgroupMemory` | bytes de memoria de threadgroup de cómputo | `maxComputeSharedMemorySize` de Vulkan | `threadgroup_memory` |
| `maxTextureLayers` | máximo de capas de un array de texturas | `maxImageArrayLayers` | `texture_arrays` |
| `supportsInt64` | aritmética de 64 bits en shaders | feature `shaderInt64` | `int64` |

**b) Los hereda NVGMetal de `MTLIOAccelDevice` sin override.** El fork tampoco los implementa: la clase de Apple responde con lo que lee del registro de IOKit del acelerador.

`lazyInitialize`, `supportLazyInitialization`, `updateGPUSelectionProperties`, `getBuiltInGPUProperties:transferRate:`, `initialKernelCommandShmemSize`, `initialSegmentListShmemSize`, `isBuiltIn`, `isHeadless`, `isLowPower`, `isRemovable`, `isSlotted`, `supportsVertexAmplification`.

Consecuencia: estas respuestas dependen de las propiedades que publica el kext en IOKit, no del plugin. Entran en el contrato RMT/kernel ([04](../04-contrato-xnu-nvg-kernel.md)) como propiedades que el controlador XNU futuro tiene que publicar igual.

**c) Métodos públicos o semipúblicos que no detectó el filtro de cabeceras.** Están marcados con † en el §3. Son métodos de protocolos públicos cuya declaración ocupa varias líneas (`newComputePipelineStateWithFunction:options:reflection:error:`), propiedades públicas con getter `is`/`are`, o métodos del protocolo que Metal llama directamente (`setLabel:`, `isActive`). NVGMetal los implementa como API pública.

## 3. Contrato por clase (MetalTest)

Lista completa de lo que recibieron las clases del plugin y que el plugin implementa: 141 pares. Se excluyen los heredados de Apple, los métodos de `NSObject` y la mecánica interna del fork (`nvmtl*`, `nv*`). † = no aparece en las cabeceras públicas según el filtro (ver §2c).

**NVMTLDevice** (53): `areProgrammableSamplePositionsSupported`†, `areRasterOrderGroupsSupported`†, `argumentBuffersSupport`, `counterSets`, `currentAllocatedSize`, `featureProfile`†, `hasUnifiedMemory`, `heapBufferSizeAndAlignWithLength:options:`, `initWithAcceleratorPort:`†, `isDepth24Stencil8PixelFormatSupported`†, `maxBufferLength`, `maxComputeThreadgroupMemory`†, `maxTextureLayers`†, `maxThreadgroupMemoryLength`, `maxThreadsPerThreadgroup`, `name`, `newBufferWithLength:options:`, `newCommandQueue`, `newCommandQueueWithMaxCommandBufferCount:`, `newComputePipelineStateWithFunction:error:`, `newComputePipelineStateWithFunction:options:reflection:error:`†, `newDepthStencilStateWithDescriptor:`, `newFence`, `newHeapWithDescriptor:`, `newIndirectCommandBufferWithDescriptor:maxCommandCount:options:`, `newLibraryWithFile:error:`, `newLibraryWithURL:error:`, `newRenderPipelineStateWithDescriptor:error:`, `newRenderPipelineStateWithMeshDescriptor:options:reflection:error:`†, `newSamplerStateWithDescriptor:`, `newSharedEvent`, `newTextureWithDescriptor:`, `readWriteTextureSupport`, `recommendedMaxWorkingSetSize`, `supports32BitFloatFiltering`, `supports32BitMSAA`, `supportsBCTextureCompression`, `supportsCounterSampling:`, `supportsDynamicLibraries`, `supportsFamily:`, `supportsFunctionPointers`, `supportsFunctionPointersFromRender`, `supportsInt64`†, `supportsPrimitiveMotionBlur`, `supportsPullModelInterpolation`, `supportsQueryTextureLOD`, `supportsRaytracing`, `supportsRaytracingFromRender`, `supportsRenderDynamicLibraries`, `supportsShaderBarycentricCoordinates`, `supportsTextureSampleCount:`, `supportsVertexAmplificationCount:`, `targetDeviceArchitecture`†

**NVMTLRenderCommandEncoder** (16): `drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:`, `drawIndexedPrimitives:indexCount:indexType:indexBuffer:indexBufferOffset:instanceCount:baseVertex:baseInstance:`, `drawMeshThreadgroups:threadsPerObjectThreadgroup:threadsPerMeshThreadgroup:`†, `drawPrimitives:indirectBuffer:indirectBufferOffset:`, `drawPrimitives:vertexStart:vertexCount:`, `drawPrimitives:vertexStart:vertexCount:instanceCount:baseInstance:`, `endEncoding`, `executeCommandsInBuffer:withRange:`, `setDepthStencilState:`, `setFragmentBuffer:offset:atIndex:`, `setFragmentBytes:length:atIndex:`, `setRenderPipelineState:`, `setStencilReferenceValue:`, `setVertexBuffer:offset:atIndex:`, `setVertexBytes:length:atIndex:`, `useResource:usage:`

**NVMTLCommandBuffer** (13): `GPUEndTime`, `GPUStartTime`, `addCompletedHandler:`, `blitCommandEncoder`, `commit`, `computeCommandEncoder`, `encodeSignalEvent:value:`, `encodeWaitForEvent:value:`, `error`, `label`, `renderCommandEncoderWithDescriptor:`, `setLabel:`†, `status`

**NVMTLTexture** (10): `arrayLength`, `gpuResourceID`, `heap`, `height`, `mipmapLevelCount`, `pixelFormat`, `replaceRegion:mipmapLevel:slice:withBytes:bytesPerRow:bytesPerImage:`, `replaceRegion:mipmapLevel:withBytes:bytesPerRow:`, `textureType`, `width`

**NVMTLBlitCommandEncoder** (7): `copyFromBuffer:sourceOffset:toBuffer:destinationOffset:size:`, `copyFromTexture:sourceSlice:sourceLevel:sourceOrigin:sourceSize:toBuffer:destinationOffset:destinationBytesPerRow:destinationBytesPerImage:`, `endEncoding`, `fillBuffer:range:value:`, `generateMipmapsForTexture:`, `updateFence:`, `waitForFence:`

**NVMTLComputeCommandEncoder** (7): `dispatchThreadgroups:threadsPerThreadgroup:`, `dispatchThreads:threadsPerThreadgroup:`, `endEncoding`, `setBuffer:offset:atIndex:`, `setComputePipelineState:`, `setTexture:atIndex:`, `useResource:usage:`

**NVMTLArgumentEncoder** (5): `encodedLength`, `setArgumentBuffer:offset:`, `setBuffer:offset:atIndex:`, `setSamplerState:atIndex:`, `setTexture:atIndex:`

**NVMTLFunction** (4): `device`, `functionType`, `name`, `newArgumentEncoderWithBufferIndex:`

**NVMTLHeap** (4): `maxAvailableSizeWithAlignment:`, `newBufferWithLength:options:`, `setPurgeableState:`, `size`

**NVMTLBuffer** (3): `contents`, `device`, `length`

**NVMTLBufferArgument** (3): `index`, `isActive`†, `type`

**NVMTLIndirectCommand** (3): `drawPrimitives:vertexStart:vertexCount:instanceCount:baseInstance:`, `setFragmentBuffer:offset:atIndex:`, `setVertexBuffer:offset:atIndex:`

**NVMTLLibrary** (3): `functionNames`, `newFunctionWithName:`, `newFunctionWithName:constantValues:error:`†

**NVMTLComputePipelineState** (2): `maxTotalThreadsPerThreadgroup`, `threadExecutionWidth`

**NVMTLSharedEvent** (2): `setSignaledValue:`†, `signaledValue`

**NVMTLCommandQueue** (1): `commandBuffer`

**NVMTLComputePipelineReflection** (1): `arguments`

**NVMTLCounterSet** (1): `name`

**NVMTLIndirectCommandBuffer** (1): `indirectRenderCommandAtIndex:`

**NVMTLResSet** (1): `addReadOnlyObject:`†

**NVMTLSamplerState** (1): `gpuResourceID`

## 4. Lo que el censo dice del rendimiento

En los 60 segundos del censo, `NVMTLBuffer` recibió 28 798 mensajes, más que todas las demás clases juntas, y 28 707 de ellos fueron `contents`. Apps y frameworks llaman a `contents` por selector en cada escritura de datos, así que en NVGMetal tiene que ser una lectura de un campo ya resuelto al crear el buffer: sin bloqueo, sin mapeo perezoso y sin llamar a nvg-core. Un buffer `Private` devuelve `NULL`, como dice el contrato público.
