# Próximo paquete: sin compilar

Pendiente de entrar (rama; userland y el kext NVGAccelerator):

- **Metal 4 activado y anunciado** (macOS 26; `docs/METAL4.md`): lo ven todas las apps y el sistema. Si el escritorio no arranca bien: desde otra sesión o por SSH `xnvg ajustes metal4 no` y reiniciar; sin escritorio, en Recovery → Terminal, `echo NVG_METAL4=0 >> /Volumes/Data/Users/Shared/xnu-nvg/env.txt` (el nombre del volumen de datos puede variar: `ls /Volumes`) y reiniciar. `sudo xnvg volver` deshace el paquete entero.
- NVGMetal: una copia solapada dentro de la misma textura se hace como en Apple (por un buffer intermedio) en vez de tirar el command buffer entero (Mapas, 26-dic: cuadro de ruido sobre el marcador). Validado en GPU sin instalar (27-dic, `51fcb73`): 9/9 copias como memmove.
- air2nvvm: `rint` y `round` en vértices (también `pack_unorm4x8`/`snorm`/`10a2`) se escriben sobre `trunc`: el compilador de NVIDIA no devolvía código y la sombra del marcador de Mapas no compilaba. Compila en la nube con 620.85.02; idéntico a `rint`/`round` en los 2^32 floats. Validado en GPU sin instalar: `Icon::shadow` compila y los valores dibujados son correctos. Falta ver Mapas tras instalarlo.
- NVGMetal: un resolve MSAA a una textura que no declara RenderTarget se dibuja en un sustituto y se copia, en vez de fallar ("no view of the resolve texture", 2 command buffers al abrir Mapas en cand2). Validado en GPU sin instalar sobre el código de cand2 (28-dic, cherry-pick limpio; con el bundle instalado falla). Falta verlo en Mapas instalado.
- NVGA (kext, `cc53957`): un cuadro en cola que en 5 s no llega a la pantalla se vuelca al registro (`present stall`) y se descarta, en vez de esperarlo sin fin (congelamiento del 26-dic 21:04, causa exacta sin probar). Nube 354/354 y compila en el Mac; **sin probar en la tarjeta**: tras instalar, buscar `present stall` en el registro.
- NVGA (kext): si los 8 registros de transacciones de la pantalla se llenan, se reutiliza el terminado más antiguo en vez de responder «no listo» en silencio y dejar la pantalla parada (`present stall` en el registro; camino nunca visto, `pipe-full` 0). Con prueba en la nube, **sin compilar en macOS**.
- APIs de Linux del driver (solo userland; módulos 89–93): NVDEC (`libnvcuvid.dylib`), NVENC (`libnvidia-encode.dylib`), Optical Flow (`libnvidia-opticalflow.dylib`) y OpenCL (`libOpenCL.dylib`: cargador e ICD de NVIDIA). Se compilan con `native/cuda/build_cuda_dylib.sh`. Más `libnvidia-nvvm` (módulo 94, el compilador de OpenCL). Probado en la RTX 5050 sin instalar (28-dic, `e7603e90`): OpenCL compila y ejecuta un kernel, 1048576/1048576; NVENC codifica y NVDEC decodifica H.264 y HEVC, 30/30 cuadros (`a0e7d43f`; regresión corta de CUDA, Vulkan y OpenGL bien); Optical Flow calcula los vectores correctos (10656/10656). Tras instalar: `tools/video_api_gpu.sh build && tools/video_api_gpu.sh run`. NvFBC no entra: exige X11 y el driver X de NVIDIA.

## Tras arrancar el candidato (un solo reinicio; corto)

Todo en un comando, sin sudo: `bash tools/tanda_candidato.sh` (pasos 1–3 de abajo, más la sonda de macOS 26 y la de Metal 4; al final lista lo que hay que mirar a mano).

1. `tools/tras_reinicio.sh` y `xnvg estado`; 0 Xid y ninguna línea `present stall` (`log show --last boot --predicate 'eventMessage CONTAINS "present stall"'`).
2. CUDA, solo si Isaac da el visto bueno al NVGRM cargado (lo escribe él): `kextstat -l | sed -n 's/.*com\.theformidable\.xnu-nvg\.NVGRM ([^)]*) \([0-9A-F-]*\).*/\1/p' > /Users/Shared/xnu-nvg/cuda-gpu-ok`
3. `tools/prueba/curioso.sh --cuda` (~12 min: vídeo, OpenGL, CUDA, modos de pantalla, memoria llena, sonido y apps, Mapas incluido). Repetir solo lo fallado: `--solo-fallos`.
4. A mano: reposo y despertar (imagen y audio), Mapas con zoom y marcador, HDR, menú del Dock si entra.

`curioso.sh` no se ha corrido nunca en 26.7.5. En Sequoia nada se puede probar en este Mac: solo lo que compile y pase en CI.

Base instalada: **reinicio37** (desde `214a3921`, instalada el 26-dic con `xnvg instalar`; kexts de reinicio36). Volver: `sudo xnvg volver`.

## Probado sobre reinicio37 (27-dic, `k1-results/reinicio37-post`)

- 0 Xid. Repetidos los 9 fallos de la dura de reinicio36 (repetición corta, 7 min): **todos PASS** (metal-render, compute, texturas, tile, video-vulkan, opengl, CUDA, estabilidad, VRAM llena sin datos erróneos).
- El FAIL de tiempo en `metal-presentacion` era de la prueba: ahora comprueba el orden (`09bacdb2`), 3/3 bien.
- Isaac: cursor y audio HDMI bien.
- Antes de publicar: `tools/prueba/curioso.sh --cuda` con Isaac (~12 min, `4bb3c36`; `--solo-fallos` repite solo lo que falló). La dura de 2 h es opcional.

## Probado sobre reinicio36 (26-dic, `k1-results/reinicio36-post` y `reinicio36-dura`)

- **Bien:** instalación con el instalador real, 0 Xid, prueba corta 77/0/11, tanda 82/0/11, recuperación armada sin `env.txt` (sin fallo 9/9), Smooth Motion por defecto, vídeo, Vulkan, Brave.
- **Prueba dura (2 h, `--cuda`): NO APTO, 158/12/22**, 0 Xid, WindowServer sin reiniciar. Con las 12 cargas a la vez la VRAM se llena (7,5–7,7 GB) y 11 cargas se retiran en 2 min. Sin error de memoria fallan `metal-texturas`, `metal-tile` y `opengl` (a investigar). El fallo de VideoToolbox era de la prueba (`e9dea1e`: PASS 90/90).
- **Dura 10 min (`--cuda`): NO APTO, 162/9/22**, 0 Xid (`reinicio36-dura10`, `reinicio36-llena2`): datos erróneos solo con el freno de VRAM (imágenes en RAM).
- **Arreglo validado sin instalar** (`dee7dfba` + `4c42cf61`, bundle aparte): 0 datos erróneos en todas las fases de `llena.sh` (`reinicio36-llena-abi`). Quedan caídas por dispositivo nulo con las sondas juntas (mesh y texturas).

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

Lo demás que falta: [PENDIENTES.md](PENDIENTES.md). Los cierres por `hash_mismatch` del 23-dic eran de RestrictEvents (`revcpu=0`).
