# Independencia de NullMoth: diseño técnico (grupo E)

**Pedido por:** Isaac, 2026-12-03 · **Estado:** diseño; no se ha implementado nada ni se ha ejecutado nada en la GPU · **Prioridad:** la última del proyecto, por decisión de Isaac · **No incluye:** reescritura del kext.

## Resumen

Hoy la ruta propietaria sustituye a Mesa (NVK, NAK, NIR) en generación de código y submission, pero **no** a NullMoth: el plugin Metal, el traductor AIR→SPIR-V, la presentación, el vídeo, el audio, los kexts y el empaquetado siguen siendo del fork **[DF, informe §23]**. Este diseño define cómo sustituir el plugin Metal derivado de NullMoth por una implementación propia (**NVGMetal**) escrita desde especificaciones de comportamiento y pruebas propias, orientada solo al driver propietario NVIDIA, y cómo dejar preparada la costura para que algún día el kernel también sea propio.

Las cinco decisiones de fondo:

1. **NVGMetal usa el driver NVIDIA por su interfaz pública (Vulkan) para todo salvo compilar shaders.** No programa la GPU a mano: ese es el modelo de NVK. Lo que Vulkan no cubre pasa por un contrato propio, **NGI** ([03](03-interfaz-plugin-xnu-nvg.md)).
2. **Un único frontend de shaders, AIR → NVVM gráfico → compilador NVIDIA**, con una interfaz estable (`nvg_shader_blob`) que no cambia mientras el grupo A pasa del interposer (S0) al SPIR-V portador (S1), al GLVC calculado (S2) y, si el driver lo permite, al import público de binarios (S3).
3. **El kernel es un transporte de RM con un contrato propio, RMT** ([04](04-contrato-xnu-nvg-kernel.md)). xnu-nvg ya usa un subconjunto pequeño y tipado del kext del fork; ese subconjunto se formaliza con un adaptador `fable-v0`, y un controlador XNU propio futuro solo tendrá que cumplir el mismo contrato.
4. **Presentación sin copia, cumpliendo el ABI de kernel que ya entiende WindowServer** (import de la IOSurface en VRAM y holds de escritura), sin tocar WindowServer ([05](05-iosurface-presentacion.md)).
5. **El fork queda como referencia y recuperación** durante toda la migración: NVGMetal se activa primero por proceso, después por app y solo al final por defecto, siempre con vuelta atrás ([08](08-migracion.md)).

## Arquitectura objetivo

```
App ─► Metal.framework [Apple]
        └─ NVGMetal.bundle: frontal Objective-C (protocolos MTL + SPI censadas)            [TF, nuevo]
             └─ nvg-core: recursos, heaps, encoders, hazards, colas, eventos, caché         [TF, nuevo]
                  ├─ plano de comandos: Vulkan 1.4 del driver NVIDIA (sin loader)
                  └─ plano de control: NGI (shaders, memoria externa, IOSurface, salud, telemetría, módulos)
                       └─ xnu-nvg: libnvg_vulkan.dylib = cargador ELF + shim + vfd          [TF, existe]
                            ├─ libnvgsc: AIR → NVVM SOLID + contrato                         [TF, en research]
                            ├─ libnvidia-eglcore/glcore/glvkspirv/gpucomp 620.70.06          [NVIDIA]
                            ├─ módulos opcionales bajo demanda: cuda (grupo F), video        [NVIDIA + TF]
                            └─ RMT ─► adaptador fable-v0 ─► NVRM.kext del fork               [hoy]
                                   └─ adaptador nvg-kernel ─► controlador XNU propio         [futuro]
                                        └─ GSP 620.70.06 ─► RTX 5050
Presentación: IOSurface en VRAM (IOAccelerator) importada por NGI, holds de escritura en el kernel
Vídeo: NVGVideo (VideoToolbox) sobre Vulkan Video del driver NVIDIA
```

Lo que **no** aparece en ningún proceso NVGMetal: NVK, NAK, NIR, AIR→NIR, el traductor AIR→SPIR-V, el loader de Khronos, código del plugin del fork.

## Documentos

| # | documento | contesta a |
|---|---|---|
| 01 | [Contrato de la implementación Metal](01-contrato-metal.md) | qué promete NVGMetal a apps y frameworks, SPI de Apple, tabla de capacidades, herencias de NVK que no se repiten, método de implementación independiente |
| 02 | [Modelo de recursos, pipelines, colas, memoria y sincronización](02-modelo-ejecucion.md) | cómo se realiza la semántica Metal sobre el driver NVIDIA |
| 03 | [Interfaz plugin Metal ↔ xnu-nvg (NGI)](03-interfaz-plugin-xnu-nvg.md) | el contrato C entre NVGMetal y xnu-nvg, entrada de shaders, módulos opcionales, dónde vive el código |
| 04 | [Contrato xnu-nvg ↔ controlador XNU (RMT)](04-contrato-xnu-nvg-kernel.md) | qué necesita xnu-nvg de cualquier kernel, cómo lo da hoy el fork, alcance del controlador propio |
| 05 | [IOSurface y presentación](05-iosurface-presentacion.md) | import en VRAM, propiedad, formatos, tiling, sincronización, frames en vuelo |
| 06 | [Vídeo y audio](06-video-audio.md) | VideoToolbox sobre Vulkan Video; audio HDMI/DP |
| 07 | [Inicialización, recuperación y telemetría](07-inicializacion-recuperacion-telemetria.md) | arranque por proceso, selección del plugin, niveles de recuperación, esquema de telemetría v2 |
| 08 | [Migración componente por componente](08-migracion.md) | fases M0-M8, K y W, puertas de salida, dependencias con A-G, riesgos |
| 09 | [Capacidades medidas del driver](09-capacidades-medidas.md) | qué anuncia de verdad el ICD 620.70.06 y qué decisiones cierra |
| 10 | [Censo SPI y capacidades en el Mac](10-censo-spi-y-capacidades-mac.md) | qué SPI piden de verdad los frameworks (solo el dispositivo hereda de Apple), features decodificadas, colas y memoria |
| 11 | [ASTC, sparse y memoria tile](11-astc-sparse-tile.md) | ASTC y memoria tile no soportados (sin hardware); sparse tier 1 viable tras ampliar vfd; sonda `test_sparse_probe` |
| 12 | [F4: WindowServer sobre NVGMetal](12-windowserver-f4.md) | cadena CAMetalLayer → IOSurface → flip con NVGA, shaders de QuartzCore (los 16 de imageblock tienen gemelo), censo de WindowServer desde NVGMetal, secuencia K1 de F4 |
| K0 | [Estudio del port del controlador XNU](K0/K0-estudio-port.md) | frontera RM↔SO de open-gpu-kernel-modules 620.70.06, decisiones D-K1..D-K11, fases K0a-K0d |

## Decisiones de Isaac (2026-12-03, 20:55 UTC)

| decisión | resultado |
|---|---|
| dónde vive NVGMetal | **aprobado:** dentro de xnu-nvg, en `metal/`. Un repositorio canónico para toda la infraestructura del controlador; MetalTest sigue siendo independiente |
| plugin del fork como selector por app en M6 | **aprobado como temporal:** no puede convertirse en dependencia permanente de NVGMetal (ver [08](08-migracion.md) M6, criterio de retirada) |
| reconstrucción transparente del dispositivo (L1 etapa 2) | **pospuesta** hasta demostrar que preserva los recursos sin corrupción ni contenido incorrecto |
| controlador XNU propio (pista K) | **diseño e investigación autorizados desde ya**: RMT, especificaciones de comportamiento, interfaces RM/GSP y estudio del port desde los componentes oficiales de NVIDIA. **No** se sustituye físicamente el kext operativo hasta cumplir las condiciones de estabilidad |
| M1 | **autorizada**, junto con todo el trabajo independiente posible |
| runtime ELF | **uno solo y compartido** para gráficos, CUDA, NGX, DLSS y vídeo; sin infraestructura duplicada ([03](03-interfaz-plugin-xnu-nvg.md) §8) |
| SPIR-V portador (S1) | **exclusivamente provisional.** La arquitectura definitiva es AIR → NVVM gráfico sin ninguna dependencia de SPIR-V (S2/S3) |

## Lo que falta medir antes de cerrar partes del diseño

- **Medido [DF], 2026-12-03:** la lista de extensiones del ICD (293) ya existe y está analizada en [09-capacidades-medidas.md](09-capacidades-medidas.md). El driver anuncia `VK_EXT_descriptor_heap`, `descriptor_buffer`, `shader_object`, `pipeline_binary`, `mesh_shader`, `device_generated_commands`, `device_fault`, semáforos externos y Vulkan Video con AV1. Los bits de features, las familias de colas y la memoria quedaron medidos en la ventana del Mac ([10](10-censo-spi-y-capacidades-mac.md)). También el censo SPI de MetalTest: solo el dispositivo hereda de una clase privada de Apple.
- **[P]** Censo SPI con CAMetalLayer, MPS, MetalFX y un juego real; origen del heap de host de 1,5 GiB.
- **[P]** El layout (lineal o block-linear) con el que NVAccel asigna las IOSurfaces en VRAM.
- **[P]** Si el ICD acepta un binario producido fuera de él por `VK_KHR_pipeline_binary` o `VK_EXT_shader_object`.

## Leyenda

Como en el [informe consolidado](../informe-consolidado/INFORME-CONSOLIDADO.md): **[DF]** demostrado físicamente en la RTX 5050, **[DC]** demostrado en CPU, **[ISV]** implementado sin validar, **[IP]** investigación parcial, **[H]** hipótesis, **[P]** pendiente, **[B]** bloqueado. Fuentes revisadas: informe consolidado (§1, 2, 7, 8, 11-16, 19-29), xnu-nvg `stage145-metal-proprietary` b055341 (`native/`, `docs/PRODUCTION-ROADMAP.md`, `research/nvvm_graphics/interpose/`), fork `claude/nvmtl-proprietary-backend` e48d686 (`plugin/`, `kexts/NVRM/*_abi.h`, `docs/HOW-IT-WORKS.md`, `NVMTL-BACKEND-CONTRACT.md`, `SURFACE-FENCE.md`, `CHANNEL-RECOVERY.md`, `PROVENANCE.md`) y MetalTest `nvidia-proprietary-strict` f5b9ab7.
