# Próximo paquete: **reinicio37** (compilado, sin instalar)

Desde `214a3921` (recompilado con el arreglo del DUP de `glff`, sin validar que sea la causa); solo cambia userland (NVGMetal, `libnvg_abi`, Vulkan, vídeo, GL); los 5 kexts son idénticos a reinicio36. Sin instalar, con su bundle: `llena.sh` sin datos erróneos ni caídas, 0 Xid; sin llenar, tile/texturas/render 5/5 (`k1-results/reinicio37-pre`, `reinicio37b-pre`: además `glff` 50/50).

```
cd ~/xnu-nvg-work/wt-diario && sudo XNVG_HDR=si XNVG_HIDPI=no XNVG_SAFARI=no XNVG_CUDA=no tools/xnvg instalar build/reinicio37-usb
```

Volver: `sudo xnvg volver` (o `~/Desktop/volver36.command`).

Tras arrancar, en orden: hashes y 0 Xid, `dura.sh --cuda` con Isaac, repetir `metal-tile` con la memoria llena, cursor y audio HDMI a ojo.

Base instalada: **reinicio36** (desde `40b7627e`, `xnvg instalar`). **Aún no es el release**: la prueba dura da NO APTO.

## Probado sobre reinicio36 (26-dic, `k1-results/reinicio36-post` y `reinicio36-dura`)

- **Bien:** instalación con el instalador real, 0 Xid, prueba corta 77/0/11, tanda 82/0/11, recuperación armada sin `env.txt` (sin fallo 9/9), Smooth Motion por defecto, vídeo, Vulkan, Brave.
- **Prueba dura (2 h, `--cuda`): NO APTO, 158/12/22**, 0 Xid, WindowServer sin reiniciar. Con las 12 cargas a la vez la VRAM se llena (7,5–7,7 GB) y 11 cargas se retiran en 2 min. Sin error de memoria fallan `metal-texturas`, `metal-tile` y `opengl` (a investigar). El fallo de VideoToolbox era de la prueba (`e9dea1e`: PASS 90/90).
- **Dura 10 min (`--cuda`): NO APTO, 162/9/22**, 0 Xid (`reinicio36-dura10`, `reinicio36-llena2`): datos erróneos solo con el freno de VRAM (imágenes en RAM).
- **Arreglo validado sin instalar** (`dee7dfba` + `4c42cf61`, bundle aparte): 0 datos erróneos en todas las fases de `llena.sh` (`reinicio36-llena-abi`). Quedan caídas por dispositivo nulo con las sondas juntas (mesh y texturas).

## Pendiente antes de publicar

1. Dura completa sobre reinicio37. Abiertos en PENDIENTES: `glff` (1 cierre en 86) y `hevc_4k` sin VRAM (error limpio).
2. ~~Cursor y audio HDMI~~: validados por Isaac en reinicio37 (27-dic).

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
