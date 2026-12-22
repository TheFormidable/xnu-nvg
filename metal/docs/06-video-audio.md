# 06. Arquitectura de vídeo y audio

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../README.md) y lo que falta en [PENDIENTES](../../docs/PENDIENTES.md).

**Parte de:** [00-INDICE.md](00-INDICE.md) · **Estado:** diseño · **Fecha:** 2026-12-03 · **Prioridad:** baja dentro del grupo E (gaming primero)

## 1. Situación de partida

| área | hoy | origen |
|---|---|---|
| decodificación H.264/HEVC | `libnvdec_*.dylib` registrados en VideoToolbox, también en procesos de la ruta propietaria **[DF, log p25]** | `vendor/nvenc` (mickys/nvenc, MIT) dentro de la referencia |
| codificación H.264/HEVC | `libnvenc_*.dylib`, NVEncVT | ídem |
| limitaciones en Blackwell | sin AV1 ni VP9, NVEncVT usa el layout de clases de Turing, sin 4:2:2 **[ISV, WINDOWS-PARITY-MEDIA de la referencia]** | |
| audio HDMI/DP | NMHDA.kext (controlador HDA de la función de audio de la GPU) **[ISV para este informe]** | la referencia |

NVEncVT programa las clases de vídeo de la GPU a mano. Es el mismo modelo que NVK para gráficos: un driver de usuario escrito fuera de NVIDIA, que se queda atrás en cada arquitectura nueva (Blackwell sin AV1).

## 2. Vídeo: arquitectura propuesta

```
app ─► VideoToolbox ─► VTDecoderXPCService / VTEncoderXPCService
                             └─ NVGVideo (plugin de decodificador/codificador VT, propio)
                                   └─ NGI módulo "video" (xnu-nvg)
                                         └─ motor: Vulkan Video del ICD NVIDIA (VK_KHR_video_decode_*/encode_*)
                                               └─ NVDEC/NVENC de la GPU
Salida: CVPixelBuffer sobre IOSurface en VRAM ─► importada como en [05] ─► Metal sin copia
```

### 2.1 Elección del motor

| opción | ventaja | coste | decisión |
|---|---|---|---|
| **V1 Vulkan Video del ICD NVIDIA** (anunciado: decode H.264/H.265/AV1/VP9 y encode H.264/H.265/AV1 **[DF, enumeración]**, ver [09](09-capacidades-medidas.md)) | mismo runtime que los gráficos, sin CUDA, códecs que NVIDIA ya soporta en Blackwell (AV1 incluido en el driver de Linux) | depende de que el ICD 620.70.06 anuncie `VK_KHR_video_*` a través de la fachada **[P]** | **preferida** |
| V2 `libnvcuvid` / `libnvidia-encode` de NVIDIA | API de NVIDIA completa (NVDEC/NVENC SDK) | requiere el módulo CUDA (grupo F) y un cierre ELF mayor | alternativa si V1 no está o no cubre codificación |
| V3 programar las clases a mano (modelo NVEncVT) | ninguna dependencia | repite el modelo NVK, se rompe con cada arquitectura | descartada |

### 2.2 Contrato del plugin NVGVideo

- Se registra en VideoToolbox como decodificador/codificador de hardware para los códecs que la tabla de capacidades marque como probados (H.264, HEVC Main/Main10, AV1 y 4:2:2 solo tras prueba).
- Corre en los procesos XPC de VideoToolbox, que no son procesos Metal: abre el runtime con `nvg_runtime_open` igual que nvg-core.
- Salida en IOSurface de VRAM (NV12/P010, un plano por import) con holds de escritura (R10), para que Metal, CoreImage o WindowServer la lean sin copia.
- No sustituye a NVEncVT hasta pasar una batería propia: decodificación bit-exacta frente a un decodificador de referencia por software sobre un corpus fijo, codificación con PSNR/SSIM mínimos, y vídeo en Safari/QuickTime sin errores durante 1 h.

### 2.2b Estado (10-dic, `metal/video/`)

| pieza | estado |
|---|---|
| parsers H.264/HEVC (VPS/SPS/PPS/slice) a `StdVideoH264*`/`StdVideoH265*` | hecho; elemento a elemento (nombre, valor, bits) igual a `ffmpeg -bsf trace_headers` en 9 clips (CAVLC/CABAC, multi-slice, listas de escalado, MBAFF, 10 bits, recorte, pirámides, WPP) |
| DPB (POC, ventana deslizante, MMCO, RPS, saltos de frame_num, orden de salida) | hecho; orden de salida igual al de ffmpeg en 9 clips y pruebas unitarias sintéticas. Sin PAFF (campos) |
| backend Vulkan Video decode (`nvg_video.c`) | escrito; probado solo contra un doble del driver que exige las reglas de la especificación. **No ejecutado en la RTX** |
| salida | opción A: copia a memoria visible (`vkCmdCopyImageToBuffer`) y recorte en CPU, NV12/P010. La IOSurface sin copia queda para cuando NVGA acepte un caché por plano de nv12 (§9.4 de NVGA) |
| AV1, VP9 decode | no implementado (cabeceras Khronos solo en versiones nuevas; capacidades medidas: familia 3 con H264, H265, AV1, VP9) |
| codificación H.264/HEVC/AV1 (familia 4) | no implementado |
| registro en VideoToolbox | no hecho: necesita censo de SPI de VT en el Mac |

Oráculo de GPU: `gen_corpus.sh` escribe también el md5 de cada frame decodificado por ffmpeg (`*.md5`); una ejecución en el K1 debe dar los mismos md5 (decodificación bit-exacta, los 8 bits y 10 bits).

### 2.3 Fuera de alcance

DRM/FairPlay (depende de Apple y de su hardware; **[H]** inalcanzable), RTX Video (necesita NGX/CUDA, grupo F).

## 3. Audio: arquitectura propuesta

El audio HDMI/DP sale por la función HDA de la propia GPU (función PCI separada). Necesita dos cosas: un controlador HDA y saber qué conector y qué *stream* corresponde a cada pantalla (ELD).

| pieza | contrato |
|---|---|
| controlador de pantalla (kernel) | publica por cabeza activa: conector, ELD, frecuencias y canales soportados, y eventos de conexión. Hoy lo hacen NVRMFB/NMHDA de la referencia (`DISPLAY-AUDIO-MAPPING.md`) |
| controlador de audio | consume ese mapa y expone dispositivos CoreAudio por pantalla |

Decisión: **NMHDA se queda** hasta la fase de kernel propio ([08](08-migracion.md), fase K). Cuando llegue, la opción a estudiar primero es una extensión DriverKit (PCIDriverKit + AudioDriverKit), que corre en espacio de usuario y no puede tumbar el kernel; su viabilidad en este hackintosh (firmas y entitlements de DriverKit con la configuración de SIP/AMFI actual) es **[H]** y se comprueba antes de diseñar más.

## 4. Pruebas

- Vídeo: corpus fijo (H.264 1080p/4K, HEVC Main10 4K HDR, AV1 4K) con hash de frames decodificados; tiempos de decodificación por frame; vídeo + juego a la vez sin Xid.
- Audio: reproducción continua por HDMI/DP 1 h, cambios de resolución y de pantalla, suspensión y reanudación.
