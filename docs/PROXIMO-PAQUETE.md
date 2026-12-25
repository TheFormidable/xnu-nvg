# Próximo paquete: reinicio28, sin compilar todavía

Base instalada: **reinicio27** (compilado desde `74bfd6e0`), arrancado el 25-dic. Se espera a que no quede nada que probar sobre él.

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

## Instalar y volver

Se escriben aquí al compilar reinicio28. Volver de reinicio27 a reinicio26: `~/Desktop/volver26.command`.

Sigue sin arreglo: tras un Xid con la recuperación apagada la sesión queda en negro; el ratón USB no siempre vuelve al despertar.

Los cierres por `hash_mismatch` del 23-dic eran de RestrictEvents y no del driver: se evitan con `revcpu=0` (`docs/AUDITORIA-MEMORIA-GPU.md`).
