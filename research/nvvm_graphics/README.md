# Grupo F: AIR → NVVM gráfico (investigación, 620.70.06)

Estado: análisis estático más sondas de CPU sin GPU. Rama aparte; no cambia el backend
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

## Lo que todavía NO se sabe (punto 4, pendiente)

Representación exacta de entradas/salidas de etapa, convención de llamada del entry point,
layout de la petición (`req`, >0x210 bytes), formato GLVC/NvvmContainer, formato del
ucode resultante y qué modo usa glcore para Blackwell. No se asume equivalencia con NVVM
público de CUDA.

## Siguiente paso propuesto

1. **Arnés CPU en Linux (sin GPU)**: glvkspirv y gpucomp cargan y responden en Linux
   x86‑64 sin dispositivo (`tools/probe_cpu.py`). Reconstruir la petición de
   `GLSPIRVC`/`LowerToNVVMIR` para compilar el corpus `shaders/` y volcar el IR que
   produce el propio NVIDIA (`GLVExportCurrentBitcode`), sin GPU ni RM. Esto responde
   el punto 4 con datos reales y no compite con el otro hilo por la RTX 5050.
2. **Traza en el iMac** (cuando el otro hilo cree pipelines): interponer en nuestro
   cargador el puntero que devuelve `__nvvm_p9Q27wN5qg` para registrar modo (`req+0x208`),
   interfaz usada y tamaños, sin parchear bibliotecas.
3. Solo con el IR real en mano: comparar con AIR y decidir si un AIR → NVVM70/SOLID es
   viable (puntos 6 a 9).

## Reproducir

```
sha256sum vendor-local/620.70.06/libnvidia-{glvkspirv,gpucomp}.so.620.70.06
python3 -I research/nvvm_graphics/tools/dump_glv_table.py <glvkspirv> 978f00
python3 -I research/nvvm_graphics/tools/dump_vtbl.py <gpucomp> GLSPIRVC=79e58a0
python3 -I research/nvvm_graphics/tools/probe_cpu.py vendor-local/620.70.06   # Linux x86-64
research/nvvm_graphics/shaders/build.sh   # glslang + spirv-val
```

SHA-256 analizados: glvkspirv `8515cefb…7406c`, gpucomp `c3ed1135…3e1d`, glcore
`94b6c619…0afc`, eglcore `1524a424…fda6`, nvvm `56d0c0eb…e1ed`, nvvm70 `64e62bd2…6acd`,
ptxjitcompiler `f8c1ea8b…ce44`.
