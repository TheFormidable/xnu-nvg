# PolyStrata: reproducciones de los fallos de NVGMetal

Origen: ~/xnu-nvg-work/polystrata, rama experimental/macos-intel-cuda (65dcfc830). No se tocó su código.
Generado solo con CPU el 2026-12-22; los mensajes de error son de las corridas ya hechas en GPU
(engine/build-metal/trace4-6.log y Testing/Temporary/LastTest.log, 02:03 a 02:16 hora local, bundle reinicio17).

## Archivos

| .metal | .air | origen | entradas que fallan |
|---|---|---|---|
| poly_quantized.metal | poly_quantized.air | volcado del motor (STRATA_METAL_MSL_DUMP) | poly_mul_q4_0, poly_mul_q4_1, poly_mul_q5_0, poly_mul_q5_1, poly_mul_q8_0 y sus variantes _1 |
| poly_flash_mma.metal | poly_flash_mma.air | volcado del motor | poly_flash_256_mma_0 |
| poly_mm_m3.metal | poly_mm_m3.air | volcado del motor | poly_mm_m3_q4_K_64_64_32_4 |
| gemv_parity.metal | gemv_parity.air | rehecho como mtl_rt.mm Context::compile_try: cabecera + strata-quant-common.h + quant.metal, units.metal, gemv.metal (sin prelude; GEMV_F16 sin definir) | ver abajo |

Cada .air es `xcrun -sdk macosx metal -std=metal3.2 -c X.metal -o X.air`. Los cuatro compilan sin errores ni avisos (X.metal-c.txt).
Son las librerías completas: cada entrada se pide por su nombre, como hace el motor.

Para repetir uno en GPU, con el cerrojo:
`clang++ -fobjc-arc engine/metal/probe/pso_compile.mm -framework Metal -framework Foundation -o pso_compile` y luego
`./pso_compile poly_quantized.metal poly_mul_q4_0`.

## Mensajes exactos (pipeline-failed.txt tiene las 15 líneas completas)

- poly_mul_q4_0 (32x1x1): `nvg_s3_compute_pipeline -3: compute NVuc: section kind 4612 (0x1204) no driver export of that stage has shown (stage 5, sections 3(8) 1(10752) 69(0) 16(24) 21(0) 23(0) 55(192) 83(16) 58(32) 4612(0); first unknown record 00…`
- poly_mul_q4_1 (32x1x1): el mismo, con las mismas secciones que q4_0.
- poly_mul_q5_0 (32x1x1): el mismo, con secciones 1(12416) y 55(208).
- poly_mul_q5_1, poly_mul_q5_0_1, poly_mul_q5_1_1: el mismo 0x1204, con 1(11392) o 1(12416).
- poly_mul_q8_0 (32x1x1): el mismo 0x1204, con 1(10368) y 55(208).
- poly_flash_256_mma_0 (32x1x1): `nvg_s3_compile 4 (-3)`.
- poly_mm_m3_q4_K_64_64_32_4: no da mensaje. La traza llega a `mtl: pipeline begin: poly_mm_m3::poly_mm_m3_q4_K_64_64_32_4` y no vuelve (se queda en nvg_s3_compile_info).
- Las librerías poly_flash y poly_mm no compilan (Metal 4, esperado en macOS 15); no se incluyen.

## gemv_parity (números malos, no rechazo)

Todo en un solo dispatch por llamada, con el pipeline especializado por la constante de función 0 = n_tok (1, 3 u 8).

- xprep: threadgroup 256x1x1, grid (n_in/16*n_tok+255)/256 grupos. Buffers: 0 x (float [8][n_in]), 1 xp, 2 n_in (uint), 3 n_tok (uint).
- gemv_T_L_R_S_K: threadgroup S*32 hilos; grid ceil(n_out / rows_per_tg) grupos, con rows_per_tg = (S/K)*(32/L)*R; n_out = 100 (a propósito no múltiplo).
  Buffers: 0 W (row_bytes(T,n_in)*100 bytes), 1 xp desplazado plane*xkind(T), 2 xp desplazado plane*4 (las escalas S16), 3 y (float [n_tok][100]),
  4 GemvArgs {n_in, n_out, n_tok, row_bytes, x_stride=n_in, y_stride=n_out} (6 x uint32). plane = 4*n_in*8 bytes.
  xkind: Q2_0 1; Q4_K y Q5_K 2; Q6_K, Q3_K y Q2_K 3; el resto 0.
- n_in 2560, 640 y 10240. T es el número de ref_quant.h: F32 0, Q4_0 2, Q5_0 6, Q8_0 8, Q2_K 10, Q3_K 11, Q4_K 12, Q5_K 13, Q6_K 14, IQ3_XXS 18, IQ4_NL 20, IQ3_S 21, IQ4_XS 23, BF16 30, NVFP4 40, Q2_0 42.
- Configuraciones (L,R,S,K): 32,1,4,1 32,2,4,1 16,1,4,1 16,2,4,1 8,1,4,1 8,2,4,1 4,2,4,1 4,1,4,1 32,1,4,4 32,2,4,2 32,1,8,8 16,1,8,4 32,1,8,2 8,1,8,1 1,1,4,1 1,2,4,1 2,1,4,1 2,2,4,1 1,1,2,1 4,4,4,1.

Resultado (gemv_parity-run.txt, 131 líneas): 52 FAIL y 76 PASS. Pasan BF16, Q8_0, Q4_0 y Q5_0 en todo.
- Error grande (rel L2 de 0,24 a 1,0): IQ4_NL e IQ4_XS en casi todas las tiles; F32 con n_tok 3 (gemv_0_16_1_8_4);
  Q2_0 con n_tok 8 (gemv_42_16_1_8_4); Q3_K, Q4_K y Q6_K con las tiles de K>1 (gemv_11_32_2_4_2, gemv_12_16_1_8_4, gemv_14_16_1_8_4, gemv_14_32_1_8_2).
- "window == one token: NO" aunque la peor rel L2 sea 1e-7 (Q3_K, Q4_K, Q6_K con 3 tokens): alguna tile da otra cosa con n_tok>1 que token a token.
- gemv_parity-kernels-fallan.txt: la tile peor de cada línea FAIL, con cuántas veces sale.
