# Próximo paquete: reinicio36 (release), compilado sin instalar

Base instalada: **reinicio35**. reinicio36 está en `build/reinicio36-usb` del Mac (desde `40b7627e`; `k1-results/reinicio36-pre`) y el paquete `0.1.0-rc1` en `build/paquete/` (sin publicar). Audio: el NMHDA de reinicio35 (sus fuentes solo cambiaron en comentarios).

Instalar (lo hace Isaac, con la USB puesta), probando el instalador real: `cd ~/xnu-nvg-work/wt-diario && sudo XNVG_CUDA=no XNVG_HIDPI=no XNVG_HDR=si XNVG_SAFARI=no tools/xnvg instalar build/reinicio36-usb && tools/xnvg ajustes defecto`; reiniciar, F12, USB. Volver: `~/Desktop/volver35.command`.

No cubre la descarga de NVIDIA ni la firma local del paquete publicado: eso queda por probar antes de publicar.

## Al arrancar, en orden

1. Base: hashes, Xid, pánicos, `xnvg estado`.
2. Recuperación armada: `env.txt` sin `NVG_RECOVER`, el registro de WindowServer dice `recovery after a GPU fault armed`; `sh tools/pruebas/recuperacion-app.sh sinfallo`.
3. Cursor: tamaño y movimiento.
4. Audio HDMI y su encendido automático.
5. Prueba corta: `tools/prueba/corta.sh` (unos 5 min; la pantalla se apaga 5 s).
6. Con Isaac delante, la dura (2 h; puede colgar el Mac): `tools/prueba/dura.sh --cuda`.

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
