# P9: API Metal de Asphalt 8+ y Angry Birds Reloaded

> **Histórico** (archivado el 24-dic-2026, antes en `metal/docs/juegos/datos/RESUMEN.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

Inventario hecho el 2026-12-04 en el Mac (x86_64, macOS 26.7, SDK de macOS 26.5), solo con CPU y lectura: no se abrió
ni se ejecutó ninguno de los dos juegos y no se tocó nada en /Applications. Aquí solo hay datos derivados (nombres de
API y de funciones, recuentos, motivos, sha256). Los binarios, los metallibs recortados y los módulos AIR se quedan
fuera del repo, en el archivo local del laboratorio anterior (ruta no disponible). Los scripts están en `metal/tools/juegos/` (python3, solo
biblioteca estándar) y la sección "Cómo se rehace" dice cómo volver a generarlo.

## Las dos .app

| | Asphalt 8+ (objetivo) | Angry Birds Reloaded (prueba rápida) |
|---|---|---|
| .app | `/Applications/Asphalt 8+.app` | `/Applications/AngryBirdsReloaded.app` |
| CFBundleIdentifier | com.gameloft.asphalt8arcade | com.rovio.abreloaded |
| versión (corta / build) | 3.0.0 / 6.0.124 | 4.2.25508 / 25508 |
| LSMinimumSystemVersion | 11.0 | 11.0 |
| SDK / Xcode | macosx26.5 / 2660 (17F113) | macosx26.2 / 2620 (17C52) |
| talla, ficheros | 3,59 GB, 17 533 | 880 MB, 286 |
| motor | Jet, el motor propio de Gameloft: rutas `.../game/libs/Jet/src/...` y macros `JET_*` en el ejecutable | Unity 6000.0.64f1 (Unity 6, Mono): UnityPlayer.dylib y la cabecera UnityFS de `data.unity3d` |
| Mach-O | 1: `Contents/MacOS/Asphalt8` (47,3 MB) | 11; solo `Contents/Frameworks/UnityPlayer.dylib` (60,4 MB) usa Metal |
| arquitecturas | x86_64 + arm64 | x86_64 + arm64 (todos) |
| cifrado | ninguno (no hay LC_ENCRYPTION_INFO, así que no hay cryptid) | ninguno en ninguno de los 11 |
| frameworks gráficos | Metal, QuartzCore, AppKit, GameController | Metal, QuartzCore, AppKit, GameController; GameKitWrapper.bundle enlaza en weak libswiftMetal/MetalKit/QuartzCore, pero no llama a Metal |

Detalle: `apps.json` (Info.plist, tallas por extensión y, por Mach-O y arquitectura, bibliotecas, minos/SDK y
cryptid), `ficheros_asphalt.tsv` y `ficheros_angry.tsv` (ruta y talla de cada fichero).

## API Metal del binario

Las clases salen de los símbolos indefinidos. Los selectores son los punteros de `__objc_selrefs` resueltos a
`__objc_methname`: los dos binarios usan LC_DYLD_INFO (direcciones ya reubicadas) y no chained fixups, aunque el
script sabe leer los dos. Coinciden uno a uno con `nm -u` y con `otool -v -s __DATA __objc_selrefs` en las dos
arquitecturas, y no quedó ningún puntero sin resolver. El mapa del SDK (`mapa_sdk.json`) se sacó de 208 cabeceras de
Metal, MetalKit, CAMetalLayer/CAMetalDisplayLink, MetalFX y MetalPerformanceShaders: 669 tipos y 2 895 selectores.
De esos selectores, 180 los declaran también frameworks que no son Metal (Foundation, AppKit, QuartzCore, SceneKit,
AVFoundation, ...); son los ambiguos y van aparte.

| | Asphalt8 | UnityPlayer.dylib |
|---|---|---|
| clases Metal importadas | 17 | 22 |
| funciones C | MTLCreateSystemDefaultDevice | MTLCreateSystemDefaultDevice, MTLCopyAllDevices |
| selectores referenciados (x86_64 / arm64) | 627 / 755 | 1020 / 1006 |
| selectores Metal no ambiguos (unión) | 109 (x86_64 109, arm64 107) | 256 (x86_64 256, arm64 255) |
| selectores ambiguos (x86_64) | 33 | 54 |
| solo en x86_64 | presentDrawable:, startCaptureWithDevice: | presentDrawable: |

94 selectores Metal son comunes a los dos juegos. Estos 15 los usa Asphalt y no Unity, así que la prueba con Angry
Birds no los cubre: `newRenderPipelineStateWithDescriptor:options:reflection:error:`, `vertexArguments`,
`fragmentArguments`, `bufferStructType`, `members`, `bufferDataSize` (reflexión de pipeline con tipos de struct),
`presentDrawable:afterMinimumDuration:`, `newCommandQueue`, `currentDrawable`, `renderPassDescriptor`,
`setLodMinClamp:`, `setLodMaxClamp:`, `setNormalizedCoordinates:`,
`textureCubeDescriptorWithPixelFormat:size:mipmapped:` y `startCaptureWithDevice:`. `currentDrawable` y
`renderPassDescriptor` solo los declara MTKView, pero Asphalt no enlaza MetalKit, así que tienen que ser de una clase
propia del juego.

**Asphalt (Jet)** usa una API de estilo GLES:
- presenta con CAMetalLayer (`nextDrawable`, `setDrawableSize:`, `setFramebufferOnly:`, `setPresentsWithTransaction:`)
  y `presentDrawable:` / `presentDrawable:afterMinimumDuration:`;
- compila MSL en marcha (`newLibraryWithSource:options:error:`, `newFunctionWithName:`);
- crea pipelines con reflexión y usa render, depth-stencil, samplers y blit;
- sube y lee texturas con `replaceRegion:...` y `getBytes:...`, y llama a `synchronizeResource:`;
- usa MTLCaptureManager.

No hay cómputo, heaps, argument buffers, dibujo indirecto ni teselado.

**Unity 6** usa además:
- cómputo, también indirecto;
- heaps, fences y `makeAliasable`;
- teselado (`drawPatches:...`, `setTessellationFactorBuffer:...`);
- texturas dispersas (`updateTextureMappings:...`, `sparseTileSizeInBytes`);
- rasterization rate maps y contadores (`sampleCountersInBuffer:...`, `resolveCounterRange:`);
- parallel render encoder;
- bibliotecas desde datos (`newLibraryWithData:error:`) y desde fuente, y function constants;
- texturas sobre IOSurface y metadatos EDR.

También guarda en `__objc_methname` otros 142 nombres de método Metal que no llama: son métodos de clases propias que
adoptan protocolos Metal.

Detalle: `docs/historico/diseno/api_metal.md` (por binario y por protocolo o clase, con el dueño probable), `api_metal_selectores.tsv`
(una fila por binario y selector) y `api_metal.json` (todo, por arquitectura).

## Shaders

**No hay ningún metallib dentro de las .app.** Las 67 apariciones de "MTLB" son falsas y se descartan por la misma
razón, offsets de sección imposibles: 66 están en el código de UnityPlayer.dylib y 1 en
`textures_macos/car_mclaren_m14a_occ_mk.tga`. Los dos juegos compilan MSL en marcha. Los metallibs salen de la caché
del compilador Metal del usuario, `$DARWIN_USER_CACHE_DIR/<bundle id>/com.apple.metal/32023/libraries.data`, escrita
cuando los juegos se ejecutaron antes en este Mac (Asphalt el 26 de noviembre, Angry Birds el 29). Esa caché no es el
juego completo: solo tiene los shaders que se compilaron en esas sesiones.

| | Asphalt 8+ | Angry Birds Reloaded |
|---|---|---|
| apariciones válidas / bibliotecas distintas | 596 / 324 | 46 / 46 |
| funciones | 324: 163 vertex `vs` y 161 fragment `fs` | 47: 20 vertex y 27 fragment (45 `xlatMtlMain`, más `clear_vs` y `clear_fs`) |
| lenguaje / destino | Metal 4.0, air64_v28-apple-macosx26.7.0 | igual |
| opciones | fast_math, denorms off, framebuffer_fetch | fast_math off en 45 de 46 |
| function constants | ninguna | `rp_output_remap_mask` en 27 funciones (26 fragment, 1 vertex) |

Todas las bibliotecas son de formato 2.9 (macOS 26.7) y llevan extensión de cabecera (HDYN, RLST, UUID). La talla de
la cabecera, en el offset 16, coincide con el final calculado en las 642 apariciones. Los ficheros están en
`p9-juegos/metallibs/<sha256>.metallib`, y el inventario (etiqueta, fichero, offset, talla, sha256 y funciones) en
`metallibs.json`.

Dónde está el MSL fuente:
- **Asphalt**: en claro, en `Contents/Resources/shaders/`. Son 239 XML, uno por técnica, con 288 pasadas; cada pasada
  tiene un bloque GLES2.0, uno DX11 y uno Metal (286 de cada; `invisible.xml` y `postfx_fxaa.xml` no tienen Metal).
  Los bloques Metal suman 10 710 líneas no vacías y solo traen el cuerpo de `vs()`/`fs()`. El ejecutable lo envuelve
  en su plantilla (`#include <metal_stdlib>`, `struct VertexOutput`,
  `vertex VertexOutput vs(VertexInput in [[stage_in]])`) y compila las permutaciones según los `#define`. 9 XML
  llevan `&&` sin escapar en atributos y se leen tras escaparlo. Detalle en `shaders_xml_asphalt.json`.
- **Unity**: dentro de `Contents/Resources/Data/data.unity3d`, un UnityFS de 436 MB con bloques LZ4HC (18 906
  bloques, 2,48 GB descomprimido). En el flujo descomprimido de los ficheros serializados se ven 72
  `xlatMtlMain\0#include <metal_stdlib>`: 36 en `resources.assets`, 35 en `Resources/unity_builtin_extra` y 1 en
  `sharedassets4.assets`. Aun así, el texto sigue comprimido con LZ4 dentro del blob de cada Shader y no lo extraje.
  UnityPlayer.dylib lleva además en claro el MSL de su shader de borrado (`clear_vs`/`clear_fs`). Detalle en
  `unityfs_angry.json`.
- `xcrun -f metal` existe (Metal Toolchain descargado), pero no hizo falta compilar MSL a mano porque había metallibs.

## Cobertura de air2nvvm

air2nvvm se compiló en el worktree con `shader/nvvm_graphics/air2nvvm/build_macos.sh` (LLVM 20.1.8 de MacPorts,
estático, `AIR2NVVM_BUILD PASS`), sobre la base 5d9286f. A cada función se le pasó
`air2nvvm <lib> --entry <f> --classify --link-auto --fc-default -o /dev/null`.

| juego | etapa | clase | funciones |
|---|---|---|---|
| asphalt | vertex | traducida | 163 |
| asphalt | fragment | traducida | 161 |
| angry | vertex | traducida | 20 |
| angry | fragment | traducida | 1 (`clear_fs`) |
| angry | fragment | metadata: "expected integer metadata" | 26 |

- **Asphalt: 324 de 324 se traducen.** Los intrínsecos que usan son muestreo 2D y cubo, conversiones f16↔f32, `dot`,
  `mix`, `fast_*`, `pow` y `rsqrt` en f16 y f32, y `discard_fragment` en una función. La tabla completa está en
  `docs/historico/diseno/cobertura.md`.
- **Angry Birds: 21 de 47.** Los 26 fragment `xlatMtlMain` restantes fallan todos por lo mismo: el índice de
  `air.render_target` no es un entero. Es la global `__metal_implicit_attr_int_expr_0`, que una función
  `air.static_init` (`_GLOBAL__sub_I_program_source`) rellena con `rp_output_remap_mask & 15`, donde
  `rp_output_remap_mask` es una function constant (uint, índice 1). Unity 6 escribe `[[color(rp_output_remap_mask &
  15)]]`. Para traducirlos, air2nvvm tiene que plegar ese inicializador con el valor de la constante (o con
  `--fc-default`) antes de leer la metadata de salida. Es el único motivo de rechazo.

Detalle: `docs/historico/diseno/cobertura.md`, `cobertura.tsv` y `cobertura.json`. La salida completa de cada ejecución está en
`p9-juegos/air2nvvm/`.

## Reflexión (segunda tanda)

`docs/historico/diseno/reflexion.md` y `reflexion.json` (script `metal/tools/juegos/reflexion_air.py`) recogen, función por función, la
metadata del AIR con la que se construye la reflexión de render: buffers con su struct_type_info, texturas, samplers,
atributos de vértice, salidas del fragment, framebuffer fetch y function constants. También comparan esa metadata con
los "arguments" de air2nvvm y prueban `--fc rp_output_remap_mask=0` y `=15` en los fragment de Unity.

## Lo que no se pudo leer o no se miró

- No hay `~/Library/Containers` ni `~/Library/Group Containers` de ninguno de los dos: no tienen sandbox. No hubo
  denegaciones de TCC.
- `~/Library/Caches/com.rovio.abreloaded` no existe y `~/Library/Caches/com.gameloft.asphalt8arcade` está vacío.
  `Application Support` de Asphalt tiene 5 `.bin` y el de Angry Birds el estado de CloudKit; no hay MTLB en ninguno, y
  el contenido no se copia porque son datos del jugador.
- El MSL de Unity dentro de cada blob de Shader no se extrajo: hace falta leer el objeto serializado sin árbol de
  tipos para encontrar las tallas LZ4. El de Asphalt no se compiló aparte porque necesita la plantilla del
  ejecutable.
- La cobertura es de `--classify` (CPU): no pasó por el compilador de NVIDIA ni por la GPU.
- Las cachés solo tienen lo que ya se compiló: el número real de funciones de los dos juegos es mayor.

## Cómo se rehace

```
python3 -I metal/tools/juegos/inventario_apps.py <datos> "asphalt=/Applications/Asphalt 8+.app" "angry=/Applications/AngryBirdsReloaded.app"
python3 -I metal/tools/juegos/sdk_metal_map.py <p9>/mapa_sdk.json
python3 -I metal/tools/juegos/macho_metal.py <p9>/mapa_sdk.json <p9>/api.json "asphalt:Asphalt8=.../Asphalt8" "angry:UnityPlayer.dylib=.../UnityPlayer.dylib" ...
python3 -I metal/tools/juegos/resumen_api.py <datos>/api_metal.json <datos>
python3 -I metal/tools/juegos/metallibs.py <p9> "asphalt-app=/Applications/Asphalt 8+.app" "asphalt-cache-metal=$(getconf DARWIN_USER_CACHE_DIR)com.gameloft.asphalt8arcade" ... "angry-cache-metal=$(getconf DARWIN_USER_CACHE_DIR)com.rovio.abreloaded" ...
python3 -I metal/tools/juegos/cobertura_air2nvvm.py <p9> build/air2nvvm <datos>
python3 -I metal/tools/juegos/shaders_xml_asphalt.py "/Applications/Asphalt 8+.app/Contents/Resources/shaders" <datos>/shaders_xml_asphalt.json
python3 -I metal/tools/juegos/unityfs.py /Applications/AngryBirdsReloaded.app/Contents/Resources/Data/data.unity3d <datos>/unityfs_angry.json --buscar
```

Aquí `<datos>` es `metal/docs/juegos/datos` y `<p9>` es el archivo local del laboratorio anterior (ruta no disponible). `metallibs.json`, `api.json`
y `mapa_sdk.json` se copian de `<p9>` a `<datos>` (`api.json` con el nombre `api_metal.json`).
