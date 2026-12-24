# Independencia de reference driver: diseño técnico (grupo E)

> **Histórico** (archivado el 24-dic-2026, antes en `metal/docs/00-INDICE.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

**Documento histórico, actualizado para la decisión vigente.** El plan de 2026-12-03 está supersedido: el objetivo actual
es reconstruir independientemente la pila dentro de `xnu-nvg`, incluido el kernel. No se permite dependencia de
producción en la referencia/ref ni en Mesa NVK/NAK. Las secciones que describen esas piezas como ruta actual son archivo
histórico, no instrucciones operativas. El build host del 2026-12-10 compiló NVGMetal y sus kexts; la suite host tuvo
pruebas aprobadas y omitidas por dependencias ausentes, y el acelerador mantiene fallos reproducibles. No hay
validación física de esta reconstrucción.

## Resumen

El objetivo actual es que Metal, presentación, cómputo, NVKMS/RM y empaquetado pertenezcan a `xnu-nvg`, sobre las interfaces oficiales de NVIDIA y Apple. El diagrama que sigue describe la arquitectura objetivo; las filas `legacy-v0` y las fases de migración de la referencia se conservan solo para entender el historial y no son una ruta de producción.

Las cinco decisiones de fondo:

1. **NVGMetal usa el driver NVIDIA por su interfaz pública (Vulkan) para todo salvo compilar shaders.** No programa la GPU a mano: ese es el modelo de NVK. Lo que Vulkan no cubre pasa por un contrato propio, **NGI** ([03](03-interfaz-plugin-xnu-nvg.md)).
2. **Un único frontend de shaders, AIR → NVVM gráfico → compilador NVIDIA**, con una interfaz estable (`nvg_shader_blob`) que no cambia mientras el grupo A pasa del interposer (S0) al SPIR-V portador (S1), al GLVC calculado (S2) y, si el driver lo permite, al import público de binarios (S3).
3. **El kernel es un transporte de RM con un contrato propio, RMT** ([04](04-contrato-xnu-nvg-kernel.md)). La ruta de producción usa el adaptador `xnvg-v1` y el servicio `XnuNvgRM`; `legacy-v0` queda únicamente para comparación de ABI y no es dependencia del runtime.
4. **Presentación sin copia, cumpliendo el ABI de kernel que ya entiende WindowServer** (import de la IOSurface en VRAM y holds de escritura), sin tocar WindowServer ([05](05-iosurface-presentacion.md)).
5. **La referencia heredada no es un runtime de recuperación.** Las pruebas comparativas no deben introducir imports, enlaces, selección de servicios ni scripts que requieran la referencia; el arranque de prueba usa exclusivamente la pila propia.

## Arquitectura objetivo

```
App ─► Metal.framework [Apple]
        └─ NVGMetal.bundle [xnu-nvg]
             └─ nvg-core [xnu-nvg]: recursos, heaps, encoders, hazards, colas, eventos y presentación
                  ├─ plano de comandos: Vulkan del driver propietario NVIDIA
                  └─ plano de control: NGI y RMT propios
                       └─ libnvg_abi / libnvg_vulkan [xnu-nvg]
                            ├─ AIR → NVVM → compilador NVIDIA [xnu-nvg + NVIDIA]
                            └─ NVGRM + UVM + NVGDisplay + NVGFramebuffer + NVGAccelerator [xnu-nvg]
                                 └─ GSP 620.70.06 ─► RTX 5050
```

Lo que **no** aparece en ningún proceso NVGMetal: NVK, NAK, NIR, AIR→NIR, el traductor AIR→SPIR-V, el loader de Khronos, código del plugin de la referencia.

## Documentos

| # | documento | contesta a |
|---|---|---|
| 01 | [Contrato de la implementación Metal](01-contrato-metal.md) | qué promete NVGMetal a apps y frameworks, SPI de Apple, tabla de capacidades, herencias de NVK que no se repiten, método de implementación independiente |
| 02 | [Modelo de recursos, pipelines, colas, memoria y sincronización](02-modelo-ejecucion.md) | cómo se realiza la semántica Metal sobre el driver NVIDIA |
| 03 | [Interfaz plugin Metal ↔ xnu-nvg (NGI)](03-interfaz-plugin-xnu-nvg.md) | el contrato C entre NVGMetal y xnu-nvg, entrada de shaders, módulos opcionales, dónde vive el código |
| 04 | [Contrato xnu-nvg ↔ controlador XNU (RMT)](04-contrato-xnu-nvg-kernel.md) | qué necesita xnu-nvg de cualquier kernel, cómo lo da hoy la referencia, alcance del controlador propio |
| 05 | [IOSurface y presentación](05-iosurface-presentacion.md) | import en VRAM, propiedad, formatos, tiling, sincronización, frames en vuelo |
| 06 | [Vídeo y audio](06-video-audio.md) | VideoToolbox sobre Vulkan Video; audio HDMI/DP |
| 07 | [Inicialización, recuperación y telemetría](07-inicializacion-recuperacion-telemetria.md) | arranque por proceso, selección del plugin, niveles de recuperación, esquema de telemetría v2 |
| 08 | [Migración componente por componente](08-migracion.md) | fases M0-M8, K y W, puertas de salida, dependencias con A-G, riesgos |
| 09 | [Capacidades medidas del driver](09-capacidades-medidas.md) | qué anuncia de verdad el ICD 620.70.06 y qué decisiones cierra |
| 10 | [Censo SPI y capacidades en el Mac](10-censo-spi-y-capacidades-mac.md) | qué SPI piden de verdad los frameworks (solo el dispositivo hereda de Apple), features decodificadas, colas y memoria |
| 11 | [ASTC, sparse y memoria tile](11-astc-sparse-tile.md) | ASTC y memoria tile no soportados (sin hardware); sparse tier 1 viable tras ampliar vfd; sonda `test_sparse_probe` |
| 12 | [F4: WindowServer sobre NVGMetal](12-windowserver-f4.md) | cadena CAMetalLayer → IOSurface → flip con NVGA, shaders de QuartzCore (los 16 de imageblock tienen gemelo), censo de WindowServer desde NVGMetal, secuencia K1 de F4 |
| 13 | [Puente MetalFX → NGX](13-puente-metalfx-ngx.md) | TemporalScaler→SR/DLAA, DenoisedScaler→RR, FrameInterpolator→FG: traducción en CPU (`metal/core/nvg_mfx.c`), hipótesis H1–H6 y ronda en tarjeta pendiente |
| K0 | [Estudio del port del controlador XNU](K0-estudio-port.md) | frontera RM↔SO de open-gpu-kernel-modules 620.70.06, decisiones D-K1..D-K11, fases K0a-K0d |

## Decisiones de Isaac (2026-12-03, 20:55 UTC)

| decisión | resultado |
|---|---|
| dónde vive NVGMetal | **aprobado:** dentro de xnu-nvg, en `metal/`. Un repositorio canónico para toda la infraestructura del controlador; MetalTest sigue siendo independiente |
| plugin de la referencia como selector por app en M6 | **aprobado como temporal:** no puede convertirse en dependencia permanente de NVGMetal (ver [08](08-migracion.md) M6, criterio de retirada) |
| reconstrucción transparente del dispositivo (L1 etapa 2) | **pospuesta** hasta demostrar que preserva los recursos sin corrupción ni contenido incorrecto |
| controlador XNU propio (pista K) | **diseño e investigación autorizados desde ya**: RMT, especificaciones de comportamiento, interfaces RM/GSP y estudio del port desde los componentes oficiales de NVIDIA. **No** se sustituye físicamente el kext operativo hasta cumplir las condiciones de estabilidad |
| M1 | **autorizada**, junto con todo el trabajo independiente posible |
| runtime ELF | **uno solo y compartido** para gráficos, CUDA, NGX, DLSS y vídeo; sin infraestructura duplicada ([03](03-interfaz-plugin-xnu-nvg.md) §8) |
| SPIR-V portador (S1) | **exclusivamente provisional.** La arquitectura definitiva es AIR → NVVM gráfico sin ninguna dependencia de SPIR-V (S2/S3) |

## Lo que falta medir antes de cerrar partes del diseño

- **Medido [DF], 2026-12-03:** la lista de extensiones del ICD (293) ya existe y está analizada en [docs/historico/diseno/09-capacidades-medidas.md](09-capacidades-medidas.md). El driver anuncia `VK_EXT_descriptor_heap`, `descriptor_buffer`, `shader_object`, `pipeline_binary`, `mesh_shader`, `device_generated_commands`, `device_fault`, semáforos externos y Vulkan Video con AV1. Los bits de features, las familias de colas y la memoria quedaron medidos en la ventana del Mac ([10](10-censo-spi-y-capacidades-mac.md)). También el censo SPI de MetalTest: solo el dispositivo hereda de una clase privada de Apple.
- **[P]** Censo SPI con CAMetalLayer, MPS, MetalFX y un juego real; origen del heap de host de 1,5 GiB.
- **[P]** El layout (lineal o block-linear) con el que NVAccel asigna las IOSurfaces en VRAM.
- **[P]** Si el ICD acepta un binario producido fuera de él por `VK_KHR_pipeline_binary` o `VK_EXT_shader_object`.

## Leyenda

Como en el informe consolidado (en la carpeta de proyecto, no en el repo): **[DF]** demostrado físicamente en la RTX 5050, **[DC]** demostrado en CPU, **[ISV]** implementado sin validar, **[IP]** investigación parcial, **[H]** hipótesis, **[P]** pendiente, **[B]** bloqueado. Fuentes revisadas: informe consolidado (§1, 2, 7, 8, 11-16, 19-29), xnu-nvg `stage145-metal-proprietary` b055341 (`native/`, `docs/PRODUCTION-ROADMAP.md`, `shader/nvvm_graphics/interpose/`), referencia `claude/nvmtl-proprietary-backend` e48d686 (`plugin/`, `kexts/NVRM/*_abi.h`, `docs/HOW-IT-WORKS.md`, `NVMTL-BACKEND-CONTRACT.md`, `SURFACE-FENCE.md`, `CHANNEL-RECOVERY.md`, `PROVENANCE.md`) y MetalTest `nvidia-proprietary-strict` f5b9ab7.
