# Tanda única "driver funcional" (14-dic)

Pedido de Isaac (14-dic 18:45Z): dejar de arreglar fallo a fallo; terminar todo lo pendiente comparando cada subsistema
con el driver de referencia y con el K1 actual (0642, `k1-results/rot-negro-20261214`), y llegar al próximo arranque con
un driver funcional. Este documento es el reparto; el detalle de cada punto sigue en `docs/PENDIENTES.md` y
`docs/AUDITORIA-VISUAL.md`. Todo en `claude/nvga-24H241`.

## Qué hace la referencia y qué nos falta (por subsistema)

| # | Área | Síntoma en el K1 0642 / pendiente | Cómo lo hace la referencia | Dueño | Estado |
|---|---|---|---|---|---|
| T1 | MTL | Launchpad sin desenfoque (transparente) | Fetch de framebuffer por copias en WS | Auditoría | f549125 (WS siempre por copias) |
| T2 | MTL | WS lee el cuadro anterior (capturas vacías, apps sin refrescar) | Sin P3 (NVK importa cualquier pitch) | Auditoría | 8fa2dea eventos tras P3; f4aa6f7 generación NVGA 0.6.39 |
| T3 | MTL | `supportsFamily` Common1/2/3, Mac2, BC, MSAA, ARGBUF Tier2 = NO (los juegos eligen ruta por esto) | Responde YES a Mac2/Common1-3/BC | Auditoría + tanda | `k1_todo.sh` corre MetalTest con `NVGMETAL_PROBE_CLAIMS`; lo que pase se enciende en `nvgmetal-caps.json` en el mismo K1 (reinstalar bundle, sin reinicio) |
| T4 | MTL | CoreImage: funciones enlazadas rechazadas | Enlaza el AIR de las funciones visibles | Auditoría | 2541b59 (`air2nvvm_link`) |
| T5 | MTL | A8 como destino rechazado; descriptores viejos en el heap | A8 nativo | Auditoría | 7944f13, 29661ab |
| T6 | MTL | Sin oráculo de píxeles de los shaders de WS | — | Auditoría | 2059ea7 (`WS_GPU_DUMP=1 ws_gpu.sh run` en normal y en K1, `tools/ws_gpu_diff.py`) |
| T7 | AIR/S3 | Pipelines rechazados (claves frescas con depth+stencil, sin NVuc) | Otro compilador (NAK) | Angry Birds | Volcado `NVG_S3_DUMP_REFUSED` en `k1_todo.sh` |
| T8 | FBR | HDMI desconectado y reconectado: no vuelve la imagen | Tabla de gamma negra tras reconectar ignorada | ACC/MTL/FBR/RMP | 508d8a01 (gamma negra nunca), cambio de modo espera al flip; sin validar |
| T9 | FBR | Rotación 90 | `kIOScaleCanRotate` + timings | ACC/MTL/FBR/RMP | 9c759ba2 (sustituye f84da523, que dejaba negro): escalador Up/Down+Rotate, probe; sin validar |
| T10 | ACC | `present: refused 1`, `revoke failed 0x33`, `flip abandoned` tras el hotplug | — | ACC/MTL/FBR/RMP | refused 1 = contador acumulado de 1 rechazo en el arranque; flip abandoned = esperado al desconectar; revoke 0x33 = cliente ya cerrado, ya no es error (4c924ad2) |
| T11 | RMP | Cuelgue en detach / apagado | — | ACC/MTL/FBR/RMP | Falta spindump |
| T12 | Vídeo | VTDecoderXPCService no usa NVGVideo (QuickTime sí, en proceso) | registro al cargar en VTDecoderXPCService (NVGMTLVideo.m, `nvgvtxpc=0` apaga) + buffers según atributos del cliente, compatibles con Metal (55855360) | VideoToolbox | Listo (sin probar en GPU) |
| T13 | Web | WebGL en navegadores | — | WebGL | Listo para revisión |

## Orden del próximo arranque (una tanda)
1. Compilar e instalar todo `claude/nvga-24H241` (NVGA 0.6.39+, NVGFB, NVGMetal, NVGRM).
2. `tools/k1_todo.sh` (MetalTest normal + con sondas de capacidades + micro + escena + recogida).
3. Si `tests-probe` no tiene FAIL nuevos: encender esos claims, regenerar (`gen_claims.py`), reinstalar NVGMetal, cerrar sesión. Prueba: Brave → https://cznull.com/tests/vsbm/index.html (ANGLE exige Mac2; Common3 ya no exige ICB por GPU, 4cdb187).
4. Launchpad, Centro de Control, Vista Previa, Angry Birds, HDMI fuera/dentro, rotación (`tools/k1_rot.sh 20`).
5. `WS_GPU_DUMP=1 metal/shader/ws_gpu/ws_gpu.sh run` (y lo mismo en el arranque normal cuando toque) → `tools/ws_gpu_diff.py`.
6. `tools/k1_collect.sh` y subir resultados.
