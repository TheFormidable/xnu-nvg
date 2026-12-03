# Respuestas de familia de Apple (`_MTLDeviceFeatureQueries`)

**Parte de:** [spi-census.md](spi-census.md) §3c · **Fecha:** 2026-12-03 · **Herramienta:** `metal/tools/family-answers/family_answers.m`

Metal crea un `_MTLDeviceFeatureQueries` por dispositivo (`-initFeatureQueries`). Ese objeto responde a las preguntas `familySupports*` a partir de lo que declara el dispositivo, sin preguntar al plugin método a método. El censo SPI vio 217 de estas preguntas, pero el registro de libobjc no guarda las respuestas. `family_answers` las vuelve a hacer, fuera de cualquier app, al objeto que guarda el propio dispositivo. Solo lee: no crea colas ni recursos, no envía nada a la GPU y nunca llama a `-validate`.

## Pasada 1: plugin instalado (ruta NVK)

Datos: [family-answers-run1-nvk.json](family-answers-run1-nvk.json).
- Dispositivo: `NVMTLDevice`, "NVIDIA GeForce RTX 5050 (NVMTL over … (NVK GB207-A))", macOS 26.7.3.
- Respuestas: 231 preguntas, 95 a 1 y ninguna sin llamar, tomadas del objeto del propio dispositivo (`device-ivar`).
- Guarda limpia: WindowServer y los 30 contadores de fallo sin cambios.

Esta pasada mide **lo que ven hoy las apps** con el plugin instalado. La ruta propietaria necesita el plugin de desarrollo y se mide aparte (pasada 2, `--plugin`).

### 1. El plugin promete en la API pública cosas que la tabla de familia de Apple niega

| pregunta | pública | familia |
|---|---|---|
| `supportsFunctionPointers` / `…FromRender` | 1 | 0 |
| `supportsRenderDynamicLibraries` | 1 | 0 |
| `supportsRaytracingFromRender` | 1 | 0 |
| `supportsPullModelInterpolation` | 1 | 0 |
| `supportsShaderBarycentricCoordinates` | 1 | 0 |
| `supportsFamily:Metal4` | 1 | todas las `familySupportsMTL4*` a 0 |
| `supportsPrimitiveMotionBlur` | 0 | 1 |

Los frameworks de Apple, como MetalFX, MPS o el compilador, consultan la tabla de familia y no el getter público. Una app puede ver "sí" en el getter y recibir "no" de Metal. NVGMetal tiene que declarar el dispositivo de forma que **las dos respuestas coincidan**. Lo correcto es corregir lo que se declara, no sobrescribir getters. `Metal4` es el caso más grave: el dispositivo lo anuncia, pero Apple niega todos los componentes de Metal 4.

### 2. La familia dice "sí" donde el driver no lo cumple

Comparado con las capacidades medidas del ICD 620.70.06 (`metal/caps/`):

- `familySupportsRayTracingIndirectInstanceAccelerationStructureBuild` = 1, pero el driver tiene `accelerationStructureIndirectBuild` **desactivado**. Es el único "sí" de familia sin respaldo directo en el driver. Si NVGMetal lo declara, tiene que construir con el número de instancias leído en GPU por otra vía real, o no declararlo.
- No tienen un equivalente Vulkan directo y quedan como pendientes de prueba: `RayTracingTraversalMetrics`, `GPUStatistics`, `PerformanceStateAssertion`, `BufferlessClientStorageTexture` y `LinearTextureFromSharedBuffer`.
- `PrimitiveMotionBlur` y `RayTracingCurves` = 1: el driver anuncia `VK_NV_ray_tracing_motion_blur` y `VK_NV_ray_tracing_linear_swept_spheres`, pero queda por comprobar que la feature esté activa.

ASTC (0) y tile shaders (0) salen bien: no se prometen.

### 3. La familia dice "no" donde el driver sí puede

| familia a 0 | el driver lo tiene |
|---|---|
| `MeshShaders` (y `Metal3` anunciado) | `VK_EXT_mesh_shader`, `meshShader` |
| `SIMDGroupMatrix` | `VK_KHR_cooperative_matrix` |
| `Int64` | `shaderInt64` |
| `AtomicFloat` | `VK_EXT_shader_atomic_float` |
| `NativeHardwareFP16` | `shaderFloat16` |
| `RasterOrderGroups` | `fragmentShaderPixelInterlock` |
| `VertexAmplification` | `multiview` |
| `SparseTextures`, `SparseHeaps` | `sparseResidencyImage2D/3D` |
| `DepthBoundsTesting` | `depthBounds` |
| `CustomBorderColor` | `VK_EXT_custom_border_color` |
| `SamplerReductionMode` | `samplerFilterMinmax` |
| `VariableRateRasterization` | `VK_KHR_fragment_shading_rate` |
| `YCBCRFormats*` | `samplerYcbcrConversion` |
| `ShaderBarycentricCoordinates` | `fragmentShaderBarycentric` |

Para Metal, estas funciones no existen en este dispositivo aunque el hardware las tenga. Para cada una, NVGMetal tiene que decidir entre declararla, con su prueba en MetalTest, o seguir negándola. Las respuestas dependen de lo que declara el dispositivo (`featureProfile`, `targetDeviceArchitecture` y similares). El siguiente paso es averiguar qué declaración activa cada familia.

## Pasada 2: ruta propietaria (plugin de desarrollo, `--plugin`)

Datos: [family-answers-run2-proprietary.json](family-answers-run2-proprietary.json).
- Dispositivo: "NVIDIA GeForce RTX 5050 (NVMTL over NVIDIA GeForce RTX 5050)", ya sin NVK. Es el mismo `registryID`, con 231 respuestas tomadas de `device-ivar`.
- Lanzada una vez por Isaac. Guarda limpia: WindowServer en el PID 204 y los 30 contadores de fallo a 0 antes y después.
- La fachada creó el `VkDevice` (RM 620.70.06), con solo los `NVG_CONTROL_REFUSED errno=95` habituales.

**Solo cambian cinco claves, y todas pasan de 1 a 0:**

| clave | NVK | propietaria |
|---|---|---|
| `familySupportsProgrammableSamplePositions` | 1 | 0 |
| `familySupportsRayTracingTraversalMetrics` | 1 | 0 |
| `areProgrammableSamplePositionsSupported` | 1 | 0 |
| `supportsRaytracing` | 1 | 0 |
| `supportsRaytracingFromRender` | 1 | 0 |

El resto queda igual, incluidas las siete contradicciones de la sección 1 y Metal 4.

**Hallazgo nuevo:** en la ruta propietaria, el getter público `supportsRaytracing` dice 0, pero la familia sigue diciendo 1 en el resto de ray tracing: `RayTracingCurves`, `ICBs`, `MultiLevelInstancing`, `PerPrimitiveData`, `BuffersFromTables`, `IndirectInstanceAccelerationStructureBuild` y `HeapAccelerationStructureAllocation`. Es otra contradicción entre las dos tablas, y en este caso en sentido contrario: el driver sí tiene `rayQuery` y aceleración de BVH, y es el plugin el que lo apaga en la API pública. Para NVGMetal, el ray tracing es un claim que hay que decidir con su prueba (grupo F) y declarar igual en las dos tablas.

## Pendiente

- Mapear qué propiedad declarada por el dispositivo cambia cada respuesta, empezando por `MeshShaders`, `Int64`, `SIMDGroupMatrix` y Metal 4.
- Añadir a `nvgmetal-caps.json` una regla que compruebe que cada claim público coincide con la familia (sección 1).
