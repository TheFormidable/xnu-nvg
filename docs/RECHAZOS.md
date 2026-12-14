# Rechazos de NVGMetal frente al driver de referencia (14-dic-2026)

Inventario de lo que NVGMetal (frontal, nvg-core, air2nvvm) rechaza y Metal permite, comparado con lo que hace el driver
de referencia (solo como guía). "Hecho" = ya no se rechaza en `claude/nvga-24H241`, con pruebas en la nube. "Honesto" =
se sigue rechazando con el motivo porque aceptarlo sería simular o daría resultados distintos.

## Hechos

| Área | Rechazo anterior | Ahora | Cómo lo comprobamos |
|---|---|---|---|
| air2nvvm | `texture type texturebuffer_1d<uint/int>` (Minecraft 26.4 por MoltenVK: el compilador de macOS 15 llama así a `texture_buffer`) | Igual que `texture_buffer` | Mismo NVVM bit a bit que la fixture `texture_buffer` |
| air2nvvm | `compare sample with an offset` (PCF de sombras) | `llvm.nvvm.tex.fetch.compare.offset` | Firma sacada de la bajada del propio NVIDIA (SPIR-V → NVVM en CPU); compila a NVuc |
| air2nvvm | `compare gather with an offset` | `tex.gather.compare.offset` | Firma del oráculo NVIDIA |
| air2nvvm | `gradient sample with an offset or a reference` | `tex.fetch[.compare].grad[.offset]` | Firma del oráculo NVIDIA |
| air2nvvm | `quad_any` / `quad_all` | Ballot del quad entre los hilos activos | Compila a NVuc; cobertura MetalTest 81/81 |
| nvg-core render | Visibilidad Boolean; offset repetido en el pase; consulta partida por fence | Aceptados; se suman (CPU al completar) | `t_visibility` en lavapipe con validación |
| nvg-core render | `setViewport` ancho/alto 0; znear/zfar fuera de [0,1] | No dibuja (scissor vacío); se recortan | `t_lenient` |
| nvg-core render | `setScissorRect` fuera del target | Se recorta a la parte interior | `t_lenient` |
| nvg-core sampler | lodBias fuera de rango, lodMin/MaxClamp negativos, invertidos o NaN; mip/aniso en coordenadas de píxel | Se recortan / se ignoran | `test_textures` |
| Formatos | R8Unorm_sRGB, B5G6R5, BGR5A1, A1BGR5, ABGR4 | Formatos propios del driver con los mismos bits (R8_SRGB, R5G6B5, A1R5G5B5, R5G5B5A1, R4G4B4A4) | `test_core`, `test_textures` |
| Formatos | BGRA10_XR(_sRGB), BGR10_XR(_sRGB) | Como la referencia: RGBA16F y A2R10G10B10 en la GPU; CPU, IOSurface y textura sobre buffer siguen rechazados (otros bytes) | `test_core`, `test_textures` |
| Frontal | setBytes de 0 bytes, reflexión de funciones enlazadas/visibles, A8 como destino | Ya hechos por otros hilos (e4e54db, 96fb25fc, 2541b59, 7944f13) | — |

## Honestos (siguen rechazados, con motivo)

| Rechazo | Por qué |
|---|---|
| ASTC, ETC2/EAC, PVRTC | La GPU no los decodifica; emularlos está descartado (usar BC1-BC7) |
| RG8Unorm_sRGB | El driver no tiene R8G8_SRGB; la referencia lo trata como unorm (color incorrecto) |
| Varios viewports/scissors | El shader puede escribir `[[viewport_array_index]]`; usar solo el primero daría otra imagen. Pendiente: soporte real |
| Viewport con ancho negativo | Vulkan no puede espejar x |
| Depth y stencil en texturas distintas | Vulkan los dibuja de una sola imagen |
| Memoryless, imageblocks, tile shaders | Necesitan memoria tile (GPUs Apple) |
| Lectura/escritura de textura de almacenamiento en nivel ≠ 0 | Hace falta una vista por nivel; pendiente |
| Muestreo con elección de nivel/bias en tiempo de ejecución | Raro; pendiente |
| Acumulación de visibilidad con buffer Private | La suma se hace en CPU; falta un pase GPU |
| ICB codificados por GPU, mesh (Metal 3) | Ver docs/TANDA-FUNCIONAL.md C6/C7 |

## Lo que más se rechaza en los K1 reales

No son de la API Metal: controles RM `0x20810107` (BINAPI) y `0x2080110b` (diagnóstico, inofensivos) y la importación de
IOSurface con pitch de 64 B (el driver pide 128; va por la ruta de copia).
