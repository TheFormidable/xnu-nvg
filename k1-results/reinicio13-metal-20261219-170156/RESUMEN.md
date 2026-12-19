# Superar el Metal — reinicio13 (2026-12-19 17:01)
1. Capacidades (RTX 5050): Metal3/Common3/Mac2 YES, argument buffers Tier2, sampleCount 2/4/8 YES, vertexAmplification(2) YES, programmableSamplePositions YES, dynamicLibraries YES. Todo lo esperado.
2. bench_pipelines 32 16 (ms por pipeline, uno a uno / a la vez): corrida 1 19,67 / 16,47; corrida 2 19,04 / 16,59; NVG_COMPILE_PARALLEL=0 26,84 / 25,01. Antes: 21,2 / 18,8. 0 fallidos, 0 kernels mal.
3. MetalTest sin NVG_MESH: mesh_shader, argument_buffer_texture_sampler, visible_function_table, raster_icb: PASS 4 FAIL 0.
4. 0 Xid en los últimos 15 min; WindowServer pid 159 antes y después.
Nota: "JIT session error: Operation not supported" en stderr (sin efecto en los resultados).
