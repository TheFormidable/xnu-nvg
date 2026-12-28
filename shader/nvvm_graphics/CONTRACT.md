# Contrato gráfico NVVM SOLID (620.70.06, Blackwell sm_120): lo medido en CPU

> Registro de la investigación de principios de diciembre de 2026. No describe el estado actual.

Todo lo de este documento sale de ejecutar las bibliotecas 620.70.06 **sin modificar** en
Linux x86-64 sin GPU (arnés `harness/`), o de leer su código. Lo que no se pudo medir se
marca como hipótesis. Ninguna prueba toca GPU, RM, ICD ni WindowServer.

## 1. Qué IR existe y quién lo produce

| IR | Dónde | Versión LLVM | Uso para nosotros |
|---|---|---|---|
| NVVM SOLID gráfico | `libnvidia-gpucomp` (frontend propio SPIR-V + pases GLV + backend NVVMCOMP) | productor `LLVM23.0.0` | **Objetivo**. Triple `nvsass-nvidia-spirv`. |
| NVVM70 gráfico (legado) | `libnvidia-glvkspirv` | LLVM 7.0.1 | Solo comparación. `GLVCompileNVVMBitcodeToUCode` pertenece a este camino. |
| NVVM público de CUDA | `libnvidia-nvvm{,70}` (libNVVM 2.0) | — | No sirve: cómputo CUDA, triple `nvptx64`, sin E/S de etapa. |
| LLVM IR genérico | — | — | gpucomp lee bitcode escrito por LLVM 18 (probado), pero solo acepta el dialecto de abajo. |

Modo de la petición `req+0x208`: con valor 3, todas las funciones GLV de glvkspirv delegan en la
interfaz `GLSPIRVC` de gpucomp (SOLID completo). El YAML que el propio compilador serializa en
este modo dice `glvSOLIDVersion: GLVSOLID_Complete`. Qué modo usa glcore en la RTX 5050 está
pendiente de captura física (ver §9).

## 2. Puntos de entrada (glvkspirv → gpucomp `GLSPIRVC`, clave {1,1})

| GLV | slot GLSPIRVC | firma observada |
|---|---|---|
| CreateGLVCompilerInstance | 0 | `inst = f(req)` → `req+0x20` |
| LowerToNVVMIR | 2 | `rc = f(req, in, out)`; `in+0` SPIR-V, `+8` tamaño, `+0x70` nombre de entrada, `+0x78` ExecutionModel |
| CompileNVVMIRToUCode | 7 | `rc = f(req, creq, res)`; `creq+0` = out, `creq+8` = `out+0x20` (info de etapa), `creq+0x10` = SM×10 (1200) |
| SerializeModule | 11 | `bc = f(req, creq, &len)` → bitcode del módulo |
| **SerializeGLVC** | 9 | `f({req, tag, creq, alloc(ctx,n)}, {&blob, &len})` |
| **DeserializeGLVC** | 10 | `rc = f({blob, len}, GLSPIRVC, {req_out, creq_out})` (glvkspirv recibe la interfaz como 2º argumento) |

`req+0` es una tabla de callbacks de **0x80 bytes** (`alloc(ctx,n)`, `free(ctx,p)`, resto NULL);
el backend copia los 0x80 bytes, por eso una tabla de 2 entradas fallaba.

**La vía para entregar IR propio sin SPIR-V es `DeserializeGLVC` → `CompileNVVMIRToUCode`.**
Reconstruye `req` y `creq` completos desde el blob, crea su propio compilador y su propio
LLVMContext. Probado en un proceso nuevo, sin haber visto nunca SPIR-V.

## 3. Contenedor GLVC (v4) = contrato de compilación completo

```
u32 4 | u32 nTypeRecords | u32 nBindingRecords | u32 bitcodeLen | u32 mode(3) | u32 tag
YAML (terminado en NUL)
nTypeRecords   × 264 bytes   (una por global de !glvc.bindings, en el mismo orden)
nBindingRecords× 264 bytes   (siempre 2 en el corpus)
bitcode LLVM (bitcodeLen bytes, al final)
```

El YAML es texto legible con todo lo que el driver decide (ejemplo completo en
`results/620.70.06-sm120/glvc-yaml/`):

- `dp:` parámetros del driver: heaps de descriptores (`vpc*HeapBase`), `pushDataHwBank/Offset`,
  `convertPushDataToHandleMode`, `firstAvailableUBOBank`, `numAvailableUBOBanks`,
  `useDescriptorHeap`, `useEmbeddedSamplerTable`, `promoteSSBO*`, `glvSOLIDVersion`,
  `glvSOLIDEnableRT`, multiview, blend opt, `warpsPerSM`, mesh/task, `packedUBODescriptorFormat`…
- `glvlo:` resumen del lowering: `usesSubgroupInsts`, `usesFragmentDiscard`, `glvOptLevel`
  (en el arnés `NVVM_OPT_LEVEL_NONE`; el valor real lo pone el driver), `uniformBufferMask`…
- `cgopts:` codegen: `archVariant: NVVM_ARCH_BLACKWELL_12_0`, `maxRRegsAllowed`,
  `schedRegTarget`, desenrollado, `sMemPerCTA`, knobs OCG/NVVM/Finalizer, PGO.
- `epi:` etapa: `execModel`, `localSize*`, modos de teselación, `earlyFragmentTests`,
  `depthReplacing`, modos FP (denormales, redondeo), `usesDrawParams`, `usesInstanceIndex`…
- `valueBindings`, `TypeIdBindings`, `TypeIdBindingsTIDs`: índices a los registros de tipo.

Registros de tipo de 264 bytes: palabra 12 = **binding**, palabra 21 = **set** (medido variando
`set/binding` de un UBO: solo cambian esos bytes). El IR no lleva set/binding.

Cambiar `set/binding` **no cambia el ucode** (idéntico byte a byte): la traducción de
binding lógico a ranura de hardware la hace el driver con `dp` al crear el pipeline. El
compilador respeta el `VkPipelineLayout` que el driver le describe; no impone uno.

Bitcode: `!glvc.epi = !{ptr @entry}`, `!glvc.bindings = !{!{globals…}}`,
`!glvc.interfaces = !{!{globals…}}`. El número de globals debe coincidir con `nTypeRecords`
(si no, `DeserializeGLVC` devuelve 2). Con cero registros vale `!{!{}}` y listas YAML vacías.

## 4. Dialecto NVVM SOLID gráfico

Datalayout fijo:
`e-p:64:64:64-p1:64:64:64-p3:32:32:32-p4:32:32:32-p5:32:32:32-i1:8:8-i8:8:8-i16:16:16-i32:32:32-i64:64:64-f32:32:32-f64:64:64-v16:16:16-v32:32:32-v64:64:64-v128:128:128-n32-a:8:8`,
punteros opacos.

Espacios de direcciones: 0 genérico/privado tras cast, 1 interfaz de etapa y SSBO (globals de
E/S), 3 shared (workgroup), 4 constante (UBO, push constants, handles de textura/sampler),
5 sombra privada de variables de salida.

Hay dos formas válidas del mismo dialecto:

**a) Forma pre-lowering (la que emite NVIDIA desde SPIR-V).** Pseudo-operaciones `nv.glv.*`
que resuelven los pases "GLV Run Post-Lower Passes": `accesschain.*`, `load_<ty>_p<as>_i`,
`store_p<as>_<ty>_i`, `atomic_p1_i`, `matrixtimesvector_*`, `dot_*`, `normalize_*`,
`globalvaraddrspacecast*`, `adjust_workgroup_{id,size}`, `adjust_local_id`,
`work.group.offset`, `kill`, `rt.trace.*`, `nv_rq_*` (ray query). Necesita registros de tipo
en el GLVC por cada global.

**b) Forma directa con intrínsecos (probada con módulo escrito a mano).** Sin globals de
interfaz ni pseudo-ops, cero registros de tipo:

| Concepto | Intrínseco / metadato |
|---|---|
| Entrada de etapa, location N | `llvm.nvvm.read.attribute.<ty>(i32 0, i32 19+N, i32 0, undef, undef)` |
| Salida de etapa, location N | `llvm.nvvm.write.attribute.<ty>(i32 0, i32 19+N, i32 0, undef, undef, val)` |
| Position (VS out / FS FragCoord) | kind 0, slot 0 |
| VertexIndex | kind 2, slot 1 |
| Render target N, componente c | `llvm.nvvm.write.render.target.comp.f32(i32 N, i8 c, float)` |
| Interpolación de entradas FS | `!nvvm.annotations = !{ptr @f, !"attribute_properties", !{!{i32 slot, i32 comps, i32 modo…}}}` |
| Textura | `llvm.nvvm.tex.fetch.v4f32(i32 67, i64 handle, i64 0, float u, float v, …)` |
| discard | `llvm.nvvm.discard.fragment` / `llvm.nvvm.exit` |
| Registros especiales | `llvm.nvvm.read.sreg.*` |
| Constantes | `llvm.nvvm.load.constant.i32` |
| Mesh | `llvm.nvvm.write.mesh.index` |
| RT | `nv.rt.read.launch.{idx,dim}.{x,y,z}` |

Resultado medido: un FS directo que lee location 0 y escribe RT0 compila a IPA + MUFU.RCP +
FMUL + EXIT, el mismo patrón que el FS equivalente que viene de SPIR-V. **Esta forma (b) es
el objetivo natural de AIR → NVVM**: no hay que imitar la estructura de SPIR-V.

### 4c. Recursos y formas medidas en la ronda 3 (las que usa air2nvvm v1)

Todas medidas compilando con NVIDIA en CPU; catálogo completo de llamadas en
`results/620.70.06-sm120/dialect/*.calls.txt`.

| Concepto | Forma |
|---|---|
| Tabla de buffers Metal | global `addrspace(4) {[31 x i64]}` con registros UBO (o SSBO) set S binding 640; `load i64` nativo (GEP normal o constante) → `LDC`, offset = 8·n |
| Buffer Metal (device/constant) | `inttoptr i64 → ptr addrspace(1)`; load/store/`atomicrmw`/`cmpxchg` nativos → LDG/STG/ATOMG/RED |
| Push constants (grid del kernel) | global `addrspace(4) {[12 x i32]}` con registros de push; `load i32` nativo |
| Threadgroup | global `addrspace(3)`; load/store/atomicrmw nativos → LDS/STS/ATOMS; registros opcionales |
| Datos constantes inicializados | **no** como global addrspace(4) (el compilador aborta sin registro); copia privada `alloca` + `store` del inicializador, como hace NVIDIA |
| Ids de kernel | `read.sreg.i32` 38–40 tid, 41–43 ntid, 44–46 ctaid, 47–49 nctaid, 12 laneid; `nv.glv.adjust_local_id/_workgroup_id/_workgroup_size` |
| Barreras | `llvm.nvvm.barrier0` + `llvm.nvvm.membar(i32 m)`: m = 17 memoria compartida, 3 grupo, 0 dispositivo |
| SIMD-group | `llvm.nvvm.shfl.{idx,bfly,up,down}.i32p(v, lane, c)` (c = 31; quad 0x1c1f; up 0); `llvm.nvvm.vote(i32 0 all / 1 any / 3 ballot, i1)` |
| Handle de textura / sampler / imagen | `load i32` de un global `addrspace(4) i32` con registro (tipo w34); muestreo: `zext(tex | sampler)` |
| Modo de textura (arg 0) | dimensión d: 1D 0, 1DArray 1, buffer 2, 2D 3, 2DArray 4, 3D 5, Cube 7, CubeArray 8; `tex.fetch` 64+d (+16 bias, +32 lod); `tex.load` 32+d (MS 256+d, buffer d); `tex.gather` 64+d; `tex.query.composite(0, h, lod)` tamaño; `tex.query(48+d)` niveles, `(64+d)` muestras |
| Superficies | `surface.load.v4{f32,i32}(i64 0x540+d, …)`, `surface.store.v4…(i64 0xd40+d, …)`; atómicos `surface.atomic.rmw/cas` con el formato codificado en el modo |
| Fragmento | front_facing `read.attribute.i32(2,17)`, sample_id `read.sreg(2)`, point_coord `read.attribute.v2f32(4,7)`, `write.frag.depth`, `write.coverage`, `dfdx/dfdy.{fine,coarse}.f32` |
| Interpolación | `attribute_properties` {slot, clave, valor…}: clave 1 modo (1 flat, 3 noperspective), clave 2 ubicación (2 centroid, 3 sample), clave 4 = 1 usado; centroid se lee con kind 4 |

Registros GLVC (`tools/glvc_records.py`, 86/86 idénticos a NVIDIA): palabra 1 = tipo compuesto
(1 struct, 2 array), palabra 2 = clase | 0x100000 variable | 0x400000 usado | 0x2000000 solo
lectura, palabra 34 = id de tipo (escalares: bool 1, i8 5, u8 9, i16 0xd, u16 0x11, i32 0x15,
u32 0x19, i64 0x1d, u64 0x21, f16 0x25, f32 0x29, f64 0x2d, +N−1 por vector; texturas
0xad/0xb8/0xc3 + d' float/int/uint; imágenes 0x8c/0x97/0xa2 + d'; depth 0x6e…; sampler 0x8b,
con d' en el orden 1D, 2D, 3D, Cube, Rect, 2DMS, Buffer, 1DArray, 2DArray, CubeArray,
2DMSArray). `!glvc.bindings` tiene una entrada por registro y `valueBindings` los índices no nulos.

## 5. Ucode: contenedor NVuc

`res+0` (y `res+0x38[0]`) apunta a un blob `NVuc` v1: cabecera de 0x20 bytes, tabla de
secciones de 32 bytes `{kind, size, ptr, aux0, aux1}` y datos. `kind 1` es el código máquina
(instrucciones de 128 bits de Blackwell; p. ej. `MOV` inmediato `0x7802`, `EXIT 0x794d`,
`BRA 0x7947`, relleno `NOP 0x7918`). Otros kinds (3, 53, 69, 21, 44, 45, 33, 57) son cabeceras,
tablas y nombres (`main_4`). Los `ptr` son direcciones absolutas del proceso;
`tools/nvuc.py norm` los pasa a offsets para comparar entre procesos. glcore conoce la cadena
`NVuc`. Desensamblado semántico completo: pendiente (no hay `nvdisasm` para sm_120 aquí).

## 6. Reproducibilidad (corpus de 31 shaders, `results/620.70.06-sm120/results.json`)

- 29/31 compilan a NVuc: VS, FS, CS, TCS, TES, GS, mesh, task, subgroup, atómicas, shared,
  derivadas, FP16, discard, control divergente, UBO, push constants, texturas, ray query y los
  9 shaders de Stage 144.
- **29/29** dan ucode idéntico (hash normalizado) al recompilar desde el GLVC en un proceso nuevo.
- Fallan: `raygen.rgen` (segfault en compile: necesita configuración RT, `glvSOLIDEnableRT`) y
  `ssbo_texel.frag` (segfault en lower: descriptor indexing / arrays sin tamaño; falta algún
  campo de `in`). Ambos se investigan en la siguiente ronda.
- Bitcode modificado (constantes cambiadas) recompila y el ucode cambia exactamente en los
  inmediatos esperados. Bitcode escrito con LLVM 18 se acepta.

## 7. Lo que el compilador no decide y debe venir del driver/ICD

Layout de descriptores y push constants (`dp`), bancos de UBO, base de heaps, multiview,
blend opt, nivel de optimización, registros máximos. El arnés deja todo en 0: el ucode del
arnés es válido para estudiar el contrato, **no** para ejecutarse. El ucode ejecutable tiene
que salir con los `dp` que pone el driver propietario para ese `VkPipelineLayout`.

## 8. Integración con el ICD propietario (propuesta, sin hooks)

glcore expone `VK_EXT_shader_object` (`vkCreateShadersEXT` con
`VK_SHADER_CODE_TYPE_BINARY_EXT`, `vkGetShaderBinaryDataEXT`) y `VK_KHR_pipeline_binary`
(`vkCreatePipelineBinariesKHR`, `vkGetPipelineBinaryDataKHR`), además de `VkPipelineCache`.
Si esos blobs contienen GLVC (IR + contrato) o NVuc más metadatos, el camino de producción es:
AIR → NVVM (forma b) → GLVC con los `dp` del driver → binario de shader/pipeline aceptado por
la API pública del mismo VkDevice. Todo el resto (descriptores, memoria, sincronización,
presentación) sigue en manos del driver NVIDIA. Pendiente de la captura física de §9.

## 9. Captura física pedida (vía coordinador, dentro de la batería del hilo MetalTest/NVMTL)

Para 2 o 3 shaders ya creados con SPIR-V: `vkGetShaderBinaryDataEXT`,
`vkGetPipelineBinaryDataKHR`, `vkGetPipelineCacheData`, `shaderBinaryUUID`,
`pipelineBinaryUUID` y UUIDs de `VkPhysicalDeviceProperties`. Solo lecturas de API.
Con eso: modo SOLID real de Blackwell (YAML), `dp` reales, y si el blob es reinyectable.

## 10. Diferencias por versión (para la capa de adaptadores)

Dependen de la versión y deben vivir en adaptadores, nunca asumirse: clave de `GLSPIRVC`
({1,1}), orden de slots, offsets de `req/in/out/creq/res`, versión GLVC (4), versión NVuc (1),
claves YAML, `archVariant`, UUID GLV `6e490429f86d5152c33183a2368dbb1d`, hashes de las libs.
Ver `adapters/620.70.06.json`.

## 11. Contrato real capturado en la RTX 5050 (n2, 2026-12-03, interposer en modo captura)

Lo que el ICD propietario pasa al compilador para cada shader de MetalTest (14 compiles, `NNN-*.icd.glvc` y
`state.txt`). Son valores leídos, no elegidos: el interposer los copia al GLVC de air2nvvm (`dp`, `cgopts`,
`glvOptLevel`, `localSize`) y `tools/glvc_splice.py` hace lo mismo en CPU.

- Petición: modo 1 en req+0x208 y +0x20c, cabecera GLVC modo 1, `glvSOLIDVersion: GLVSOLID_Partial`,
  `glvOptLevel: NVVM_OPT_LEVEL_2`, `reconvergenceEnabled: true`, `glvSOLIDEnableRT: true`.
- `dp`: bases de heap `vpcTextureDescriptorHeapBase 0x8`, `vpcSamplerDescriptorHeapBase 0x345`,
  `vpcBindlessImageHeapBase 0x1AA`, sus pares `compute*` (0x2D, 0x2F, 0x2E), `bindlessImageDescriptorSize 0x50`,
  `computeVpcConstGraphicsVpcPointer 0x33`, MSAA (`vpcImageMsAAMethodBase 0x10B`, 2X 0x10C, 4X 0x10E, 8X 0x122),
  `vpcPixldOffset 0x32D`, `vpcPixldSampleInfo 0x32E`, `vpcVkBuiltins0 1` / `computeVpcVkBuiltins0 0x35`,
  `warpsPerSM 0x30`, `firstAvailableUBOBank 2`, `numAvailableUBOBanks 8`, `descriptorPromotionFlags 243`,
  `firstVPCBindingIndex 56`, `maxVPCBindingCount 64`, `emulateTextureBuffersUse2D`/`hopperTextureHeader`/
  `enableTxqToLdgOptimization` true, `shaderCallScope Max`, `acqBulkMode BEFORE_APP_ACCESSES`,
  `uniformBufferMask` bit 48.
- `cgopts`: `OptimizerConstBank 1`, `localWindowStartAddress 0xFA0101000000`, `oglFastMathFlags 7`,
  `WorkGroupOffsetConstantOffset 0x10`, `sMemPerCTA = sMemPerSM = 0xC000`, 24 `ctaRegTargets`
  (255×4, 168, 168, 128, 128, 96, 96, 80, 80, 72, 72, 64, 64, 56, 56, 48, 48, 40×4), umbral de reconvergencia 0x14,
  `enableScalarizer`/`enableConstantTracking`/`enableMatMulReassociation` true.

### 11a. Modo de compilación de un GLVC sustituido

El modo 1 del driver aplicado a una petición nueva (`GLVDeserializeGLVC`) falla dentro de glvkspirv: en la GPU
(n2/n3) y en CPU, también con los GLVC del propio driver. Un GLVC de air2nvvm (SOLID complete) se compila en
modo 3 con los `dp`/`cgopts`/nivel de optimización reales; el interposer lo hace así por defecto.

### 11b. Nivel de optimización 2 al recargar un GLVC

Con `glvOptLevel` 1-3, las pseudo-operaciones `nv.glv.accesschain.*` de un GLVC recargado pierden su destino y
todo lo que depende de ellas se borra (los GLSL de NVIDIA, `ssbo2`/`ubo64`, quedan en 16 instrucciones: EXIT, BRA
y NOPs; a NONE dan 32/64). Un GEP normal sobre la global enlazada a los registros compila igual a NONE y
sobrevive al optimizador. air2nvvm direcciona así push constants, tabla y storage buffers (`gep3`) y carga los
descriptores de 4 bytes/8 bytes con `nv.glv.load_<i|i64>_p4_i`. Resultado: el e2e de CPU compila 10/10 a NONE y
a nivel 2, y `integerOracle` a nivel 2 da 136 instrucciones como el driver.

### 11c. Layout de recursos de la ruta MetalTest (la que el ICD compila hoy)

El pipeline layout lo construye MetalTest a partir del SPIR-V de su traductor provisional, que decide por shader:
un `[[buffer(n)]]` direccionable directamente es un storage buffer `{ uint v[]; }` en set 0 binding n (con
`NonWritable` si es de solo lectura); si el kernel necesita punteros de dispositivo usa la tabla de direcciones
u64 en set 0 binding 640 como uniform block. Texturas de escritura en 480+n, samplers en 160+n, y en algunos
shaders un heap bindless en set 2 (bindings 0 y 1). Push constants: `metal2vulkan_dispatch_region`, 12 u32 con
el mismo significado que en NVMTL (palabra 3-5 thread_base). El tamaño de workgroup llega por spec constants
(SpecId 0-2, más SpecId 3 para linealizar) y el driver lo resuelve antes de serializar: se copia `localSize`.

air2nvvm emite cualquiera de las dos formas de buffer (`--ssbo n,..` / `--buffers ssbo|table`); los registros
del storage buffer son idénticos byte a byte a los de NVIDIA para `layout(std430) [readonly] buffer { uint v[]; }`.
`tools/spv_layout.py` lee el layout del SPIR-V capturado y `tools/build_payload.py` rechaza todo GLVC cuyo
binding no exista en él con el mismo tipo. Pendiente: heap bindless de set 2 y storage buffers en vertex shaders
(las cargas nativas desde un SSBO en un vertex shader hacen fallar el backend de NVIDIA en CPU; con la tabla no).

### 11d. Ventana n4 (b79f34b): Xid 13 con storage buffers, y lo que lo explica

- La sustitución compiló (modo 3, sin SIGSEGV), pero el `integerOracle` de air2nvvm provocó Xid 13 y
  `VK_ERROR_DEVICE_LOST` en el primer dispatch. El NVuc del Mac es idéntico (normalizado) al de la CPU.
- Diferencia con el NVuc del driver: el nuestro trae la sección 59 y nombres `nvmtl.buf.0/1` en la sección 33,
  que son reubicaciones de variables globales. Un load/store nativo a través de un puntero dentro de un storage
  buffer hace que el compilador trate el bloque como una global en memoria, no como un descriptor. El ICD nunca
  parchea esas reubicaciones, así que la dirección queda inválida.
- La forma tipada de NVIDIA (`accesschain` + `nv.glv.load/store`, ahora `lowerSsboAccess`) no reubica, pero en
  modo 3 fuera de la petición del ICD tampoco genera LDG/STG. Lo mismo pasa con el GLSL `ssbo2` de NVIDIA, por la
  ruta directa y por la recarga, a cualquier nivel de optimización. Conclusión: en modo 3 el compilador no
  resuelve storage buffers sin el estado de layout que el ICD solo pasa en modo 1.
- La tabla de direcciones u64 (UBO 640) más `inttoptr` produce LDG/STG/RED sin reubicaciones (atomicOracle). Pero
  solo existe en el pipeline layout de los shaders cuyo SPIR-V la declara.
- `tools/build_payload.py` ahora rechaza todo NVuc cuyas secciones no coincidan con las del NVuc del driver.

### 11e. Palabras resueltas de los registros: lo que faltaba en modo 3

El lowering del ICD escribe en cada registro de tipo dónde puso el pipeline layout ese recurso: palabras 3, 26-29
y 38-44 (clase de descriptor, banco de constantes o ubicación en el heap; por miembro de push, su ubicación). Por
ejemplo, en el SSBO de integerOracle w38=3, w39=0x100, w41=0x250, w29=w42=0xd0/0xe0 (binding 0/1); en la imagen
480 w38=2, w29=w42=0x480; en la tabla 640 (UBO dinámico) w3=0x400 y w38=2, w41=0x280. Sin esas palabras, el
compilador no ubica storage buffers ni miembros de push: no hay LDG/STG, o todo lo que cuelga de un accesschain
se borra a nivel 2. Eso explicaba el colapso de §11b, que no era culpa del nivel de optimización.

Copiándolas del GLVC del driver del mismo shader (`glvc_splice.py records`; el interposer hace lo mismo y rechaza
el recurso que el driver no tenga), con las formas de NVIDIA (`accesschain` + `nv.glv.load/store`), a nivel 2:
integerOracle da 136/136 instrucciones con la misma mezcla LDG/STG que el driver, atomicOracle 32/32 y
specialize 24/24, y todas las secciones del NVuc son las del driver. Con GEP sobre push o tabla, el compilador
emite LDG desde memoria en vez de leer el banco de constantes, así que las cargas de descriptores van siempre por
`accesschain`.

### 11f. Memoria threadgroup (ventana n5: groupOracle devolvía 0)

En n5 (80213ab) integerOracle, atomicOracle y specialize sustituidos dieron 12/12 en la RTX 5050; con los siete
kernels, 11/12: `threadgroup_memory_barriers` leyó 0 donde esperaba 2016. Los loads/stores nativos sobre la global
`addrspace(3)` compilan, pero el compilador coloca la variable en el offset compartido 0x100 (`UMOV UR4, 0x100`
como base de todos los STS/LDS), fuera del bloque que dimensiona el ICD. El driver usa la forma tipada:

    accesschain._p3_i._p3._a<N>_i.2_i(@g, [N x i32] undef, 0, i)  +  load_i_p3_i / store_p3_i_i (0, INT_MAX, 0, 0, undef)

(la forma que la librería de 620.70.06 acepta: con el operando de tipo, como push/SSBO; la variante sin él que se
ve en el bitcode del ICD pierde el índice al recargarse). air2nvvm reescribe ahora cada global threadgroup a
`[N x i32]` y lleva todo acceso por esa forma (la misma bajada por palabras de 32 bits que los SSBO:
`lowerWordAccess`; las escrituras de 8/16 bits y los atómicos sobre threadgroup se rechazan, todavía no hay forma
tipada para ellos). Los registros también necesitan las palabras que resuelve el ICD: w31 del array y w26 del
elemento (4 y 4 en groupOracle). Sin ellas los accesos se borran; sin el operando de tipo, el índice desaparece y
todo va a la dirección 0. `glvc_splice.py records` y el interposer copian esas dos palabras del n-ésimo array
threadgroup del driver (mismo tamaño, elementos escalares de 4 bytes) y rechazan si el driver no las trae
resueltas. Resultado en CPU, desde la captura n5: groupOracle compila a `STS [R2.X4]`, `LDS [R2.X4]`,
`LDS [R3.X4]`, `STS [R2.X4]`, `LDS [0]`, la misma secuencia de memoria que el NVuc del driver (40 instrucciones
frente a 48; la diferencia está en el bucle), con las mismas secciones. Los otros seis kernels no cambian ni un
byte de código.

simdOracle y textureWrite se sustituyeron dos veces en n5 porque MetalTest crea dos pipelines con el mismo SPIR-V
(004/005 y 006/008 tienen el mismo FNV-1a): es el mismo kernel, no otro con el mismo nombre.

### 11g. SASS con nvdisasm (aprobado por Isaac solo en la nube, 2026-12-03)

`tools/sass.py` desensambla la sección de código del NVuc con `nvdisasm -b SM120` (CUDA 13.5, rueda PyPI; no se
redistribuye) y compara instrucción por instrucción con el NVuc del driver del mismo SPIR-V
(`results/sass-n5/*.txt`, payload ronda 5 contra la captura n5). Lo que mostró y se corrigió:

- **atomicOracle**: nuestros `atomicrmw` iban con el ámbito por defecto de LLVM (sistema): `REDG.E.ADD.STRONG.SYS`.
  El driver usa `.STRONG.GPU`. El ámbito de Metal (penúltimo argumento de `air.atomic.*`, 2 = device) pasa ahora a
  `syncscope("device")`, que compila a `.STRONG.GPU` (`"block"` daría `.STRONG.SM`). Queda una diferencia
  menor: nuestra dirección es de 64 bits (`[R2.64+UR4]`, `MATCH.ALL.U64`) y la del driver de 32.
- **simdOracle**: `simd_sum` era un bucle con un `SHFL` por carril activo. NVIDIA, con el warp completo, usa
  `REDUX`: `llvm.nvvm.redux(op, x)`. Los códigos se comprobaron con nvdisasm: 0 SUM, 1 SUM.S32, 2 MIN,
  3 MIN.S32, 4 MAX, 5 MAX.S32, 8 OR y 10 XOR. 6/7 salen como `REDUX` sin sufijo, presumiblemente AND, sin
  confirmar, así que siguen yendo por el bucle. air2nvvm toma esa vía cuando ballot == todos los carriles. Hay una
  trampa: si la prueba usa el mismo valor que la máscara del bucle, el compilador forma un `switch` y lo baja a
  `BRX` con una tabla de saltos en `c[0x1]` (secciones NVuc 16 y 0x1210). El driver no las tenía en ese shader y build_payload lo
  rechazó, y ahora la prueba usa su propio ballot.
- Sin cambios: integerOracle y specialize tienen el mismo número de instrucciones que el driver y las mismas
  operaciones de memoria (specialize, idéntico). groupOracle tiene la misma secuencia STS/LDS. textureWrite comprueba
  límites con `TXQ` donde el driver lee la cabecera de la textura del heap (`c[0x0][0x2d0]`) y comprueba el
  descriptor nulo. floatOracle hace la raíz cuadrada con la ruta precisa (comprueba los denormales) donde el driver
  usa `MUFU.SQRT`.

### 11h. Ventana n7 y captura gráfica n7g (2026-12-03)

- n7 (887693b): compute 12/12 y all 12/12 exactas, con atomicOracle en `.STRONG.GPU` y simdOracle en `REDUX`. Sin cambios
  en el contador Xid (16), WindowServer el mismo y sin informes de fallo. Los runners de stage145 (4d11c5d) ya
  devuelven 10 si algo de eso cambia.
- n7g-capture: 109 compilaciones del driver sin sustitución (suite completa + escena): 11 vertex, 17 fragment,
  79 compute, 1 TCS y 1 TES. Corrección a §11g: las secciones 16/0x1210 (tablas de salto BRX en `c[0x1]`) **sí**
  las genera el driver en 4 shaders (sceneFragment incluido) y el ICD las prepara. build_payload sigue exigiendo las
  mismas secciones que el NVuc del driver de ese shader, que es lo prudente.
- sceneFragment con AIR→NVVM (CPU, nivel 2, contrato del driver, set 1 binding 640, tabla): 1989 instrucciones
  frente a 2578, sin BRX ni pila local, la mitad de saltos y FFMA 86 frente a 289. El SPIR-V no prohíbe la
  contracción, así que el driver fusiona FMUL+FADD. AIR solo la permite en `llvm.fmuladd`, porque MetalTest compila
  con `-fno-fast-math`. Sin ejecutar. Listados en `/mnt/project-files/nvvm-grafico/grupoB/`.

### 11i. Ventanas n8 y n9: quién escribe las palabras resueltas y cómo salen del layout (2026-12-03)

- n9 (33d9188): 45/45 en vf, compute2 y n9 (half_conversion_math y discard_depth_export arreglados), sin Xid y con
  WindowServer intacto. Escena con sceneFragment, fullscreen, geometry, geometryFrag y animate de air2nvvm: 340,6 FPS
  frente a 134,5 con los shaders del driver; PSNR frente al driver 80,7 / 74,0 / 77,4 dB.
- GLVLowerToNVVMIR no escribe las palabras resueltas. En 89 de 99 compilaciones, el GLVC justo después de Lower
  (`.lower.glvc`) carece de palabras que sí tiene la petición de compilación del ICD. El ICD las rellena entre Lower
  y la compilación, a partir del layout de descriptores (entradas de 36 u32 por binding, `in+0x48`).
- `tools/derive_resolved.py` deduce, por contexto de registro (clase, modelo, tipo de set, banderas, w1) y palabra,
  la regla que explica todas las observaciones. Con el volcado completo de n9 y la captura n7g, 894 de 903 pares
  tienen regla (`results/620.70.06-sm120/resolved-rules-n9.{txt,json}`):
  - Direcciones de SSBO e imágenes: w29 y w42 son la palabra 20 de la entrada del binding, es decir, el hueco del
    banco de constantes donde el ICD pone la dirección.
  - El resto (w27 y w39 = 0x100, w38, w41, w3 = 0x400 de la tabla, el banco w28 de la tabla: 2 en compute y vertex,
    4 en fragment) son constantes por clase y etapa.
  - Quedan abiertos 9 pares: el offset w29 de los miembros de push (0x20 + offset, sin una palabra del registro que
    lo explique sola), w28 y w3 de algunas imágenes, y los registros del sampler o heap del set 2.
  - Límite: todo sale de un único layout de pipeline (el de MetalTest). Una regla "const" puede depender de ese
    layout; para confirmarlas hace falta una captura con layouts distintos (otros sets, más bindings, push mayor).
  Es la base para que la ruta sin SPIR-V calcule los registros desde el layout de NVGMetal en vez de copiarlos del
  GLVC del driver.

- Ronda 10 (sin el GLVC del driver para los registros): `derive_resolved.py --no-lower` da reglas que no dependen
  de Lower. El contexto incluye el tipo de descriptor de la entrada del layout (palabra 1). Explican 998 de 1001
  pares. Los miembros de push usan `w29 = w13 + 0x20`, donde w13 es el offset del miembro.
  `resolve_layout.py` y su gemelo en C, `interpose/layout_resolve.h`, dan registros idénticos a los del splice en 37
  de 39 shaders del payload, incluida la escena. Los dos restantes son las texturas en el banco (w28 abierto: 2 o 3
  según el binding o el slot; el layout de MetalTest no permite distinguirlo). El hook calcula estas palabras en
  tiempo de compilación con `NVG_AIR2NVVM_SPLICE=...,layout`. En ese modo, un registro sin regla rechaza la
  compilación.
  Ventana n10: en modo comprobación, 54 sustituciones con 0 palabras distintas. Con todas las palabras del layout,
  45 de 45 pruebas sin fallos y la escena a 339,7 FPS frente a 139,2 FPS del driver, con PSNR de 80,7 / 74,0 /
  77,4 dB (igual que en n9).
- Ronda 11 (dp y cgopts propios): `tools/dp_template.py` clasifica cada clave del driver en tres tipos:
  - dispositivo: constante por modelo, guardada en la plantilla `interpose/dp-templates/`;
  - estado de pipeline: blend, formatos, máscaras de salida, modo de vértice y tamaño de grupo;
  - shader: hashes propios, versión SOLID, profundidad constante, memoria compartida y los objetivos de registros
    por CTA, que salen de una fórmula comprobada en 83 de 83 compilaciones.

  En los 68 compiles capturados, nuestras secciones son iguales a las del driver salvo los hashes. El código NVuc es
  idéntico en CPU en los 39 shaders. Con el hook en modo `state,local,layout`, del driver solo sale el estado de
  pipeline.
  Ventana n11: 45 de 45 sin fallos, 54 sustituciones con `state` y `layout`, y escena a 340,1 FPS frente a 139,1 del
  driver, con el mismo PSNR que en n10.

### 11j. Reglas de layout por etapa y huella del layout (2026-12-04)

- La captura P6 de pb2 (otro layout de compute) mostró que el tipo de descriptor y el slot de banco de una entrada
  del layout son por etapa: palabra 1+modelo y 15+modelo (vertex, tess control, tess eval, geometry, fragment,
  compute = modelo de ejecución). Las reglas usaban la palabra 1, que solo coincide en MetalTest.
- También mostró que w41 (fin de la región kind 0x30 del set: 0x250 en MetalTest, 0x40 en pb2) y w44 son
  propiedades del layout entero. Una regla "const" derivada de un único layout no vale para otro.
- `derive_resolved.py` guarda ahora la huella de cada layout del que salen las reglas (FNV-1a 64 de las entradas no
  nulas con su set y binding, `layout_fp`; `lr_fp` en C). `resolve_layout.py` y `layout_resolve.h` rechazan un
  layout de ese modelo con otra huella, en vez de aplicar reglas de otro layout.
- Con el contexto por etapa, w28 de la textura en el banco cierra como `2 + bit 2 del slot` (regla nueva `bit`):
  999 de 1001 pares; los 2 abiertos son cuentas de miembros compuestos, que siguen siendo de air2nvvm.
  `resolve_layout.py --check`: 39 de 39 shaders iguales al splice (antes 37; entran textureWrite y texBufferWrite).
  C y Python escriben GLVC idénticos en los 34 casos con layout volcado, y rechazan igual un layout alterado.
- Límite: en el layout de MetalTest las dos hipótesis (paridad del binding y bit 2 del slot) coinciden en todos los
  bindings de textura (32+n, 480+n) y solo difieren en 0x19, 0x1b, 0x1d y 0x1f, que MetalTest usa para buffers. La
  huella impide aplicar la regla a otro layout. P6 no la desempata: en compute sus texel buffers e imagen van al
  heap (tipo 0x30, w28 = 0), no al banco. Para otro layout (NVGMetal) hay que derivar de nuevo desde su captura.

### 11k. Texturas muestreadas desde el heap bindless (2026-12-04)

- El traductor de MetalTest pone toda textura muestreada en el heap: `image[]` en set 2 binding 0, con índice = 17
  bits bajos de la entrada 64+n de la tabla de direcciones (0 selecciona 1); el handle del sampler se combina con OR.
  El NVVM del driver hace exactamente eso (n7g: textureRead, sampleTexel).
- `air2nvvm --tex-heap` emite ese ABI (una variable de heap por tipo de imagen, leída al inicio de la entrada con el
  accesschain del driver). Registros: array clase 0x41 + elemento handle (`glvc_records.tex_heap`).
- n7g: 51 shaders compilan en CPU con las secciones NVuc del driver (antes 40); palabras resueltas desde el layout 51
  de 51 iguales al driver. PERO el SASS no tiene la semántica del driver: el índice del heap se descarta (carga el
  descriptor 0 del heap y no lee la entrada 64 de la tabla). n12: 5 FAIL, Xid 0. No se usa hasta resolverlo
  (interpose/README, ronda 12). Lección: mismas secciones NVuc no es misma semántica; comparar SASS siempre.
