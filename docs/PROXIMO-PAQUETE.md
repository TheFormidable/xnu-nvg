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
| Safari con GPU | **No quedó puesto**: la copia en Preboot no está tras arrancar |
| Brave, desplazamiento con GPU (`k1-results/brave-fps-r27`) | 20 → 54 fps, sin Xid; cuadros negros sin comprobar |

Falta: tanda de CUDA (visto bueno de Isaac para este arranque), recuperación con fallo real (solo con Isaac).

## Qué irá en reinicio28

| commit | qué | cómo se comprueba |
|---|---|---|
| `9f0c4266` | Pantallas con HDR: los modos del panel llevan Default y vuelve el 1080p60 (kext NVGFramebuffer) | Ajustes → Pantallas carga, hay 60 Hz y no se ve lavado |
| pendiente | Safari: volver a poner la copia en cada arranque | `bash metal/install/nvgmetal_safari.sh status` tras reiniciar y WebGL en Safari |

## Instalar y volver

Se escriben aquí al compilar reinicio28. Volver de reinicio27 a reinicio26: `~/Desktop/volver26.command`.

Sigue sin arreglo: tras un Xid con la recuperación apagada la sesión queda en negro; el ratón USB no siempre vuelve al despertar.

Los cierres por `hash_mismatch` del 23-dic eran de RestrictEvents y no del driver: se evitan con `revcpu=0` (`docs/AUDITORIA-MEMORIA-GPU.md`).
