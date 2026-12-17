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
| T11 | ACC | Cuelgue en detach / apagado | shutdown_stall: clientClose de WS paginaba por BAR1 bajo fam_lock | ACC/MTL/FBR/RMP | 42ad68a2 (planos al reaper, IOSurface huérfana sin copia); sin validar |
| T12 | Vídeo | VTDecoderXPCService no usa NVGVideo (QuickTime sí, en proceso) | registro al cargar en VTDecoderXPCService (NVGMTLVideo.m, `nvgvtxpc=0` apaga) + buffers según atributos del cliente, compatibles con Metal (55855360) | VideoToolbox | Listo (sin probar en GPU) |
| T13 | Web | WebGL en navegadores | — | WebGL | Listo para revisión |

## Orden del próximo arranque (una tanda)
1. Compilar e instalar todo `claude/nvga-24H241` (NVGA 0.6.39+, NVGFB, NVGMetal, NVGRM).
2. `tools/k1_todo.sh` (MetalTest normal + con sondas de capacidades + micro + escena + recogida).
3. Si `tests-probe` no tiene FAIL nuevos: encender esos claims, regenerar (`gen_claims.py`), reinstalar NVGMetal, cerrar sesión. Prueba: Brave → https://cznull.com/tests/vsbm/index.html (ANGLE exige Mac2; Common3 ya no exige ICB por GPU, 4cdb187).
4. Launchpad, Centro de Control, Vista Previa, Angry Birds, HDMI fuera/dentro, rotación (`tools/k1_rot.sh 20`).
5. `WS_GPU_DUMP=1 metal/shader/ws_gpu/ws_gpu.sh run` (y lo mismo en el arranque normal cuando toque) → `tools/ws_gpu_diff.py`.
6. `tools/k1_collect.sh` y subir resultados.

## Cierre de Metal sobre Vulkan propietario (14-dic 22:30Z)

Isaac no instala más hasta tener Metal completo sobre el Vulkan propietario (y GL propietario en todo el sistema, hilo
OpenGL). Lo que falta, con su estado y dueño. "K1" = se valida en el próximo arranque, todo junto.

| # | Qué | Estado | Dueño |
|---|---|---|---|
| C1 | Parpadeo global (todas las ventanas, vídeo de Angry Birds, barra de QuickTime) | Causa: la generación de NVGA se movía al abrir el hold, antes de la escritura. 450aed5 (NVGMetal solo con ready=1) + NVGA 0.6.40 (gen al terminar). Instalado en 0652. **17-dic RESUELTO**: Isaac confirma que el vídeo de Apple Arcade de Angry Birds no parpadea con reinicio3-usb/final14 | Auditoría |
| C2 | App de Claude en blanco 1 s (proceso GPU de Electron, SIGSEGV) desde la 0650 | Sospecha: 8f3cd55 mandaba texture buffers a la ruta de copia sin VkImage → 5077b9a (solo 2D color). Interruptores: `NVG_BUFFER_VIEW=0`, `NVG_CRASH_LOG=1` en `/Users/Shared/xnu-nvg/env.txt` | Auditoría |
| C3 | Familias Mac2/Common1-3, BC, MSAA, ARGBUF Tier2 en NO (ANGLE exige Mac2) | Common3 ya no exige ICB por GPU (4cdb187). `k1_todo.sh` las prueba con `NVGMETAL_PROBE_CLAIMS`; si pasan, encender en `nvgmetal-caps.json` | Auditoría (K1) |
| C4 | Brave/VSBM falla, Firefox sí | Depende de C3 (Mac2) y del gemelo WebGL | WebGL |
| C5 | Pipelines S3 rechazados (claves frescas con depth+stencil, sin NVuc) | Censo K1 0652 (`k1-results/s3-refused-1733`): **0 rechazos S3** en Angry Birds 47/47, Vista Previa 22/22, Launchpad, Brave, Firefox. La causa de los de Brave era el gemelo (dual source, gl_FragCoord.zw: 0f06539, 01395b5/d9ae25b). Falta: los procesos GPU de Brave y Firefox (sandbox) no salen en el log; Grayscale/Spine en partida | Angry Birds |
| C6 | Metal 3 (malla): la referencia lo anuncia | 659d906: malla + fragment sobre `VK_EXT_mesh_shader` propietario con `NVG_MESH=1` (opt-in: cambia la huella del layout gráfico), una variante por `threadsPerMeshThreadgroup`; probado en lavapipe con validación. Faltan funciones objeto (necesitan un set propio en el layout) e indirectos de malla, así que Metal3 sigue en NO. K1: `NVG_MESH=1` + `metaltest:mesh` | Auditoría |
| C7 | ICB codificados por GPU (fase 2, diseño PR #256) | Rechazado con motivo donde se usa; la referencia lo tiene opt-in | Auditoría (después de C1-C6) |
| C8 | MetalFX aborta (`computeFunction must not be nil`) | Excluido de las pruebas; sin causa | Auditoría |
| C9 | Texturas sobre buffer con pitch no alineado en WS | 8f3cd55 + 5077b9a (ruta de copia); validar que desaparecen los 159 rechazos | Auditoría (K1) |
| C10 | Rechazos honestos restantes (XR, ASTC/ETC/PVRTC, varios viewports, depth/stencil separados, memoryless) | Ver `xnu-nvg-rechazos`/PENDIENTES; XR por RGBA16F como la referencia es candidato | Auditoría |
| C11 | `presentedTime` = 0 | Sin implementar | Auditoría |
| C12 | HDMI desconectado/reconectado sin imagen, rotación, detach | Ver T8-T11 | ACC/MTL/FBR/RMP |
| C13 | GL propietario en todo el sistema | Fuera de Metal | OpenGL |
