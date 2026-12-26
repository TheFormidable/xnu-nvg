# Próximo paquete: ninguno preparado

Base instalada: **reinicio36** (desde `40b7627e`, instalada el 26-dic con `xnvg instalar`). Volver: `~/Desktop/volver35.command`. **Aún no es el release**: la prueba dura da NO APTO.

## Probado sobre reinicio36 (26-dic, `k1-results/reinicio36-post` y `reinicio36-dura`)

- **Bien:** instalación con el instalador real, 0 Xid, prueba corta 77/0/11, tanda 82/0/11, recuperación armada sin `env.txt` (sin fallo 9/9), Smooth Motion por defecto, vídeo, Vulkan, Brave.
- **Prueba dura (2 h, `--cuda`): NO APTO, 158/12/22**, 0 Xid, WindowServer sin reiniciar. Con las 12 cargas a la vez la VRAM se llena (7,5–7,7 GB) y 11 cargas se retiran en 2 min. Sin error de memoria fallan `metal-texturas`, `metal-tile` y `opengl` (a investigar). El fallo de VideoToolbox era de la prueba (`e9dea1e`: PASS 90/90).
- **Dura 10 min (`--cuda`): NO APTO, 162/9/22**, 0 Xid (`reinicio36-dura10`, `reinicio36-llena2`): datos erróneos solo con el freno de VRAM (imágenes en RAM).
- **Arreglo validado sin instalar** (`dee7dfba` + `4c42cf61`, bundle aparte): 0 datos erróneos en todas las fases de `llena.sh` (`reinicio36-llena-abi`). Quedan caídas por dispositivo nulo con las sondas juntas (mesh y texturas).

## Pendiente antes de publicar

1. Rechazar en vez de caer en `newRenderPipelineStateWithMeshDescriptor` y `nvg_texture_package_init` con la VRAM llena («Auditar»).
2. Compilar reinicio37 (lleva `dee7dfba`, `4c42cf61`, el arreglo de 1 y las pruebas `ba288270`, `8ca5f7e3`, `dca7d72c`) y repetir la dura; revisar `video-vulkan` (1 de 27), `glff` y CUDA sin memoria.
3. Cursor y audio HDMI, a ojo (Isaac).

## Probado sobre reinicio35 (26-dic, `k1-results/reinicio35-post`)

- **Bien:** instalado igual a lo compilado, 0 Xid, tanda sin CUDA 82/0/11, Smooth Motion activado por defecto (480 presentadas por 240), `host-refused` 0 (antes 940.923).
- **Recuperación con fallo real (Isaac):** programa aparte PASS 9/9 (10 s) y escritorio PASS (mismo WindowServer, sin pedir inicio de sesión; Isaac lo vio normal).
- **Isaac:** fluido junto al Dock; Smooth Motion en Minecraft se nota «un poco»; por defecto queda sin validar en el juego (sin prueba de fotogramas generados).
- **Sin repetir:** CUDA.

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
