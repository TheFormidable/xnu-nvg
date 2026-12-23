# 12. Puente MetalFX → NGX (DLSS SR/DLAA, RR y FG para juegos de Mac)

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../README.md) y lo que falta en [PENDIENTES](../../docs/PENDIENTES.md).

**Grupo F · 2026-12-04 · Estado: [DC] traducción en CPU con pruebas de host. Nada de esto está validado en la tarjeta y
no se anuncia hasta la ronda del §6.** Decisión de Isaac (2026-12-04): se harán las dos rutas de DLSS para juegos, R1
(este puente) y R2 (Wine + DXVK/vkd3d), pero ahora no son la prioridad. Wine/DXVK no se empieza todavía
([juegos-medicion](../../native/ngx/juegos-medicion.md) §2).

## 1. Qué hace y qué no

MetalFX (SDK de macOS 26) crea sus efectos desde descriptores (`-newTemporalScalerWithDevice:`,
`-newTemporalDenoisedScalerWithDevice:` y `-newFrameInterpolatorWithDevice:`) y los ejecuta con sus propios shaders a
través de la API pública de Metal. La introspección del framework en el Mac encontró 30 clases (`_MFXTemporalScalingEffectV3/V4`,
`_MFXTemporalDenoisingScalingEffect`, `_MFXFrameInterpolatorEffect` y otras), sin ninguna SPI de dispositivo. Por eso el
puente no puede colgarse del `MTLDevice`. Tiene que responder a la fábrica del descriptor con un objeto propio que cumpla
el protocolo público (`MTLFXTemporalScaler`, `MTLFXTemporalDenoisedScaler` o `MTLFXFrameInterpolator`), y solo cuando NGX
puede hacer exactamente lo que pide el descriptor. En cualquier otro caso devuelve la implementación de Apple, que ya
funciona sobre NVGMetal.

| MetalFX | NGX | Cuándo |
|---|---|---|
| `MTLFXTemporalScaler` | DLSS SR | entrada < salida y un modo de NGX cubre todo el rango de contenido |
| `MTLFXTemporalScaler` | DLAA | entrada == salida y el rango de DLAA cubre el contenido |
| `MTLFXTemporalDenoisedScaler` | DLSS RR (DLSS-D) | además de lo anterior, normales, albedos y rugosidad presentes |
| `MTLFXFrameInterpolator` | DLSS-G | un fotograma generado por `encode` (2×). MFG no se expone: MetalFX no lo pide |

La parte que decide está en `metal/core/nvg_mfx.{h,c}`. Es C11 puro, sin Vulkan, NGX ni Objective-C, y se prueba en
Linux o macOS con `metal/core/test_core.sh` (65 comprobaciones). Tiene dos pasos:

- **plan** (al crear): valida el descriptor, elige el modo PerfQuality y los flags, y da un veredicto
  (`NVG_OK`/`NVG_INVALID`/`NVG_UNSUPPORTED`/`NVG_PENDING`) con su motivo;
- **eval** (en cada `encode`): traduce jitter, vectores de movimiento, exposición, subrect, matrices y reinicio.

Las respuestas de NGX (`GET_OPTIMAL_SETTINGS` por modo y `*_Available`) entran en `struct nvg_mfx_ngx_caps` tal como
las da el driver. El núcleo no inventa ningún tamaño. Mientras `conventions_validated` valga 0, todo plan sale
`NVG_PENDING`: completo e inspeccionable, pero apagado.

## 2. Selección del modo (SR, DLAA y RR)

- MetalFX llama escala a salida / contenido de entrada. Con `inputContentPropertiesEnabled`, el contenido varía entre
  `ceil(salida / maxScale)` y `ceil(salida / minScale)`, y el máximo no puede superar la textura de entrada.
- **DLAA** cuando la entrada es igual a la salida, siempre que su `[min, max]` contenga todo el rango (en 1080p DLAA
  acepta de 1901×1069 a 1920×1080).
- **SR**: de los modos presentes, el que tenga un `[min, max]` que contenga todo el rango y un óptimo más cercano a la
  entrada. NGX acepta cualquier tamaño de render dentro del rango de un modo (resolución dinámica), y el modo solo elige
  el preset de la red.
- Un modo que NGX no respondió, o que respondió 0×0, no existe: hoy UltraQuality sobre 620.70.06. Una relación 1,3× se
  sirve con el rango medido de Balanced, nunca con UltraQuality.
- Sin modo que lo cubra, el veredicto es `UNSUPPORTED` y la implementación de Apple se queda con él.

Datos de la prueba, medidos en la RTX 5050 con 1920×1080 (20 ejecuciones idénticas, `tools/cuinit/runs/s148-ngx3*`):

| pq | modo | óptimo | mín | máx |
|---|---|---|---|---|
| 0 | Performance | 960×540 | 960×540 | 1920×1080 |
| 1 | Balanced | 1114×626 | 960×540 | 1920×1080 |
| 2 | Quality | *no consultado* | | |
| 3 | UltraPerformance | 640×360 | 640×360 | 640×360 |
| 4 | UltraQuality | 0×0 (no disponible) | | |
| 5 | DLAA | 1920×1080 | 1901×1069 | 1920×1080 |

## 3. Correspondencia de campos

**Creación de SR y RR** (`NVSDK_NGX_DLSS_Create_Params` y `NVSDK_NGX_DLSSD_Create_Params`):

| MetalFX (descriptor) | NGX |
|---|---|
| `inputWidth/Height`, `outputWidth/Height` | `InWidth/InHeight`, `InTargetWidth/InTargetHeight` |
| textura de movimiento al tamaño de entrada | flag `MVLowRes` (siempre) |
| `depthReversed` | flag `DepthInverted` |
| `autoExposureEnabled` | flag `AutoExposure` |
| formato de color flotante (RGBA16F, RGBA32F, RG11B10F, RGB9E5) | flag `IsHDR` **[H]** |
| `reactiveMaskTextureEnabled` | `pInBiasCurrentColorMask` **[H]** |
| RR: `roughnessTexture` aparte | `InRoughnessMode = Unpacked` |
| RR: `depthTexture` (buffer de profundidad) | `InUseHWDepth = HW` **[H]**: la sonda validó `Linear` |
| RR: `transparencyOverlayTexture`, `denoiseStrengthMaskTexture` | **PENDING**: sin correspondencia estudiada |

Formatos aceptados:

- color: con equivalente Vulkan muestreable;
- profundidad: un formato de profundidad, R32F o R16F;
- movimiento: RG16F o RG32F;
- salida: imagen *storage* en esta GPU (sRGB no lo es);
- todo lo demás es `UNSUPPORTED`.

**Evaluación** (`NVSDK_NGX_VK_DLSS_Eval_Params` y `_DLSSD_Eval_Params`):

| MetalFX (por `encode`) | NGX |
|---|---|
| `jitterOffsetX/Y` (píxeles de entrada) | `InJitterOffsetX/Y` × `jitter_sign` **[H]** |
| `motionVectorScaleX/Y` | `InMVScaleX/Y`: los dos en píxeles y apuntando a la posición anterior (ver §4) |
| `preExposure` | `InPreExposure`; `InExposureScale = 1` |
| `exposureTexture` (sin auto exposure) | `pInExposureTexture` |
| `inputContentWidth/Height` | `InRenderSubrectDimensions`, comprobado dentro del rango del plan |
| `reset` / `shouldResetHistory` | `InReset` |
| RR: `worldToViewMatrix`, `viewToClipMatrix` | `pInWorldToViewMatrix`, `pInViewToClipMatrix` (mismos 16 floats, §4) |

**Frame Generation** (parámetros `NVSDK_NGX_DLSSG_*`, los mismos que pasa la sonda validada):

| MetalFX | DLSS-G |
|---|---|
| `outputWidth/Height`, `inputWidth/Height` | `Width/Height`, `InternalWidth/Height` |
| `colorTextureFormat` | `BackbufferFormat` (VkFormat de la tabla). La salida debe tener el mismo formato o queda PENDING |
| `colorTexture`, `outputTexture` | `Backbuffer`, `OutputInterpolated`; `BackbufferFrameID` lo lleva NVGMetal, +1 por fotograma real |
| `prevColorTexture` | no se pasa: DLSS-G guarda su propio historial del backbuffer anterior |
| `fieldOfView` (grados), `aspectRatio`, `nearPlane`, `farPlane` | `CameraFOV` (radianes), `CameraAspectRatio`, `CameraNear/Far`, y `CameraViewToClip` y `ClipToCameraView` construidas a partir de ellos **[H]** |
| (no existe) | `ClipToPrevClip`, `PrevClipToClip` y `ClipToLensClip` como identidad, con `CameraMotionIncluded = 1` **[H]** |
| `depthReversed`, `shouldResetHistory` | `DepthInverted`, `Reset` |
| `uiTexture` con `uiTextureComposited` | `Backbuffer` con la UI dentro y `UI` = `uiTexture` |
| `uiTexture` sin componer | **PENDING**: DLSS-G necesita el backbuffer final y falta un pase de composición en NVGMetal |
| `deltaTime` | no se usa |

## 4. Convenciones

- **Vectores de movimiento.** MetalFX, con escala 1, espera que cada vector apunte a la posición del píxel en el
  fotograma anterior, en píxeles: un objeto que baja y va a la derecha 10 px da (-10, -10). DLSS usa la misma dirección
  y unidad con `InMVScale = 1`, y la sonda pasa 1,0. No hay inversión. La textura de movimiento de MetalFX está a la
  resolución de entrada, de ahí `MVLowRes`. No se pone `MVJittered` porque MetalFX no dice que los vectores lleven jitter **[H]**.
- **Matrices de RR.** `simd_float4x4` guarda columnas y se usa como M·v. DLSS toma la matriz por filas y la usa como
  v·N, con N = Mᵀ. En memoria son los mismos 16 floats (`nvg_mfx_matrix_from_simd`, comprobado en la prueba).
- **Perspectiva de FG.** +z hacia delante, w = z y z/w en [0, 1] (invertida si `depthReversed`), por filas y v·M. Es la
  convención de `perspective()` en la sonda, y con 90° y 16:9 la prueba exige la misma matriz. MetalFX no dice si el
  espacio de vista del juego es diestro o zurdo **[H]**.
- **Jitter.** MetalFX lo describe como el desplazamiento que el escalador muestrea para volver al marco de referencia.
  Que el signo coincida con el de NGX no se puede deducir de las cabeceras: es `caps.jitter_sign` y se mide (§6).

## 5. Hipótesis abiertas (todas se cierran en la tarjeta, ninguna se da por buena)

| # | Hipótesis | Cómo se cierra |
|---|---|---|
| H1 | signo del jitter (+1 o −1) | escena estática con jitter conocido: el signo correcto converge al MAE más bajo frente a la referencia de CPU, y el otro se ve borroso |
| H2 | `IsHDR` por formato flotante | mismo color en lineal HDR con y sin flag: se compara el MAE |
| H3 | máscara reactiva → `BiasCurrentColorMask` | objeto con movimiento mal declarado: menos estela con la máscara |
| H4 | RR con `InUseHWDepth = HW` | la sonda validó Linear; repetir RR con profundidad de hardware |
| H5 | FG con cámara en movimiento solo por vectores (matrices de movimiento en identidad) | escena con paneo: interpolado frente a la referencia de CPU del fotograma intermedio |
| H6 | lateralidad del espacio de vista en FG | la misma escena con +z y con −z hacia delante |

## 6. Ronda en la tarjeta antes de encender nada

En una ventana de GPU autorizada por Isaac, ampliando `test_rt_probe` y la sonda NGX y no un juego:

1. Consultar en 1080p, 1440p y 4K las tablas que faltan: Quality (pq 2) de SR y la tabla entera de RR
   (`NGX_DLSSD_GET_OPTIMAL_SETTINGS`). Hoy la prueba de host usa la de SR como sustituta de la de RR, y lo dice.
2. H1–H6, cada una con MAE frente a la referencia de CPU, como SR, RR y FG en K-UVM §9.
3. Solo si todas pasan: `conventions_validated = 1` para esa versión del driver y de NGX.

Después, la medición en juegos sigue [juegos-medicion](../../native/ngx/juegos-medicion.md), con las columnas Nativo,
SR/DLAA, FG/MFG y Calidad separadas.

## 7. Límites y decisiones pendientes

- **Enganche en la fábrica (decisión D-MFX1, de Isaac).** Sustituir la fábrica del descriptor obliga a cambiar el
  comportamiento de MetalFX dentro del proceso del juego: una categoría o un *swizzle* de
  `-new*WithDevice:` cargado con NVGMetal, solo cuando el dispositivo es el nuestro. No toca WindowServer, las
  bibliotecas de NVIDIA ni el disco, y es por proceso y reversible. Aun así es un parche en tiempo de ejecución de un
  framework de Apple, y no se hace sin decisión explícita. La alternativa honesta es no sustituir nada y dejar MetalFX
  con sus shaders.
- **Metal 4** (`MTL4FX*`, `newTemporalScalerWithDevice:compiler:`) queda fuera de este primer corte.
- **MFG** (3× o 4×) no llega por MetalFX: el interpolador da un fotograma por `encode`. Llegaría por R2.
- **Catálogo**: los juegos de Mac con MetalFX suelen ser solo arm64. El puente sirve cuando aparezca uno x86_64; el censo
  SPI lo confirma sin tocar nada.
- Los FPS con DLSS o FG nunca se publican como nativos.
