# Pendientes (22-dic-2026)

Lista viva de lo que falta. El detalle fila a fila sigue en [AUDITORIA-REFERENCIA.md](AUDITORIA-REFERENCIA.md); la lista
antigua está en [historico/PENDIENTES.md](historico/PENDIENTES.md).

Fuentes: hilos del proyecto (los recientes, mensaje final; los anteriores al 15-dic, releídos uno a uno por su final y contrastados con el
código), auditoría, README, CHANGELOG, `k1-results` de reinicio15, CI y memoria. "Sin confirmar" = no comprobado
hoy. No se usó la GPU. Actualizado el 22-dic con las respuestas de Isaac: Asphalt 8 funciona.

## 1. Se puede hacer ya (arranque actual: reinicio15, 620.85.02)

| Qué | Hilo | Estado |
|---|---|---|
| Ray tracing (M36): movimiento, curvas, estructuras en heap, `intersection_query`, y anunciar `supportsRaytracing` | Superar el Metal de la referencia | en marcha; 44/44 en GPU |
| Shader de PolyStrata que deja a NVGMetal compilando sin fin (fallo del driver, aunque el port esté en pausa) | Arreglar la compilación eterna de shaders Metal | en marcha |
| MPSGraph aborta (símbolo duplicado); después textura nula e `intersect()` con tablas (PB7) | Acelerar el runtime | en marcha |
| Confirmar que `NVGVIDEO_HOST=2` estuvo activo en Angry Birds antes de dejarlo por defecto | Acelerar el runtime | Isaac no vio parpadeo; falta prueba de que estaba activo |
| CI que compila todo el driver | Hacer el driver fácil de instalar y usar | última ejecución de `compilar.yml` en verde (0b68788) |
| CI "Host tests": en verde desde 7e84355; fallos sueltos en `metal/core/test_core.sh` (e497558, 47f65b9), sin revisar | nadie | |
| Recuperación tras un fallo de GPU: probar con un Xid real y en WindowServer (`NVG_RECOVER=1`, M1/PB1) | nadie | sin validar |
| DLSS Ray Reconstruction y máscara reactiva en el puente MetalFX | nadie | RR solo en sonda |
| Sonido por HDMI: **no funciona** (probado por Isaac) | Arreglar el sonido por HDMI | NMHDA compilado y NVGFramebuffer listo; instalar y probar en reinicio16 (`kernel/audio/docs/AUDIO-00-diseno.md` §5) |
| Limpiar el repositorio (código y archivos sobrantes) | Limpiar el repositorio | en marcha |

## 2. Necesita reinicio (reinicio16)

Hilo "Cerrar el reinicio único": kexts compilados y revisados (182005f3); faltan bundle final52, NVGGL/NVGVideo, firma y comando.

| Qué | Hilo |
|---|---|
| Caché de shaders en apps con sandbox (Brave, "Nueva pestaña", 96af858f) y repetir `tools/pestanas`. La ráfaga de 8 pestañas sigue algo más lenta por otra causa sin identificar | Encontrar la lentitud al abrir pestañas |
| Copia de IOSurface sin intermedio en 620.85.02 (9206ff7d) y medir `page-on-ms` | Cerrar el reinicio único |
| Nombre "RTX 5050" en Información del sistema (29f9c789) | Cerrar el reinicio único |
| `-[MTLTexture swizzleKey]` e `importedLibraries` (PB6), sin compilar en el Mac | entra con el bundle |
| Quitar de `env.txt` los ajustes de diagnóstico (`NVG_LAZY_DEVICE`, `NVGVIDEO_HOST`, `NVG_RECOVER`, logs) — sin confirmar cuáles siguen | Cerrar el reinicio único |

## 3. Necesita a Isaac (o hardware)

| Qué | Nota |
|---|---|
| Probar brillo del monitor por DDC/CI | el bus se publica en reinicio15; el ajuste no consta probado |
| Desenchufar/enchufar el monitor y arrancar sin monitor (F2, F3) | código hecho, sin validar |
| Apagado/detach de XnuNvgRM que se colgaba (R1/PB16): spindump si vuelve a pasar | sin confirmar que siga |
| Menús o contenido que no se refrescaban hasta reabrir la app (11-dic) | sin confirmar que siga |
| Multimonitor, surround, ELD, perfiles de color (F10, F11, U2) y multi-GPU (A8) | sin probar: no hay otro monitor ni otra tarjeta |
| Monitor de más de 100 Hz: DSC y latch del flip (F4, F5), VRR | falta hardware |
| Decidir sobre `chatgpt/reflex2-desktop` (baja latencia): se recomendó traer solo la prueba de `VK_NV_low_latency2` (14-dic) | sin respuesta; nada integrado |
| Instalar en el disco interno (B1/B4) | preparado; "no por ahora" (17-dic) |

Pantalla: controles de color (F13) hechos sin probar en GPU; HiDPI (F7, `nvgfbhidpi=1`) hecho sin probar en GPU (recompila NVGDisplay y NVGFramebuffer); HDR (F6, `nvgfbhdr=1`) hecho sin probar en GPU; gamma de inicio de sesión (F12) falta verla; EDID provisional al despertar (F9) sin código. Detalle en `AUDITORIA-REFERENCIA.md`.

## 4. En pausa o al final

- PolyStrata en Mac Intel: en pausa (compila; no hace inferencia). Rama `experimental/macos-intel-cuda` del fork.
- No Man's Sky (rejilla de bloques y tinte morado): al final. Siguiente paso: qué textura lee el pase `GetHighLowZ`.
- Web: después del próximo reinicio que funcione.
- Más adelante: Tahoe y Metal 4 (PB5: campos privados de IOAccelerator sin confirmar), RTD3/GC6 (PB20), inyección de fallos en pruebas host.
- Descartado: tile shading/imageblocks (M14, S11), laboratorio virtual, ASTC, Frame Generation, GPU en Safari.

## 5. Limpieza (sin hilo)

- PC1 IOSurface solo P1 en VRAM; PC3 presentar la IOSurface sin blit extra (Zink ya quitado); PC5 retirar paginador opt-in; PC6 capas Linux duplicadas; PC7 código repetido;
  PC8 sacar traductor de `research/`; PC10 tabla única de interruptores `NVG_*`; PC11 terminar de partir `vfd.c`/`air2nvvm.cpp`.
- PC9: el árbol bajó de 1,4 GB a 625 MB (d6de726c).
- Ramas y PR #285: pendientes de que Isaac ejecute el comando del hilo «Limpiar el repositorio».
- `~/xnu-nvg` del Mac con conflictos sin resolver (nota del 21-dic).
