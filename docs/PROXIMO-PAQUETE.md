# Próximo paquete: ninguno preparado

Base instalada: **reinicio34** (desde `539c2c28`, 35/35; `k1-results/reinicio34-pre`), arrancada el 26-dic. Volver: `~/Desktop/volver32.command`.

## Pendiente sobre reinicio34

1. Recuperación con fallo real: la prueba de app FALLÓ (26-dic, escritorio intacto; «package slot 3: rebuild failed»). Arreglado en `1075fb191` (solo NVGMetal; en la 5050 sin fallo real: instalado 1/4 falla, arreglo 8/8). No correr `recuperacion.sh probar` en reinicio34. Con el paquete que lo lleve: `sh ~/xnu-nvg-work/recuperacion-app.sh` y, solo si pasa, la de escritorio, con Isaac delante.
2. Apps de llama.cpp y Basalt: no abren (`~/Library/Logs/xnu-nvg-*.log`).
3. Tanda 81/1/11, explicado: a las 21:03:26 la VRAM estaba llena, el RM negó 4 MiB para una superficie y WindowServer la copió (vía prevista bajo presión; sin cambio en el driver).
4. Para el próximo paquete: `1075fb191` y `2ca30d6a` (Smooth Motion activado por defecto, pedido por Isaac).

## Probado sobre reinicio34 (26-dic, `k1-results/reinicio34-post`)

- **Bien (Isaac):** dormir y despertar, rotación con clics, Pantallas y HDR, Minecraft, Strata, PolyStrata, Ollama.
- **Bien (pruebas):** arranque (0 Xid), Smooth Motion en Minecraft (540 fps de juego, unos 1100 presentados), vídeo H.264/HEVC, Vulkan por el cargador, Brave (WebGL2, WebGPU, H.264/HEVC sin fotogramas perdidos), WindowServer en reposo 0,5–2,7 % de CPU.

## Probado sobre reinicio32 (no se repite salvo que cambie su código)

- **Bien:** arranque, Pantallas y HDR en todas las frecuencias (Isaac), tanda de CUDA y OptiX (58 PASS; la cola compartida CUDA-Vulkan no la trae el driver de NVIDIA), borrado de VRAM, DLSS en MetalTest (16/0), Smooth Motion instalado (480 presentadas por 240), vídeo H.264/HEVC, Vulkan por el cargador, llama.cpp con Vulkan (`k1-results/reinicio32-bateria`, `k1-results/cuda-20261225-r32`).
- **Falla:** Minecraft no arrancaba y los clics no giraban (arreglos en reinicio34); tanda 81/1/11 (WindowServer al 25 % de CPU en reposo, umbral 20 %, sin repetir).
- **No verificado:** dormir, recuperación con fallo real, Brave (falló el guion de prueba).

## Probado sobre reinicio30 (25-dic, `k1-results/reinicio30-post`)

- **Bien:** arranque, Pantallas carga, H.264 en Brave y QuickTime (Isaac), 0 Xid.
- **Falla:** opción HDR ausente; recuperación (`probar`: WindowServer cayó dentro del driver de NVIDIA y la sesión volvió sola en 3 s).

## Antes, sobre reinicio28

Batería completa en `k1-results/reinicio28-bateria`; CUDA 45/47 en `k1-results/cuda-20261225-r28`. Sigue sin arreglo en el driver: cuadros negros en Strata (hay rodeo).

Lo demás que falta: [PENDIENTES.md](PENDIENTES.md). Los cierres por `hash_mismatch` del 23-dic eran de RestrictEvents (`revcpu=0`; `docs/AUDITORIA-MEMORIA-GPU.md`).
