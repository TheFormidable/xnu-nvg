# Próximo paquete: reinicio31 (candidato), compilado sin instalar

Base instalada: **reinicio30**. reinicio31 está en `build/reinicio31-usb` del Mac (desde `c7e17576`, 33/33; `k1-results/reinicio31-pre`).

Instalar (lo hace Isaac, con la USB puesta): `~/xnu-nvg-work/wt-diario/tools/reinicio.sh instalar reinicio31 reinicio30 hdr recuperar`. Volver: `~/Desktop/volver30.command` (queda sin HDR).

| commit | qué | cómo se comprueba |
|---|---|---|
| `86819f59` | Pantallas + HDR: HDR10 de vuelta y ajuste de monitor hdr-policy | `hdr.sh ver` admite HDR; Ajustes → Pantallas carga con el interruptor; sin `_defaultMode is nil` |
| `dbc95e97` | registro de Strata (sin arreglo de fondo) | `defaults delete ai.strata.desktop WebKitDebugAcceleratedDrawingEnabled`, reabrir Strata y `sh ~/xnu-nvg-work/cazar_negro.sh` cargando el modelo |
| `c7e175766` | recuperación: los buffers sin copia se reimportan desde un mapeo propio (validado sin fallo, 46/0) | la última, con Isaac: `recuperacion.sh probar` deja las ventanas, sin pedir iniciar sesión |

## Al arrancar, en orden

1. Base (sin abrir apps): hashes, boot-args, Xid, pánicos, `hash_mismatch`.
2. Isaac: Ajustes → Pantallas (interruptor HDR) y `~/xnu-nvg-work/wt-diario/tools/pruebas/hdr.sh`.
3. Dormir y despertar, con audio.
4. Minecraft con Vulkan (SKLauncher).
5. Strata (fila de arriba).
6. Motores por Vulkan: llama.cpp compilado (`~/xnu-nvg-work/vulkan-motor`), sin probar: `sh ~/xnu-nvg-work/vulkan-motor/probar.sh`.
7. La última, con Isaac delante: `sh ~/xnu-nvg-work/recuperacion.sh probar`.

## Probado sobre reinicio30 (25-dic, `k1-results/reinicio30-post`)

- **Bien:** arranque, Pantallas carga, H.264 en Brave y QuickTime (Isaac), 0 Xid.
- **Falla:** opción HDR ausente; recuperación (`probar`: WindowServer cayó dentro del driver de NVIDIA y la sesión volvió sola en 3 s).

## Antes, sobre reinicio28

Batería completa en `k1-results/reinicio28-bateria`; CUDA 45/47 en `k1-results/cuda-20261225-r28`. Sigue sin arreglo: cuadros negros en Strata y 4 conexiones al RM tras OptiX.

Lo demás que falta: [PENDIENTES.md](PENDIENTES.md). Los cierres por `hash_mismatch` del 23-dic eran de RestrictEvents (`revcpu=0`; `docs/AUDITORIA-MEMORIA-GPU.md`).
