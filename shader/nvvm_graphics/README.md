# AIR → NVVM gráfico (620.70.06)

> **Nota (24-dic-2026):** la refactorización movió ficheros. `air2nvvm.cpp` se troceó en `shader/nvvm_graphics/air2nvvm/src/`, las carpetas `s145`–`s148` se retiraron (lo vivo en `native/ngx/`, `native/inproc/cubin/`, `tools/cuinit/`) y las sondas Python de la raíz se borraron. Las rutas antiguas que siguen aquí son historia.

> `s145/` se retiró el 23-dic-2026 (está en el historial antes de `1296b7e3`); las órdenes `s145/...` de estas notas son registro, no se ejecutan.

> **Nota (22-dic-2026):** Cuadernos de investigación de principios de diciembre. El estado actual está en el [README](../../README.md) y lo que falta en [PENDIENTES](../../docs/PENDIENTES.md).

**Fuente canónica (grupo G, 2026-12-03):** la antigua rama claude/air2nvvm (ya borrada) (que sale de `stage145-metal-proprietary`)
es la única fuente de desarrollo de air2nvvm, `tools/`, el interposer (`interpose/`) y el runner
`s145/air2nvvm-run.sh`. Las ramas anteriores quedan congeladas como snapshots reproducibles:
las antiguas ramas claude/air-nvvm-graphics-research (71a4d42) y claude/air2nvvm-interpose (887693b). Ya no reciben
commits. El proxy de la nube no deja crear etiquetas, así que el snapshot es el par rama + commit. AIR → NVVM es el
único frontend AIR de la arquitectura definitiva. La ruta AIR → SPIR-V de MetalTest queda como ruta provisional y
oráculo.

Estado: análisis estático, arnés de compilación en CPU y prototipo AIR → NVVM, todo sin GPU. Rama aparte; no cambia el backend
Vulkan ni la ruta SPIR-V principal. Bibliotecas sin modificar, tomadas de
`vendor-local/620.70.06` del iMac (SHA-256 abajo). Nada aquí ejecuta comandos en la GPU.

## Resultado corto

1. `_nv002nvvm` existe en `libnvidia-glvkspirv.so.620.70.06` (0x7cb80). Es
   **`GLVCompileNVVMIRToUCode`**. La traza del foro es coherente con nuestra versión.
2. Los `_nvNNNnvvm` exportados son alias ofuscados de una tabla nombre→función que
   resuelve `__nvvm_p9Q27wN5qg(const char *name)` (tabla en 0x978f00, 28 entradas).
   glcore/eglcore hacen `dlopen(glvkspirv)` + `dlsym("__nvvm_p9Q27wN5qg")` y piden
   13 de ellas por nombre. Mapa completo en la tabla de abajo.
3. glvkspirv **no importa** gpucomp. Recibe del llamador (glcore) punteros a interfaces
   que glcore obtuvo de `gpucomp!nvGetCompilerInterface`.
4. gpucomp exporta solo `nvGetCompilerInterface(uint64 tag, const uint64 key[2], void **out)`.
   Interfaces confirmadas llamándolas en CPU (rc 0 con la clave correcta, rc 2 con otra):
   `NVVMCOMP`, `GLSPIRVC`, `LLVMAPIS`, `OCGASMCL`, `NGPUCNTL`, `LIBNVVMC`, `HOSTTILE`
   (+ `IFINALIZ`, `RTCORECP` no probadas). glcore pide `NVVMCOMP`, `GLSPIRVC`,
   `OCGASMCL`, `LLVMAPIS`, `NGPUCNTL`.
5. Hay **dos** frontends gráficos en este driver:
   - **Legado (glvkspirv)**: SPIR-V → LLVM **7.0.1** ("NVVM70") con pases `GLV*`
     → "Bitcode Serialization" → "Convert NVVM70 to NVVMSOLID" → "GLV Run NVVM SOLID
     Passes" → "GLV Convert NVVM IR To Ucode" (llamada indirecta a interfaz de gpucomp),
     o bien "Container Serialization" (NvvmContainer).
   - **SOLID (gpucomp)**: gpucomp contiene su propio parser SPIR-V ("Invalid SPIR-V
     magic number"), los mismos pases GLV y un LLVM moderno (≥21: `dead_on_return`,
     `captures(...)`, análisis DXIL). Enum `GLVSOLID_Disabled/Partial/Complete`,
     opciones `glvSOLIDVersion`, `glvSOLIDEnableRT`. En glvkspirv, cuando el campo de
     modo de la petición (`req+0x208`) vale 3, Lower/Finalize/Compile/CreateGLVCompiler
     **delegan por completo** en la interfaz `req+0x200` (p. ej. Lower → slot +0x10).
     Hipótesis a confirmar: modo 3 = SOLID completo vía `GLSPIRVC`.
6. "NVVM gráfico" = **LLVM IR** (bitcode), no PTX. NVVM70 es el dialecto LLVM‑7
   (como el IR público de libNVVM 7.0); "NVVM SOLID" es el IR del LLVM moderno de
   gpucomp, con metadatos `nvvmir.version` (2 o 4 operandos) y `NvvmContainer`
   versionado. Mensajes de gpucomp: "Error: can only compile Unified IR".
7. libNVVM público (`libnvidia-nvvm.so.4`, `libnvidia-nvvm70.so.4`): `nvvmVersion` 2.0,
   `nvvmIRVersion` 2.0 / debug 3.2. Solo CUDA; no exporta nada gráfico. **No** es la
   entrada gráfica. `libnvidia-ptxjitcompiler` es PTX→SASS de cómputo; tampoco.

## Mapa `_nvNNNnvvm` (glvkspirv 620.70.06)

| export | función | | export | función |
|---|---|---|---|---|
| `_nv000nvvm` | GLVCheckNVVMSupported (devuelve 0 siempre) | | `_nv009nvvm` | GLVDestroyLoweredOutput |
| `_nv001nvvm` | **GLVCompileNVVMBitcodeToUCode** | | `_nv010nvvm` | GLVDestroySerializedModule |
| `_nv002nvvm` | **GLVCompileNVVMIRToUCode** | | `_nv011nvvm` | GLVExportCurrentBitcode |
| `_nv003nvvm` | GLVCreateCompilerInstance | | `_nv012nvvm` | GLVGetUUID (`6e490429f86d5152c33183a2368dbb1d`) |
| `_nv004nvvm` | GLVCreateGLVCompilerInstance | | `_nv013nvvm` | **GLVLowerToNVVMIR** |
| `_nv005nvvm` | GLVDeserializeGLVC | | `_nv014nvvm` | GLVSerializeGLVC |
| `_nv006nvvm` | GLVDestroyCompilerInstance | | `_nv015nvvm` | GLVSerializeModule |
| `_nv007nvvm` | GLVDestroyExportedBitcode | | `_nv016nvvm` / `_nv017nvvm` | GLVStart/StopMultithreaded |
| `_nv008nvvm` | GLVDestroyGLVCompilerInstance | | (sin export) | FinalizeNVVMIR, CompileFinalNVVMIRToUCode, Destroy{BindingMaps,LLVMModule,Dispatcher}, CompilerTerminate, {Create,Destroy}MemoryPool, Get{,Compiler}Messages |

`_nv002nvvm(a, b, c)` = `FinalizeNVVMIR(a, b)`; si ok, `CompileFinalNVVMIRToUCode(a, b, c)`;
luego destruye dispatcher y, salvo `b+0x115`, el `LoweredOutput`.

## Frontera glvkspirv → gpucomp (lo que ya se sabe)

- Interfaces de gpucomp: tablas de punteros a funciones (sin RTTI). Tamaños: GLSPIRVC 13,
  LLVMAPIS 57, OCGASMCL 12, NGPUCNTL 17 (incluye LIBNVVMC 15), HOSTTILE 5. NVVMCOMP es
  un objeto C++ singleton (vtable de 18 slots) en `.data`.
- `GLVCompileNVVMBitcodeToUCode` acepta **bitcode** y glcore lo resuelve; junto con
  `GLVSerializeGLVC/DeserializeGLVC` y `__GL_SHADER_DISK_CACHE*` apunta a que la caché de
  shaders guarda IR (formato GLVC) y recompila desde bitcode. Es el punto de entrada
  más prometedor para entregar IR propio sin SPIR-V, **si** el formato GLVC/bitcode se
  identifica.
- Data layouts presentes en glvkspirv: además de `p1/p3/p4/p5` aparece `p7:32:32:32`
  (espacio de direcciones adicional, uso gráfico aún sin identificar).
- Builtins gráficos compartidos por glvkspirv y gpucomp: `nvvm_tex_*`, `nvvm_sparse_tex_*`,
  `nvvm_surface_{load,store}`, `nvvm_tex_query*`, `nvvm_tex_footprint*`. Metadatos:
  `nvvm.annotations`, `nvvm.annotations_transplanted`, `nvvm.reflection`, `nvvm.rt.annotations`,
  `nvvm.kernel`, `nvvm.load.constant`. Triples en gpucomp: `nvsass-nvidia-spirv`,
  `nvsass-nvidia-directx`, `nvsass-nvidia-{cuda,nvcl,rt,rtcore}`, `nvptx64-nvidia-*`.
- Opciones de compilación visibles en gpucomp: `pushDataHwOffset`, `computePushDataHwBank`,
  `convertPushDataToHandleMode`, `vpcEmbeddedSamplerTable`, `packedUBODescriptorFormat`,
  `supports64bBuffers`, `sharedCompilerConstants`… (layout de descriptores/push data
  lo decide el compilador con parámetros del driver, no el IR solo).

## Ronda 2 (2026-12-03): arnés CPU, contrato y primer AIR → NVVM

Detalle en [CONTRACT.md](CONTRACT.md) y 2508c38b:docs/historico/diseno/STELA-AUDIT.md.

- Arnés CPU (`harness/`): SPIR-V (solo oráculo) → NVVM SOLID → **ucode Blackwell sm_120**
  con las libs originales en Linux x86-64, sin GPU. 29/31 shaders del corpus (incluidos los 9
  de Stage 144) compilan; los 29 dan ucode idéntico al recompilar desde GLVC en otro proceso.
- **GLVC** = IR + contrato completo (YAML con `dp`/`glvlo`/`cgopts`/`epi`, registros con
  set/binding, bitcode). `GLVDeserializeGLVC` → `GLVCompileNVVMIRToUCode` es la entrada de IR
  propio sin SPIR-V. El ucode no depende de set/binding: el driver resuelve el layout.
- Módulos NVVM escritos a mano y bitcode modificado compilan; existe una forma directa del
  dialecto con intrínsecos (`read/write.attribute`, `write.render.target.comp`) sin registros.
- **air2nvvm v0** (`air2nvvm/`): pase LLVM→LLVM sin Mesa/NIR/SPIR-V. VS y FS AIR de prueba
  compilan a ucode con el compilador de NVIDIA.
- Capa de adaptadores (`adapters/`): manifiesto 620.70.06 con hashes, UUID, clave y offsets de
  slots; `check.py --probe` rechaza cualquier build que no coincida.
- No medido todavía: ejecución en GPU, `dp` reales del driver, modo SOLID real en la RTX 5050 y
  formato de los blobs de `VK_EXT_shader_object` / `VK_KHR_pipeline_binary` (captura pedida al
  hilo MetalTest/NVMTL).

## Ronda 3 (2026-12-03): air2nvvm v1 sobre AIR real

Arquitectura: Metal AIR → air2nvvm (LLVM→LLVM) → NVVM SOLID → GLVC → compilador propietario de
NVIDIA. Sin SPIR-V, NIR, Mesa, NVK ni NAK en la ruta; los shaders GLSL de este directorio solo
sirven para que NVIDIA nos muestre su dialecto (catálogos), nunca como camino de producción.

- **Corpus real**: MetalTest y los fixtures del PR #36 compilados con el Metal Toolchain de Apple
  (macOS 26.7.3, metalfe-32023.883): 217 módulos, **464 funciones de entrada**.
  `tools/classify_corpus.py` las pasa todas por air2nvvm + NVIDIA (CPU) y las clasifica:
  **330 compilan a ucode sm_120** (ejecución en GPU aún no verificada), 43 con metadatos
  pendientes, 32 recursos pendientes, 32 etapas no traducidas (visible/mesh/object/intersection),
  14 intrínsecos pendientes, 10 de legalización y 3 errores del compilador de NVIDIA. Las
  constantes de función sin valor se compilan a 0 para clasificar (`--fc-default`, anotado en la
  reflexión). Detalle por función en `results/620.70.06-sm120/air-corpus/`.
- **air2nvvm v1** (`air2nvvm/air2nvvm.cpp`): lee metallib, `.air` envuelto, bitcode o texto;
  `--entry`; kernels (ids por `read.sreg` + `nv.glv.adjust_*`, ABI de push de 48 B de NVMTL),
  buffers Metal por la tabla de direcciones (set S, binding 640, 31×u64) con loads/stores/atómicos
  **LLVM nativos** (LDC → LDG/STG/ATOMG/RED), memoria threadgroup como globales addrspace(3),
  barreras, SIMD-group y quad (`shfl`/`vote`, reducciones y scans sobre los lanes activos),
  texturas, samplers (de argumento y constexpr) e imágenes con los intrínsecos de NVIDIA
  (`tex.fetch/load/gather/query`, `surface.load/store`), derivadas, discard, interpolación
  perspective/flat/no_perspective/centroid, function constants (`--fc`), conversiones con
  saturación, pack/unpack (unorm/snorm 4x8 y 2x16, half2x16, rgb565), mad_sat, mad24/mul24,
  ldexp, fmedian3, loads/stores device_coherent, is_uniform y la mayoría de la matemática AIR.
  Framebuffer fetch `[[color(n)]]` como input attachment (set 3, binding 192+n, registro idéntico al
  de NVIDIA para `subpassInput`), render targets enteros (`write.render.target.comp.i32`),
  point_size, layer y viewport, amplification_id (índice de vista, banco 0 offset 4), constantes de
  función en inicializadores estáticos (plegadas, con `is_function_constant_defined`) y argumentos
  o salidas condicionados por una constante. El cuerpo LLVM del shader se conserva; solo se
  reescriben llamadas `air.*`, argumentos y espacios de direcciones. Lo no soportado se rechaza
  con categoría, nunca se adivina.
- **Registros GLVC de 264 bytes** (`tools/glvc_records.py`): generador escrito desde cero,
  **86/86 casos idénticos byte a byte** a los que emite NVIDIA (tabla de buffers UBO/SSBO,
  push constants, 30 tipos de textura, 33 de imagen, samplers, depth, threadgroup).
  `tools/air2glvc.py` empaqueta módulo + reflexión en un GLVC.
- **Dialecto medido** (`results/620.70.06-sm120/dialect/`): formas exactas de NVIDIA para
  subgroup/quad, texturas por dimensión, superficies, atómicos de imagen, consultas, barreras
  (`membar` 0 = dispositivo, 3 = grupo, 17 = memoria compartida), derivadas, front_facing,
  sample_id, point_coord, frag depth y coverage.
- Hallazgos: un global addrspace(4) sin registro hace abortar al compilador (los datos
  constantes inicializados se copian a privado, como hace NVIDIA); `TypeIdBindings` puede ir
  vacío; el primer byte de la tabla de registros es el terminador del YAML.
- Plantillas de etapa con `glvOptLevel NONE` y `dp` en cero: compilación válida pero no el
  contrato de producción. `air2glvc.py --opt 3` y la captura real del driver quedan para la
  siguiente ronda.

- **Integración con el backend propietario** (`interpose/`, también en la antigua rama
  claude/air2nvvm-interpose desde Stage 145): un gancho opcional del cargador in-process
  (`NVG_LINK_INTERPOSE`) envuelve solo la búsqueda de funciones GLV de libnvidia-glvkspirv.
  - Captura: por cada compilación guarda el GLVC del propio driver (el contrato real: dp, cgopts,
    glvOptLevel, registros), el SPIR-V y el NVuc.
  - Sustitución: compila los shaders del mapa desde el GLVC de air2nvvm (`GLVDeserializeGLVC`),
    con dp/cgopts/opt/localSize del GLVC real del mismo shader. El NVuc entra en el resultado del
    driver.
  - Probado en CPU con las bibliotecas reales: el ida y vuelta da ucode idéntico, y la sustitución
    de `core:integerOracle` compila.
  - `s145/air2nvvm-run.sh` hace la captura y las ejecuciones físicas en la RTX 5050 (pendiente de
    la ventana GPU del hilo MetalTest).

## Reproducir

```
sha256sum vendor-local/620.70.06/libnvidia-{glvkspirv,gpucomp}.so.620.70.06
python3 -I shader/nvvm_graphics/tools/dump_glv_table.py <glvkspirv> 978f00
python3 -I shader/nvvm_graphics/tools/dump_vtbl.py <gpucomp> GLSPIRVC=79e58a0
python3 -I shader/nvvm_graphics/tools/probe_cpu.py vendor-local/620.70.06   # Linux x86-64
shader/nvvm_graphics/shaders/build.sh   # glslang + spirv-val (XNU_NVG_MAIN=<main checkout> añade Stage 144)
sh shader/nvvm_graphics/harness/build.sh /tmp/probe_stages
python3 -I shader/nvvm_graphics/harness/run_corpus.py /tmp/probe_stages vendor-local/620.70.06 shader/nvvm_graphics/shaders /tmp/corpus
python3 -I shader/nvvm_graphics/adapters/check.py vendor-local/620.70.06 --probe
sh shader/nvvm_graphics/air2nvvm/build.sh /tmp/air2nvvm   # necesita llvm-18-dev
sh shader/nvvm_graphics/air2nvvm/run_e2e.sh /tmp/air2nvvm /tmp/probe_stages vendor-local/620.70.06 /tmp/e2e
python3 -I shader/nvvm_graphics/tools/glvc_records.py verify shader/nvvm_graphics/results/620.70.06-sm120/records/catalog.json
python3 -I shader/nvvm_graphics/tools/classify_corpus.py <air corpus out> /tmp/cls --air2nvvm /tmp/air2nvvm --probe /tmp/probe_stages --lib vendor-local/620.70.06
# corpus AIR: en un Mac con el Metal Toolchain, tools/compile_air_corpus.sh (fuentes MetalTest + PR #36 sin modificar)
```

SHA-256 analizados: glvkspirv `8515cefb…7406c`, gpucomp `c3ed1135…3e1d`, glcore
`94b6c619…0afc`, eglcore `1524a424…fda6`, nvvm `56d0c0eb…e1ed`, nvvm70 `64e62bd2…6acd`,
ptxjitcompiler `f8c1ea8b…ce44`.
