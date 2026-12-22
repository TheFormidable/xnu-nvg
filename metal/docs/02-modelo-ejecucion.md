# 02. Modelo de recursos, pipelines, colas, memoria y sincronización

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../README.md) y lo que falta en [PENDIENTES](../../docs/PENDIENTES.md).

**Parte de:** [00-INDICE.md](00-INDICE.md) · **Estado:** diseño · **Fecha:** 2026-12-03

Cómo nvg-core realiza la semántica de Metal sobre el driver propietario NVIDIA (ICD Vulkan 620.70.06 alojado por xnu-nvg). Todo lo que depende de una extensión cuya presencia no consta lleva **[P]**: hay que leer la lista real del ICD antes de cerrar esa parte ([01](01-contrato-metal.md) §7).

## 1. Principio rector

nvg-core usa el driver NVIDIA **por su interfaz pública (Vulkan 1.4 + extensiones)** para todo lo que no sea compilar shaders. No programa clases de GPU, pushbuffers ni GPFIFO por su cuenta: eso es exactamente la arquitectura de NVK (un driver de usuario completo escrito a mano) y duplicaría lo que el driver NVIDIA ya hace mejor **[DF: el propietario gana en submission de cómputo y pases sencillos, informe §0.5]**. Las únicas puertas no públicas son las de compilación (GLV/gpucomp) y las de memoria/presentación que Vulkan no cubre, y pasan todas por NGI ([03](03-interfaz-plugin-xnu-nvg.md)).

## 2. Recursos

### 2.1 Objetos

| Metal | nvg-core | realización en el driver NVIDIA |
|---|---|---|
| `MTLBuffer` | `nvg_buffer` (asignación + offset + dirección GPU) | suballocación de un `VkDeviceMemory` con `VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT`; `gpuAddress` = dirección de dispositivo |
| `MTLTexture` | `nvg_image` + vistas | `VkImage` (tiling óptimo salvo IOSurface/linear), vistas por swizzle/formato |
| `MTLSamplerState` | `nvg_sampler` | `VkSampler` deduplicado por descriptor |
| `MTLHeap` | `nvg_heap` (rango de memoria propio) | un `VkDeviceMemory` dedicado; los recursos del heap son alias en él (`placement` explícito o automático) |
| `MTLAccelerationStructure` | `nvg_accel` | `VK_KHR_acceleration_structure`, solo con el módulo CUDA cargado (grupo F) |
| `MTLIndirectCommandBuffer` | `nvg_icb` | registros en buffer + ejecución con `vkCmdDraw*Indirect`/device-generated commands si existe **[P]** |
| `MTLResidencySet` | `nvg_residency` | prioridad de memoria (`VK_EXT_pageable_device_local_memory` **[P]**) o no-op documentado |

### 2.2 Identidad de recurso

Cada recurso tiene un `nvg_resource_id` de 64 bits estable durante su vida: es el `MTLResourceID` que la app escribe en argument buffers (índice en el heap bindless, ver §3) y la clave de hazards y residencia. Nunca se reutiliza mientras haya trabajo GPU que lo referencie (contador de época por slot).

## 3. Modelo de binding (sustituye la "tabla NVK")

El ABI de binding es el que ya consumen la ruta provisional y air2nvvm **[DF, log p25]**, formalizado como **NVG Binding ABI v2** y publicado en `include/nvg_binding_abi.h` (código de Isaac, PR #36, reutilizable):

- **set 0** (por pipeline, rápido): buffers 0-31, texturas 32-159, samplers 160-191, storage 480-607, tabla de direcciones 640 (`[31 x i64]`), push constants de 48 B.
- **set 2** (global, por dispositivo): heap bindless de texturas, samplers, storage images y texel buffers, `UPDATE_AFTER_BIND | PARTIALLY_BOUND`, creado una vez, nunca movido.

Cambios frente a la referencia:

1. **Sin sombra ni copias:** el heap bindless se escribe solo al crear o destruir un recurso. No hay kernel que copie tablas cada N submits.
2. **Argument buffers tier 2:** un argument buffer es memoria de la app; contiene direcciones GPU (buffers) y `MTLResourceID` (índices del heap) que el shader AIR→NVVM lee directamente. El encoder de argumentos (`MTLArgumentEncoder`) solo escribe esos valores. No hay traducción de layout en el momento del draw.
3. **Ruta preferida (actualizado con [09](09-capacidades-medidas.md)):** el driver anuncia `VK_EXT_descriptor_heap` y `VK_EXT_descriptor_buffer` **[DF, enumeración]**; la preferida pasa a ser `descriptor_heap`, con `descriptor_buffer` como alternativa. Texto original: `VK_EXT_descriptor_buffer` haría que el heap sea memoria normal escrita por CPU o GPU, lo que encaja aún mejor con argument buffers escritos por la GPU. Si no está, se usa descriptor indexing (ya presente **[DF]**).
4. **Versionado:** el ABI lleva versión; el GLVC de air2nvvm y nvg-core la comprueban al crear el pipeline. Una discrepancia es un error de creación, no un fallo silencioso.

## 4. Colas y submission

### 4.1 Mapeo

- nvg-core abre, al crear el dispositivo, **una cola por familia útil**: gráfica+cómputo, cómputo asíncrono y transferencia. **Medido** ([10](10-censo-spi-y-capacidades-mac.md) §2): familia 0 gráficos+cómputo (16 colas), familia 2 cómputo asíncrono (8), familia 1 transferencia (2), y una cola de decode y otra de encode de vídeo.
- Una `MTLCommandQueue` es una **línea de tiempo lógica** (un timeline semaphore propio), no una `VkQueue`. Los command buffers de una `MTLCommandQueue` se reparten por encoder a la cola física adecuada (blit puro → transferencia; cómputo sin dependencia de render → async compute cuando la cola lo permita) y se encadenan con el timeline para conservar el orden Metal.
- Política inicial conservadora: todo a la cola gráfica (como hoy) y activar el reparto por medición; el grupo B mide el solapamiento (`concurrent_queues`: 1,31× hoy frente a 2,71× en B **[DF]**).

### 4.2 Command buffer

- Un `MTLCommandBuffer` graba uno o más `VkCommandBuffer` de pools por hilo, reciclados por época.
- `commit` entrega a un **hilo de envío por cola física** (no por cola Metal), que agrupa submits contiguos en un solo `vkQueueSubmit2` y señaliza el timeline.
- `frames_in_flight`: no lo decide nvg-core. Lo limita el número de drawables del CAMetalLayer y la app. nvg-core no introduce esperas de CPU propias.

### 4.3 Barreras

Dos clases y solo dos:

| clase | cuándo | en producción |
|---|---|---|
| **corrección** | hazards de recursos `Tracked`, transiciones de layout de imagen, `MTLFence`, `memoryBarrier` de la app, fin de render pass | sí |
| **diagnóstico** | witness por dispatch, barrera total tras cada dispatch/pass, fills de marca | solo con `NVG_DIAG=1`; se cuentan aparte en la telemetría |

El informe atribuye a las barreras y al witness por dispatch una parte probable de los 9,0 µs por dispatch frente a 1,9 **[H]**. En NVGMetal no existen fuera de diagnóstico.

## 5. Hazards (seguimiento automático)

- **Granularidad:** por recurso (buffer o subrecurso de imagen: nivel de mip × capa), con estado `{última escritura: encoder, etapa, acceso; lecturas desde entonces}`.
- **Dentro de un command buffer:** al abrir un encoder se calculan las dependencias contra los encoders anteriores del mismo command buffer y se emite **una** barrera agregada (`vkCmdPipelineBarrier2` con todas las dependencias del encoder).
- **Entre command buffers de la misma cola Metal:** las cubre el timeline (orden total) más barreras de memoria al inicio del command buffer cuando cambia de cola física.
- **Entre colas Metal:** Metal no garantiza orden; solo `MTLEvent`/`MTLSharedEvent`. nvg-core no añade sincronización entre colas que Metal no pide.
- **Untracked:** cero trabajo de seguimiento; la app es responsable (`MTLFence`, `MTLEvent`).
- **Heaps:** por defecto `Untracked` (como en Metal); un heap `Tracked` se sigue como un único recurso.

La lógica de hazards es C puro, probada en el host con trazas de MetalTest.

## 6. Memoria

### 6.1 Tipos

| `storageMode` | memoria | nota |
|---|---|---|
| `Private` | device-local | la normal |
| `Shared` | host-visible coherente; **device-local + host-visible: el driver la ofrece** (tipo 4, toda la VRAM, medido en [10](10-censo-spi-y-capacidades-mac.md) §2) | la referencia deja los `Shared` siempre en RAM del sistema (`NVMTL_SHARED_VRAM` desactivado) **[DF]**; NVRM de la referencia amplía BAR1 a 8 GB **[DF, HOW-IT-WORKS]**. Elegir VRAM o sysmem por tamaño y patrón de acceso es medición del grupo B **[P]** |
| `Managed` | no existe en Apple Silicon; en Mac2 sí: device-local + copia sombra en sysmem, `didModifyRange:` sube, `synchronizeResource:` baja | |
| `Memoryless` | device-local de vida de render pass (`LAZILY_ALLOCATED` no existe en NVIDIA de escritorio: se asigna normal y se reutiliza de un pool) | |

### 6.2 Asignador

- **Un solo asignador de dispositivo** en nvg-core: bloques de 64 MiB (o el tamaño que recomiende el driver) por tipo de memoria, suballocación con buddy para recursos ≤ 4 MiB y asignaciones dedicadas por encima. Hoy xnu-nvg redondea a 2 MiB por RM **[DF]**: el asignador trabaja por encima de ese grano.
- **Presupuesto:** `VK_EXT_memory_budget` (presente **[DF]**) alimenta `recommendedMaxWorkingSetSize` y `currentAllocatedSize` con valores medidos.
- **Purgeable:** `setPurgeableState:` libera de verdad la memoria en `Empty` y la marca en `Volatile`.
- **Zero-fill:** solo cuando Metal lo exige (texturas y buffers nuevos que la app lee sin escribir son indefinidos en Metal; la referencia rellena con ceros **[DF]**). Se mantiene el relleno para buffers por compatibilidad hasta medir su coste.

### 6.3 Memoria compartida con otros módulos

El asignador exporta e importa memoria con `VK_KHR_external_memory_fd` (presente **[DF]**; el "fd" es un token de vfd, no un descriptor Linux real). Es la base para:
- IOSurface en VRAM ([05](05-iosurface-presentacion.md));
- interoperabilidad con el módulo CUDA opcional del grupo F (`cuImportExternalMemory` sobre el mismo objeto RM), sin un segundo gestor de memoria;
- vídeo ([06](06-video-audio.md)).

## 7. Pipelines

- **Clave propia de pipeline** (sustituye al FNV-1a del SPIR-V): `SHA-256(hash AIR de cada función + constantes de función + estado del pipeline relevante + versión del NVG Binding ABI + manifiesto del driver)`. El manifiesto (`adapters/620.70.06.json`) ya da hashes de los módulos ELF **[DF]**.
- **Compilación:** asíncrona en un pool de hilos (`newRenderPipelineStateWithDescriptor:completionHandler:` real, no síncrona disfrazada). AIR→NVVM y el compilador NVIDIA corren en paralelo por pipeline.
- **Caché persistente propia** indexada por la clave anterior, con el NVuc/pipeline binario del driver como valor. Hoy la caché de disco de NVIDIA (`GLCache`) está vacía **[DF]** y la escena tarda unos 670 ms en compilar **[DF]**.
- **Variantes:** las que Metal permite (constantes de función, `MTLLinkedFunctions`, visible functions) se resuelven en AIR→NVVM; las variantes de estado (formatos de render target, blending) en el pipeline del driver.
- Cómo entra el código NVVM en el driver: [03](03-interfaz-plugin-xnu-nvg.md) §5.

## 8. Sincronización

| Metal | nvg-core | realización |
|---|---|---|
| orden de una `MTLCommandQueue` | timeline por cola Metal | `VkSemaphore` timeline |
| `MTLFence` | dependencia entre encoders | barrera (misma cola física) o timeline (colas distintas) |
| `MTLEvent` | timeline local | `VkSemaphore` timeline, wait/signal en el submit |
| `MTLSharedEvent` | timeline exportable | timeline exportado como token vfd (`VK_KHR_external_semaphore_fd` **[P]**); `signaledValue` lee el contador; `notifyListener:` lo atiende el hilo de completado |
| `MTLSharedEvent` entre procesos (`newSharedEventHandle`) | objeto RM compartible | **[P]**: requiere el contrato de kernel de [04](04-contrato-xnu-nvg-kernel.md) §4.5 |
| `waitUntilCompleted`, completion handlers | hilo de completado por dispositivo | `vkWaitSemaphores` sobre el timeline; termina en la espera de eventos del kernel (selector 6 hoy) |
| `addScheduledHandler` | al entrar en la cola física | al volver `vkQueueSubmit2` |
| `GPUStartTime`/`GPUEndTime` | timestamps | `vkCmdWriteTimestamp2` al inicio y fin, convertidos a `mach_absolute_time` |

El pool de fences del backend propietario actual bajó la ida y vuelta de un dispatch de 784 a 116 µs **[DF]**; con timelines no hace falta un pool, pero el objetivo de latencia se conserva como criterio de aceptación.

## 9. Criterios de aceptación de este modelo

1. MetalTest `tests` sin regresión frente a la ruta propietaria de la referencia (45 PASS, 4 UNSUPPORTED hoy **[DF]**), con imagen idéntica en las pruebas con referencia.
2. CPU por dispatch y por draw iguales o mejores que la referencia en la ruta propietaria (9,0 µs y 2,5-3,7 µs hoy **[DF]**), con objetivo de acercarse a B (1,9 µs y 0,7-1,5 µs).
3. `concurrent_queues` con solapamiento > 1,31×.
4. Cero barreras de diagnóstico en modo producción (contador en la telemetría).
5. Prueba larga ≥ 2 h y multiproceso sin Xid ni fugas de objetos RM (contadores de vfd).
