# NGX/DLSS en el invitado ELF: sonda v2 (2026-12-04)

> **Histórico** (archivado el 24-dic-2026, antes en `native/ngx/v2/ngx-analisis.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

Este documento amplía `docs/historico/diseno/ngx-analisis.md` (v1). Las secciones 2 a 4 de la v1 siguen siendo válidas: core, carga firmada, NVML, updater y requisitos del lado Mac. Aquí solo va lo nuevo.

Base: driver 620.70.06 (Linux x86-64) y DLSS SDK **v310.9.16** (NVIDIA/DLSS, commit `9981c6350dc58c0ce21f024fd65e31e851c31689`).

Todo se ha hecho en la nube, sin GPU. Ninguna tecnología nueva se da por soportada hasta validarla en la RTX 5050.

## 1. Archivos

| Archivo | Contenido |
|---|---|
| `libnvg_ngx_probe.so` | Sonda v2. sha256 `f3c3d4dcab4b08508165701c44e724417126056652b6639b77af0d92a31e6416`, 397 KB, SONAME `libnvg_ngx_probe.so`, sin RPATH |
| `nvg_ngx_probe.cpp`, `nvg_ngx_probe.h` | Fuente y API C (v1 + v2) |
| `build.sh` | Compilación reproducible: `TC=… DLSS=… VKINC=… ./build.sh` |
| `nm-undefined.txt` | `nm -D --undefined-only --with-symbol-versions` |
| `t/unit_cpu.cpp` | Pruebas de CPU de half, patrones, bilineal, perspectiva y estadísticas |
| `t/prueba_v2.c` | Prueba de carga con dlopen |
| `snippet/` | Snippets firmados del SDK (`lib/Linux_x86_64/rel/`): `libnvidia-ngx-dlss.so.310.9.16`, `libnvidia-ngx-dlssd.so.310.9.16`, `libnvidia-ngx-dlssg.so.310.9.16`. Basta pasar esta carpeta como `snippet_dir` |
| `SHA256SUMS` | Sumas de todo lo anterior |

### Mismo entorno de build que la v1

- Toolchain: conda-forge gcc 13.4 con sysroot glibc 2.17, `-static-libstdc++ -static-libgcc` y `libnvsdk_ngx.a` estática.
- **DT_NEEDED idénticos a la v1:** `libdl.so.2`, `libpthread.so.0`, `libc.so.6`, `ld-linux-x86-64.so.2`.
- **Conjunto de símbolos importados idéntico a la v1:** los mismos 86, con versión máxima `GLIBC_2.17` (`secure_getenv`).
- Ningún import `vk*`.
- Sin `libm`: los patrones usan una onda triangular en lugar de seno.
- Todas las cadenas de la sonda son ASCII. La v1 tenía dos mensajes con tildes y la v2 los ha pasado a ASCII.

### Compatibilidad con la v1

- Las 9 funciones v1 conservan nombre, firma y comportamiento:
  - `dlss_create` sigue siendo 960x540 → 1920x1080, MaxPerf, `MVLowRes|AutoExposure`.
  - `dlss_eval` sigue limpiando el color a (0.25, 0.5, 0.75, 1), con MV 0, depth 0.5 e `InReset=1`.
  - `dlss_eval_result` sigue igual.
- El arnés actual (`native/inproc/test_rt_probe.c`, fase 8) no necesita cambios.
- `shutdown` libera ahora también RR y FG.

## 2. API nueva

Los detalles están en `nvg_ngx_probe.h`. Las funciones devuelven `NVSDK_NGX_Result`. Las que graban en un cmd no hacen submit: la app envía el cmd y espera antes de leer resultados o liberar.

| Función | Qué hace |
|---|---|
| `nvg_ngx_probe_api_version()` | Devuelve 2 |
| `nvg_ngx_probe_set_queue_family(fam)` | Indica la familia de cola, para saber si hay timestamps (`timestampValidBits`) |
| `nvg_ngx_probe_feature_requirements(feature, inst, pd, app, snip, &bits, &minArch, os[256])` | `NVSDK_NGX_VULKAN_GetFeatureRequirements`, antes de init |
| `nvg_ngx_probe_feature_extensions(feature, inst, pd, app, snip, …)` | Extensiones de instancia y de dispositivo que pide cada feature, antes de crear el dispositivo |
| `nvg_ngx_probe_dlss_optimal(out_w, out_h, pq, &in_w, &in_h, &min…, &max…)` | `NGX_DLSS_GET_OPTIMAL_SETTINGS`: la resolución de render que propone el snippet |
| `nvg_ngx_probe_dlss_create2(cmd, in_w, in_h, out_w, out_h, pq, flags)` | SR con cualquier modo. **DLAA = pq 5, que exige entrada = salida.** Si falta `MVLowRes`, la sonda crea los MV a resolución de salida |
| `nvg_ngx_probe_dlss_eval2(cmd, pattern, reset)` | Sube el patrón por staging y graba el eval con timestamps más la copia de la salida |
| `nvg_ngx_probe_dlss_stats(&stats)` | Compara la salida con una bilineal calculada en CPU |
| `nvg_ngx_probe_rr_caps / rr_create / rr_eval / rr_stats / rr_release` | Ray Reconstruction (DLSS-D) |
| `nvg_ngx_probe_fg_caps / fg_create / fg_eval / fg_stats / fg_release` | Frame Generation y Multi Frame Generation (DLSS-G) |

Cada feature (SR, RR y FG) usa su propio mapa de parámetros NGX, para que las claves de uno no se mezclen con las de otro.

### Patrón determinista

Se sube con `vkCmdCopyBufferToImage` desde un buffer host-visible. El patrón `NVG_NGX_PATTERN_GRADIENT_CHECKER` es:

- `r = x/(w-1)`
- `g = y/(h-1)`
- `b` = 0.8 si `((x>>4)+(y>>4))` es impar, y 0.2 si no (damero de 16 px)
- `a = 1`

Las coordenadas son las de la imagen de entrada. El patrón 0 es el color plano de la v1.

### Estadísticas (`nvg_ngx_probe_stats`, 280 bytes, tipos fijos)

- **Recuentos:** `compared_pixels`, `written_pixels` (RGB ≠ 0) y `nonfinite_pixels` (NaN/Inf).
- **Error:** `mean_abs_err` (media de |salida − referencia| en RGB), `max_abs_err` y su posición, y error medio por canal.
- **Medias:** `out_mean` y `ref_mean`, para detectar sesgos de color o exposición.
- **5 muestras:** centro, (w/4, h/4), (3w/4, h/4), (w/4, 3h/4) y (3w/4, 3h/4), con el RGBA de la salida y el de la referencia.
- **`gpu_ms`:** tiempo de GPU del `EvaluateFeature`, medido con `vkCmdWriteTimestamp(ALL_COMMANDS)` justo antes y después. Vale −1 si la familia de cola no tiene timestamps. No incluye la subida ni la lectura. **Es tiempo de GPU de una evaluación aislada, no FPS.**
- **Referencia SR/RR:** bilineal con centros de píxel (`(x+0.5)·in/out − 0.5`) y borde clamp, calculada sobre el patrón **ya cuantizado a half**.
- **Referencia FG:** ver sección 4.

DLSS no es un filtro bilineal: afila bordes y reconstruye el damero. Un error medio pequeño pero no nulo en los bordes es lo esperado. Las cifras de referencia sirven para detectar salidas rotas (ceros, NaN, sesgos, desplazamientos), no para exigir igualdad.

## 3. Ray Reconstruction (DLSS-D)

**Caps.** Se leen los parámetros `SuperSamplingDenoising.{Available, NeedsUpdatedDriver, MinDriverVersionMajor/Minor, FeatureInitResult}` de `GetCapabilityParameters`.
- Según la guía de RR, en Linux el driver ya no sigue el modelo de versión mínima («Linux Driver Compatibility», `doc/DLSS-RR Integration Guide.pdf`, pág. 37), así que `MinDriverVersion` es solo informativo.

**Create.** `NGX_VULKAN_CREATE_DLSSD_EXT1` con:
- Denoise `DLUnified`
- Roughness `Unpacked`
- Depth `Linear`
- Dimensiones, `PerfQuality` y flags que pasa la app
- Modos soportados por RR: Performance, Balanced, Quality, UltraPerformance y DLAA

**Eval.** Todos los guide buffers van a resolución de entrada, con valores conocidos:

| Entrada | Formato | Valor |
|---|---|---|
| Color | RGBA16F | Patrón (staging) |
| Albedo difuso | RGBA16F | (0.5, 0.5, 0.5) |
| Albedo especular | RGBA16F | (0.04, 0.04, 0.04) |
| Normales | RGBA16F | (0, 0, −1) |
| Rugosidad | R16F | 0.5 (sin empaquetar) |
| Depth | R32F | 10.0 (lineal, espacio de vista) |
| MV | RG16F | 0 |
| Distancia de impacto especular | R16F | 10.0. La guía la exige junto con las matrices cuando no hay MV especulares |
| World→View | — | Identidad |
| View→Clip | — | Perspectiva de 90°, fila mayor y multiplicación por la izquierda, como pide la guía (near 0.1, far 1000) |

- Además se fija `FrameTimeDelta` = 16.67 ms.
- La salida es RGBA16F a resolución de salida.

**Snippets disponibles.**
- Driver: `libnvidia-ngx-builtin-dlssd.so.310.9.0` (junto al core; sha256 `c220c872…a559`).
- SDK: `libnvidia-ngx-dlssd.so.310.9.16` (sha256 `a5d59de1…fb96`), en `snippet/`.
- Según el orden de búsqueda de la v1 (sección 2.6), un `snippet_dir` que contenga el del SDK se consulta antes que el builtin. Para probar el builtin del driver, pasar un `snippet_dir` sin `libnvidia-ngx-dlssd*`. El log de NGX dice cuál cargó («Found … driver builtin snippet at …»).
- Ambos llevan 33 kernels PTX `.target sm_89` y **ningún sm_120**, así que el ICD tendrá que compilarlos con JIT en `vkCreateCuModuleNVX`, igual que DLSS SR.

## 4. Frame Generation y Multi Frame Generation (DLSS-G)

### ¿Existe un snippet dlssg para Linux?

**Sí, en el SDK 310.9.16.**

- **Archivo:** `lib/Linux_x86_64/rel/libnvidia-ngx-dlssg.so.310.9.16` (y `dev/`).
  - sha256 `574839cae01c835de4d5845c36ca9cf75361f8160bd52397142c36a24e29e6f7`, 7,4 MB, sección `.nvsig`.
  - NEEDED: librt, libm, libc, ld-linux, libpthread y libdl.
- **Exporta la ruta Vulkan completa:** `NVSDK_NGX_VULKAN_{Init, Init_Ext, Init_Ext2, CreateFeature, CreateFeature1, EvaluateFeature, ReleaseFeature, GetFeatureRequirements, GetScratchBufferSize, PopulateParameters_Impl, Shutdown, Shutdown1}`, además de la ruta CUDA y `NVSDK_NGX_VULKAN_DLSSG_GetCurrentSettingsCallback_Impl`.
- **Vulkan que usa:**
  - `vkCreateCuModuleNVX`, `vkCreateCuFunctionNVX` y `vkCmdCuLaunchKernelNVX`, que requieren **VK_NVX_binary_import** (error literal: «vkCreateCuModuleNVX() and/or vkCreateCuFunctionNVX() functions are not available. Request VK_NVX_binary_import extension»).
  - `vkGetImageViewHandleNVX`, `vkGetImageViewHandle64NVX` y `vkGetImageViewAddressNVX` (VK_NVX_image_view_handle).
  - `vkCmdPushDescriptorSetKHR`.
  - Pipelines compute (`vkCreateShaderModule`, `vkCreateComputePipelines`).
  - `vkGetBufferDeviceAddress*`.
  - Timestamps (`vkCmdWriteTimestamp`, `vkGetQueryPoolResults`).
  - `vkGetPhysicalDeviceImageFormatProperties2`.
  - No usa libcuda en la ruta Vulkan, ni presentación ni swapchain: la presentación y el ritmo de los frames los gestiona la app.
- **Kernels:** **32 PTX `.target sm_120`** y 71 `.target sm_89`. Es el único snippet con código para Blackwell.
- **NVML:** carga `libnvidia-ml.so.1` en `GetFeatureRequirements` y en `SetGPUArch`, es decir, la NVML propia que ya funciona.
- **Mensajes de MFG en el binario:**
  - `DLSSG.MultiFrameCountMax`
  - «Multi frame is not supported on this device. Found count (%d) but expected (1)»
  - «input MultiFrameCount %d is greater than the maximum supported count (%d)»
- **Core 620.70.06:** contiene los nombres de feature `dlssg` y `dlssd` y los parámetros `FrameGeneration.*` y `FrameGenerationMode`.

**Documentación** (`doc/DLSS-FG Programming Guide.pdf`, versión 310.7.0):
- La sección 1 indica para Linux la librería `libnvidia-ngx-dlssg.so.<ver>`.
- Sin embargo, **los requisitos de sistema solo citan Windows 10 20H1 o superior**.
- FG necesita una RTX 40 o superior; **MFG necesita una RTX 50** (la RTX 5050 lo es).
- MFG se detecta con `DLSSG.MultiFrameCountMax` en los caps: 3 significa hasta 4x.

**Conclusión.** El binario Linux con ruta Vulkan existe y es el oficial del SDK, pero NVIDIA no documenta Linux como sistema soportado para FG. Hasta que no funcione físicamente en la RTX 5050 no se puede anunciar.

### Lo que hace la sonda

**Caps.** Lee `FrameGeneration.{Available, NeedsUpdatedDriver, MinDriverVersion*, FeatureInitResult}` y `DLSSG.MultiFrameCountMax`. Si NGX no publica el máximo, devuelve 0.

**Create.**
- `CreateFeature1(FrameGeneration)` con `Width/Height`, `DLSSG.Width/Height`, `DLSSG.InternalWidth/Height` (= backbuffer, sin upscaler delante) y `DLSSG.BackbufferFormat` (el valor `VkFormat`).
- Formatos admitidos: RGBA8_UNORM y RGBA16F.
- No se usa el helper `NGX_VK_CREATE_DLSSG` porque llama a `CreateFeature` sin `VkDevice`.

**Eval.** Cada llamada genera **un** frame intermedio:

- **Backbuffer:** patrón periódico de 64 px en x, desplazado `cur_shift_px`:
  - `xm = (x − shift) mod 64`
  - `r = 0.1 + 0.8·triángulo(xm/64)`
  - `g = y/(h−1)`
  - `b` = 0.8 si `(⌊xm/32⌋ + (y>>5))` es impar, y 0.2 si no
- **MV (RG16F, en píxeles, de actual a previo):** `(prev − cur, 0)`, con `mvecScale = 1`.
- **Depth:** 0.5, R32F, no invertida.
- **Cámara:** estática (`clipToPrevClip` = identidad), con `cameraViewToClip`/`clipToCameraView` de la perspectiva de 90° y vectores de cámara canónicos. `cameraMotionIncluded=1`.
- **Parámetros MFG:** `multiFrameCount`, `multiFrameIndex` y `BackbufferFrameID` (que sube en cada frame real).
- **Referencia de `fg_stats`:** el patrón desplazado `prev + (cur − prev)·index/(count+1)`, excluyendo `|cur − prev| + 8` columnas en cada lado, que es donde entra contenido nuevo.
- **Reset:** tras un reset, el primer frame intermedio es una copia del color de entrada (guía, sección 6).
- **Parámetros que no se fijan:** se rellenan solo los obligatorios de la guía (sección 6). `MvecInvalidValue`, HUDLess, UI y Distortion se dejan sin fijar o nulos.

## 5. Secuencia propuesta para validar en el Mac

Va después de `init` + `dlss_caps`, con `snippet_dir = v2/snippet`. Los umbrales son provisionales y hay que calibrarlos con la primera ejecución.

1. **`feature_extensions` (SR, RR, FG).** Antes de crear el dispositivo; confirma si FG o RR piden extensiones de dispositivo adicionales. En la nube, a nivel de instancia, las tres piden solo `VK_KHR_get_physical_device_properties2`; las de dispositivo las resuelve el core en tiempo de ejecución.
2. **SR con patrón.**
   - `dlss_create2(960x540 → 1920x1080, Quality=2, MVLowRes|AutoExposure)`.
   - `dlss_eval2(pattern 1, reset 1)` seguido de 3 × `dlss_eval2(pattern 1, reset 0)`, con `dlss_stats` tras cada uno.
   - Esperado: `nonfinite=0`, `written=2073600`, `out_mean ≈ ref_mean` (±0.02) y `mean_abs_err` pequeño (≲0.05). `gpu_ms` informa del coste.
3. **DLAA.**
   - `dlss_optimal(1920, 1080, 5)` tiene que devolver 1920x1080.
   - `dlss_release` y luego `dlss_create2(1920x1080 → 1920x1080, DLAA=5, AutoExposure)`.
   - Eval con patrón 1: la salida debería quedar muy cerca de la entrada.
4. **Otros modos.** UltraPerformance, Performance, Balanced y UltraQuality, usando `dlss_optimal` para la resolución de entrada.
5. **RR.**
   - `rr_caps` y luego `rr_create(960x540 → 1920x1080, Quality, MVLowRes|AutoExposure)`.
   - `rr_eval(pattern 1, reset 1)` + 3 × `rr_eval(…, reset 0)` y `rr_stats`.
   - Probar con el snippet del SDK (310.9.16) y con el builtin del driver (310.9.0).
6. **FG / MFG.**
   - `fg_caps`: `Available` y `MultiFrameCountMax`.
   - `fg_create(1920x1080, RGBA8)`.
   - `fg_eval(0, 0, 1, 1, reset=1)`.
   - `fg_eval(0, 16, 1, 1, 0)`: la referencia es un desplazamiento de 8.
   - Si `MultiFrameCountMax ≥ 3`: `fg_eval(16, 32, 3, i, 0)` para i = 1, 2, 3, con referencias en 20, 24 y 28. `fg_stats` y `gpu_ms` tras cada evaluación.

Solo se puede decir «soportado» de una tecnología cuando el create devuelve 1, el eval devuelve 1, `nonfinite=0` y las estadísticas son coherentes con la referencia en la GPU real.

## 6. Pruebas sin GPU (nube)

- **`t/unit_cpu.cpp`:** **UNIT PASS (0 fallos)**.
  - `float2half` coincide bit a bit con `_Float16` de gcc en 1.045.246 floats.
  - `half2float` coincide en los 65.536 halfs.
  - Patrones, bilineal y perspectiva: `P·P⁻¹ = I`.
  - Estadísticas de SR: una salida igual a la bilineal da `max|err|` = 0.00024 (cuantización half); una salida a cero da 0.49996; NaN detectado.
  - Estadísticas de FG: una salida igual a la referencia da error 0; copiar el frame actual da 0.105.
  - Margen de FG y `gpu_ms` comprobados con un stub de la query.
- **`t/prueba_v2.c`:** **PRUEBA PASS**.
  - Carga de la `.so` y presencia de los 27 símbolos.
  - `api_version=2`.
  - `required_extensions` coincide con la v1.
  - `feature_extensions` (1, 13, 11) devuelven 0x1 con `VK_KHR_get_physical_device_properties2`.
  - Sin `init`, `create2` y `fg_caps` devuelven `0xBAD00007` (NotInitialized), `rr_eval` devuelve `0xBAD00004` (FeatureNotFound) y `fg_stats` devuelve −1, todos sin fallar.
- **Sin probar** (necesitan GPU): todas las llamadas reales a create y eval, los caps de RR y FG, y el JIT de PTX en el ICD.
