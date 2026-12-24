# Diseño: ASTC, recursos sparse y memoria tile en NVGMetal

> **Nota (24-dic-2026):** la refactorización movió ficheros. `air2nvvm.cpp` está en `shader/nvvm_graphics/air2nvvm/src/`, las carpetas `s145`–`s148` se retiraron (lo vivo en `native/ngx/`, `native/inproc/cubin/`, `tools/cuinit/`) y las sondas Python de la raíz se borraron. Las rutas antiguas que siguen aquí son historia.

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../README.md) y lo que falta en [PENDIENTES](../../docs/PENDIENTES.md).

2026-12-04 · Copia del documento de diseño (Claude Doc: https://claude.ai/artifact/L9Uh2F5BJ9yeJ6cJJsRBGe). El documento vivo es la fuente; esta copia es para los demás hilos.

## Resumen

De las tres funciones, solo los recursos sparse tienen respaldo real en la RTX 5050 con el driver 620.70.06. ASTC y la memoria tile se declaran no soportados. Para sparse hace falta trabajo en vfd antes de poder anunciarlo.

| función | respaldo en el driver (medido) | decisión propuesta | coste |
| --- | --- | --- | --- |
| ASTC (LDR, HDR, 3D) | ninguno: `textureCompressionASTC_LDR` y `textureCompressionASTC_HDR` a 0, ningún formato ASTC con features | no soportado; la emulación conforme queda como opción que decide Isaac | 1 a 2 días para el rechazo limpio; 2 a 3 semanas si se emula |
| sparse textures y sparse heaps (tier 1) | sí: `sparseBinding`, `sparseResidencyImage2D/3D/MS/Aliased`, bloques estándar, lecturas no residentes a cero | implementar con página de 64 KiB después de ampliar vfd | 3 a 5 semanas en total, casi todo en la nube |
| contadores de acceso (sparse tier 2) | no hay contadores por tile en hardware | no soportado: las texturas informan tier 1 | 0 |
| tile shaders, imageblocks, memoryless, threadgroup en render | no: GPU de modo inmediato y ningún tipo de memoria `LAZILY_ALLOCATED` | no soportado, con rechazo limpio | 2 a 3 días |
| raster order groups | sí: `fragmentShaderPixelInterlock` y `SampleInterlock` | ya está en `nvgmetal-caps.json` como pendiente de air2nvvm | fuera de este documento |

Principios que se aplican a todo el documento:

- Una función se anuncia solo cuando su prueba pasa en la RTX 5050. La respuesta pública del dispositivo y la tabla de familia de Apple tienen que coincidir.
- No se anuncia ninguna familia `MTLGPUFamilyApple*`. Lo que Metal solo ofrece mediante una familia Apple queda como no ofrecido y documentado ([01-contrato-metal.md](https://github.com/TheFormidable/xnu-nvg/blob/stage145-metal-proprietary/metal/docs/01-contrato-metal.md) §2.1).
- Lo que no existe en el hardware se rechaza con un error claro. No se devuelven ceros ni datos inventados.

## ASTC

ASTC queda como no soportado: lo decidió Isaac el 2026-12-04. La compresión de texturas va por BC1 a BC7, que el hardware sí decodifica. La RTX 5050 no decodifica ASTC, y ninguna conversión lo hace aparecer sin coste visible para la app. Ningún Mac con GPU AMD o Intel lo ofrece tampoco, así que los juegos para macOS ya tienen texturas BC para ese caso.

### Qué espera Metal

- 42 formatos `MTLPixelFormatASTC_*`: 14 tamaños de bloque, de 4x4 a 12x12, cada uno en LDR, sRGB y HDR. Hay también texturas 3D ASTC (`familySupports3DASTCTextures`).
- Las apps lo comprueban con `supportsFamily:MTLGPUFamilyApple2` o superior. Metal pregunta además al dispositivo con el selector privado heredado `isASTCPixelFormatsSupported`, que aparece en el censo SPI ([10](https://github.com/TheFormidable/xnu-nvg/blob/stage145-metal-proprietary/metal/docs/10-censo-spi-y-capacidades-mac.md) §4).
- La app sube bloques comprimidos con `replaceRegion`, con blits desde un buffer o entre texturas, y los lee con `getBytes` o con blits hacia un buffer. Después los muestrea en los shaders.

### Evidencia

| fuente | dato |
| --- | --- |
| `features-620.70.06.txt` | `textureCompressionASTC_LDR` y `textureCompressionETC2` en la lista off |
| `caps-620.70.06-decoded.json` | `textureCompressionASTC_HDR` a 0 (Vulkan 1.3) |
| `n8-icd-caps.json` (`icd_caps`, captura n8) | 176 formatos con features. Ninguno es ASTC. Los 16 BC tienen `optimalTilingFeatures` 0x1D401: muestreo, filtrado lineal y minmax, blit de origen y copias. No admiten storage ni attachment |
| respuestas de familia, ruta propietaria | `familySupportsASTCTextureCompression`, `ASTCHDR` y `3DASTC` a 0. BC y 3D BC a 1. Las dos tablas coinciden |
| `nvgmetal-caps.json` | claim `MTLPixelFormatASTC*` en `off` con esa medida como evidencia |

### Opciones

La memoria se calcula sobre bloques de 128 bits, así que los bits por píxel valen 128 / (ancho × alto del bloque).

| bloque | ASTC (bpp) | decodificado a RGBA8 | decodificado HDR a RGBA16F | BC7 (8 bpp) |
| --- | --- | --- | --- | --- |
| 4x4 | 8,00 | 4× | 8× | 1× |
| 6x6 | 3,56 | 9× | 18× | 2,25× |
| 8x8 | 2,00 | 16× | 32× | 4× |
| 12x12 | 0,89 | 36× | 72× | 9× |

Por ejemplo, una textura de 2048² con mipmaps ocupa 1,4 MB en ASTC 8x8 y 22,4 MB en RGBA8.

1. **No soportado (recomendada).** El dispositivo responde no en la tabla de familia y en `isASTCPixelFormatsSupported`. `newTextureWithDescriptor:` devuelve nil con un mensaje de validación. Es el comportamiento de cualquier Mac sin GPU Apple.
2. **Emulación conforme y opcional.** Cada textura ASTC tendría un plano oculto descomprimido: RGBA8 para LDR y sRGB, RGBA16F para HDR. Se guardarían también los bloques originales, para que `getBytes` y los blits de salida devuelvan exactamente lo que subió la app. `replaceRegion` decodificaría en CPU. Los blits decodificarían en GPU con un kernel de cómputo escrito en MSL y compilado por AIR → NVVM, sin crear otro frontend. Es la misma técnica que usan RADV y ANV en Mesa ([MR 19886](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/19886), basado en el decodificador MIT de Granite; [MR 25467](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/25467) para ANV). El resultado es correcto, pero la memoria y el ancho de banda crecen como en la tabla. Sería anunciar una función que el hardware no tiene, así que choca con la regla de no simular capacidades y necesita la decisión expresa de Isaac.
3. **Transcodificar a BC7 o BC6H al subir. Descartada.** Pierde calidad dos veces, porque es lossy sobre lossy. Los valores muestreados no coinciden con una decodificación ASTC, y los bloques que no son 4x4 no tienen correspondencia directa. Para una app sería ASTC falso.

### Propuesta

- Ahora: opción 1. Hay que asegurar el rechazo limpio en NVGMetal: nil con error en la creación y la misma respuesta en el getter público, la tabla de familia y el selector privado. MetalTest `extra:astc` debe dar UNSUPPORTED por capacidad, no por familia (deficiencia 7).
- La opción 2 queda aplazada hasta que un juego la necesite. Si llega, irá desactivada por defecto y activada por app, sin descompresión silenciosa: el aumento de VRAM se declara en la entrada de la app. En `nvgmetal-caps.json` figuraría como `emulated`, con una prueba bit a bit frente al decodificador de referencia de ARM (astc-encoder, Apache-2.0).

### Coste

- Opción 1: 1 a 2 días en la nube y una pasada de MetalTest `extra` en el Mac.
- Opción 2 (estimación): de 3 a 4 días para la ruta CPU y de 1 a 2 semanas para el kernel MSL con su traducción en air2nvvm. Las pruebas de conformidad llevan unos 3 días más, y queda una ventana de GPU para medir la velocidad de decodificación, que todavía no se ha medido.

## Recursos sparse

Las sparse textures y los sparse heaps de Metal (tier 1) tienen respaldo completo en el driver y se pueden ofrecer de verdad, con página de 64 KiB. Hoy los bloquean tres límites de vfd, que solo admite el patrón del heap de shaders del ICD, y la declaración del dispositivo, que dice dos cosas distintas. Los contadores de acceso (tier 2) no tienen equivalente y no se ofrecen.

### Qué espera Metal y con qué se corresponde

| Metal | driver 620.70.06 (medido) | estado |
| --- | --- | --- |
| `MTLHeapTypeSparse`, de tamaño múltiplo de `sparseTileSizeInBytes`, almacenamiento private | `VkDeviceMemory` como reserva de páginas de 64 KiB | viable |
| textura creada en el heap sparse, sin memoria al crearla | `VkImage` con `SPARSE_BINDING` y `SPARSE_RESIDENCY`; `sparseResidencyImage2D/3D` y 2 a 16 muestras a 1 | viable |
| `MTLSparsePageSize` 16, 64 o 256 KiB (macOS 13); `MTLHeapDescriptor.sparsePageSize`, 16 KiB por defecto | la GMMU mapea memoria de vídeo sparse en páginas grandes de 64 KiB; vfd rechaza las de 4 KiB | 64 nativo; 256 como cuatro páginas de 64 KiB contiguas mapeadas juntas; 16 no soportado |
| `sparseTileSizeWithTextureType:…`, `convertSparsePixelRegions…` | `residencyStandard2DBlockShape`, `Standard2DMultisampleBlockShape` y `Standard3DBlockShape` a 1; medido: RGBA8 128x128, RGBA16F 128x64, RGBA32F 64x64, BC7 256x256, BC1 512x256 y RGBA8 3D 32x32x16 | viable |
| `updateTextureMapping(s)` en `MTLResourceStateCommandEncoder`, con map y unmap en orden de codificación | `vkQueueBindSparse`; las familias de colas 0, 1 y 2 tienen el bit sparse | viable; obliga a partir el command buffer (ver abajo) |
| `firstMipmapInTail`, `tailSizeInBytes` | `imageMipTailFirstLod` e `imageMipTailSize`; `residencyAlignedMipSize` a 0 | viable |
| leer una región sin mapear devuelve ceros | `residencyNonResidentStrict` a 1 | coincide |
| `sparse_sample` y `sparse_color` con estado de residencia | `shaderResourceResidency` y `shaderResourceMinLod` a 1; air2nvvm ya adapta el retorno `{<4 x T>, i8}` (`air2nvvm.cpp:396`); gpucomp tiene builtins `nvvm_sparse_tex_*` | falta validarlo en GPU |
| `sparseTextureTier` tier 2 (macOS 26): contadores por tile con `getTextureAccessCounters`, estimados a partir de fallos de caché | no hay contadores por tile. `VK_NV_shader_image_footprint` da la huella en el shader, que no es lo mismo | **no soportado**: las texturas informan tier 1 |
| Metal 4: `MTL4CommandQueue updateMappings` con heap de tipo placement (macOS 26) | la misma ruta de bind | fase posterior; `familySupportsMTL4PlacementSparse` está a 0 |
| sparse depth attachments | D32F y D16 en 2D sí (128x128 y 256x128); profundidad MSAA no | viable sin MSAA |

Fuentes de Apple: [creating sparse heaps](https://developer.apple.com/documentation/metal/creating-sparse-heaps-and-sparse-textures), [assigning memory](https://developer.apple.com/documentation/metal/assigning-memory-to-sparse-textures), [MTLSparsePageSize](https://developer.apple.com/documentation/metal/mtlsparsepagesize), [tier 2](https://developer.apple.com/documentation/metal/mtltexturesparsetier/tier2), [access counters](https://developer.apple.com/documentation/metal/estimating-how-often-a-texture-region-is-accessed).

### Qué falta

1. **vfd solo admite el patrón del heap de shaders del ICD.** La ventana del 2026-12-04 encontró un límite anterior a los otros tres: vfd rechazaba la reserva de VA de toda imagen sparse de color, así que vkCreateImage devolvía -2. Es una reserva NVOS32 TEXTURE con ancho, alto y, en MSAA, el número de muestras. Está corregido en el PR #19 y falta confirmarlo en una segunda ventana. La segunda ventana mostró que los tres límites siguientes son del camino NVOS46, que vkQueueBindSparse no usa; siguen valiendo para los binds NVOS46 sueltos:
   - Cada bind tiene que mapear una asignación física entera desde el offset 0 (`vfd.c`, `worker_sparse_map_locked`: `arg->offset` distinto de 0 devuelve 95). Un heap sparse de Metal es una sola reserva física de la que salen páginas con offsets distintos.
   - La tabla admite 256 binds por raíz (`DISCOVERY_SPARSE_BIND_MAX`, `vfd.c:31`). Una textura de 16k² en RGBA8 tiene 16.384 tiles en el nivel 0.
   - Cada reserva sparse tiene un máximo de 4 GiB (`NVG_WORKER_SPARSE_VA_MAX`, `rm_root.h:129`).

   El ICD hace sus binds sparse con NV00FE\_CTRL\_CMD\_SUBMIT\_OPERATIONS sobre su memory mapper, con offsets físicos libres y hasta 4096 operaciones por envío. vfd lo admite desde el PR #19 validando cada operación. El tope de 4 GiB por reserva queda pendiente para texturas mayores.
2. **La declaración se contradice.** El getter público `sparseTileSizeInBytes` responde 65536, pero `familySupportsSparseTextures` y `familySupportsSparseHeaps` están a 0. Hay que averiguar qué declaración del dispositivo activa esas familias, la misma pregunta abierta de [family-answers.md](https://github.com/TheFormidable/xnu-nvg/blob/stage145-metal-proprietary/metal/docs/spec/family-answers.md) §3. Hasta que pase la prueba, las dos tablas tienen que decir no.
3. **Orden en la GPU.** Metal ordena el encoder de estado de recursos con los encoders del mismo command buffer. NVGMetal tiene que cortar el envío en ese punto: el trabajo previo señala un semáforo timeline, `vkQueueBindSparse` lo espera y señala otro, y el resto del command buffer espera ese segundo. `MTLFence` usa los mismos semáforos.
4. **MetalTest** prueba sparse por familia Apple (deficiencia 7). Tiene que probarlo por capacidad: crear el heap, mapear, rellenar, muestrear con residencia, desmapear y comprobar ceros.

### Propuesta

Ofrecer sparse tier 1 con página de 64 KiB (y 256 KiB compuesta), solo cuando la prueba pase y las dos tablas coincidan. No ofrecer la página de 16 KiB ni el tier 2.

Hay que contar con un beneficio limitado. Apple recomienda comprobar `MTLGPUFamilyApple6`, que este dispositivo nunca anunciará, así que muchas apps no usarán sparse aquí aunque funcione. Las que lo detectan por capacidad sí lo usarán. El trabajo en vfd sirve además para cualquier uso de sparse del propio ICD.

### Coste (estimación)

- vfd: de 3 a 5 días en la nube, con pruebas host, más una ventana de GPU.
- NVGMetal: heap, textura, encoder de estado, corte de envíos, cola de mipmaps, consultas de tamaño y validación de `sparse_sample` en air2nvvm. De 1 a 2 semanas en la nube y dos ventanas de GPU.
- Metal 4 placement sparse: aparte, cuando se aborde Metal 4.

## Memoria tile e imageblocks

No se ofrece ninguna función de memoria tile. La RTX 5050 es una GPU de modo inmediato: no tiene memoria por tile visible para los shaders ni memoria de asignación diferida. Metal solo ofrece estas funciones a las familias Apple, que el contrato prohíbe anunciar. Se queda fuera también la emulación, porque necesitaría esa familia y sus costes irían contra lo que la app busca. Raster order groups es la excepción: sí existe en Mac y tiene respaldo.

### Lo que Metal espera en una GPU TBDR

| función de Metal | familia medida (ruta propietaria) | base en el driver | decisión |
| --- | --- | --- | --- |
| tile shaders: `MTLTileRenderPipelineDescriptor`, `dispatchThreadsPerTile` | `familySupportsTileShaders` 0 | ninguna | no soportado |
| imageblocks explícitos (`imageblock<T>`) e implícitos; `imageblockSampleLength` | `familySupportsImageBlocks` 0 | ninguna | no soportado |
| threadgroup memory persistente en el render pass; `tileWidth` y `tileHeight` | sin familia propia; va con tile shaders | ninguna | no soportado |
| `MTLStorageModeMemoryless` | `familySupportsMemorylessRenderTargets` 0 | ningún tipo de memoria `LAZILY_ALLOCATED`: los cinco tipos medidos tienen flags 0, 1, 6, 14 y 7 | no soportado |
| programmable blending (leer `[[color(n)]]` en el fragment shader) | solo familias Apple | `dynamicRenderingLocalRead` y `fragmentShaderPixelInterlock` a 1 | no soportado: solo se puede anunciar con familia Apple |
| lossy compression | `familySupportsLossyCompression` 0 | NVIDIA comprime sin pérdida internamente (kinds comprimibles, `COMPR_ANY` en Stage 144); no es la API de Metal | no soportado |
| sample coverage de imageblocks, tiles no cuadrados, tile dispatch condicional | 0 en las tres | ninguna | no soportado |
| raster order groups | `areRasterOrderGroupsSupported` existe en Mac | `fragmentShaderPixelInterlock` y `SampleInterlock` a 1 | claim pendiente de air2nvvm (ya en `nvgmetal-caps.json`) |

### Por qué no se emula

Se podría hacer funcionar, pero no sería honesto ni útil:

- **Imageblocks:** un buffer de VRAM por píxel con acceso bajo interlock. Con 32 bytes por píxel, que es típico en un G-buffer diferido, ocupa 66 MB a 1080p y 265 MB a 4K, y todo pasa por memoria.
- **Tile shaders:** cortar el render pass en cada dispatch por tile y lanzar un cómputo sobre todo el attachment.
- **Memoryless:** respaldarlo con VRAM real.

Las apps usan estas funciones precisamente para ahorrar ancho de banda en TBDR. La emulación gastaría más del que ahorra, y además exigiría declarar `MTLGPUFamilyApple4`, que `nvgmetal-caps.json` prohíbe. Los juegos para Mac ya tienen un camino sin tile para las GPU AMD e Intel (familia Mac2), y es el que deben tomar aquí.

### Lo que sí hay que hacer

1. **Rechazo limpio en los shaders.** air2nvvm tiene que fallar con un diagnóstico que nombre la función y el motivo. Hoy el corpus opt 2 da «15 x argument kind not translated yet: air.imageblock» (`air-corpus-opt2/summary.md`). La creación del pipeline devuelve un `NSError` con ese texto. Nunca se descarta el argumento en silencio.
2. **Rechazo limpio en la API.** La validación de NVGMetal rechaza `MTLStorageModeMemoryless`, los render passes con `tileWidth`, `imageblockSampleLength` o `threadgroupMemoryLength` mayores que 0, y los pipelines de tile.
3. **Tablas coherentes.** El getter público y la tabla de familia ya dicen 0 en todo. Se añade una prueba de regresión en `check_caps` para que siga así.
4. **MetalTest** marca estas pruebas como UNSUPPORTED por capacidad, con el motivo.

### Coste

De 2 a 3 días en la nube: el diagnóstico en air2nvvm, la validación en NVGMetal y las pruebas. No hace falta medir en GPU, porque la decisión sale de las capacidades ya medidas.

## Sondas

Solo sparse necesita medir en la GPU. ASTC y la memoria tile se deciden con las capacidades que ya están medidas. La sonda de sparse está escrita: `native/inproc/test_sparse_probe.c`, con su runner con guarda `s145/sparse-probe-run.sh`. En la nube se probó contra lavapipe, el Vulkan por software de Mesa, y pasó las cuatro fases. Esa pasada solo valida la lógica de la sonda y no dice nada de la RTX 5050.

| fase | qué hace | GPU | qué decide |
| --- | --- | --- | --- |
| P1 | propiedades sparse, y para 23 formatos de Metal (color, profundidad, BC y ASTC) si admiten imagen sparse 2D, 3D y con 2 a 8 muestras, y su forma de bloque | no: solo consultas, sin dispositivo | la tabla de `sparseTileSizeWithTextureType`, las sparse depth attachments y que ASTC no tiene features |
| P2 | dispositivo con sparse y siete imágenes como las que crearía Metal (16k² RGBA8 con mipmaps, BC7, BC1, 3D, D32F y MSAA x4): tamaño, alineación y cola de mipmaps | crea el dispositivo y no envía nada | `firstMipmapInTail` y `tailSizeInBytes`, y la página real |
| P3 | imagen de 1024² y tres tiles mapeados en las páginas 3, 0 y 7 de una sola reserva. Se copia un patrón y se lee: los tiles mapeados deben devolver el patrón y los demás, cero. Después se desmapea un tile, se lee cero, se vuelve a mapear en la página 5 y se comprueba. El bind y las copias se ordenan con un semáforo | sí: un bind y unas pocas copias de 4 MB | si vfd deja pasar binds con offset distinto de 0. Se espera rechazo, porque hoy vfd exige offset 0 |
| P4 | 300 tiles de una imagen de 4096² en un solo `vkQueueBindSparse`, cada uno en su propia asignación de 64 KiB con offset 0. Es la única forma que vfd admite hoy, así que lo único que se mide es el número de binds | sí: 19 MB de páginas y 64 MB de copias | el límite de 256 binds de vfd. Se espera rechazo |

Códigos de salida: 0 pasa, 4 rechazo honesto, 1 datos erróneos, 3 estado de GPU incierto y 2 fallo de preparación. Si un bind se rechaza, la sonda no desmonta nada y sale, igual que la sonda de ray tracing del grupo F. La guarda es la de MetalTest: el PID y la hora de arranque de WindowServer, y los 30 contadores de fallos de NVRM y NVAccel. Si cambia cualquiera, la salida es 10.

La sonda de la parte de Metal, que aún no está escrita, es CPU en el Mac. Hay que ampliar `family_answers` para averiguar qué declaración activa `familySupportsSparseTextures` y qué valida Metal.framework cuando un heap pide `sparsePageSize` 16 en un dispositivo de 64 KiB. Se hace en la fase de NVGMetal.

### Petición de ventana

Una ventana corta, de unos 10 minutos con la compilación, en una carpeta propia:

1. `bash native/build_inproc.sh`
2. `NVG_PROBE_PHASES=12 s145/sparse-probe-run.sh lectura 120`, que no envía nada a la GPU.
3. `NVG_PROBE_PHASES=3 s145/sparse-probe-run.sh offsets 120`, con la GPU en exclusiva.
4. `NVG_PROBE_PHASES=4 s145/sparse-probe-run.sh binds 180`, también con la GPU en exclusiva. Va aparte porque un bind rechazado detiene las fases de GPU.

Si P3 o P4 dan rechazo, es el resultado esperado. Confirma los límites de vfd y deja en el registro las peticiones exactas del ICD (`NVG_WORKER_SPARSE_MAP_NATIVE`) para el cambio de vfd.

### Resultado de la primera ventana (2026-12-04)

La guarda salió limpia en las tres pasadas: WindowServer siguió en el PID 204 y ningún contador de fallos cambió. Los registros están en `/mnt/project-files/astc-sparse-tile-mac1.tgz`.

- **P1 completó la medida.** Todos los formatos de color y BC tienen formas de bloque estándar de 64 KiB, en 2D, en 3D y en MSAA de color (2, 4 y 8 muestras). La profundidad admite sparse en 2D, pero no en MSAA. Las imágenes BC no admiten MSAA, como es normal. Ningún formato ASTC tiene features ni admite imagen sparse.
- **P2 a P4 se pararon al crear la imagen.** `vkCreateImage` devolvió -2 en todas las imágenes de color; solo la de profundidad D32F se creó. La causa es vfd, que rechazó con 95 la reserva de VA tipada: NVOS32 TEXTURE, flags 0x40ac10d, attr 0x1020004 o 0x902000x, con ancho y alto. vfd solo admitía esas dimensiones en DEPTH, y rechazaba el campo AA\_SAMPLES (0x9020034 en la imagen de 4 muestras).
- **Arreglo en el PR #19.** TEXTURE tipada admite ahora ancho y alto (hasta 32768) y las muestras 2, 4, 4\_ROTATED y 8. Siguen rechazados 6, 16, los modos VIRTUAL y las muestras en DEPTH. La prueba host `RM_WORKER_ICD_SPARSE_TEXTURE_VA_FIXTURE` lo cubre, y `test_abi_runtime.sh` pasa en Linux.
- **Siguiente paso.** Una segunda ventana con los mismos pasos 2 a 4, para que P2 mida colas de mipmaps y P3 y P4 lleguen a los binds.

### Resultado de la segunda ventana (2026-12-04)

La guarda volvió a salir limpia. Los registros están en `/mnt/project-files/astc-sparse-tile-mac2.tgz`.

- **P1 y P2 completos.** Se crean las imágenes sparse de color, D32F y MSAA x4. La cola de mips empieza en el mip 8 para RGBA8 16384² (64 KiB), en el 7 para RGBA16F, en el 6 para BC7 y en el 5 para BC1 y 3D.
- **P3 y P4 devolvieron -4 (DEVICE\_LOST).** La causa no era NVOS46. `vkQueueBindSparse` del ICD envía `NV00FE_CTRL_CMD_SUBMIT_OPERATIONS` (0xfe0101, 229392 bytes) a su `NV_MEMORY_MAPPER`, y vfd rechazaba ese control con 95. El ICD convierte el rechazo en DEVICE\_LOST en lugar de un error limpio.
- **Arreglo en el PR #19.** vfd admite el envío en un mapper propio y revisa cada operación antes de RM. MAP: de una reserva sparse propia a una asignación física propia, granular a 64 KiB y dentro de ambas. Puede llevar offset físico distinto de 0, sigue la regla de flags sparse de NVOS46 y lleva kindOverride 0. UNMAP: flags 0. WAIT y SIGNAL los valida RM contra la superficie del mapper. NOP y tipos desconocidos se rechazan. El array nativo se reconstruye con los campos nombrados, así que el relleno de la unión no sale del proceso. Lo cubre la prueba host `RM_WORKER_MEMORY_MAPPER_SUBMIT_FIXTURE`.
- **Siguiente paso.** Una tercera ventana con P3 y P4.

### Resultado de la tercera ventana (2026-12-04)

P3 y P4 pasan con la guarda limpia. WindowServer siguió en el PID 204, ningún contador de fallos cambió y los indicadores de memoria acabaron igual que empezaron. Los registros están en `/mnt/project-files/astc-sparse-tile-mac3.tgz`.

- **P3 pasa.** Los tres tiles se mapean en las páginas 3, 0 y 7 de una sola reserva, con offsets físicos distintos de 0. Los tiles mapeados devuelven el patrón y los 61 restantes devuelven cero. Al desmapear un tile se lee cero. Al volver a mapearlo en la página 5 se lee el patrón. No hay ningún dato erróneo.
- **P4 pasa.** Los 300 tiles entran en un solo `vkQueueBindSparse` (24,7 ms). Los 300 devuelven el patrón y los 724 sin mapear devuelven cero.
- **Cómo lo envía el ICD.** Cada `vkQueueBindSparse` es un solo envío al memory mapper: una espera de semáforo, un UNMAP y un MAP por tile, y una señal al final. Los 300 tiles son 602 operaciones, todas procesadas con estado 0.
- **Conclusión.** La base de sparse tier 1 (F2) queda probada en la RTX 5050. Lo siguiente es F3, en NVGMetal.

### Resultado de la cuarta ventana (2026-12-04)

La fase P5 pasa con la guarda limpia (WindowServer siguió en el PID 204, rc 0). Los registros están en `/mnt/project-files/astc-sparse-tile-mac4.tgz`.

- **Layout del driver.** Una textura RGBA8 de 512×512 con 10 niveles mide 1441792 bytes, con tiles de 128×128 y el mip tail desde el nivel 3 (65536 bytes). El tail empieza en el offset 1376256 = 21 × 64 KiB, justo detrás de los 16 + 4 + 1 tiles de los niveles 0 a 2, como espera nvg-core.
- **Binds de nvg-core.** El mapeo da 7 binds (6 tiles y el tail) en un solo `vkQueueBindSparse` (0,72 ms). Tras llenar y leer los 10 niveles, las 13 regiones mapeadas tienen el patrón, las 15 restantes leen cero y no hay ningún dato erróneo. Al desmapear un tile y el tail (2 binds) quedan 5 con el patrón y 23 a cero. `release` desmapea los 5 restantes y el heap vuelve a 16 de 16 páginas.
- **Envíos al memory mapper.** Los tres envíos (16, 4 y 7 operaciones) se procesan enteros con estado 0.
- **Conclusión.** La lógica sparse de NVGMetal funciona en la RTX 5050, incluido el bind opaco del mip tail.

## Plan y decisiones

El trabajo cabe en cuatro fases. Tres son casi todo nube. La quinta solo existe si Isaac elige emular ASTC. En total son de 4 a 6 semanas sin esa fase y cuatro ventanas de GPU cortas.

| fase | contenido | dónde | coste (estimación) | puerta para cerrarla |
| --- | --- | --- | --- | --- |
| F0 | rechazo limpio de ASTC y tile: diagnóstico de `air.imageblock` y de las funciones de tile en air2nvvm (hecho), validación en NVGMetal (hecho: `metal/core/nvg_rules.c`, conectada al plugin en el driver de referencia PR #39), regresión en `check_caps` (hecho), MetalTest por capacidad (hecho: pasada cap3-extra del 2026-12-04, ASTC, memoryless e imageblocks dan UNSUPPORTED con el motivo de nvg-core y la guarda limpia) | nube y una pasada de MetalTest `extra` | hecho | `extra` da UNSUPPORTED por capacidad con motivo, y la guarda queda limpia |
| F1 | sondas sparse P1 a P4 | ventana de unos 10 minutos | hecho: tres ventanas, P1 a P4 pasan | tablas P1 y P2 guardadas y resultado de P3 y P4 |
| F2 | vfd: binds sparse por el memory mapper del ICD (hecho en el PR #19), límite de la reserva; pruebas host en `test_rm_register.c` | nube y una ventana | 3 a 5 días | P3 y P4 pasan, guarda limpia |
| F3 | NVGMetal sparse tier 1: heap, textura, encoder de estado con corte de envíos, cola de mipmaps, consultas de tamaño, `sparse_sample` en air2nvvm, sonda de familia en el Mac, prueba de MetalTest. Primera parte hecha en `metal/core/` (`nvg_sparse.c`: regiones de tiles, mip tail, páginas del heap y binds; 872 comprobaciones host contra las ventanas 1 a 3) y fase P5 de la sonda, que hace los binds con ese código en la GPU | nube y dos ventanas | 1 a 2 semanas | prueba sparse de MetalTest pasa, las dos tablas coinciden y el claim pasa a `on` |
| F4 | aplazada (Isaac, 2026-12-04), solo si un juego la necesita: emulación ASTC opcional por app | nube y una ventana | 2 a 3 semanas | conformidad bit a bit con astcenc y memoria medida |

No se hará: sparse tier 2 (contadores), la página sparse de 16 KiB, tile shaders, imageblocks, memoryless, threadgroup memory en render, programmable blending, lossy compression ni ninguna familia Apple.

### Decisiones para Isaac

1. **ASTC.** Decidido por Isaac el 2026-12-04: no soportado, y la prioridad es BC1 a BC7 acelerado por hardware. La emulación conforme de la fase F4 queda aplazada hasta que un juego la necesite. La arquitectura ya le reserva sitio: en nvgmetal-caps.json sería una entrada aparte con estado emulated, desactivada por defecto y activada por app, y check_caps.py rechaza cualquier entrada de hardware ausente que no esté en off.
2. **Orden de sparse.** Recomiendo hacer F2 pronto, porque es barato y endurece vfd, y dejar F3 para cuando NVGMetal tenga su núcleo. Muchas apps comprueban sparse con `MTLGPUFamilyApple6`, así que el beneficio en juegos es limitado.

### Fuentes

- Capacidades medidas: `metal/caps/features-620.70.06.txt`, `caps-620.70.06-decoded.json`, `n8-icd-caps.json` (captura n8), [family-answers.md](https://github.com/TheFormidable/xnu-nvg/blob/stage145-metal-proprietary/metal/docs/spec/family-answers.md), [09-capacidades-medidas.md](https://github.com/TheFormidable/xnu-nvg/blob/stage145-metal-proprietary/metal/docs/09-capacidades-medidas.md).
- Código: `native/vfd.c` (`worker_sparse_map_locked`, `DISCOVERY_SPARSE_BIND_MAX`), `native/rm_root.h`, `shader/nvvm_graphics/air2nvvm/air2nvvm.cpp`, rama `stage145-metal-proprietary` (b814916).
- Apple: [creating sparse heaps and sparse textures](https://developer.apple.com/documentation/metal/creating-sparse-heaps-and-sparse-textures), [assigning memory to sparse textures](https://developer.apple.com/documentation/metal/assigning-memory-to-sparse-textures), [managing sparse texture memory](https://developer.apple.com/documentation/metal/managing-sparse-texture-memory), [MTLSparsePageSize](https://developer.apple.com/documentation/metal/mtlsparsepagesize), [MTLHeapDescriptor.sparsePageSize](https://developer.apple.com/documentation/metal/mtlheapdescriptor/sparsepagesize), [sparse tier 2](https://developer.apple.com/documentation/metal/mtltexturesparsetier/tier2), [texture access counters](https://developer.apple.com/documentation/metal/estimating-how-often-a-texture-region-is-accessed), [MTL4CommandQueue updateMappings](<https://developer.apple.com/documentation/metal/mtl4commandqueue/updatemappings(texture:heap:operations:)>).
- Mesa: [MR 19886](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/19886) (decodificación ASTC por cómputo, basada en Granite, MIT) y [MR 25467](https://gitlab.freedesktop.org/mesa/mesa/-/merge_requests/25467) (emulación ASTC LDR en ANV).
