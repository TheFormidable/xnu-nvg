# NVGMetal, paquete 7: caché de pipelines

Todo pipeline de NVGMetal sigue la única ruta permitida: AIR → NVVM (air2nvvm) → compilador de NVIDIA (sin modificar)
→ S3. Este paquete guarda el resultado de cada **etapa** (el NVuc y la reflexión que el pipeline necesita) para que una
etapa ya compilada no se traduzca ni se compile otra vez. El pipeline en sí (claves S3 y `VkPipeline`) se sigue creando
en cada creación, desde el NVuc guardado (0,05–0,5 ms medidos en pb27), así que el driver sigue validando todo.

| pieza | qué |
|---|---|
| `metal/shader/nvg_shader_cache.{h,c}` | SHA-256, identidad, caché por app (un archivo por etapa) y archivos en memoria (MTLBinaryArchive) |
| `metal/shader/nvg_shader.c` | consulta archivos del pipeline → caché de la app → compila y guarda; `nvg_shader_function_info` (reflexión de un kernel, también en caché) |
| `metal/frontal/NVGMTLPipelineCache.{h,m}` | caché de la app al abrir el dispositivo, `NVGMTLBinaryArchive`, creación asíncrona, rechazos de código enlazado |
| `metal/shader/test_shader_cache.c`, `metal/core/test_pkg_pipeline_cache.sh` | prueba de host (ASan + UBSan, y TSan) |

## Caché de la app (siempre activa)

`<caché del usuario>/com.theformidable.nvgmetal/pipelines/<bundle id o nombre del proceso>/<identidad>/<clave>.nvgsc`.
En una app con sandbox el directorio de caché del usuario es el de su contenedor, así que la caché es por app de forma
natural. Al abrir el dispositivo se borran los directorios de otras identidades (solo nuestros `.nvgsc`/`.tmp`). Límite
de 1 GiB por app: pasado eso no se guarda más y se sigue compilando. Escritura a nombre temporal + `rename`, así que
varios procesos de la misma app comparten el directorio.

Esto es lo que acorta la carga de Asphalt 8+: el juego no usa MTLBinaryArchive, pero desde el segundo arranque cada
etapa sale de disco en lugar de pasar por air2nvvm y el compilador de NVIDIA.

## Identidad y clave

- **Identidad** (32 B): LC_UUID de la imagen de NVGMetal (air2nvvm, nvg_shader y las claves de estado van enlazados
  dentro), contenido de `Resources/templates`, `dp-templates` y `compute-layout` (ausente cuenta), vendor, device,
  `driverVersion` y `pipelineCacheUUID`. Cualquier cambio → nada coincide → se recompila.
- **Clave** (32 B, SHA-256): etapa, bytes del AIR, todas las opciones de air2nvvm de esa compilación (entry, local size,
  constantes, `--tg-len`, `--link`, máscara de salida, `--heap-index`, `--opt`) y las claves de estado del GLVC. Las rutas
  de las plantillas no entran (su contenido está en la identidad).
- Cada archivo lleva su clave, la identidad y un SHA-256 de todo; uno dañado o ajeno es un fallo de caché y se borra.

## MTLBinaryArchive

- `newBinaryArchiveWithDescriptor:`: archivo en memoria; con `url` lee un archivo de NVGMetal. Uno de otra identidad
  (otro build u otro driver) se abre vacío y lo dice en el log (como un archivo de otra GPU: todo falla y `add*` lo
  rellena); uno que no es nuestro o está dañado → `MTLBinaryArchiveErrorInvalidFile`.
- `addComputePipelineFunctionsWithDescriptor:`, `addRenderPipelineFunctionsWithDescriptor:`,
  `addMeshRenderPipelineFunctionsWithDescriptor:`: crean el pipeline como lo haría la app, con el archivo grabando
  cada etapa; así el archivo tiene exactamente lo que la creación va a buscar.
- `serializeToURL:` escribe `NVGMBA01 | identidad | entradas | SHA-256` de forma atómica.
- `binaryArchives` de los descriptores de cómputo y render: se buscan primero, luego la caché de la app.
  `MTLPipelineOptionFailOnBinaryArchiveMiss`: si una etapa no está en los archivos, la creación falla con el motivo.
  Las variantes que se crean más tarde (otro tamaño de grupo en un dispatch) usan solo la caché de la app.
- Rechazados con motivo: `addTileRenderPipelineFunctionsWithDescriptor:` (los archivos no admiten pipelines de tile),
  `addFunctionWithDescriptor:library:` (funciones binarias = punteros a función), `addLibraryWithDescriptor:` (stitched).

## Creación asíncrona

`newComputePipelineStateWithFunction:completionHandler:`, `...WithFunction:options:completionHandler:`,
`...WithDescriptor:options:completionHandler:`, los dos de render, tile y malla: el trabajo va a una cola serie de
NVGMetal (el compilador es uno por proceso, `NVGMTLCompileLock`) y el handler se entrega en una cola global, así que un
handler que espera otra creación no se bloquea a sí mismo. `newLibraryWithSource:options:completionHandler:` sigue en
una cola global (el compilador de Apple no usa el nuestro). `maximumConcurrentCompilationTaskCount` = 1, tal cual.

## Rechazos con motivo (no hay punteros a función ni librerías dinámicas)

- `linkedFunctions` (functions, binaryFunctions, privateFunctions, groups), `preloadedLibraries`,
  `supportAddingBinaryFunctions` en cómputo; sus equivalentes de vértice y fragmento en render.
- `MTLCompileOptions` con `libraryType = Dynamic` o `libraries`.
- `MTLFunctionOptionCompileToBinary`, `newIntersectionFunctionWithDescriptor:`, `newLibraryWithStitchedDescriptor:`.
- `newDynamicLibrary*` siguen en el paquete de argumentos.

## Qué falta medir

- Tiempo real de carga de Asphalt 8+ en frío y en caliente (sin medir).
- La prueba de host usa dobles de air2nvvm y del compilador para contar llamadas; que el NVuc del compilador real sea el
  mismo es lo que ya comprueba `check_shader.sh` (la caché solo guarda esa salida).
