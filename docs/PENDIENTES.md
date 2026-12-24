# Pendientes (22-dic-2026, 09:35Z)

Lista viva de lo que falta. El detalle fila a fila sigue en [AUDITORIA-REFERENCIA.md](AUDITORIA-REFERENCIA.md), las
decisiones en [DECISIONES-22DIC.md](DECISIONES-22DIC.md) y la lista antigua en [historico/PENDIENTES.md](historico/PENDIENTES.md).

Arranque actual: reinicio17 (final56, 620.85.02). Tanda instalada 78 PASS, 1 FAIL (M27, de tiempo), 11 SKIP, 0 Xid, sin pánicos.

**Cerrado hoy:** tile shading (también MSAA), convolución de MPSGraph (15/15), las 7 librerías CUDA opcionales (con cuDNN),
compilación sin fin de shaders Metal, nombre de la GPU, Asphalt 8 y Terminal sin redibujar (reinicio18).

**Fallos abiertos:**
- **Cuelgue del Mac al activar NMHDA** (audio HDMI, reinicio17, 08:27Z, `debug.nmhda_on=1`). Fuera de la v0.1.0 (5db038b6) y de reinicio18; en reinicio19 NMHDA carga sin activar, sin probar. No activarlo hasta tener arreglo. El sonido por HDMI sigue sin funcionar.

## A. Se puede cerrar en la nube

| Qué | Hilo |
|---|---|
| Causa y arreglo del cuelgue de NMHDA | Completar audio HDMI y pantalla |
| PolyStrata (con GPU): validar 0x1204 y exp2/MUFU (flash MMA); repetir `gemv_parity` (en CPU el traductor da bien, `tools/oraculo-cpu`); muestra del proceso cuando `poly_mm_m3` no termina | Superar el Metal de la referencia | sin validar físicamente |
| Safari con GPU: probar `sudo metal/install/nvgmetal_safari.sh install` (opt-in, sin probar, necesita Filesystem Protections desactivadas) | Superar el Metal de la referencia | solo en el Mac |
| PolyStrata en Intel Mac: setup | Portar PolyStrata a Mac Intel |
| CUPTI no entrega registros en GPU (INVALID_DEVICE; causa sin determinar) | Completar las librerías de CUDA |
| Pestañas de Brave, recuperación de GPU, rendimiento y arquitectura | Recuperar la GPU tras un fallo real |
| ccache para RM+UVM y puntos 4 a 6 de la auditoría externa | Auditar el proyecto para optimizarlo |
| Anotar las decisiones | Llevar el registro de decisiones |
| Limpieza de código: PC2 (con PA6 paso 2), PC10 (borrar opt-in), PC11 (partir `air2nvvm.cpp`, mover `.py`) | hilos sobre esos ficheros |
| Fallos sueltos de `metal/core/test_core.sh` en CI (47f65b9, e497558, 010e151, 6e3779c): sin reproducir en la nube (22-dic); desde ahora el fallo deja sus últimas líneas como anotación del run (`gh api …/check-runs/<id>/annotations`) | esperar al próximo fallo |
| Borrar las ramas `claude/{cuda-libs1,cuda-libs2,f4-sonda,mfx-mask,polystrata-repros,project-thread-8civ7w,prueba-firma,tile-msaa}` (ya traído lo útil, 22-dic) | Isaac |
| PolyStrata CUDA genera a 49,9 t/s y llama.cpp a 54 t/s con Qwen3.5-9B Q4_K_M (RTX 5050, mismo prompt): medido 22-dic: real (+8,4%, IC95 8,2-8,6%), ambos al 100% de GPU y 130 W; memoria 88% contra 94%: son los kernels de decode de PolyStrata. Falta perfilarlos por kernel y mejorarlos (importante para Isaac) | Portar PolyStrata a Mac Intel |
| PolyStrata CUDA, tests en GPU: 60 de 248 con el código actual, fallan gemm_w16_parity y prefill_fused_iq_test_q2n (con el anterior también native_dense_parity, native_dense_types_parity, poly_bell_test); causa sin mirar. Comando para retomar en docs/MAC_INTEL_CUDA.md del fork (experimental/macos-intel-cuda) | Portar PolyStrata a Mac Intel |
| RTD3/GC6 y ACPI (PB20), P3 | sin hilo |

## B. Solo se verifica en el Mac

| Qué | Nota |
|---|---|
| Quitar y poner el cable HDMI, cambiar resolución y Hz | arreglo del cuelgue (58996c94) instalado desde reinicio20; confirmar en reinicio24 |
| No Man's Sky con MetalFX entra al mundo | arreglo 19dd6615 sin probar |
| Ajustes → Pantallas con HDR | arreglo 78ab027b sin instalar |
| Cuadros negros en Strata | sin causa |
| Tanda completa en reinicio24 | sin correr |
| NMHDA y sonido por HDMI | con el arreglo, en un reinicio posterior |
| Encender HiDPI (F7) y recuperación en WindowServer; validar HDR10 (encendido) | con Isaac |
| Repetir la tanda CUDA completa y DPMS en este arranque | |
| OpenGL sin el blit de Apple (PC3, `NVGGL_LAYER=1`, c84b4e34) | programado y compilado en el Mac de GitHub, no validado |
| Pestañas de Brave (ráfaga), Angry Birds con `NVGVIDEO_HOST=2` activo confirmado | |
| Prueba del instalador v0.1.0 (`xnvg`) | pendiente |
| Brillo por DDC/CI: validado a ojo el 22-dic (30→80→30; la relectura tras escribir 80 dio 30, sin explicar). Desenchufar el monitor y arrancar sin él (F2, F3); gamma del login (F12) | código hecho |
| EDID provisional al despertar (F9) | sin código: hace falta el EDID real |
| Apagado de XnuNvgRM colgado (R1/PB16) y menús que no refrescaban | spindump si vuelve a pasar |
| No Man's Sky (malla y tinte) | al final |
| CUDA sin cambios (`tools/xnvg-cuda`): Ollama compilado así, en la tarjeta | el ejemplo y llama.cpp sin modificar ya pasan en la tarjeta (23-dic, dos corridas en dos arranques); [OTROS-MOTORES.md](OTROS-MOTORES.md) |
| CUDA: código propio para la serie RTX 50 (sm_120, sm_120a) hecho con clang 20.1.7, en la tarjeta | el ejemplo y llama.cpp sin modificar, compilados con clang 23.1.7, ya pasan en la RTX 5050 con su código sm_120, el primer arranque está medido una vez y al generar van igual que los de sm_90, con las mismas capas (23-dic); falta ejecutar lo hecho con clang 20.1.7 (traerlo al Mac son 1,5 GB); [OTROS-MOTORES.md](OTROS-MOTORES.md#código-propio-para-la-serie-rtx-50-sm_120) |
| Basalt (experimental) en la tarjeta: saber por qué dos respuestas que deberían ser iguales no lo son y por qué tres pruebas de núcleos no dan el resultado exacto; probar su servidor | compila y genera en la RTX 5050 con el borrador acertando (23-dic, `basalt-bench`, una corrida: 60, 159 y 68 tokens por segundo); la carga del modelo grande ya no cuelga el escritorio; comparado con Strata y PolyStrata con el mismo modelo (23-dic, [tabla y límites](OTROS-MOTORES.md#basalt-strata-y-polystrata-con-el-mismo-modelo)); [OTROS-MOTORES.md](OTROS-MOTORES.md#basalt-experimental) |
| CUDA: repetir en la tarjeta la guía (ejemplo, `test-backend-ops`, Qwen) con la nueva traducción de `-use_fast_math`; probar si `-ffp-contract=on` arregla las pruebas de Basalt que no dan el resultado exacto; funciones rápidas que clang no tiene (`expf`, `powf`, `tanf`, `tanhf`, `exp10f`, `log10f`) | compila y pasa `native/cuda/tools/test_fast_math.sh` en la nube (clang 20.1.7 y 23.1.7); [OTROS-MOTORES.md](OTROS-MOTORES.md#coma-flotante) |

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
| CUDA compilado para RTX 20, 30 o 40 (sm_75, sm_86, sm_89) | una de esas tarjetas |
| Más de 100 Hz: DSC y latch del flip (F4, F5) | monitor de más de 100 Hz |
| VRR | monitor con VRR |

## En pausa o descartado

- Tahoe y Metal 4 (PB5), inyección de fallos en pruebas host: más adelante.
- Descartado: laboratorio virtual, ASTC, Frame Generation.
