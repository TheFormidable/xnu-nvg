# Próximo paquete: reinicio32 (candidato a presentar), compilado sin instalar

Base instalada: **reinicio30**. reinicio32 está en `build/reinicio32-usb` del Mac (desde `8a2176fa`, 35/35; `k1-results/reinicio32-pre`). Sustituye a reinicio31.

Instalar (lo hace Isaac, con la USB puesta): `~/xnu-nvg-work/wt-diario/tools/reinicio.sh instalar reinicio32 reinicio30 hdr recuperar`. Volver: `~/Desktop/volver30.command` (queda sin HDR).

Trae: Pantallas + HDR (`86819f59`); recuperación (`c7e175766`, `0644293f`, `4a67a135`); DLSS Frame Generation, Ray Reconstruction y Smooth Motion (`aaef035`; Smooth Motion apagado salvo `NVPRESENT_ENABLE_SMOOTH_MOTION=1`); registro de Strata (`dbc95e97`) y rodeo de los cuadros negros (`d1efc989`: apaga el dibujo acelerado de WebKit en todas las apps; `vuelta` lo restaura).

## Al arrancar, en orden

1. Base (sin abrir apps): hashes, boot-args, Xid, pánicos, `hash_mismatch`, audio HDMI solo.
2. Isaac: Ajustes → Pantallas (interruptor HDR, sin `_defaultMode is nil`) y `~/xnu-nvg-work/wt-diario/tools/pruebas/hdr.sh`.
3. Isaac: dormir y despertar, con audio; girar la pantalla 90° y volver.
4. Strata: cargar un modelo, sin cuadros negros (con el rodeo).
5. Isaac: Minecraft con Vulkan (SKLauncher).
6. llama.cpp con Vulkan: `sh ~/xnu-nvg-work/vulkan-motor/probar.sh`.
7. Frame Generation: `cd ~/xnu-nvg-work/k1/metaltest-src && ./run.sh --dlss` (HDR FP16 sale SKIP o FAIL: límite de NVIDIA).
8. Smooth Motion (unas 480 presentadas por 240 enviadas): `cd ~/xnu-nvg-work/wt-diario && clang -fobjc-arc -I vendor-local/Vulkan-Headers/include native/wsi/vkpresent_probe.m -framework Cocoa -framework QuartzCore -o /tmp/vkpresent_probe && NVPRESENT_ENABLE_SMOOTH_MOTION=1 NVG_VKAPPS_STATS=1 /tmp/vkpresent_probe /Library/GPUBundles/xnu-nvg-vk/libvulkan.1.dylib 240 30`
9. Tanda de CUDA y OptiX (visto bueno de Isaac por arranque).
10. Las últimas, con Isaac delante: `sh ~/xnu-nvg-work/recuperacion-app.sh` (bien: `NVGMETAL_RECOVER PASS`, mismo WindowServer) y, solo si pasa, `sh ~/xnu-nvg-work/recuperacion.sh probar`.

Sin guion todavía: comprobar el borrado de VRAM entre procesos.

## Lo que no está validado

HDR instalado; recuperación con fallo real; Smooth Motion instalado; Frame Generation solo en bundle de prueba. Cuadros negros en Strata: rodeo, sin causa en el driver.

## Para el siguiente reinicio (reinicio34, sin compilar aún)

Entra: `f782ee4e` (Minecraft: las notas no bloquean; ya compilado solo como userland en `build/reinicio33-usb`), `c8d9b590` (rotación: puntero y clics) y lo que salga de las pruebas de reinicio32. Además de lo pendiente de reinicio32 (dormir, Strata, DLSS instalado, borrado de VRAM, recuperación), probar: las apps de doble clic de `~/Desktop/Motores-nuevos` (Ollama.app, llama.cpp.app: la primera vez piden descargar CUDA, varios GB; chatear y cerrar), Minecraft con Smooth Motion, y girar 90° y 180° con los clics en su sitio.

## Probado sobre reinicio30 (25-dic, `k1-results/reinicio30-post`)

- **Bien:** arranque, Pantallas carga, H.264 en Brave y QuickTime (Isaac), 0 Xid.
- **Falla:** opción HDR ausente; recuperación (`probar`: WindowServer cayó dentro del driver de NVIDIA y la sesión volvió sola en 3 s).

## Antes, sobre reinicio28

Batería completa en `k1-results/reinicio28-bateria`; CUDA 45/47 en `k1-results/cuda-20261225-r28`. Sigue sin arreglo: cuadros negros en Strata y 4 conexiones al RM tras OptiX.

Lo demás que falta: [PENDIENTES.md](PENDIENTES.md). Los cierres por `hash_mismatch` del 23-dic eran de RestrictEvents (`revcpu=0`; `docs/AUDITORIA-MEMORIA-GPU.md`).
