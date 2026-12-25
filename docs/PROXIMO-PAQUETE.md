# Próximo paquete: reinicio28, compilado sin instalar

Base instalada: **reinicio27** (compilado desde `74bfd6e0`), arrancado el 25-dic. reinicio28 está en `build/reinicio28-usb` del Mac (compilado desde `1244e43f`, 33/33 en SHA256SUMS; `k1-results/reinicio28-pre`).

## Comprobado en reinicio27

Registro: `k1-results/reinicio27-post`.

| qué | resultado |
|---|---|
| Arranque (9 binarios, boot-args, Xid, pánicos, `hash_mismatch`) | PASS |
| Cambio de Hz 99,63 ↔ 59,88 | PASS |
| `avconvert` a HEVC | PASS |
| `mpslanczos` (tanda 50) | PASS 17/17 |
| `nvgmetal_tile`, con MSAA 2x | PASS 6/6 |
| Audio HDMI encendido solo | PASS |
| Recuperación sin fallo provocado (`rebuild_core_probe`) | PASS 28/28 |
| Ajustes → Pantallas con HDR | **FAIL** («Recopilando datos») |
| Safari con GPU | **No verificado** y aparcado (Isaac, 25-dic): el paso `safari` falla, Preboot no deja escribir ahí |
| Prueba larga, 4 rondas de la tanda (`k1-results/reinicio27-estres`) | PASS 82/0/11, sin Xid ni fugas; assert NVRM `gpu_vaspace.c:1801` 3 veces sin efecto |
| No Man's Sky (`k1-results/reinicio27-nms`) | sin errores; pico 7,2 GB de VRAM; fps bajos en ultra |
| Dormir y despertar, con sonido al volver (con Isaac) | PASS |
| Brave, desplazamiento con GPU (`k1-results/brave-fps-r27`) | 20 → 54 fps, sin Xid. **Cerrado** (Isaac, 25-dic: aprobado como listo) |

CUDA: `vk-again` PASS; la tanda entera no se repitió. Recuperación con fallo real: **NO PROBADA** (411 buffers sin copia de WindowServer); queda activada.

## Qué irá en reinicio28

| commit | qué | cómo se comprueba |
|---|---|---|
| `9f0c4266` | Pantallas con HDR: los modos del panel llevan Default y vuelve el 1080p60 (kext NVGFramebuffer) | Ajustes → Pantallas carga, hay 60 Hz y no se ve lavado |
| `c2ed7b5c` | HDR10: NVKMS rechazaba el modo (kext NVGFramebuffer) | `tools/pruebas/hdr.sh`: el monitor avisa HDR y el registro no dice «refused at validation» |
| `b4c0549f`, `4f729f9c` | Recuperación: reconstruir con los buffers sin copia de WindowServer (solo NVGMetal; `rebuild_core_probe` 39/39 en la tarjeta) | `sh ~/xnu-nvg-work/recuperacion.sh probar`, solo con Isaac y la última; `reinicio.sh instalar` conserva `NVG_RECOVER=1` si ya está |
| `1244e43f` | Cuadros negros de Strata: diagnóstico en NVGA, sin cambiar el comportamiento | reproducirlos y volcar (hilo de Strata) |

## Instalar y volver

```sh
~/xnu-nvg-work/wt-diario/tools/reinicio.sh instalar reinicio28 reinicio27 hdr
```

Volver a reinicio27 (o `~/Desktop/volver27.command`):

```sh
~/xnu-nvg-work/wt-diario/tools/reinicio.sh instalar reinicio28 reinicio27 vuelta
```

**Arrancado 25-dic.** Base PASS (binarios, boot-args, sin Xid). Pantallas **FAIL**: el bit de modo por omisión solo lo lleva la copia HDR10, no el id 1 (`k1-results/reinicio28-post`).

## Batería sobre reinicio28 (25-dic, sin Isaac; `k1-results/reinicio28-bateria`)

PASS: tanda 82/0/11, vídeo H.264 y HEVC (codificar y decodificar), Vulkan por el cargador Khronos, seis apps de Apple, cambio de Hz, apagar/encender la pantalla, HDR por software (solo registro). FAIL: Pantallas (arreglo en reinicio29). 0 Xid, 0 `hash_mismatch`, WindowServer sin reinicios. No verificado: cómo se ve el HDR.

## reinicio29, compilado sin instalar (desde `d4ba3173`, 33/33; `k1-results/reinicio29-pre`)

| commit | qué | cómo se comprueba |
|---|---|---|
| `ee712a87` | Pantallas + HDR: el driver lista sus propios modos HDR10 en vez de anunciarlo en IOFBTimingRange | `hdr.sh ver` sin «NO admite HDR»; Ajustes → Pantallas carga; `hdr.sh` enciende y el registro no dice «refused» |
| `tools/reinicio.sh ... recuperar` | deja la recuperación activada al instalar | la última, con Isaac: `sh ~/xnu-nvg-work/recuperacion.sh probar` |

Instalar: `tools/reinicio.sh instalar reinicio29 reinicio28 hdr recuperar`. Volver: `~/Desktop/volver28.command`.

Al arrancar: (1) base y errores, sin abrir apps; (2) Isaac abre Ajustes → Pantallas; (3) `tools/pruebas/hdr.sh`; (4) cuadros negros de Strata, si salen; (5) la última, con Isaac: `sh ~/xnu-nvg-work/recuperacion.sh probar` (no `activar`, no tocar env.txt). En reinicio28 la recuperación no estaba: Isaac había corrido `quitar` antes de instalar.

## Al arrancar, en orden

1. Base (sin abrir apps): hashes, boot-args (`nvgfbhdr=1`, `revcpu=0`), Xid, pánicos, `hash_mismatch`.
2. Isaac abre Ajustes → Pantallas; luego `~/xnu-nvg-work/wt-diario/tools/pruebas/hdr.sh`.
3. Cuadros negros de Strata, si salen: volcado (hilo de Strata).
4. La última, con Isaac delante: `sh ~/xnu-nvg-work/recuperacion.sh probar`.

Sigue sin arreglo: tras un Xid con la recuperación apagada la sesión queda en negro; el ratón USB no siempre vuelve al despertar.

Los cierres por `hash_mismatch` del 23-dic eran de RestrictEvents y no del driver: se evitan con `revcpu=0` (`docs/AUDITORIA-MEMORIA-GPU.md`).
