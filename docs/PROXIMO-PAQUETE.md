# Próximo paquete: reinicio34, compilado sin instalar

Base instalada: **reinicio32**. reinicio34 está en `build/reinicio34-usb` del Mac (desde `539c2c28`, 35/35; `k1-results/reinicio34-pre`).

Instalar (lo hace Isaac, con la USB puesta): `~/xnu-nvg-work/wt-diario/tools/reinicio.sh instalar reinicio34 reinicio32 hdr recuperar`. Volver: `~/Desktop/volver32.command`.

Cambia: `f782ee4e` (Minecraft: las notas no bloquean en una tubería llena) y `c8d9b590` (rotación: puntero y clics giran con la imagen).

## Al arrancar, en orden

1. Base (sin abrir apps): hashes, boot-args, Xid, pánicos, `hash_mismatch`.
2. Dormir y despertar, con audio.
3. Girar 90° y 180° en Pantallas: el clic cae donde apunta; volver a Estándar.
4. Minecraft normal y con Smooth Motion (con SKLauncher cerrado): `open -a sklauncher --env NVPRESENT_ENABLE_SMOOTH_MOTION=1 --env NVG_VKAPPS_STATS=1` (sin probar).
5. Strata: cargar un modelo, sin cuadros negros.
6. Apps de motores (`~/Desktop/Motores-nuevos` y `~/Desktop/Motores`), de una en una: la primera vez descargan CUDA (varios GB); chatear y Detener. Errores en `~/Library/Logs/xnu-nvg-*.log`.
7. Las últimas, con Isaac delante: `sh ~/xnu-nvg-work/recuperacion-app.sh` y, solo si pasa, `sh ~/xnu-nvg-work/recuperacion.sh probar`.

## Probado sobre reinicio32 (no se repite salvo que cambie su código)

- **Bien:** arranque, Pantallas y HDR en todas las frecuencias (Isaac), tanda de CUDA y OptiX (58 PASS; la cola compartida CUDA-Vulkan no la trae el driver de NVIDIA), borrado de VRAM, DLSS en MetalTest (16/0), Smooth Motion instalado (480 presentadas por 240), vídeo H.264/HEVC, Vulkan por el cargador, llama.cpp con Vulkan (`k1-results/reinicio32-bateria`, `k1-results/cuda-20261225-r32`).
- **Falla:** Minecraft no arrancaba y los clics no giraban (arreglos en reinicio34); tanda 81/1/11 (WindowServer al 25 % de CPU en reposo, umbral 20 %, sin repetir).
- **No verificado:** dormir, recuperación con fallo real, Brave (falló el guion de prueba).

## Probado sobre reinicio30 (25-dic, `k1-results/reinicio30-post`)

- **Bien:** arranque, Pantallas carga, H.264 en Brave y QuickTime (Isaac), 0 Xid.
- **Falla:** opción HDR ausente; recuperación (`probar`: WindowServer cayó dentro del driver de NVIDIA y la sesión volvió sola en 3 s).

## Antes, sobre reinicio28

Batería completa en `k1-results/reinicio28-bateria`; CUDA 45/47 en `k1-results/cuda-20261225-r28`. Sigue sin arreglo: cuadros negros en Strata y 4 conexiones al RM tras OptiX.

Lo demás que falta: [PENDIENTES.md](PENDIENTES.md). Los cierres por `hash_mismatch` del 23-dic eran de RestrictEvents (`revcpu=0`; `docs/AUDITORIA-MEMORIA-GPU.md`).
