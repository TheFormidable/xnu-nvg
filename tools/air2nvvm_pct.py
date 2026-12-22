#!/usr/bin/env python3
"""Porcentaje de AIR->NVVM (research/nvvm_graphics/air2nvvm + nvg_shader/S3). Lista fija y repetible de lo que Metal
puede pedir a un shader en este equipo (RTX 5050, Sequoia 24H241; Metal 3, sin Metal 4 ni Apple-GPU-only como tile
memory). Cada entrada lleva tres notas:
  trad: 1 air2nvvm lo traduce siempre, 0.5 parcial (refusa con motivo una parte), 0 refusa
  cpu:  1 el compilador de NVIDIA 620.70.06 (GLVCompileNVVMIRToUCode, CPU) da NVuc, 0.5 en parte, 0 sin probar
  gpu:  1 validado en la RTX (K1 o proceso de usuario), 0.5 en parte, 0 sin ejecutar en la tarjeta
% = suma / n por columna. Corpus medidos (se regeneran con sus scripts):
  MetalTest 81/81 a NVuc: research/nvvm_graphics/tools/cobertura_metaltest.sh   (nube, libs 620.70.06 Linux)
  RT: research/nvvm_graphics/tools/check_rt.sh                                     (nube)
  WindowServer 258: metal/shader/ws_gpu (GPU 242/258, 12-dic)
Actualizar la tabla y ejecutar:  python3 tools/air2nvvm_pct.py > docs/historico/AIR2NVVM-PORCENTAJE.md"""
import datetime
F = [
 # (función, trad, cpu, gpu, nota)
 ('Kernels: buffers, tabla de direcciones, push, ids de hilo/grupo', 1, 1, 1, 'MetalTest core, WS 258'),
 ('Vertex/fragment: stage_in, varyings, posición, color(n), depth', 1, 1, 1, 'escritorio acelerado WS'),
 ('Matemática Metal (precisa, fast_*, half) con la precisión del shader', 1, 1, 0.5, 'K1: math_precision FAIL (DSETP uniforme ya admitido, sin revalidar)'),
 ('Enteros, conversiones, pack/unpack, any/all', 1, 1, 1, 'MetalTest int64_math PASS'),
 ('Texturas: sample/read/write/gather/consultas, 1D-3D, cubo, arrays', 1, 1, 1, 'WS + MetalTest'),
 ('Samplers constexpr y estáticos', 1, 1, 1, 'WS'),
 ('Texel buffers (texture_buffer)', 1, 1, 0.5, 'texture_buffer_offsets PASS en K1; record 32+n/480+n por confirmar'),
 ('Argument buffers y heap de texturas (--heap-index raw)', 1, 1, 0.5, 'argumentOracle compila; sondas args en GPU parciales'),
 ('Atómicos de buffer (device)', 1, 1, 1, 'MetalTest atomicOracle, sync 37/37'),
 ('Atómicos threadgroup (add/sub/and/or/xor/xchg/min/max/cas 32 bits)', 1, 1, 1, 'pb49 K1 12-dic (52 shaders)'),
 ('Atómicos threadgroup float/64 bits', 0, 0, 0, 'refusados con motivo (sin forma medida)'),
 ('Barreras y memoria threadgroup', 1, 1, 1, 'MetalTest, WS'),
 ('SIMD-group y quad (shuffle, reducciones, ballot, prefijos)', 1, 1, 1, 'MetalTest simd/simd2'),
 ('Derivadas, discard_fragment', 1, 1, 1, 'WS'),
 ('Framebuffer fetch ([[color(n)]] leído)', 1, 1, 1, 'WS path_blit 3 adjuntos (#180)'),
 ('Function constants (especialización)', 1, 1, 1, 'WS variantes'),
 ('Funciones visibles (enlazadas en el que llama)', 1, 1, 0, 'visibleCaller compila; sin GPU'),
 ('Mesh y object shaders', 1, 1, 0.5, 'MetalTest mesh; malla nativa'),
 ('Teselado: post-tess vertex (quad/triangle, patch_control_point)', 1, 1, 0, 'tessellation_quad FAIL en K1: runtime de teselado en NVGMetal'),
 ('Raster order groups', 1, 1, 0, 'MetalTest rog compila; sin GPU'),
 ('Ray tracing: intersect() sin funciones de intersección', 1, 1, 0, 'nv_rq_* (check_rt.sh), NVuc del mismo tamaño que el de NVIDIA'),
 ('Ray tracing: opciones de intersect() (culling, opacidad, winding, world_space_data)', 1, 1, 0, 'medidas con rt_intersect.air (Mac 12-dic), 22/22 a NVuc'),
 ('Ray tracing: intersection_query (consulta paso a paso)', 0.5, 0.5, 0, 'reset/next/abort/commit y getters committed; getters de candidato salvo el tipo refusan'),
 ('Ray tracing: funciones de intersección y tablas', 0, 0, 0, 'refusado con motivo'),
 ('Juegos: Asphalt 8+ (324 shaders)', 1, 0, 0, '--classify 324/324; sin compilador NVIDIA ni pantalla'),
 ('Juegos: Angry Birds (47 shaders)', 1, 0, 0, '--classify 47/47; hilo de juegos (PR #249)'),
 ('Reflexión para NVGMetal (argumentos, struct_type_info)', 1, 1, 0.5, 'cómputo validado; render por validar con Asphalt'),
]
# Fuera de la lista (este GPU no lo tiene o Metal 4): imageblocks/tile memory (MTLGPUFamilyApple4+; WS tile_* va por gemelo),
# MTL4*, ASTC.
import sys
n = len(F)
t, c, g = (sum(x[i] for x in F) for i in (1, 2, 3))
print('# AIR→NVVM: porcentaje (%s)\n' % datetime.date.today().isoformat())
print('Generado por `tools/air2nvvm_pct.py`; el método está en su cabecera.\n')
print('| Funciones | % traducción | % compilador NVIDIA (CPU) | % validado en GPU |\n|---|---|---|---|')
print('| %d | %d %% | %d %% | %d %% |\n' % (n, round(100 * t / n), round(100 * c / n), round(100 * g / n)))
print('| Función | Trad. | CPU | GPU | Nota |\n|---|---|---|---|---|')
f = lambda v: ('%g' % v).replace('.', ',')
for name, a, b, d, note in F: print('| %s | %s | %s | %s | %s |' % (name, f(a), f(b), f(d), note))
