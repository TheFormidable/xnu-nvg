# 01. Contrato de la implementación Metal

> **Histórico** (archivado el 24-dic-2026, antes en `metal/docs/01-contrato-metal.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

**Parte de:** [docs/historico/diseno/00-INDICE.md](00-INDICE.md) · **Estado:** diseño, nada implementado · **Fecha:** 2026-12-03

Este documento fija qué promete la nueva implementación Metal a las aplicaciones y a los frameworks de Apple, y cómo se demuestra que lo cumple sin derivar del plugin de la referencia. Etiquetas de evidencia como en el informe consolidado: **[DF]** demostrado físicamente, **[DC]** demostrado en CPU, **[H]** hipótesis, **[P]** pendiente.

## 1. Qué es "la implementación Metal"

Es el código que Metal.framework carga para la RTX cuando una app pide un `MTLDevice`. Hoy es `NVMTLDriver.bundle` (clase `NVMTLDevice`, subclase de la clase privada de Apple `MTLIOAccelDevice`, creada con `initWithAcceleratorPort:`) **[DF, código de la referencia]**. Metal.framework lo encuentra porque el IOAccelerator del kext NVAccel publica `MetalPluginName = ../../../Library/GPUBundles/NVMTLDriver` y `MetalPluginClassName = NVMTLDevice` **[DF, Info.plist de NVAccel]**.

La nueva implementación (nombre provisional **NVGMetal**, bundle `NVGMetal.bundle`, clase `NVGMTLDevice`) se divide en dos piezas:

| pieza | lenguaje | qué hace | qué no hace |
|---|---|---|---|
| **Frontal Metal** (`NVGMetal.bundle`) | Objective-C, fino | implementa los protocolos `MTL*` y las SPI que Metal, QuartzCore, MPS, CoreImage y MetalFX llaman; valida argumentos; traduce a llamadas de nvg-core | no conoce Vulkan, ni RM, ni el compilador |
| **nvg-core** (`libnvgcore.dylib`) | C11 | modelo de ejecución de Metal: recursos, heaps, encoders, colas, eventos, hazards, residencia, caché de pipelines; graba comandos en el driver NVIDIA a través de la interfaz NGI ([03](03-interfaz-plugin-xnu-nvg.md)) | no conoce Objective-C ni las clases de Apple |

Separarlas permite probar la lógica de nvg-core en el host (lógica pura: hazards, layouts, suballocación), igual que xnu-nvg prueba hoy sus puentes, sin simular nunca una GPU ni un RM.

## 2. Las tres caras del contrato

### 2.1 Contrato público (API Metal)

- **Fuente de verdad:** la documentación pública de Apple, la Metal Shading Language Specification, las Metal Feature Set Tables y los headers públicos del SDK de macOS 26.
- **Versión objetivo:** la API Metal de macOS 26 (Metal 3 completo y Metal 4 progresivo), familia `MTLGPUFamilyMac2` y `MTLGPUFamilyMetal3`, como anuncia hoy la referencia **[DF]**.
- **Regla de capacidades:** cada capacidad que se anuncia (`supportsFamily:`, `supports*`, límites `max*`, formatos) se deriva de una capacidad real del dispositivo NVIDIA consultada en tiempo de ejecución, y lleva una entrada en la **tabla de capacidades** (sección 4). No se anuncia nada que no tenga una prueba que pase en la RTX 5050.
- **Familias Apple:** no se anuncia ninguna familia `MTLGPUFamilyApple*`. Las funciones que Apple documenta solo para familias Apple (sparse, tile shaders, ASTC, imageblocks, raster order groups) se ofrecen cuando hay una consulta pública por capacidad (`supportsTextureSampleCount:`, `sparseTileSizeWithTextureType:`, `supportsRasterizationRateMapWithLayerCount:` …) y el hardware las respalda; si la única forma de anunciarla es una familia Apple, queda como no ofrecida y documentada. Esto coincide con la deficiencia 7 que el informe atribuye a MetalTest (§24).

### 2.2 Contrato privado con los frameworks de Apple (SPI)

Metal.framework, QuartzCore (CAMetalLayer), MPS, CoreImage y MetalFX llaman al plugin con selectores que no son públicos, y lo tratan como subclase de `MTLIOAccelDevice`, `MTLIOAccelCommandQueue`, `MTLIOAccelBuffer`, etc. La referencia resuelve los selectores que no implementa reenviando la firma a esas clases de Apple (`NVMTLForward.m`) **[DF, código]**.

Decisión de diseño:

1. **Herencia (corregido por el censo, ver [10](10-censo-spi-y-capacidades-mac.md) §1):** NVGMetal hereda de `MTLIOAccelDevice` **solo en el dispositivo**; el resto de objetos son clases propias sobre `NSObject` con los protocolos públicos, como en la referencia, y con eso MetalTest pasa 45/45. Queda por confirmar con CAMetalLayer, MPS y MetalFX en apps reales. Texto original: NVGMetal hereda de las mismas clases base privadas de Apple (`MTLIOAccelDevice` y hermanas). Es lo que hace que IOSurface, drawables, pools de recursos y estadísticas funcionen con WindowServer y CoreAnimation; no hay alternativa pública. Es una dependencia de Apple, no de la referencia.
2. **Censo de SPI:** antes de escribir el frontal se hace un **censo de SPI** con el plugin actual como instrumento de observación: un modo de registro que anota cada selector no público que llega al plugin (quién llama, con qué tipos, con qué frecuencia) en un corpus de apps: MetalTest, una app SwiftUI, Safari (WebGPU/WebGL), un juego Metal, MetalFX, MPS, CoreImage, Vista Previa. El resultado es una **especificación de comportamiento** (`spec/spi-census.md`) con un selector por línea, su semántica observada y la prueba que la verifica. Esto es observación de comportamiento, no copia de código.
3. **Selector desconocido:** en NVGMetal, un selector fuera del censo se registra siempre. En modo estricto (`NVG_STRICT=1`, el que usa MetalTest) se reporta como fallo visible; en modo normal se deja a la clase base de Apple. Nunca se responde con éxito inventado.

### 2.3 Contrato de shaders

- Entrada: AIR (metallib o fuente compilada por Apple en proceso). Único frontend: **AIR → NVVM gráfico → compilador NVIDIA**, por decisión de Isaac del 2026-12-03. El contrato de esa ruta lo mantiene el hilo AIR→NVVM (`/mnt/project-files/nvvm-grafico/contrato-nvvm-solid.md`). NVGMetal solo define la **interfaz** con el compilador (sección 5 de [03](03-interfaz-plugin-xnu-nvg.md)).
- SPIR-V no forma parte del contrato de NVGMetal. Se conserva solo como oráculo de validación (la ruta provisional de la referencia) y no se carga en procesos NVGMetal.
- **Precisión matemática:** la de la MSL Specification (tabla de ULP por función, `fastMathEnabled`, `mathMode`, `mathFloatingPointFunctions` de `MTLCompileOptions`). Las variantes rápidas solo se usan cuando las opciones de la app lo permiten. Esto ata el grupo B (acos/atan2/pow) al contrato: la variante rápida es legal con `fastMathEnabled = YES` (el valor por defecto de Metal) **[H, hay que verificar contra la especificación por función]**.

## 3. Semántica que NVGMetal garantiza (resumen; el detalle está en [02](02-modelo-ejecucion.md))

| área | garantía |
|---|---|
| orden | los command buffers de una `MTLCommandQueue` se ejecutan en el orden de `enqueue`/`commit` |
| hazards | recursos con `MTLHazardTrackingModeTracked` se sincronizan solos entre encoders; los `Untracked` solo con `MTLFence`/`MTLEvent`/barreras de la app |
| completado | `addCompletedHandler` se llama cuando la GPU terminó de verdad (no al enviar), con `GPUStartTime`/`GPUEndTime` medidos |
| errores | un fallo de GPU se refleja en `status = MTLCommandBufferStatusError` y `error` con el código Metal que corresponda; nunca se reporta como completado un trabajo que no se ejecutó |
| memoria | `storageMode` y `cpuCacheMode` se respetan; `contents` de un buffer `Shared` es coherente al terminar el command buffer que lo escribió |
| presentación | `presentDrawable:` presenta solo después de que la GPU terminó de escribir el drawable ([05](05-iosurface-presentacion.md)) |
| capacidades | lo anunciado se cumple; lo no anunciado no se usa en secreto |

## 4. Tabla de capacidades (fuente única)

Un archivo de datos versionado (`caps/nvgmetal-caps.json`) con una fila por capacidad Metal:

```
{ "metal": "supportsRaytracing", "requires": ["VK_KHR_acceleration_structure", "VK_KHR_ray_query", "module:cuda"],
  "test": "metaltest:hardware_ray_intersection", "state": "off", "evidence": "B: libcuda no incorporada" }
```

- `requires` nombra las capacidades del driver NVIDIA (extensiones y features Vulkan consultadas en NGI, o módulos opcionales como CUDA).
- `state` solo puede pasar a `on` con una prueba de MetalTest que pase en la RTX 5050 y quede enlazada en `evidence`.
- El frontal genera las respuestas de `supports*` a partir de esta tabla en tiempo de arranque. El informe de backend (`nvg_backend_report_v2`, [07](07-inicializacion-recuperacion-telemetria.md)) la incluye.

Esto sustituye a `nvmtl_claims.h` de la referencia, que ata los anuncios a NVK (por ejemplo, mesh shaders "bajados a compute en el plugin" porque NVK no tenía `VK_EXT_mesh_shader`).

## 5. Decisiones heredadas de NVK que NVGMetal no repite

| herencia en la referencia [DF salvo indicación] | en NVGMetal |
|---|---|
| tipos internos `nvk_buffer`, `nvk_pipeline`, `nvk_image` en todos los objetos | objetos de nvg-core con handles opacos propios |
| sombra GPU de la tabla de descriptores de imagen de NVK (un kernel cada 64 submits) | no existe: el heap bindless es de NVGMetal y se escribe una vez |
| dummies tipados en el heap (slots 1-5) | `nullDescriptor` de `VK_EXT_robustness2` si el driver lo ofrece **[P]**, o sin dummies y validación en CPU |
| caché de pools limitada a 32 "porque cada pool guarda chunks de NVK" | pools dimensionados por medición en el driver NVIDIA |
| mesh/object shaders bajados a compute + vertex en el plugin | `VK_EXT_mesh_shader` del driver NVIDIA si está **[P]** |
| barrera de ordenación y witness tras cada dispatch | solo en modo diagnóstico explícito (`NVG_DIAG`) |
| una sola `VkQueue` | colas por familia y async compute ([02](02-modelo-ejecucion.md) §4) |
| traductor AIR→SPIR-V cargado siempre | no se carga |
| copia del drawable a la IOSurface | import de la IOSurface en VRAM ([05](05-iosurface-presentacion.md)) |
| canal reconstruido por NVK (`channel-recover`) | recuperación propia por niveles ([07](07-inicializacion-recuperacion-telemetria.md)) |

## 6. Cómo se escribe de forma independiente

1. **Especificaciones de comportamiento** en `spec/` (una por área: recursos, sincronización, presentación, SPI), escritas desde la documentación de Apple y desde la observación (censo de SPI, logs de la referencia, resultados de MetalTest). Cada afirmación de la especificación tiene una prueba.
2. **Pruebas primero:** MetalTest es la suite de aceptación. Las especificaciones nuevas añaden pruebas a MetalTest antes de implementarse (grupo D ya lleva la referencia de imagen, la verificación estricta AIR→NVVM y la precisión por ULP).
3. **La referencia es referencia de comportamiento, no fuente de código.** Se pueden leer sus logs y su comportamiento observable; el código nuevo no se copia de `plugin/` (la referencia, PolyForm Noncommercial). Se reutiliza libremente lo que es de Isaac: el layout universal del PR #36 y los commits del backend propietario. Esto es una regla de independencia técnica, no una auditoría de licencias (que Isaac ha dicho que no es prioridad).
4. **Doble ejecución:** durante la migración, cada prueba de MetalTest corre con la referencia (ruta propietaria) y con NVGMetal en el mismo equipo, y se comparan resultados e imágenes. Una divergencia es un fallo de NVGMetal hasta que se demuestre lo contrario.

## 7. Preguntas abiertas

- **Resuelto el 2026-12-03:** ver [docs/historico/diseno/09-capacidades-medidas.md](09-capacidades-medidas.md). Texto original: lista completa de extensiones y features que anuncia el ICD 620.70.06 a través de la fachada. Solo constan en los logs `VK_EXT_mutable_descriptor_type`, `VK_EXT_image_drm_format_modifier`, `VK_EXT_memory_budget`, `VK_EXT_extended_dynamic_state3`, `VK_EXT_depth_clip_enable`, `VK_EXT_external_memory_host`, `VK_KHR_external_memory_fd`, descriptor indexing, barycentrics y cooperative matrix. Sin esa lista no se pueden cerrar las decisiones que dependen de `VK_EXT_descriptor_buffer`, `VK_EXT_shader_object`, `VK_KHR_pipeline_binary`, `VK_EXT_mesh_shader` o `VK_KHR_video_*`. Es una lectura barata en la próxima ventana física.
- **[P]** ¿Qué selectores SPI son imprescindibles para WindowServer? Solo importa al final (WindowServer no se toca todavía), pero el censo debe incluirlo en modo solo lectura cuando se pueda.
