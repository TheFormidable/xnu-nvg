# Próximo paquete: reinicio27, empaquetado sin instalar

Base instalada: reinicio26. reinicio27 está en `build/reinicio27-usb` del Mac (compilado desde `74bfd6e0`, 25-dic, sin GPU; 34/34 en SHA256SUMS; resumen en `k1-results/reinicio27-pre`). No está instalado. Trae todos los arreglos del driver hasta ese commit.

## Instalar y volver (con la USB puesta)

```sh
~/xnu-nvg-work/wt-diario/tools/reinicio.sh instalar reinicio27 reinicio26 safari hdr
```

Volver a reinicio26 (o `~/Desktop/volver26.command`):

```sh
~/xnu-nvg-work/wt-diario/tools/reinicio.sh instalar reinicio27 reinicio26 vuelta
```

## Qué cambia frente a reinicio26 (nada validado instalado)

| commit | qué | cómo se comprueba |
|---|---|---|
| `6f6a6b7d` | Pantallas con HDR: la copia HDR10 del modo nativo se lista en lugar del modo simple | Ajustes → Pantallas carga; 1080p60 no se ve lavado |
| `79fc0ed` | Codificador HEVC (`avconvert` fallaba con -16103; causa probable) | `avconvert` con PresetHEVC1920x1080; si falla, registro de `org.xnu-nvg.nvgvideo` |
| `303810d1` | air2nvvm: MPS Lanczos | **PASS en la tarjeta** (25-dic, sin instalar); repetir instalado con la tanda 50 |
| `436d44b7`, `4bfa6bf6` | Audio HDMI encendido solo tras iniciar sesión; «vuelta» lo quita | `tail /Library/Logs/xnvg-audio.log` y sonido |
| `602f5baa` | Recuperación: `activar` reinicia el Mac y `probar` exige `NVG_RECOVER` leído | `tools/pruebas/recuperacion.sh`, solo con Isaac |
| `86013389` | NVGA: el aviso de escritura de CPU sale espaciado | tamaño del registro |
| `5b0504e7`, `e8ccaf56` | Brave lento: reutiliza semáforos de timeline y pide el estado de varias superficies en una llamada (kext NVGA y bundle) | `tools/pestanas/traza.sh` gpu y ganesh frente a `k1-results/brave-fps-r26`; sin «NVGA without the state of several planes», cuadros negros ni Xid |
| `d08efbcd` | air2nvvm: tile shading con MSAA 2x | en la tarjeta sin instalar: `nvgmetal_tile` 6/6 |
| `7cffa025` | HDMI: el cambio de modo no se queda esperando; un EDID malformado no sustituye a una pantalla buena | cambiar Hz; desenchufar y enchufar el HDMI |
| `41871918` | Recuperación: los punteros de CPU de la app sobreviven a la reconstrucción y se cierra una carrera | `rebuild_core_probe` 28/28 en la tarjeta; en el escritorio solo con Isaac: `recuperacion.sh activar` y luego `probar` |
| paso `safari` (opcional, sí de Isaac 25-dic) | Copia NVGMetal en Preboot para que Safari tenga GPU; si falla no aborta; `vuelta` la quita. Filesystem Protections ya está apagado en el Mac | `bash metal/install/nvgmetal_safari.sh status` y WebGL en Safari |

## Al arrancar, en orden

1. En otra ventana: `~/xnu-nvg-work/wt-diario/tools/ramhash/vigilar.sh 120`.
2. Base: hashes, boot-args (`nvgfbhdr=1`, `revcpu=0`), Xid, pánicos, `hash_mismatch`.
3. Pantallas con HDR, `avconvert`, `mpslanczos`, registro de audio, Brave, cambio de Hz, Safari (WebGL) y la tanda de CUDA (pide el visto bueno de Isaac para ese arranque; `CHECK PASS CUDA vk-again` y «recursos» sin FAIL).
4. Solo con Isaac delante: sonido, desenchufar HDMI, dormir con audio, recuperación.

Sigue sin arreglo: tras un Xid con la recuperación apagada la sesión queda en negro; el ratón USB no siempre vuelve al despertar.

## Comprobado en reinicio26 (24-dic)

- Arranque limpio; `ramhash` «MAL: 0» con `revcpu=0`. Tanda 82/1/12 (solo `mpslanczos`). `test_core.sh` PASS.
- Pantalla apagar/encender 3/3, gamma, vídeo H.264 y HEVC, 99 → 60 → 99 Hz: PASS.
- Audio HDMI: se oyó por el monitor.
- Dormir y despertar: GPU bien. Ratón USB: una vez no volvió solo.
- Recuperación: prueba no válida (el cierre de sesión no reinició WindowServer).

Los cierres por `hash_mismatch` del 23-dic eran de RestrictEvents y no del driver: se evitan con `revcpu=0` (`docs/AUDITORIA-MEMORIA-GPU.md`).
