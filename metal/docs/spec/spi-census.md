# Especificación de comportamiento del frontal de NVGMetal (censo SPI)

**Versión:** 2 (2026-12-03): MetalTest `tests`, `extra` y la escena en ventana con CAMetalLayer. **Fuente:** `spi-census-MetalTest.json` en esta carpeta: mensajes que recibieron las clases del plugin mientras corría MetalTest `--tests-only --seed 7` con el plugin de la referencia en modo propietario (45 PASS). El análisis está en [docs/historico/diseno/10-censo-spi-y-capacidades-mac.md](../../../docs/historico/diseno/10-censo-spi-y-capacidades-mac.md).

**Cómo se usa:** cada selector de este documento es algo que Metal o una app pidió de verdad. NVGMetal lo implementa a partir de la semántica que se indica, no del código de la referencia. La columna "prueba" dice qué lo verifica. Un selector que llegue a NVGMetal y no esté aquí se registra siempre, y en `NVG_STRICT=1` es un fallo visible ([01](../../../docs/historico/diseno/01-contrato-metal.md) §2.2).

## 1. Estructura de clases

| objeto | base | motivo |
|---|---|---|
| dispositivo | `MTLIOAccelDevice` (y por debajo `_MTLDevice`) | Metal lo crea con `initWithAcceleratorPort:` y le delega 241 selectores que ya implementa Apple (225 de `_MTLDevice` y 16 de `MTLIOAccelDevice`) |
| todos los demás | `NSObject` + protocolo público (`MTLBuffer`, `MTLTexture`, `MTLCommandQueue`...) | el censo no muestra ningún método de Apple heredado fuera del dispositivo |

**Confirmado en la versión 2.** La escena en ventana (CAMetalLayer, 600 frames, 64 FPS con el censo activo) y la suite `extra` (MetalFX temporal, Metal 4 y librerías dinámicas) tampoco piden ninguna base privada fuera del dispositivo. CAMetalLayer crea sus drawables con el método **público** `newTextureWithDescriptor:iosurface:plane:` (3 llamadas, una por drawable), lee `iosurface` de la textura en cada presentación y presenta con `presentDrawable:`. MPS y MetalFX espacial ya estaban cubiertos en `tests`. Queda Core Image, que MetalTest no prueba todavía (grupo D).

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

**b) Los hereda NVGMetal de `MTLIOAccelDevice` sin override.** La referencia tampoco los implementa: la clase de Apple responde con lo que lee del registro de IOKit del acelerador.

`lazyInitialize`, `supportLazyInitialization`, `updateGPUSelectionProperties`, `getBuiltInGPUProperties:transferRate:`, `initialKernelCommandShmemSize`, `initialSegmentListShmemSize`, `isBuiltIn`, `isHeadless`, `isLowPower`, `isRemovable`, `isSlotted`, `supportsVertexAmplification`.

Consecuencia: estas respuestas dependen de las propiedades que publica el kext en IOKit, no del plugin. Entran en el contrato RMT/kernel ([04](../../../docs/historico/diseno/04-contrato-xnu-nvg-kernel.md)) como propiedades que el controlador XNU futuro tiene que publicar igual.

**b2) Heredados de las bases de Apple que aparecen solo en la ventana o en `extra`:** `_registerInterestNotification`, `_setAcceleratorService:`, `initWorkarounds`, `isASTCPixelFormatsSupported`, `isMsaa32bSupported`, `isPlacementHeapSupported`, `samplerReductionModeSupport`. Los implementa Apple. Los tres `is*Supported` y `samplerReductionModeSupport` dependen de lo que declare el dispositivo, así que la prueba `limits_profile` tiene que registrar también sus respuestas.

**c) Métodos públicos o semipúblicos que no detectó el filtro de cabeceras.** Están marcados con † en el §3. Son métodos de protocolos públicos cuya declaración ocupa varias líneas (`newComputePipelineStateWithFunction:options:reflection:error:`), propiedades públicas con getter `is`/`are`, o métodos del protocolo que Metal llama directamente (`setLabel:`, `isActive`). NVGMetal los implementa como API pública.

## 3. Contrato por clase (MetalTest)

Lista completa de lo que recibieron las clases del plugin y que el plugin implementa: 141 pares. Se excluyen los heredados de Apple, los métodos de `NSObject` y la mecánica interna de la referencia (`nvmtl*`, `nv*`). † = no aparece en las cabeceras públicas según el filtro (ver §2c).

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

## 3b. Añadidos por `extra` y por la escena en ventana

39 pares de contrato nuevos. Se excluyen `methodSignatureForSelector:` y `forwardingTargetForSelector:`, que son el mecanismo de reenvío de la referencia y no forman parte del contrato. Todo lo que queda es API pública de Metal, incluido Metal 4 (`MTL4CommandQueue`, allocator, residency sets), aunque el filtro de cabeceras no reconozca algunos métodos.

**NVMTLDevice** (11): `newCommandAllocator`, `newCommandBuffer`, `newComputePipelineStateWithDescriptor:error:`, `newComputePipelineStateWithDescriptor:options:reflection:error:`, `newCounterSampleBufferWithDescriptor:error:`, `newDynamicLibrary:error:`, `newMTL4CommandQueue`, `newResidencySetWithDescriptor:error:`, `newTextureWithDescriptor:iosurface:plane:`, `sampleTimestamps:gpuTimestamp:`, `supportsRasterizationRateMapWithLayerCount:`

**NVMTL4Queue** (4): `addResidencySet:`, `commit:count:`, `commit:count:options:`, `signalEvent:value:`

**NVMTL4CommandBuffer** (3): `beginCommandBufferWithAllocator:`, `computeCommandEncoder`, `endCommandBuffer`

**NVMTLComputeCommandEncoder** (3): `sampleCountersInBuffer:atSampleIndex:withBarrier:`, `setBytes:length:atIndex:`, `setThreadgroupMemoryLength:atIndex:`

**NVMTLRenderCommandEncoder** (3): `drawPrimitives:vertexStart:vertexCount:instanceCount:`, `sampleCountersInBuffer:atSampleIndex:withBarrier:`, `setFragmentTexture:atIndex:`

**NVMTLTexture** (3): `iosurface`, `setLabel:`, `usage`

**NVMTL4ComputeEncoder** (2): `endEncoding`, `initWithCommandBuffer:`

**NVMTLBlitCommandEncoder** (2): `copyFromTexture:sourceSlice:sourceLevel:sourceOrigin:sourceSize:toTexture:destinationSlice:destinationLevel:destinationOrigin:`, `sampleCountersInBuffer:atSampleIndex:withBarrier:`

**NVMTLResidencySet** (2): `addAllocation:`, `commit`

**NVMTLCommandBuffer** (1): `presentDrawable:`

**NVMTLCommandQueue** (1): `setLabel:`

**NVMTLCounterSampleBuffer** (1): `resolveCounterRange:`

**NVMTLLibrary** (1): `type`

**NVMTLResSet** (1): `count`

**NVMTLSharedEvent** (1): `waitUntilSignaledValue:timeoutMS:`

## 3c. Preguntas de familia que Apple se responde a sí mismo

`_MTLDeviceFeatureQueries`, una clase de Apple, hizo **217 preguntas `familySupports*` distintas** entre las tres ejecuciones (ray tracing, Metal 4, YCbCr, compresión, tile shaders...). Apple las responde a partir de lo que declara el dispositivo, sin preguntar al plugin método a método. NVGMetal no puede cambiar esas respuestas directamente, solo lo que declara el dispositivo. El registro de libobjc no incluye los valores devueltos. **Pendiente:** ampliar la herramienta de censo para registrar las respuestas de `_MTLDeviceFeatureQueries`, y comparar con la tabla de capacidades que ninguna respuesta prometa algo que el driver no tiene (por ejemplo, ASTC o tile shaders).

## 4. Lo que el censo dice del rendimiento

En los 60 segundos del censo, `NVMTLBuffer` recibió 28 798 mensajes, más que todas las demás clases juntas, y 28 707 de ellos fueron `contents`. Apps y frameworks llaman a `contents` por selector en cada escritura de datos, así que en NVGMetal tiene que ser una lectura de un campo ya resuelto al crear el buffer: sin bloqueo, sin mapeo perezoso y sin llamar a nvg-core. Un buffer `Private` devuelve `NULL`, como dice el contrato público.

En la escena en ventana, los métodos más llamados son `setFragmentTexture:atIndex:` (3942), `sampleCountersInBuffer:atSampleIndex:withBarrier:` (7620 entre los tres encoders, por la medición por pase), `iosurface` (2622), `drawPrimitives:...` (1314) y `presentDrawable:` (1312). Los dos primeros tienen que ser registros de estado sin trabajo hasta el draw, e `iosurface` una lectura de campo.
