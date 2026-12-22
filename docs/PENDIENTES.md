# Pendientes (22-dic-2026, 09:35Z)

Lista viva de lo que falta. El detalle fila a fila sigue en [AUDITORIA-REFERENCIA.md](AUDITORIA-REFERENCIA.md), las
decisiones en [DECISIONES-22DIC.md](DECISIONES-22DIC.md) y la lista antigua en [historico/PENDIENTES.md](historico/PENDIENTES.md).

Arranque actual: reinicio17 (final56, 620.85.02). Tanda instalada 78 PASS, 1 FAIL (M27, de tiempo), 11 SKIP, 0 Xid, sin pánicos.

**Cerrado hoy:** tile shading (también MSAA), convolución de MPSGraph (15/15), las 7 librerías CUDA opcionales (con cuDNN),
compilación sin fin de shaders Metal, nombre de la GPU y Asphalt 8.

**Fallos abiertos:**
- **Cuelgue del Mac al activar NMHDA** (audio HDMI, 08:27Z, `debug.nmhda_on=1`). Fuera de la v0.1.0 (5db038b6). No activarlo hasta tener arreglo. El sonido por HDMI sigue sin funcionar.
- **Terminal no redibuja el texto nuevo.** Arreglo en NVGA (09917926), sin verificar: entra en reinicio18 con la prueba `39-acc-f4`.

## A. Se puede cerrar en la nube

| Qué | Hilo |
|---|---|
| Preparar reinicio18 (Terminal, registro limitado, contadores 8879209a, tile MSAA, PolyStrata; NMHDA solo si hay arreglo) | Cerrar el reinicio único |
| Causa y arreglo del cuelgue de NMHDA | Completar audio HDMI y pantalla |
| PolyStrata (reinicio18, con GPU): validar 0x1204 y exp2/MUFU (flash MMA); repetir `gemv_parity` (en CPU el traductor da bien, `tools/oraculo-cpu`); muestra del proceso cuando `poly_mm_m3` no termina | Superar el Metal de la referencia | sin validar físicamente |
| Safari con GPU: probar `sudo metal/install/nvgmetal_safari.sh install` (opt-in, sin probar, necesita Filesystem Protections desactivadas) | Superar el Metal de la referencia | solo en el Mac |
| PolyStrata en Intel Mac: setup | Portar PolyStrata a Mac Intel |
| CUPTI (compila en CI; sin probar en GPU) y guía de otros motores | Completar las librerías de CUDA |
| Pestañas de Brave, recuperación de GPU, rendimiento y arquitectura | Recuperar la GPU tras un fallo real |
| ccache para RM+UVM y puntos 4 a 6 de la auditoría externa | Auditar el proyecto para optimizarlo |
| Anotar las decisiones | Llevar el registro de decisiones |
| Presentar la IOSurface sin el blit extra (PC3) | sin hilo |
| Limpieza de código: PC2 (con PA6 paso 2), PC10 (borrar opt-in), PC11 (partir `air2nvvm.cpp`, mover `.py`) | hilos sobre esos ficheros |
| Fallos sueltos de `metal/core/test_core.sh` en CI (e497558, 47f65b9), sin revisar | sin hilo |
| Borrar las ramas `claude/{cuda-libs1,cuda-libs2,f4-sonda,mfx-mask,polystrata-repros,project-thread-8civ7w,prueba-firma,tile-msaa}` (ya traído lo útil, 22-dic) | Isaac |
| RTD3/GC6 y ACPI (PB20), P3 | sin hilo |

## B. Solo se verifica en el Mac

| Qué | Nota |
|---|---|
| Terminal (`39-acc-f4`), contadores de copia directa y tile MSAA instalado | reinicio18 |
| NMHDA y sonido por HDMI | con el arreglo, en reinicio18 |
| Encender de uno en uno HiDPI (F7), color (F13), HDR10 (F6) y recuperación en WindowServer | con Isaac |
| CUPTI en GPU; repetir CUDA y DPMS en este arranque | |
| Pestañas de Brave (ráfaga), Angry Birds con `NVGVIDEO_HOST=2` activo confirmado | |
| Prueba del instalador v0.1.0 (`xnvg`) | tras reinicio18 |
| Brillo por DDC/CI; desenchufar el monitor y arrancar sin él (F2, F3); gamma del login (F12) | código hecho |
| EDID provisional al despertar (F9) | sin código: hace falta el EDID real |
| Apagado de XnuNvgRM colgado (R1/PB16) y menús que no refrescaban | spindump si vuelve a pasar |
| No Man's Sky (malla y tinte) | al final |

## Esperan una decisión de Isaac

Licencia, publicar la v0.1.0, identidad visual, purga de las capturas en GitHub Support, traer o no la prueba de
`chatgpt/reflex2-desktop` (si la rama se borró, se da por cerrado) e instalar en el disco interno (tras un reinicio que salga bien).

## No validado físicamente (no cuenta como completo)

Regla de Isaac (22-dic): lo que no se pueda validar en su equipo (Ryzen 5 5500, RTX 5050, MSI MP242L) no está completo,
aunque tenga código.

| Qué | Falta |
|---|---|
| Multimonitor, surround, ELD, perfiles de color (F10, F11, U2) | otro monitor |
| Varias tarjetas gráficas (A8) | otra tarjeta |
| Más de 100 Hz: DSC y latch del flip (F4, F5) | monitor de más de 100 Hz |
| VRR | monitor con VRR |

## En pausa o descartado

- Tahoe y Metal 4 (PB5), inyección de fallos en pruebas host: más adelante.
- Descartado: laboratorio virtual, ASTC, Frame Generation.
