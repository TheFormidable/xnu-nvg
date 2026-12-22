# NVGVideo en VideoToolbox: diseño con lo medido en 24H241

> **Nota (22-dic-2026):** El plugin de VideoToolbox que aquí figura como pendiente ya existe y decodifica en las apps (NVGVideoDecoder). El estado actual está en el [README](../../README.md) y lo que falta en [PENDIENTES](../../docs/PENDIENTES.md).

Fuentes: `macos-24H241/README.md` (censo, solo CPU) y `nvg_vt.{h,c}` (capa probada en el host). Nada de esto se ha ejecutado en el Mac con GPU.

## Hecho (probado en el host, con el doble del driver)

`nvg_vt.h`: la forma que necesita un decodificador de VideoToolbox, sin tipos de Apple. Entra una muestra (una imagen, con longitudes de 4 bytes, más avcC/hvcC de la descripción de formato). Cada frame sale por `deliver` en orden de pantalla, escrito en los planos del buffer que dé `acquire`: NV12 como `420v` y P010 como `x420`. Códigos de estado de `VTErrors.h`: -12909 datos malos, -12910 formato no soportado, -12911 fallo del decodificador, -12904 sin memoria. Un SPS nuevo se resuelve dentro (se vacía el flujo viejo y se repite la muestra); ningún clip lo ejercita todavía. `nvg_vt_pixel_formats` da la lista de formatos que anuncia el decodificador, medida con `nvg_video_get_info`. `test_video.sh` lo ejecuta (modo `vt-h264`/`vt-hevc`) en los 9 clips.

## El plugin (pendiente; solo se puede construir y medir en el Mac)

`vtplugin/Info.plist.template`: un BNDL con `CMClassImplementations` como los decodificadores de Apple del censo: `CMClassID = com.apple.videotoolbox.videodecoder`, `CMFactoryFunction`, `VTCodecType = avc1/hvc1/hev1`, `VTIsHardwareAccelerated`, `VTRating`. `CMDependencies.IORegistryRequiredKey = NVGVideoDecode` hace que VideoToolbox solo lo ofrezca si esa propiedad existe en el IORegistry. Ningún kext la publica hoy; NVGA debe ponerla solo cuando la cola de vídeo haya funcionado en la GPU. Así no se anuncia nada que no se haya probado.

El código del plugin (la función `NVGVideoDecoder_CreateInstance` y la tabla de métodos del decodificador) usa SPI de VideoToolbox no documentada. **Hace falta un segundo censo antes de escribirlo:** la firma de la factoría y la tabla de métodos de un decodificador de Apple, que se leen desmontando el BNDL de Apple, con `otool -tV`, sin copiar código. No se escribe a ciegas.

## El obstáculo: el sandbox de VTDecoderXPCService

Los decodificadores por hardware corren allí. Su sandbox deniega por defecto y solo deja `iokit-open` a AVD, ProRes, JPEG, Athena, Afterburner y la paravirtualización de VT, más lo que cubra `(system-graphics)`. `disable-library-validation` sí permite cargar nuestro bundle sin firma de Apple y `/Library/Video/Plug-Ins` es legible. Pero el runtime de NVGVideo (`nvg_runtime_open` y Vulkan) abre `XnuNvgRMT` y `NVGAccelerator`, y eso podría negarse. Tres caminos:

| ruta | qué es | depende de |
|---|---|---|
| A. En proceso | el plugin llama `nvg_video_open` dentro de VTDecoderXPCService | que `(system-graphics)` admita los user clients de NVGA y de RMT. Medible con una sonda |
| B. Servicio aparte | el plugin es cliente de un servicio mach/XPC (`nvgvideod`, launchd, fuera del sandbox) que decodifica; los frames vuelven por IOSurface | que el sandbox deje `mach-lookup` a ese servicio. Medible con una sonda; si no, no hay B |
| C. Registro en proceso del cliente | la app llama `VTRegisterVideoDecoder` ella misma | solo vale para apps nuestras, no para el sistema |

Recomendación: medir A y B con la misma sonda (un BNDL mínimo que registre la decisión del sandbox en `os_log` al cargarse: `IOServiceOpen` de cada clase de NVGA y `bootstrap_look_up` de un servicio de prueba). Es la primera prueba del hilo K1. Si A pasa, B no hace falta. Si NVGA tiene que ser `IOAccelSharedUserClient2` para entrar por `(system-graphics)`, eso es un cambio de NVGA (hilo NVG-ACC), no del plugin.

## Medido en el Mac (12-dic, sandbox-exec con el perfil de VT, sin instalar nada)

- Sonda 1: dentro del perfil se abren los user clients de NVGAccelerator (tipos 0, CONTROL y RMT 0x4e47xxxx) gracias a `(system-graphics)`. XnuNvgRM/XnuNvgUVM directos dan NotPermitted y `mach-lookup` a un servicio propio da NOT_PRIVILEGED. **La ruta B (servicio aparte) queda descartada.**
- Sonda 2: `nvgmetal_devices --runtime-only` con el runtime de `/Library/GPUBundles/NVGMetal.bundle/Contents/MacOS/NVGMetal` (que ahora exporta `nvg_runtime_*`) da PASS idéntico con y sin sandbox, sin ninguna denegación: carga la clausura 620.70.06 y da vkGetInstanceProcAddr. El modo Metal del sistema también pasa. **La ruta A (en proceso) es viable.** Límite: era un binario propio bajo sandbox-exec; el servicio real de Apple puede añadir AMFI o hardened runtime (tiene `disable-library-validation`), y eso se comprueba al cargar el bundle de verdad.
- El plugin (`vtplugin/NVGVideoDecoder.c`) abre ese runtime por defecto (`NVGVIDEO_RUNTIME` lo cambia).

- Censo 3: VideoToolbox llama a +34 (finishDelayedFrames) desde FinishDelayedFrames y WaitForAsynchronousFrames; +3C/+44/+4C son la API de tiles (NULL en el plugin). Una clave desconocida en copyProperty/setProperty se responde con -12900 (kVTPropertyNotSupportedErr), como AppleH264SW.
- `build_vtplugin.sh` compila en el Mac (ca30a6b) y los desplazamientos de vtable, CMBaseClass y clase coinciden con AppleH264SW. Sin instalar: el paso siguiente es copiarlo a /Library/Video/Plug-Ins (Isaac) con NVGA publicando `NVGVideoDecode`, y decodificar los clips de `gen_corpus.sh` con VTDecompressionSession.

## Pedidos a otros hilos (no hechos aquí)

- NVG-ACC: publicar `NVGVideoDecode` en el IORegistry cuando la cola de vídeo funcione, y la clase de user client admisible desde el sandbox si hace falta.
- K1 (con autorización escrita de Isaac): la sonda de sandbox, luego decodificar los clips y comparar con los md5 de `gen_corpus.sh`.
- Salida IOSurface sin copia: espera el plano 1 de nv12 de NVGA. Mientras, `acquire` entrega los planos bloqueados de la IOSurface y se copia.

## `/Library/Video/Plug-Ins` no sirve; el registro es en proceso (K1, 12-dic)

- Con NVGA 0.6.31 publicando `NVGVideoDecode`, VideoToolbox responde -12906 y `VTCopyVideoDecoderList` no lista el plugin. CoreMedia (`figRegistryAddResultItem`) valida cada bundle con `kFigRegistryAppleCodeSignRequirement`. Control: una copia de AppleH263.bundle refirmada ad-hoc tampoco aparece. No depende de `CMDependencies` ni de `CMClassImplementationVersion`. El ajuste `figregistry_ignore_codesign` solo se lee en sistemas internos de Apple.
- El driver de referencia registra sus decodificadores desde el plugin Metal en cada proceso. Aquí: `NVGVideoDecoder_Register()` (`VTRegisterVideoDecoderWithInfo`, SPI) para avc1/hvc1/hev1/av01/vp09 (AV1 exige `av1C` en la descripción de formato; VP9 lee `vpcC` si viene; 4:2:2/4:4:4 y monocromo se dejan al siguiente decodificador). Con la GPU denegada por sandbox, `VTIsHardwareDecodeSupported` pasa a 1 y la sesión llega a `start_session`.
- `gpu/vthw.sh` decodifica los clips así (también los IVF de AV1/VP9: `vthw` construye `av1C`/`vpcC` como un MP4), sin instalar nada. Pendiente: que NVGMetal lo llame en los procesos que cargan VideoToolbox (no en WindowServer).
- `VTCopyVideoDecoderList` y la conversión de formatos de VideoToolbox abren NVGMetal: una prueba «solo CPU» debe denegar `iokit-open`.
- NVGMetal ya lo hace (`metal/frontal/NVGMTLVideo.m`). Al iniciar, el plugin rechaza H.264 entrelazado, monocromo y 4:2:2/4:4:4; medido con decodificadores de prueba: tras un rechazo en `start_session`, VideoToolbox pasa al siguiente. Comprobación en K1: `gpu/k1_video.sh antes|despues`.
- VTDecoderXPCService (decodifica para los clientes con sandbox que le pasan sus sesiones: proceso GPU de Safari, Chromium con sandbox de GPU, QuickTime cuando delega): Metal mapea allí el bundle NVGMetal pero no crea dispositivo, así que se registra al cargar (constructor en `frontal/NVGMTLVideo.m`, como el driver de referencia en ese proceso). Se apaga solo ahí con el boot-arg `nvgvtxpc=0`. Una sesión creada antes de que NVGMetal registre el decodificador usa la CPU.
