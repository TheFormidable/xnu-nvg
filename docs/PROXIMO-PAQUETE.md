# reinicio30, arrancado (25-dic 17:04Z)

Base (`k1-results/reinicio30-post`): PASS. Binarios y kexts del paquete, boot-args, 0 Xid/pánicos/`hash_mismatch`, WindowServer sin caídas, recuperación activada. **Pantallas carga.** **Regresión:** la opción HDR no aparece (`ee712a87` quitó HDR10 de IOFBTimingRange; lo lleva «Completar audio HDMI y pantalla»). H.264 validado por Isaac en Brave y QuickTime (`61d4d1a9`). Falta la recuperación. Siguiente paquete: `86819f59` (Pantallas + HDR, sin validar).

Antes de instalar la base era reinicio28. reinicio30 está en `build/reinicio30-usb` del Mac (desde `4fd2c2c4`, 34/34 en SHA256SUMS; `k1-results/reinicio30-pre`). Sustituye a reinicio29.

Instalar (lo hace Isaac, con la USB puesta): `~/xnu-nvg-work/wt-diario/tools/reinicio.sh instalar reinicio30 reinicio28 hdr recuperar`. Volver: `~/Desktop/volver28.command`.

| commit | qué | cómo se comprueba |
|---|---|---|
| `ee712a87` | Pantallas + HDR: el driver lista sus propios modos HDR10 | `hdr.sh ver` sin «NO admite HDR»; Ajustes → Pantallas carga; `hdr.sh` enciende y el registro no dice «refused» |
| `61d4d1a9` | plugin de vídeo: H.264 sale cuadro a cuadro (en Brave no salía ninguno) | vídeo H.264 en Brave avanza; QuickTime sin cuadros grises ni desordenados |
| `reinicio.sh ... recuperar` | deja la recuperación activada | la última, con Isaac: `sh ~/xnu-nvg-work/recuperacion.sh probar` |

## Al arrancar, en orden

1. Base (sin abrir apps): hashes, boot-args, Xid, pánicos, `hash_mismatch`.
2. Isaac abre Ajustes → Pantallas; luego `~/xnu-nvg-work/wt-diario/tools/pruebas/hdr.sh`.
3. H.264 en Brave y QuickTime.
4. La última, con Isaac delante: `sh ~/xnu-nvg-work/recuperacion.sh probar` (no `activar`, no tocar env.txt).

## Probado sobre reinicio28 (25-dic, sin Isaac)

- **Bien** (`k1-results/reinicio28-bateria`): tanda 82/0/11; codificar y decodificar H.264/HEVC con `avconvert`; Vulkan por el cargador Khronos; seis apps de Apple; cambio de Hz; apagar/encender pantalla; Brave WebGL2, WebGPU y HEVC; No Man's Sky hasta el menú. CUDA 45/47 y guía de motores entera (`k1-results/cuda-20261225-r28`). 0 Xid.
- **Falla:** Ajustes → Pantallas (arreglo en reinicio30); H.264 en Brave (arreglo en reinicio30); cuadros negros en Strata al cargar un modelo (sin causa); OptiX deja 4 conexiones al RM sin explicar (el otro fallo, el denoiser, era de la copia de pruebas).
- **No verificado:** cómo se ve el HDR y cómo se oye el audio; motores por Vulkan/Metal (los instalados son CUDA); Minecraft (no instalado); dormir y recuperación con fallo real (necesitan a Isaac).

Lo demás que falta: [PENDIENTES.md](PENDIENTES.md). Los cierres por `hash_mismatch` del 23-dic eran de RestrictEvents (`revcpu=0`; `docs/AUDITORIA-MEMORIA-GPU.md`).
