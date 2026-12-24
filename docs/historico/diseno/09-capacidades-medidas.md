# 09. Lo que el driver NVIDIA 620.70.06 ofrece de verdad, y qué decisiones cierra

> **Histórico** (archivado el 24-dic-2026, antes en `metal/docs/09-capacidades-medidas.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

**Parte de:** [docs/historico/diseno/00-INDICE.md](00-INDICE.md) · **Fecha:** 2026-12-03 · **Fuente:** [features-620.70.06.txt](../../../metal/caps/features-620.70.06.txt), enumeración del ICD propietario a través de la fachada en la ventana P1 del grupo F: 293 extensiones de dispositivo y 14 structs de features, idénticos en dos ejecuciones **[DF]**. La copia original está en la raíz de la carpeta del proyecto.

**Cómo leerlo:** que una extensión aparezca significa que el driver la anuncia. No demuestra que funcione con la fachada ni que acepte lo que NVGMetal le quiera dar. Cada fila marca qué queda por probar.

## 1. Decisiones que esta lista cierra o cambia

| tema | anunciado | consecuencia para el diseño | lo que queda por probar |
|---|---|---|---|
| modelo de binding | `VK_EXT_descriptor_heap` 1, `VK_EXT_descriptor_buffer` 1 (4 features activas), `VK_EXT_mutable_descriptor_type` | **Cambia la recomendación de [02](02-modelo-ejecucion.md) §3:** la ruta preferida de NVGMetal pasa a ser `VK_EXT_descriptor_heap`. Su modelo (heaps de descriptores en memoria, índices escritos por la app o por la GPU) es el más parecido a los argument buffers tier 2 y a `MTLResourceID` de Metal. `descriptor_buffer` queda como alternativa y el set 2 de descriptor indexing como base que ya funciona | que la fachada lo soporte al crear el dispositivo; que air2nvvm y el GLVC puedan expresar accesos por heap (contrato con el grupo A) |
| entrada de shaders S3 | `VK_EXT_shader_object` 1, `VK_KHR_pipeline_binary` 1 | S3 tiene **camino público candidato** ([03](03-interfaz-plugin-xnu-nvg.md) §5) | los bits de feature de estos dos structs no se decodificaron (el volcado da 2 bits y el header tiene 1 campo); hay que confirmar `shaderObject` y `pipelineBinaries` activos, y sobre todo si el driver **acepta un binario producido fuera de él** (ver §2) |
| mesh/object shaders | `VK_EXT_mesh_shader` 1 (y `VK_NV_mesh_shader`) | NVGMetal usa mesh shaders nativos; no se repite la bajada a compute de la referencia | feature bits sin decodificar; traducción en air2nvvm |
| ICB y comandos generados por GPU | `VK_EXT_device_generated_commands` 1 | `MTLIndirectCommandBuffer` codificado por la GPU puede ir por DGC en vez de registros + kernels | semántica frente a Metal (orden, estado heredado) |
| vídeo | `VK_KHR_video_queue` 8; decode H.264, H.265, **AV1**, **VP9**; encode H.264, H.265, **AV1**, más feedback2, intra refresh y quantization map | **V1 de [06](06-video-audio.md) es viable**: NVGVideo sobre Vulkan Video sin CUDA, con AV1 y VP9 que NVEncVT no tiene en Blackwell | colas de vídeo reales (`video_codec_operations` por familia) y decodificación bit-exacta |
| sincronización entre procesos | `VK_KHR_external_semaphore_fd` 1, `VK_KHR_external_fence_fd` 1, `VK_KHR_timeline_semaphore` 2 | `MTLSharedEvent` entre procesos y la opción (b) de [05](05-iosurface-presentacion.md) §5 tienen base en el driver | que el "fd" exportado viaje por vfd/RMT entre procesos (RMT §4.5) |
| IOSurface | `VK_KHR_external_memory_fd` 1, `VK_EXT_image_drm_format_modifier` 2, `VK_EXT_external_memory_host` 1. **No** hay `VK_EXT_external_memory_dma_buf` | el import P1 tiene que ir por fd opaco (token vfd de un objeto RM), como estaba previsto, no por dma-buf | layout de NVAccel y import de VRAM ajena |
| recuperación | `VK_KHR_device_fault` 1, `VK_EXT_device_fault` 2 | tras `VK_ERROR_DEVICE_LOST`, nvg-core puede pedir al driver la descripción del fallo (dirección, tipo, proveedor) y ponerla en el informe y en el `NSError` de Metal ([07](07-inicializacion-recuperacion-telemetria.md) §2.2, etapa 1) | qué rellena el driver en esta GPU |
| memoria | `VK_EXT_pageable_device_local_memory` 1, `VK_EXT_memory_priority` 1, `VK_EXT_memory_budget`, `VK_EXT_host_image_copy` 1 | `MTLResidencySet` y `setPurgeableState` tienen realización real (prioridad y paginación de memoria de dispositivo); `host_image_copy` sirve para `replaceRegion` sin copia intermedia | comportamiento con la fachada |
| tiempos | `VK_KHR_calibrated_timestamps` 1 | `GPUStartTime`/`GPUEndTime` en el reloj de la CPU, y tiempos de presentación del grupo C | — |
| raster order groups | `VK_EXT_fragment_shader_interlock` 1 | `areRasterOrderGroupsSupported` se puede ofrecer cuando air2nvvm lo traduzca | traducción |
| formatos | `textureCompressionBC` sí; `textureCompressionASTC_LDR` y `ETC2` **no** | ASTC y ETC2 no se anuncian (se confirma la regla de [01](01-contrato-metal.md) §2.1) | — |
| sparse | `sparseBinding`, `sparseResidencyBuffer/Image2D/Image3D/2-16 samples/Aliased` | sparse textures/buffers de Metal tienen respaldo; MetalTest debe probarlas por capacidad, no por familia Apple | traducción de las consultas Metal y prueba |
| ray tracing | `VK_KHR_acceleration_structure` 13, `VK_KHR_ray_query`, `VK_KHR_ray_tracing_pipeline` | anunciados, pero el dispositivo con RT exige `libcuda.so.1` y `libnvidia-rtcore.so` en el runtime compartido (grupo F) | grupo F |
| tensor | `VK_KHR_cooperative_matrix` 2 (`cooperativeMatrix` activo, `RobustBufferAccess` no), `VK_NV_shader_atomic_float16_vector` | `simdgroup_matrix` puede ir a cooperative matrix | traducción en air2nvvm |

## 2. Pregunta que sigue abierta para S3

Que el driver anuncie `VK_KHR_pipeline_binary` y `VK_EXT_shader_object` no dice si acepta un binario que no haya producido él. En Vulkan estos binarios llevan una clave y un formato propios del driver; lo normal es que solo acepte los que él mismo exportó con el mismo `pipelineCacheUUID`. Hay dos formas de usarlos sin violar eso:

1. **Como caché, no como entrada:** compilar una vez por S2 (GLVC calculado), exportar el binario con `vkGetPipelineBinaryDataKHR` y reimportarlo en arranques posteriores. Elimina la recompilación, pero no el interposer de la primera vez.
2. **Como entrada:** construir el binario con el NVuc de air2nvvm. Exige conocer el formato del contenedor; es investigación en CPU del grupo A, con las librerías sin modificar.

La arquitectura definitiva (sin SPIR-V) solo exige S2. S3 es una mejora de robustez frente a versiones del driver.

## 3. Lo que no se ha medido todavía

**Actualización:** ambos puntos quedaron medidos en la ventana del Mac; ver [10](10-censo-spi-y-capacidades-mac.md) §2. Era relleno de alineación, no un desajuste de header.


- Los bits de feature de 10 structs que el volcado no decodificó (Vulkan 1.2 y 1.3, acceleration structure, ray query, ray tracing pipeline, mesh shader, shader object, pipeline binary, fragment shading rate y extended dynamic state 3): el recuento de bits no coincide con el header usado. `native/inproc/nvg_caps_dump.c` (PR #7) imprime cada struct con el orden de campos del header con el que se compiló y registra la versión de ese header (`header_version`), así que la próxima lectura no tendrá este desajuste.
- Las familias de colas (cuántas de cómputo asíncrono y de transferencia, y cuáles hacen vídeo), que deciden [02](02-modelo-ejecucion.md) §4.
