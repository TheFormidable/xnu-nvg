# Próximo paquete: reinicio27, empaquetado sin instalar

Base instalada: reinicio26. reinicio27 está en `build/reinicio27-usb` del Mac (compilado con `9d1dbc86`, 25-dic, sin GPU; 34/34 en SHA256SUMS; registro en `k1-results/reinicio27-pre`). No está instalado.

## Instalar y volver (con la USB puesta)

```sh
~/xnu-nvg-work/wt-diario/tools/reinicio.sh instalar reinicio27 reinicio26 hdr
```

Volver a reinicio26 (o `~/Desktop/volver26.command`):

```sh
~/xnu-nvg-work/wt-diario/tools/reinicio.sh instalar reinicio27 reinicio26 vuelta
```

## Qué cambia frente a reinicio26 (nada validado todavía)

| commit | qué | cómo se comprueba |
|---|---|---|
| `6f6a6b7d` | Pantallas con HDR: la copia HDR10 del modo nativo se lista en lugar del modo simple | Ajustes → Pantallas carga; 1080p60 no se ve lavado |
| `79fc0ed` | Codificador HEVC (`avconvert` fallaba con -16103; causa probable) | `avconvert` con PresetHEVC1920x1080; si falla, registro de `org.xnu-nvg.nvgvideo` |
| `303810d1` | air2nvvm: MPS Lanczos | **PASS en la tarjeta** (25-dic, sin instalar); repetir instalado con la tanda 50 |
| `436d44b7`, `4bfa6bf6` | Audio HDMI encendido solo tras iniciar sesión; «vuelta» lo quita | `tail /Library/Logs/xnvg-audio.log` y sonido |
| `602f5baa` | Recuperación: `activar` reinicia el Mac y `probar` exige `NVG_RECOVER` leído | `tools/pruebas/recuperacion.sh`, solo con Isaac |
| `86013389` | NVGA: el aviso de escritura de CPU sale espaciado | tamaño del registro |
| `5b0504e7` | NVGMetal reutiliza los semáforos de timeline (Brave lento) | `tools/pestanas/traza.sh`, modos gpu y ganesh; sin Xid ni cuelgues |

## Al arrancar, en orden

1. En otra ventana: `~/xnu-nvg-work/wt-diario/tools/ramhash/vigilar.sh 120`.
2. Base: hashes, boot-args (`nvgfbhdr=1`, `revcpu=0`), Xid, pánicos, `hash_mismatch`.
3. Pantallas con HDR, `avconvert`, `mpslanczos`, registro de audio.
4. Solo con Isaac delante: sonido, dormir con audio, recuperación.

Para el paquete posterior a reinicio27: `e8ccaf56` (Brave, segunda parte; cambia el kext NVGA y el bundle; CI en verde, sin validar). Medir antes reinicio27 y luego éste con `tools/pestanas/traza.sh` gpu y ganesh frente a `k1-results/brave-fps-r26`; no debe salir «NVGA without the state of several planes», sin cuadros negros ni Xid.

También para el posterior a reinicio27: `d08efbcd` (air2nvvm, tile shading con MSAA 2x; en la tarjeta sin instalar: `nvgmetal_tile` 6/6 y `mpslanczos` PASS).

También para el posterior a reinicio27: `41871918` (recuperación; runtime y NVGMetal nuevos; `rebuild_core_probe` 28/28 en la tarjeta sin fallo provocado). La prueba en el escritorio, solo con Isaac: `recuperacion.sh activar` y luego `probar`.

Sigue sin arreglo: tras un Xid con la recuperación apagada la sesión queda en negro; el ratón USB no siempre vuelve al despertar. CUDA y Basalt en pausa.

## Comprobado en reinicio26 (24-dic)

- Arranque limpio; `ramhash` «MAL: 0» con `revcpu=0`. Tanda 82/1/12 (solo `mpslanczos`). `test_core.sh` PASS.
- Pantalla apagar/encender 3/3, gamma, vídeo H.264 y HEVC, 99 → 60 → 99 Hz: PASS.
- Audio HDMI: se oyó por el monitor.
- Dormir y despertar: GPU bien. Ratón USB: una vez no volvió solo.
- Recuperación: prueba no válida (el cierre de sesión no reinició WindowServer).

## Corrupción de RAM del 23-dic

**Causa hallada** (`a76f6f9`, `docs/AUDITORIA-MEMORIA-GPU.md`): no es el driver ni la RAM. RestrictEvents (`revcpu=1`, nombre de la CPU) escribe en una página cargada de `dyld_shared_cache_x86_64h` (+`0xe5bc000`). Isaac dijo sí (24-dic): `tools/reinicio.sh instalar` pone `revcpu=0` en los boot-args de la USB (también con «vuelta»). Validar: `tools/ramhash/vigilar.sh 120`, abrir «Acerca de este Mac» y `system_profiler`; todo «MAL: 0».
