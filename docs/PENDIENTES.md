# Pendientes (24-dic-2026)

Lista viva de lo que falta. El detalle fila a fila sigue en [AUDITORIA-REFERENCIA.md](AUDITORIA-REFERENCIA.md), las
decisiones en [DECISIONES-22DIC.md](DECISIONES-22DIC.md) y la lista antigua en [historico/PENDIENTES.md](historico/PENDIENTES.md).

Arranque actual: reinicio25 (b86ce3c4, 620.85.02). Tanda 82/0/12, 0 Xid; CUDA (ejemplo y `test-backend-ops` 24 832/24 832).

**Fallos abiertos:**
- **Audio HDMI: validado físicamente** en reinicio26 (24-dic): los 4 pasos con INTx (NMHDA 509e70af) sin cuelgue y sonido por el MSI MP242L. Desde el paquete siguiente se enciende solo tras iniciar sesión (`tools/install/nvg-audio.sh`; apagarlo: boot-arg `nvgaudio=0`). Sin validar físicamente: ese encendido automático, y dormir/despertar con el audio encendido. El cuelgue de reinicio17 era con MSI; que MSI fuera la causa no está demostrado.

## Para el 100 % (comparación del 24-dic, sin CUDA)

CUDA y Basalt en pausa (Isaac, 24-dic): las filas de CUDA y PolyStrata de más abajo esperan.
Comparado con la referencia (`main` 9b26f25, 3.4.1 y sin publicar), tu fork (`fable`, 3.0.20) y, por conocimiento general
(sin verificar hoy), los drivers de NVIDIA de Linux y Windows. "Falta" = no está o no está validado en tu equipo.

### Prioridad para el próximo reinicio

| N.º | Qué falta | Quién lo tiene | Hilo |
|---|---|---|---|
| 1 | Audio HDMI: encendido automático y dormir/despertar con audio, sin validar físicamente (el sonido ya funciona) | referencia, Linux, Windows | Completar audio HDMI y pantalla |
| 2 | Pantallas con HDR (812ae2d0 sin probar), HDR10 y HiDPI. El cursor en HiDPI (referencia #759) ya se escala en tamaño y posición; sin validar en pantalla | referencia, Linux, Windows | Completar audio HDMI y pantalla |
| 3 | Dormir y despertar el Mac: el código está en NVGRM y NVGFB, sin validar. La referencia además abre en NVAccel una "ventana de sueño" (los page-off conservan la VRAM) que no vemos en `kernel/accel`: revisar en la nube (`docs/SLEEP-WAKE.md` de la referencia) | referencia (validado en una RTX 5050), fork, Linux, Windows | Arreglar dormir y despertar (compuerta de sueño: d0aa5a32, sin validar) |
| 4 | Recuperación de WindowServer tras un fallo de la GPU | referencia, Linux, Windows | Recuperar la GPU tras un fallo real |
| 5 | Fallos con apps: cuadros negros en Strata, No Man's Sky con MetalFX, carga grande de RAM | | Refactorizar NVGMetal / Auditar |
| 6 | Captura de pantalla sin frenar WindowServer (A1, parcial) | referencia y fork 3.0.20 | Auditar (código hecho; falta validar con `nvgapounlocked=1` y la prueba 38-acc-captura) |

### Después

| Qué | Quién lo tiene |
|---|---|
| Límite de potencia, relojes y ventilador, y app de monitorización (hoy `tools/nvg-smi` solo lee). Sin comprobar qué deja cambiar la RTX 5050 | Linux, Windows; NVMetrics en tu fork (ventilador experimental) |
| Versión publicada e instalable, desinstalador probado y ajustes sin editar `env.txt` ni boot-args | referencia |
| OpenGL sin la copia extra (PC3, apagado) y lentitud al abrir pestañas | |
| Safari con GPU (opt-in, necesita Filesystem Protections apagadas). En tu fork Safari dibuja por software | |

### Decide Isaac (hoy excluido o aplazado, y cuenta para el 100 %)

- DLSS Frame Generation (referencia y Windows): lo excluye tu regla.
- Tahoe, Metal 4 y con ello Ray Reconstruction (referencia): aplazado.
- Baja latencia tipo Reflex (Linux, Windows): decidir qué hacer con `chatgpt/reflex2-desktop`.
- OpenCL (Linux, Windows): no lo exponemos; es cómputo, lo damos por en pausa con CUDA.

No alcanzable con fuentes públicas: RTX Video Super Resolution y HDR, DLDSR, G-Sync con módulo (la referencia los marca
igual). No cuenta en tu equipo: AMD, Intel, portátiles híbridos, Kepler y Maxwell, macOS 10.7 a 14, y lo de "No validado
físicamente". Donde vamos por delante de tu fork: decodificación AV1 y VP9 en RTX 50.

## A. En la nube

Repartido el 24-dic (sin Mac ni tarjeta):

| Qué | Hilo |
|---|---|
| PolyStrata CUDA: causa de los fallos de `gemm_w16_parity` y `prefill_fused_iq_test_q2n`, leyendo el código (confirmarlo pide tarjeta) | Portar PolyStrata a Mac Intel |

A la espera: fallos sueltos de `metal/core/test_core.sh` en CI, sin reproducir en la nube; el próximo deja sus últimas líneas como anotación del run.

Después del reinicio (chocan con lo que va en el paquete o no se pueden verificar antes):

| Qué | Hilo |
|---|---|
| Limpieza PC2 (con PA6 paso 2), PC10 y PC11 (troceo de `NVGFramebuffer.cpp` y `nvga_present.cpp` hecho el 24-dic, sin validar físicamente) | Auditar y refactorizar todo el driver |
| RTD3/GC6 y ACPI (PB20), P3 | sin hilo |

Safari y audio HDMI no tienen trabajo útil sin el Mac: la prueba opt-in de Safari y el encendido automático del audio ya están escritos.

## Tras el diagnóstico de RAM

El diagnóstico de Windows y la prueba por CPU no dieron errores ([PROXIMO-PAQUETE.md](PROXIMO-PAQUETE.md)). Falta la carga grande de RAM en reinicio25.

- PolyStrata en la tarjeta: validar 0x1204 y exp2/MUFU, repetir `gemv_parity` y muestrear `poly_mm_m3` cuando no termina.
- PolyStrata CUDA: perfilar por kernel (49,9 t/s contra 54 de llama.cpp con Qwen3.5-9B; importante para Isaac). En GPU pasan 60 de 248 pruebas con el código actual; cómo retomar: `docs/MAC_INTEL_CUDA.md` del fork (`experimental/macos-intel-cuda`).

## Tras el próximo reinicio, o solo verificable en el Mac

| Qué | Nota |
|---|---|
| Safari con GPU (`sudo metal/install/nvgmetal_safari.sh install`, opt-in) | Isaac decide si desactiva Filesystem Protections |
| Pestañas de Brave, recuperación de GPU, rendimiento; desalojo de texturas frías solo si la medida lo pide | |
| Quitar y poner el cable HDMI, cambiar resolución y Hz | arreglo del cuelgue (58996c94) instalado desde reinicio20; confirmar en reinicio25 |
| No Man's Sky con MetalFX entra al mundo | arreglo 19dd6615 instalado en reinicio25, sin probar |
| Ajustes → Pantallas con HDR | 78ab027b no bastó en reinicio25; 812ae2d0 va en el próximo paquete |
| Cuadros negros en Strata | sin causa |
| Carga grande de RAM en reinicio25 | sin hacer |
| Audio HDMI automático y dormir/despertar con audio | comprobar tras el próximo reinicio |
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
| Basalt (experimental) en la tarjeta: compilar en el Mac la rama tal como está publicada; repetir las respuestas con la colocación de expertos fijada, para confirmar por qué la misma pregunta da textos distintos; ejecutar Basalt entero compilado con la herramienta del 24-dic y medir su velocidad; ejecutarlo compilado con `--fmad=false` (compila); `basalt serve` y los demás modelos | compila y genera en la RTX 5050 con el borrador acertando (23-dic: 60, 159 y 68 tokens por segundo con `basalt-bench`; 82, 157 y 82 por su servidor); la carga del modelo grande ya no cuelga el escritorio; comparado con Strata y PolyStrata con el mismo modelo; puerto publicado en la rama [`macos-intel`](https://github.com/TheFormidable/basalt/tree/macos-intel) de un fork; con la herramienta del 24-dic, sin ninguna opción, pasan sin ninguna diferencia dos de las tres pruebas de núcleos que fallaban (24-dic, en la tarjeta) y la tercera solo falla en sus huellas guardadas; caso completo en [BASALT.md](BASALT.md#lo-que-queda-abierto) |
| CUDA: ejecutar en la tarjeta llama.cpp recompilado con la herramienta del 24-dic (la traducción nueva de `-use_fast_math`, las seis funciones rápidas y el cambio que junta multiplicaciones y sumas donde `nvcc`): compilarlo en `build-ff` en el clon de la guía, con la herramienta nueva ya en su árbol, y `tools/llama-comparar.sh build build-ff`, que lo comprueba contra la CPU y mide Qwen con el de antes y con el nuevo. Carga un modelo | la traducción nueva está validada en la RTX 5050 con su prueba (`native/cuda/tools/test_fast_math.sh gpu`, 23-dic, clang 19.1.7 y 23.1.7, antes y después) y pasa sin tarjeta en Linux y en el Mac de GitHub; el código de tarjeta de llama.cpp entero está comparado con las dos traducciones (24-dic: compila todo y cambia lo que se buscaba); las seis funciones rápidas salen con las mismas operaciones que escribe el compilador de NVIDIA (sin tarjeta, en Linux, con clang 19.1.7, 20.1.7 y 23.1.7), llama.cpp entero compila con ellas y en la RTX 5050 pasan su prueba (24-dic, clang 19.1.7 y 23.1.7: error mayor 7,8e-6); las multiplicaciones y sumas se juntan donde las junta `nvcc` 12.9.86 (24-dic, sin tarjeta: núcleo a núcleo y hasta el código máquina, [cifras](OTROS-MOTORES.md#las-fusiones-medidas)) y en la RTX 5050 la misma prueba lo confirma en la suma, la resta y el producto que además se guarda; el 24-dic, con reinicio25, el ejemplo y `test-backend-ops` (24 832 de 24 832) pasaron otra vez con lo ya compilado, y en otro arranque de ese día de nuevo, con el ejemplo compilado ya con la herramienta nueva; la compilación de llama.cpp con ella se empezó y se cortó al pausarse CUDA; [OTROS-MOTORES.md](OTROS-MOTORES.md#coma-flotante) |
| CUPTI en la RTX 5050: una pasada de `tools/cupti-prueba.sh` en la tarjeta | la causa muy probable está hallada sin tarjeta: la CUPTI 12.9.79 es anterior a esta tarjeta y no conoce su chip (GB207), como pasa en Linux. Hay una 13.0.85 preparada (`NVG_TOOLKIT_CUPTI=13`). La pasada confirma la causa con la respuesta del propio CUPTI y dice si la 13.0.85 funciona. El 24-dic se intentó y no llegó a correr: iba sin permiso para descargar, y al árbol de ese Mac le faltan las cabeceras de NVTX (85 kB), que `setup` baja antes de compilar; pide además bajar la 13.0.85 (13 MB); [CUDA-UVM.md](CUDA-UVM.md#cupti-y-la-rtx-5050) |

## Esperan una decisión de Isaac

Licencia, publicar la v0.1.0, identidad visual, purga de las capturas en GitHub Support, traer o no la prueba de
`chatgpt/reflex2-desktop` (si la rama se borró, se da por cerrado) e instalar en el disco interno (tras un reinicio que salga bien).

También: borrar las ramas `claude/{cuda-libs1,cuda-libs2,f4-sonda,mfx-mask,polystrata-repros,project-thread-8civ7w,prueba-firma,tile-msaa}` (ya traído lo útil), crear el repositorio recopilatorio de motores y lo de «Dar visibilidad al driver».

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
