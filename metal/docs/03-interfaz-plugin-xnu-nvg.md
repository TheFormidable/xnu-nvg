# 03. Interfaz entre el plugin Metal y xnu-nvg (NGI)

> **Nota (22-dic-2026):** Documento de diseño de principios de diciembre: explica por qué está hecho así, pero sus frases sobre lo que falta o no se ha probado ya no valen. El estado actual está en el [README](../../README.md) y lo que falta en [PENDIENTES](../../docs/PENDIENTES.md).

**Parte de:** [00-INDICE.md](00-INDICE.md) · **Estado:** diseño · **Fecha:** 2026-12-03

## 1. Qué existe hoy [DF, código de stage145-metal-proprietary b055341 y de la referencia e48d686]

El plugin de la referencia hace `dlopen(NVMTL_ICD_LIB)` sobre `libnvg_vulkan.dylib` y usa:

- `vk_icdNegotiateLoaderICDInterfaceVersion` y `vk_icdGetInstanceProcAddr` (la interfaz ICD de Khronos, sin loader);
- `nvg_backend_identity_v1`, `nvg_backend_owner_v1`, `nvg_backend_error_v1` y `nvg_backend_rm_stats_v1` (procedencia y contadores);
- variables de entorno para todo lo demás (`NVG_LINK_INTERPOSE`, mapas del payload, caché del driver).

Todo lo que Vulkan no cubre (shaders NVVM, IOSurface en VRAM, salud de la GPU, telemetría RM, CUDA) no tiene interfaz: o no existe, o va por un interposer configurado con variables de entorno.

## 2. Objetivo de NGI

**NGI (NVG Graphics Interface)** es el único contrato entre la implementación Metal (NVGMetal: frontal + nvg-core) y xnu-nvg. Reglas:

1. **Dos planos.** Plano de comandos = Vulkan 1.4 del driver NVIDIA, sin loader, con una lista cerrada de extensiones requeridas y opcionales. Plano de control = funciones C `nvg_*` versionadas para lo que Vulkan no cubre.
2. **Sin escape genérico.** Ninguna función NGI pasa un ioctl, una escape RM o un puntero a estructuras internas de NVIDIA. Cada operación es tipada y revisada, igual que la regla actual de vfd ("typed, read-only backend callback; never generic escape").
3. **Sin fallback.** Si algo no se puede cargar o verificar, la función falla con un motivo legible; nunca elige otro driver ni simula éxito.
4. **ABI estable por versión.** Estructuras con `{uint32_t type; uint32_t size;}` al principio (como `sType` de Vulkan), `nvg_api_version` mayor/menor, y funciones nuevas solo por número de versión mayor o por `nvg_get_proc("nombre")`.
5. **Independiente de la versión del driver NVIDIA.** Lo que cambia con cada versión (offsets internos, hashes, interfaz GLV) vive en el adaptador `adapters/<versión>.json` dentro de xnu-nvg. NVGMetal no ve offsets ni símbolos de NVIDIA.

## 3. Biblioteca y carga

- Sigue siendo `libnvg_vulkan.dylib` (Mach-O), que ya carga el cierre ELF una sola vez por proceso y nunca reintenta **[DF]**. NGI se añade como exportaciones nuevas; las exportaciones ICD actuales se conservan para apps Vulkan nativas.
- La carga del cierre es **perezosa**: un proceso Metal que no crea dispositivo no carga nada.
- Los módulos opcionales (CUDA, vídeo) son cierres ELF adicionales que solo se cargan con `nvg_module_load` (§8).

## 4. Funciones del plano de control (v1)

```c
/* include/nvg_api.h (borrador) */
typedef int32_t nvg_result;               /* 0 = éxito; <0 = -errno de Linux o código NVG_E_* */

/* 4.1 arranque e identidad */
nvg_result nvg_runtime_open(const nvg_runtime_open_info *info, nvg_runtime **out);
nvg_result nvg_runtime_vk(nvg_runtime *rt, nvg_vk_entry *out);   /* GIPA del ICD NVIDIA; sin loader */
nvg_result nvg_runtime_identity(nvg_runtime *rt, nvg_identity *out); /* manifiesto, hashes ELF, RM, PCI, kernel */
nvg_result nvg_runtime_caps(nvg_runtime *rt, nvg_caps *out);     /* extensiones+features del ICD, módulos, ABI */

/* 4.2 shaders (ver §5) */
nvg_result nvg_shader_import(nvg_runtime *rt, VkDevice dev, const nvg_shader_blob *blob, nvg_shader **out);
nvg_result nvg_shader_stage_info(nvg_shader *s, VkPipelineShaderStageCreateInfo *out); /* para crear el pipeline */
void       nvg_shader_release(nvg_shader *s);

/* 4.3 memoria externa (ver [05] y [06]) */
nvg_result nvg_mem_export(VkDevice dev, VkDeviceMemory mem, nvg_mem_token *out);
nvg_result nvg_mem_import(VkDevice dev, const nvg_mem_token *tok, const VkMemoryAllocateInfo *ai, VkDeviceMemory *out);
nvg_result nvg_surface_import(VkDevice dev, const nvg_surface_import_info *info, nvg_surface_lease **out);
nvg_result nvg_surface_publish(nvg_surface_lease *l, VkSemaphore timeline, uint64_t value);
void       nvg_surface_release(nvg_surface_lease *l);

/* 4.4 salud, recuperación y telemetría (ver [07]) */
nvg_result nvg_health_query(nvg_runtime *rt, nvg_health *out);            /* power, xid_count, último Xid, canal */
nvg_result nvg_health_subscribe(nvg_runtime *rt, nvg_health_cb cb, void *ctx);
nvg_result nvg_telemetry_snapshot(nvg_runtime *rt, nvg_telemetry *out);   /* RM, relojes, potencia, VRAM, contadores */

/* 4.5 módulos opcionales (ver §8) */
nvg_result nvg_module_load(nvg_runtime *rt, const char *name, nvg_module **out); /* "cuda", "video" */
```

Detalles por grupo:

- **4.1 `nvg_runtime_caps`** devuelve la lista real de extensiones y features del ICD (consultada una vez), la versión del NVG Binding ABI que el runtime acepta, los módulos disponibles en disco y el estado del kernel (capacidades del contrato de [04](04-contrato-xnu-nvg-kernel.md)). Es la entrada de la tabla de capacidades de [01](01-contrato-metal.md) §4.
- **4.3 tokens de memoria:** `nvg_mem_token` envuelve el token vfd que hoy hace de "fd" Linux para `VK_KHR_external_memory_fd` **[DF: el ICD anuncia la extensión]**. NVGMetal nunca ve el handle RM.
- **4.4 salud:** sustituye a `nvg_backend_rm_stats_v1` y a la escape `NVRM_ESC_CHAN_NOTE` que hoy solo usa NVK.

## 5. Entrada de shaders AIR→NVVM en el driver

Es el punto más delicado y lo ejecuta el grupo A. NGI define una sola interfaz estable y deja que la implementación cambie por debajo.

`nvg_shader_blob` contiene:

| campo | origen |
|---|---|
| `identity` (32 B) | clave propia de shader: SHA-256 de AIR de la función + constantes + opciones de compilación + versión del Binding ABI |
| `stage`, `entry` | reflexión de AIR |
| `nvvm` | NVVM SOLID de air2nvvm |
| `contract` | interfaz del shader: bindings usados, E/S, push constants, `localSize`, uso de threadgroup, derivado **de la reflexión de AIR**, no del SPIR-V |
| `options` | fast-math y precisión según `MTLCompileOptions` |

Implementaciones por fases (NVGMetal no cambia entre ellas):

| fase | cómo llega el NVVM al compilador NVIDIA | dependencia que elimina | estado |
|---|---|---|---|
| **S0** | interposer actual: el ICD compila un SPIR-V, el hook sustituye el GLVC por el de air2nvvm cuando el FNV del SPIR-V está en el mapa | — | **[DF]** en 7 kernels de cómputo |
| **S1** | **SPIR-V portador**: xnu-nvg genera desde `contract` un SPIR-V mínimo con la misma interfaz (entry point, E/S, bindings) y un marcador con `identity`. El hook empareja por `identity`, no por FNV, y el traductor metal2vulkan deja de cargarse | metal2vulkan, FNV | **[H]**: hay que comprobar en CPU que el `dp`/`cgopts`/palabras de registro que el driver deriva del portador coinciden con los del SPIR-V completo |
| **S2** | **GLVC calculado**: xnu-nvg rellena `dp`, `cgopts`, `glvOptLevel`, `localSize` y las palabras de registro desde `contract` y el adaptador de versión, y llama a `GLVCompileNVVMIRToUCode` sin pasar por `GLVLowerToNVVMIR` | GLVLowerToNVVMIR, el GLVC del driver | **[P]** (grupo A) |
| **S3** | **import público**: el NVuc entra por `VK_KHR_pipeline_binary` o `VK_EXT_shader_object` (`VK_SHADER_CODE_TYPE_BINARY_EXT`), si el ICD acepta binarios con ese formato | el interposer | **[DF] en cómputo (pb4-pb6, 2026-12-04):** el ICD acepta por `VK_KHR_pipeline_binary` un blob `NVDANVVM` + NVuc + estado de 748 B sin cola GLVC ni módulo SPIR-V, ejecuta el NVuc que lleva y toma el tamaño de grupo del estado; pb6 corrió 4096/4096 un kernel compilado en CPU y empaquetado en la nube. Constructor en C: `native/inproc/nvg_s3_blob.c`. **[DF] formato cerrado (pb7-pb18):** blob = u32 tamaño + frame zstd de bloques raw con `NVDANVVM` + NVuc normalizado + estado de 748 B + 4096 bytes a cero (sin el relleno, 3 de 30 procesos fallaban al crear el pipeline); estado sin exportación (`nvg_s3_state_compute`/`_graphics`); gráficos = un binario por etapa (vértice ranura 0, fragmento 1, cómputo 5), dibujo 4096/4096 sin módulos. **Clave:** 16 bytes que solo el driver genera (una propia o cualquier bit cambiado da `VK_PIPELINE_COMPILE_REQUIRED`) + u32 de ranura exacta; vale cualquier clave del driver de la misma ranura, con cualquier contenido, en otro proceso (pb12, pb13), y varios binarios distintos pueden compartirla (pb13 w2+x6, pb18 m1+m2). **[P]** cómo obtener una clave del driver por ranura sin SPIR-V: ver la nota bajo la tabla |

**S1 es exclusivamente provisional** (decisión de Isaac): sirve para dejar de cargar metal2vulkan y de emparejar por FNV mientras S2 madura, y se retira cuando S2 cubra el corpus. La arquitectura definitiva (S2 o S3) no contiene SPIR-V en ningún punto, ni siquiera como portador.

**Clave de S3 (2026-12-04; Isaac eligió (a), "donante fijo por versión", a las 04:55Z).** El driver solo acepta claves que él generó, pero una sola clave por ranura de etapa sirve para todos los binarios. Opciones: (a) "donante": la primera vez por versión del driver, nvg-core crea un pipeline trivial fijo por etapa (vértice, fragmento, cómputo) con un SPIR-V mínimo embebido que no deriva de ningún shader Metal, exporta sus claves y las guarda junto a la clave global del driver; después todo pasa por AIR→NVVM→S3 sin SPIR-V. (b) quedarse en S2 (el hook) como camino definitivo. Decisión: (a). Es la única excepción a la regla de "sin SPIR-V": tres shaders triviales fijos (native/inproc/nvg_s3_donor_spv.h), una vez por versión del driver, que no derivan de ningún shader Metal y nunca se ejecutan; implementado en native/inproc/nvg_s3_keys.c (f90f9da). Sin verificar aún: que las claves sobrevivan a un reinicio y a otro proceso con el driver recién cargado (pb19). Ampliación (pb19-pb24; Isaac eligió a las 05:22Z "gemelo generado por interfaz"): la clave de cómputo se dona con el layout del pipeline de destino (nvg_s3_keys_donate_like), y la de vértice junto a un fragment "gemelo" que lee vivos exactamente los mismos componentes que el fragment real (pb23: uno más y se rechaza). El gemelo lo genera native/inproc/nvg_s3_twin.c solo desde la interfaz (air2nvvm la refleja como fragment_twin), es SPIR-V trivial que nunca se ejecuta y no contiene código de ningún shader Metal; se cachea por (layout, estado, interfaz del fragment). **Arquitectura de producción (Isaac, 2026-12-04 05:28Z, opción A):** air2nvvm extrae la interfaz viva del fragment; el gemelo se genera solo desde ella, sin traducir código Metal; las claves van a una caché persistente (native/inproc/nvg_s3_keycache.c) por interfaz (id canónico del gemelo, así que interfaces equivalentes comparten donación), layout (id calculado de los create infos, no del handle), GPU y versión del driver (vendor, device, driverVersion, pipelineCacheUUID y clave global); una clave cacheada que el driver rechace se dona de nuevo, y la comprobación del driver es la única. Pendiente de validar en GPU entre procesos y tras un reinicio (pb27). S2 sale de la ruta de producción. Se sigue investigando cómo prescindir del gemelo SPIR-V sin retrasar S3.

**Cadena de compilación de producción (2026-12-04, sin S2).** S2 sale de la ruta de producción (decisión de Isaac, 05:28Z): el hook queda solo como instrumento de investigación. Lo que reemplaza a S2 sin SPIR-V del shader, sin hook y sin GLVC del driver:

1. **GLVC del shader** (una vez por función AIR): `air2nvvm --glvc` escribe el contenedor GLVC v4 con la plantilla de etapa, los campos epi/glvlo, los registros de tipo y el `dp`/`cgopts` de la plantilla de dispositivo del modelo de ejecución. Es idéntico byte a byte a lo que escribían `air2glvc.py` + `dp_template.py apply` (`tools/check_glvc_writer.sh`: 120 GLVC, 0 diferencias).
2. **Claves de estado del pipeline** (por pipeline): `metal/core/nvg_glvc_state.c` las calcula del descriptor Metal (máscara de salida, optimizaciones de blend medidas, escrituras de depth/stencil, per-sample, salidas muertas desde las lecturas vivas del fragment, modo de vértice) y `nvg_glvc_with_state` las pone en la GLVC. Son idénticas al texto del driver en las 680 claves de pb32.
3. **NVuc** (por shader y estado): `native/inproc/nvg_s3_compile.c` llama en el propio proceso a `GLVDeserializeGLVC` y `GLVCompileNVVMIRToUCode` de las librerías originales 620.70.06. En la nube da el NVuc del arnés byte a byte, y para a3 da exactamente el NVuc que pb28 dibujó 4096/4096. En el Mac lo prueba pb33.
4. **Pipeline**: `nvg_s3_blob_build(_graphics)` + claves donadas y cacheadas (`nvg_s3_pipeline.c`).

Pendiente en esta cadena: liberar los objetos del compilador tras cada compilación (las llamadas `GLVDestroy*` se leerán del orden de llamadas del propio ICD bajo la traza del hook, no se adivinan), y las palabras de registro resueltas por layout para recursos que no sean los del layout fijo (hoy `layout_resolve.h` en el hook).

`nvg_shader_stage_info` devuelve lo que el pipeline necesita en cada fase (un `VkShaderModule` portador en S1/S2, un binario en S3). La caché persistente de nvg-core ([02](02-modelo-ejecucion.md) §7) guarda el resultado por `identity`.

## 6. Ubicación del compilador AIR→NVVM

- `libnvgsc.dylib` dentro de xnu-nvg (hoy `research/nvvm_graphics/`, que pasa a `sc/` cuando cubra el corpus de la escena). Contiene air2nvvm sobre LLVM 18 y la construcción del `contract`.
- Se carga perezosamente desde nvg-core: `nvg_sc_compile(air, función, opciones, binding_abi) → nvg_shader_blob`.
- Va en xnu-nvg y no en el plugin porque su salida depende de la versión del compilador NVIDIA (adaptador) y la consume el runtime.

## 7. Ubicación del código (recomendación para el grupo G)

| componente | repo | ruta propuesta |
|---|---|---|
| runtime (cargador ELF, shim, vfd) + NGI | xnu-nvg | `native/`, `include/nvg_api.h` |
| compilador AIR→NVVM | xnu-nvg | `sc/` (desde `research/nvvm_graphics/`) |
| NVGMetal (frontal + nvg-core) | xnu-nvg | `metal/frontal/`, `metal/core/` |
| especificaciones y tabla de capacidades | xnu-nvg | `metal/spec/`, `metal/caps/` |
| driver de referencia | driver de referencia | sin cambios: referencia y recuperación |

Un solo repo canónico encaja con la consolidación del grupo G y evita repetir la sincronización manual de `interpose/` entre ramas **[DF, informe §1.1]**. Licencia del código nuevo: Apache-2.0, como prefiere Isaac, sin que eso bloquee nada.

## 8. Módulos opcionales

| módulo | contenido | carga | lo usa |
|---|---|---|---|
| `cuda` | `libcuda.so.1` 620.70.06 y su cierre ELF; UVM mínimo | `nvg_module_load(rt,"cuda")` la primera vez que la app pida RT o DLSS, nunca al crear el dispositivo | acceleration structures, ray queries, NGX (grupo F) |
| `video` | extensiones `VK_KHR_video_*` del ICD o, si hace falta, librerías de vídeo NVIDIA | primera sesión de VideoToolbox | [06](06-video-audio.md) |

Reglas comunes (decisión de Isaac del 2026-12-03: **un único runtime ELF compartido** para gráficos, CUDA, NGX, DLSS y vídeo):
- Hay un solo cargador ELF, un solo shim de glibc, una sola tabla vfd y una sola conexión RMT por proceso. Un módulo añade módulos ELF al mismo espacio de enlace (`link_registry`), no abre un segundo runtime. NGX y DLSS no tienen cargador propio: el `dlss/elfhost.c` de la referencia no se reproduce en NVGMetal.
- Un módulo comparte el mismo cliente RM cuando es posible; la memoria se comparte con tokens (§4.3), no con un segundo asignador.
- Un fallo al cargar un módulo deja el dispositivo gráfico intacto y marca las capacidades que dependen de él como no ofrecidas, con motivo.
- La app que no pide RT ni DLSS nunca inicializa CUDA.

## 9. Pruebas del contrato NGI

- **CPU (Linux, librerías 620.70.06 sin GPU):** carga del cierre, `nvg_runtime_caps` sobre el ICD, S1/S2 de shaders (comparar NVuc con el del SPIR-V completo), estructuras y versiones. Es lo que ya hace `test_hook_cpu.c` para S0 **[DC]**.
- **GPU (ventana física agrupada):** import de memoria, IOSurface, salud y telemetría, siempre con comprobación de contadores NVRM, Xid y PID de WindowServer antes y después.
