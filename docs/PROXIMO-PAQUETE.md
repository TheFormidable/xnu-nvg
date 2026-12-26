# Próximo paquete: reinicio35, compilado sin instalar

Base instalada: **reinicio34**. reinicio35 está en `build/reinicio35-usb` del Mac (desde `64e60060`; `k1-results/reinicio35-pre`).

Instalar (lo hace Isaac, con la USB puesta): `~/xnu-nvg-work/wt-diario/tools/reinicio.sh instalar reinicio35 reinicio34 hdr recuperar`. Volver: `~/Desktop/volver34.command`.

Cambia: `1075fb191` (recuperación de la GPU en apps, PASS 9/9 con fallo real sin instalar), `2ca30d6a` (Smooth Motion activado por defecto) y `23a2a881` (30 fps junto al Dock, kext NVGAccelerator, sin validar).

## Al arrancar, en orden

1. Base (sin abrir apps): hashes, boot-args, Xid, pánicos, `hash_mismatch`; tanda.
2. 30 fps junto al Dock: `ioreg -r -c NVGFramebuffer -d1 -w0 | grep nvgfb-flips` moviendo junto al Dock; `host-refused` casi quieto, `host-hits` sube, 0 Xid; vigilar `host-evicted` y la imagen.
3. Smooth Motion por defecto: Minecraft sin variables; que las demás apps sigan bien.
4. Apps de llama.cpp y Basalt.
5. Las últimas, con Isaac delante: `sh ~/xnu-nvg-work/recuperacion-app.sh` y, solo si pasa, `sh ~/xnu-nvg-work/recuperacion.sh probar` (escritorio, nunca validada con fallo real).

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
