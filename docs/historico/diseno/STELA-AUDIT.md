# Auditoría: qué reutilizar de Stela (AIR→NIR) y de la referencia driver de referencia para AIR→NVVM

> **Histórico** (archivado el 24-dic-2026, antes en `shader/nvvm_graphics/STELA-AUDIT.md`). Refleja el diseño o las mediciones de su fecha; no describe el driver actual. Estado vigente: [README](../../../README.md) y [PENDIENTES](../../../docs/PENDIENTES.md).

Copias de solo lectura en `~/theformidable/` (repos originales sin tocar). Stela en `0f40d46`,
compilador en `crates/stela-driver-gpu/src/compiler/`. Licencia de Stela: GPL-2.0-or-later.
xnu-nvg no tiene fichero LICENSE: **antes de copiar código de Stela hay que decidir la licencia
de xnu-nvg** (copiar GPL obliga a que el resultado sea GPL). Mientras tanto, air2nvvm se escribe
desde cero y Stela solo se usa como referencia del contrato AIR observado.

`driver de referencia` no tiene AIR→NIR: su traductor es `metal2vulkan` (Rust, LGPL, AIR→SPIR-V,
~323k líneas). Es AIR→SPIR-V, así que no entra en producción; sirve como **oráculo** (comparar
semántica de shaders Metal compilados por dos caminos) y como fuente de casos de prueba.

## Acoplamiento a NIR/Mesa, fichero a fichero (líneas, referencias `nir_`/`nak_`, includes de Mesa)

| Fichero | Líneas | nir | Mesa | Veredicto |
|---|---|---|---|---|
| air_metadata.c/.h | 3415+790 | 0 | 0 | **Reutilizable tal cual**: reflexión AIR (argumentos, buffers, texturas, stage-in, render targets) con la API C de LLVM. Es el analizador semántico y de recursos que necesita air2nvvm. |
| library_assembly.c/.h, library_manifest.h | 749+159 | 0 | 0 | **Reutilizable**: lectura de metallib y ensamblado de librerías. |
| apple_source.c/.h | 476 | 0 | 0 | Reutilizable (identificación del productor/versión AIR). |
| air_constants.c/.h | 790 | 0 | 10 | Reutilizable; cambiar las tablas hash de Mesa por contenedores propios. |
| air_calls.c/.h | 1638 | 0 | 27 (`util/hash_table`, `util/set`) | Resolución de llamadas/intrínsecos AIR. Reutilizable tras quitar `util/*`. |
| air_stitch.c | 885 | 0 | 1 | Reutilizable (stitching de funciones visibles). |
| threadgroup.c/.h | 136 | 0 | 0 | Reutilizable (tamaños de threadgroup). |
| vulkan_buffers.c/.h | 804 | 0 | 0 | Reutilizable como **especificación** del mapeo de índices de buffer Metal a bindings (lo necesita NVMTL para los registros GLVC). |
| air_commands, air_log, air_call | ~800 | 6–28 | ≤1 | Lógica pequeña; reescribir sobre LLVM. |
| air_math.c | 1142 | 304 | 2 | **Reescribir** como tabla AIR→intrínseco LLVM (air2nvvm ya tiene el esqueleto). Las fórmulas de precisión de Stela valen como referencia. |
| air_precise.c | 1046 | 505 | 2 | Reescribir sobre LLVM; mantener sus casos de precisión como tests. |
| air_simd.c, air_matrix.c | 646 | 147 | 1 | Reescribir: SIMD-group → intrínsecos de subgroup de NVVM (el corpus ya muestra los de NVIDIA). |
| air_texture.c | 2136 | 486 | 2 | Reescribir: texturas → `llvm.nvvm.tex.*` + registros de recurso GLVC. Su catálogo de operaciones AIR de textura es valioso. |
| metal_abi.c/.h | 4178 | 1809 | 3 | Reescribir. La parte de **contrato** (qué argumento es qué, argument buffers, layout) se conserva como especificación; la emisión NIR se tira. |
| air_to_nir.c/.h | 10681 | 1682 | 51 | Reescribir por completo como pase LLVM→LLVM. Es el traductor instrucción a instrucción; en AIR→NVVM casi todo el IR ya es LLVM y pasa sin traducir. |
| metal_compiler.c/.h | 1709 | 96 | 5 | Reescribir: orquestación (aquí: air2nvvm → GLVC → compilador NVIDIA). |
| tests/ (49 ficheros) | — | — | algunos usan NAK | **Reutilizar los fixtures AIR** (`air_*_fixture.h`, texto LLVM original, no bytes de Apple). Los oráculos de efecto (`air_effect_oracle.h`) sirven como oráculos CPU. Quitar `air_test_nak.h`. |

Resumen: ~9.000 líneas sin NIR (metadatos, metallib, constantes, llamadas, stitching, buffers)
se pueden llevar casi tal cual a C/C++ sobre LLVM; ~23.000 líneas con NIR se sustituyen por
pases LLVM→LLVM, que son mucho más cortos porque AIR ya es LLVM IR: la mayor parte del cuerpo
del shader (aritmética, control de flujo, memoria privada) se conserva y solo hay que
reescribir llamadas `air.*`, argumentos de entrada/salida y accesos a recursos.

## Diseño de air2nvvm (prototipo v0 en `air2nvvm/`)

Pase LLVM→LLVM sin Mesa/NIR/NAK/SPIR-V:

1. Leer AIR (bitcode o texto), localizar `!air.vertex/fragment/kernel`.
2. Crear `main_4` y materializar argumentos: `read.attribute` (stage-in, varyings, builtins).
3. Llamar a la función AIR, inlinear, y reescribir llamadas `air.*` a intrínsecos LLVM/NVVM.
4. Escribir salidas: `write.attribute` (position, varyings) y `write.render.target.comp`.
5. Quitar AIR, fijar triple/datalayout NVVM, añadir `glvc.*` y `nvvm.annotations`.
6. Envolver en GLVC con la plantilla de etapa (`tools/glvc.py wrap`) y compilar con NVIDIA.

Estado v0, probado en CPU (`air2nvvm/run_e2e.sh`): un VS AIR (vertex_id → position + varying)
y un FS AIR (varying perspectiva + flat, dot/sqrt/saturate/fract → RT0) compilan a ucode
Blackwell con el compilador de NVIDIA, sin SPIR-V. El VS sale con 36 instrucciones frente a 61
del equivalente que viene de SPIR-V (sin variables sombra ni stores locales).

Pendiente (siguiente ronda), en este orden: recursos (buffers/UBO/SSBO, texturas, samplers,
argument buffers) con generación de registros GLVC de 264 bytes; kernels y threadgroup
memory; interpolación centroid/sample/no_perspective (claves de `attribute_properties`);
SIMD-group; reutilizar `air_metadata.c` para la reflexión completa; tests con los fixtures de
Stela y comparación con el oráculo SPIR-V.
