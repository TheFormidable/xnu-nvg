# 10. Resultados de la ventana en el Mac: censo SPI de MetalTest y capacidades decodificadas

> **Histórico** (archivado el 24-dic-2026, antes en `metal/docs/10-censo-spi-y-capacidades-mac.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

**Parte de:** [docs/historico/diseno/00-INDICE.md](00-INDICE.md) · **Fecha:** 2026-12-03 · **Fuente:** lote del grupo E ejecutado por el hilo MetalTest con el commit `bb8e3f0`. Los datos crudos están en [mac/](../../../metal/caps).

| | resultado |
|---|---|
| `nvg_caps_dump` | rc 0; header 363; 23 extensiones de instancia y 293 de dispositivo; ni `VkDevice` ni submits |
| censo SPI | 12,4 millones de líneas de libobjc; 526 pares receptor/selector en las clases del plugin y de Apple; 38 clases |
| MetalTest (`--tests-only --seed 7`, runner con guarda) | PASS 45, FAIL 0, UNSUPPORTED 4; las 53 funciones por el compilador de NVIDIA |
| estabilidad | WindowServer siguió en el PID 204. `nvrm_xid_count` 16 y `nvrm_fence_wait_timeout` 34 antes y después; el resto de los contadores de error en 0 |
| desviaciones | `--suite` no existe en MetalTest y se usó `--tests-only`. SIP elimina `DYLD_INSERT_LIBRARIES` al pasar por bash, así que el runner lo aplica solo a MetalTest con `NVG_MT_INSERT` (ver `mac/LEEME.txt`) |

## 1. Censo SPI: lo que los frameworks de Apple piden al plugin

**Hallazgo principal: la superficie privada es mucho menor de lo que suponía el diseño.** En la referencia, solo `NVMTLDevice` hereda de una clase privada de Apple (`MTLIOAccelDevice`, y esta de `_MTLDevice`). Buffers, texturas, colas, command buffers, encoders, pipelines, heaps y eventos son subclases de `NSObject` que cumplen los protocolos públicos de Metal. Se ve en el registro, porque todo método heredado de esas clases lo implementa `NSObject`, y se confirma en las declaraciones `@interface` de la referencia. Con eso, MetalTest pasa 45 de 45.

Clasificación de los 526 pares observados:

| papel | pares | qué significa para NVGMetal |
|---|---|---|
| heredado de una base de Apple | 241 | todos en el dispositivo (225 de `_MTLDevice` y 16 de `MTLIOAccelDevice`). NVGMetal los obtiene gratis al heredar de `MTLIOAccelDevice` |
| contrato que implementa el plugin | 141 | lo que NVGMetal tiene que implementar: 53 en el dispositivo y 88 en el resto de clases. Casi todo son métodos de los protocolos públicos |
| heredado de `NSObject` u override de `NSObject` | 85 | sin contenido de Metal |
| interno de la referencia (`nvmtl*`, `nv*`) | 45 | mecánica propia de la referencia: no es contrato y no se reproduce |
| clases de Apple en sí | 14 | `initWithAcceleratorPort:`, el pool de memoria compartida de `MTLIOAccelDevice` y `_MTLDeviceFeatureQueries` |

Selectores privados que el plugin implementa y Apple le pide (no aparecen en las cabeceras públicas del SDK):

- en el dispositivo: `initWithAcceleratorPort:`, `featureProfile`, `targetDeviceArchitecture`, `maxComputeThreadgroupMemory`, `maxTextureLayers`, `supportsInt64`;
- heredados de `MTLIOAccelDevice` sin override: `lazyInitialize`, `supportLazyInitialization`, `updateGPUSelectionProperties`, `getBuiltInGPUProperties:transferRate:`, `initialKernelCommandShmemSize`, `initialSegmentListShmemSize`, `isBuiltIn`, `isHeadless`, `isLowPower`, `isRemovable`, `isSlotted`, `supportsVertexAmplification`.

`_MTLDeviceFeatureQueries` (de Apple) valida el dispositivo y pregunta por familias de funciones: arrays de texturas, saltos de command buffer, filtrado bicúbico, shuffles y reducciones SIMD, y texturas de lectura y escritura tier 2. Lo que responde depende de lo que el dispositivo declara, así que la tabla de capacidades tiene que cubrir esas preguntas.

### Decisión que cambia en [01](01-contrato-metal.md) §2.2

El diseño decía que NVGMetal heredaría de `MTLIOAccelDevice` "y hermanas" (`MTLIOAccelBuffer`, `MTLIOAccelCommandQueue`...). El censo lo corrige: **NVGMetal hereda de `MTLIOAccelDevice` solo en el dispositivo. El resto de objetos son clases propias sobre `NSObject` que cumplen los protocolos públicos.** La dependencia de SPI de Apple se reduce a 18 selectores privados del dispositivo. Esto acota mucho el riesgo ante cambios de macOS.

### Lo que este censo no cubre todavía

MetalTest en `--tests-only` no pasa por CAMetalLayer, MPS, Core Image ni MetalFX de una app real. Son justo los caminos donde Apple podría esperar un `MTLIOAccelTexture` o un `MTLIOAccelResource` y no un `NSObject`. Faltan, en este orden: una app SwiftUI con CAMetalLayer, un juego Metal, MPS/MetalFX y Vista Previa. Safari y otras apps con hardened runtime ignoran la inyección; quedan fuera y se listan como no cubiertas, sin suponer nada.

El censo cuenta mensajes recibidos, no quién los envía. Las llamadas del plugin a sí mismo también cuentan, y por eso los selectores `nvmtl*` se separan aparte.

## 2. Capacidades decodificadas

Los bits ya tienen nombre ([mac/caps-620.70.06-decoded.json](../../../metal/caps/caps-620.70.06-decoded.json), generado con `native/inproc/decode_caps.py` y el registro de Khronos). **El desajuste de "N bits para N-1 campos" era el relleno de alineación:** un struct con un número impar de `VkBool32` lleva una palabra de relleno al final. Las 20 palabras de relleno valen 0, y el decodificador lo comprueba.

Features desactivadas, de las 20 estructuras leídas (todo lo demás está activo):

| struct | desactivado | consecuencia |
|---|---|---|
| Vulkan 1.1 | `storageInputOutput16`, `protectedMemory` | entradas y salidas de shader de 16 bits se amplían a 32 en air2nvvm; sin memoria protegida |
| Vulkan 1.3 | `textureCompressionASTC_HDR` | ASTC fuera, como ya se sabía |
| cooperative matrix | `cooperativeMatrixRobustBufferAccess` | `simdgroup_matrix` sin accesos robustos |
| acceleration structure | `accelerationStructureIndirectBuild`, `accelerationStructureHostCommands` | builds de BVH solo directos y en GPU (lo normal en Metal) |

**Confirmado activo:**

- Vulkan 1.2 completo (47 de 47) y Vulkan 1.4 completo (21 de 21);
- `descriptorHeap` y `descriptorHeapCaptureReplay`;
- descriptor buffer (4 de 4);
- `shaderObject` y `pipelineBinaries`;
- mesh shaders completos (task, mesh, multiview, VRS por primitiva y queries);
- device generated commands (2 de 2);
- fragment shader interlock (3 de 3);
- extended dynamic state 3 (31 de 31);
- `pageableDeviceLocalMemory`;
- ray query.

Con esto, S3 y `VK_EXT_descriptor_heap` pasan de "anunciado" a "anunciado y con la feature activa". Que el driver acepte un binario externo sigue abierto ([09](09-capacidades-medidas.md) §2).

### Familias de colas (cierra [02](02-modelo-ejecucion.md) §4.1)

| familia | capacidades | colas | timestamps | uso en NVGMetal |
|---|---|---|---|---|
| 0 | gráficos + cómputo + transferencia + sparse | 16 | 64 bits | cola principal (render y cómputo dependiente) |
| 1 | transferencia + sparse | 2 | 64 | blit puro y subidas |
| 2 | cómputo + transferencia + sparse | 8 | 64 | cómputo asíncrono |
| 3 | decode de vídeo: H.264, H.265, AV1, VP9 | 1 | 32 | NVGVideo (V1) |
| 4 | encode de vídeo: H.264, H.265, AV1 | 1 | 32 | NVGVideo (V1) |
| 5 | optical flow (NV) + transferencia | 1 | 64 | sin uso por ahora (posible ayuda para frame pacing; no para Frame Generation) |

Hay colas de sobra para el reparto de [02](02-modelo-ejecucion.md) §4.1. Las colas de vídeo existen de verdad y no solo como extensión anunciada, lo que confirma V1 de [06](06-video-audio.md).

### Memoria

| heap | tamaño | tipos |
|---|---|---|
| 0, device-local | 7,96 GiB | tipo 1 device-local; **tipo 4 device-local + host-visible + coherente** |
| 1, host | 1,5 GiB | tipo 2 host-visible coherente; tipo 3 host-visible coherente con caché; tipo 0 sin flags |

- **El driver expone toda la VRAM como host-visible (ReBAR).** El tipo 4 hace posible `MTLStorageModeShared` en VRAM, sin copia, como planteaba [02](02-modelo-ejecucion.md) §6.1. Elegir VRAM o sysmem por tamaño y patrón sigue siendo medición del grupo B.
- **El heap de host es de solo 1,5 GiB**, cuando el driver de Linux suele anunciar la mitad de la RAM. Probablemente sea un límite de la fachada o de vfd. Hay que averiguar de dónde sale antes de basar `Shared` en sysmem en apps grandes: lo dejo como pregunta para el grupo C y no lo trato como un dato del hardware.

## 3. Pendiente

- Censo en el resto del corpus (SwiftUI con CAMetalLayer, juego, MPS/MetalFX, Vista Previa). Necesita otra ventana del mismo tipo.
- El origen del heap de host de 1,5 GiB.
- Escribir `metal/docs/spec/spi-census.md` (selector, semántica observada y prueba), empezando por los 18 selectores privados del dispositivo.

## 4. Segunda ventana (2026-12-03, 22:05 UTC): legacy-v0 y censo de `extra` y de la ventana

Datos en la carpeta del proyecto `independencia-ref/mac2/`. Guarda limpia: WindowServer siguió en el PID 204 y `nvrm_xid_count` en 16.

**RMT legacy-v0 contra NVRM.kext: PASS 17/17.**
- RM 620.70.06, PCI 10de:2d83.
- Bits `TOKEN_MAP | EVENT_REASON` (0x3).
- Índice de cliente 409.
- Evento con timeout 0: razón 1 ("solo se leyó la cuenta").
- El adaptador rechazó el escape prohibido y el CHECK_VERSION de tamaño incorrecto sin que llegaran al kernel.

Con esto, `legacy-v0` (PR #9, ya integrado) cumple las operaciones de solo lectura del contrato RMT. El siguiente paso es que vfd lo use, con MetalTest completo como prueba de que el comportamiento no cambia.

**Censo SPI:**
- `extra`: PASS 3 y UNSUPPORTED 3 (ASTC, sparse y tile shaders, por familia Apple). Cubre MetalFX temporal, Metal 4 y librerías dinámicas.
- Escena en ventana: PASS a 64 FPS con el censo activo. Imagen determinista e igual a la referencia de CPU.

Resultados:
- **CAMetalLayer no exige ninguna base privada:** fuera del dispositivo, todo sigue siendo `NSObject`. Los drawables se crean con el método público `newTextureWithDescriptor:iosurface:plane:`, y CoreAnimation lee `iosurface` en cada presentación. La decisión del §1 queda confirmada para el camino de presentación.
- **39 selectores de contrato nuevos**, todos de API pública, incluido Metal 4. Están en [spec/spi-census.md](../../../metal/docs/spec/spi-census.md) §3b.
- **7 privados heredados nuevos** en el dispositivo, que implementa Apple (`isASTCPixelFormatsSupported`, `isPlacementHeapSupported`, ...).
- **217 preguntas `familySupports*`** que Apple se responde a sí mismo a partir de lo que declara el dispositivo. Falta registrar las respuestas para comprobar que ninguna promete algo que el driver no tiene.
