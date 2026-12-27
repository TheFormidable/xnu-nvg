# Pendientes (27-dic-2026)

Lista viva de lo que falta. El detalle fila a fila sigue en [AUDITORIA-REFERENCIA.md](AUDITORIA-REFERENCIA.md), las
decisiones del 22-dic y la lista antigua, en git ([cómo verlo](INDICE.md#histórico)).

Arranque actual: reinicio37 (`k1-results/reinicio37-post`): 0 Xid; los 9 fallos con VRAM llena de reinicio36 pasan. La prueba de 2 horas ya no es requisito del release; la sustituye `tools/prueba/curioso.sh`. El release espera al candidato para Sequoia y Tahoe.

**Audio HDMI: validado físicamente.** Sonido por el MSI MP242L en reinicio26 (activado por pasos, INTx, NMHDA 509e70af) y encendido automático al iniciar sesión en reinicio27 (25-dic, `tools/install/nvg-audio.sh`; apagarlo: boot-arg `nvgaudio=0`). Dormir y despertar con el audio encendido, validado en reinicio27 (25-dic, `k1-results/reinicio27-post/audio-dormir/`).

**Desconectar y conectar el HDMI: validado físicamente** en reinicio27 (25-dic): la imagen y el audio por el monitor vuelven, 0 Xid (`k1-results/reinicio27-post/hdmi-replug/`).

**Sin confirmar o sin control:** el enlace HDMI a 10 bits no está confirmado; el brillo por DDC solo va con `tools/pruebas/brillo.sh`, sin control desde macOS.

**Fallos abiertos:**
- Congelación de pantalla en reinicio37 (26-dic 21:04, hora del Mac), sin Xid; causa sin saber. Guardia `cc53957` compilada, sin probar.
- Mapas: cuadro de ruido sobre el marcador. Arreglos `0bb654b` y `51fcb73` pasan en la GPU sin instalar.
- macOS 26.7.5 (25G450): imagen sin aceleración (NVGAccelerator exigía la build 24H241); en adaptación, sin instalar.
- Prueba dura sobre reinicio36 (26-dic): `opengl` (glff) se cerró 1 vez en 86, sin pila todavía; `video-vulkan` `hevc_4k` sin VRAM con error limpio (no es fallo de datos).
- Las apps de doble clic de llama.cpp y Basalt no abrieron (reinicio34). Sin probar en reinicio35.
- El ratón USB puede no volver solo al despertar (XHCI de AMD, no es el driver): reenchufarlo.

## Para el 100 % (comparación del 24-dic, sin CUDA)

CUDA y motores reanudados (Isaac, 25-dic).
Comparado con la referencia (`main` 9b26f25, 3.4.1 y sin publicar), tu fork (`fable`, 3.0.20) y, por conocimiento general
(sin verificar hoy), los drivers de NVIDIA de Linux y Windows. "Falta" = no está o no está validado en tu equipo.

### Prioridad para el próximo reinicio

| N.º | Qué falta | Hilo |
|---|---|---|
| 1 | Apps de llama.cpp y Basalt (no abrieron en reinicio34) | |
| 2 | Fallos con apps: causa de fondo de los cuadros negros en Strata (hoy con rodeo de WebKit) y No Man's Sky: FPS bajos con MetalFX en «ultra quality» | |
| 3 | Captura de pantalla sin frenar WindowServer (A1, apagada; `nvgapounlocked=1` y la prueba 38-acc-captura) | Auditar |
| 4 | Recuperación del escritorio por defecto: hecha en el código (sin línea en env.txt; `xnvg ajustes recuperacion no` la apaga). Falta verla puesta en el paquete del release instalado sin `NVG_RECOVER` (docs/B5-PRUEBA-ESCRITORIO.md, paso 1) | Cerrar el reinicio único |

### Después

| Qué | Quién lo tiene |
|---|---|
| Límite de potencia, relojes y ventilador, y app de monitorización (hoy `tools/nvg-smi` solo lee). Sin comprobar qué deja cambiar la RTX 5050 | Linux, Windows; NVMetrics en tu fork (ventilador experimental) |
| Versión publicada e instalable, desinstalador probado y ajustes sin editar `env.txt` ni boot-args | referencia |
| OpenGL sin la copia extra (PC3, apagado) | |
| Límites de la recuperación (no bloquean): el escritorio queda parado ~19 s hasta que el driver da la pérdida; no se recuperan las apps con MetalFX/DLSS cargado (NGX), con trazado de rayos en uso, con un evento compartido con otro proceso o que hayan llenado la VRAM (esto último también vale para el escritorio, hasta reiniciar); si una reconstrucción falla, el proceso cae (docs/B5-RECONSTRUIR.md) | |

Brave lento con GPU: **cerrado** (Isaac, 25-dic). Scroll de 20 a 54 fps en reinicio27 (`k1-results/brave-fps-r27`); con `--disable-features=SkiaGraphite`, 84 fps.

### Decide Isaac (hoy excluido o aplazado, y cuenta para el 100 %)

- DLSS Frame Generation (permitida desde el 25-dic): en el driver (NVGMetalDLSS.h), validado en la tarjeta con MetalTest (25-dic: SDR, HDR10, 4x); HDR RGBA16F no lo admite NVIDIA. Ningún juego la puede pedir en Sequoia (MTLFXFrameInterpolator es de macOS 26).
- Smooth Motion de NVIDIA para apps Vulkan (25-dic, 6bf6594): probado con programa propio (240 enviados, 480 presentados; 0 Xid). Validado en Minecraft en reinicio34 (540 fps, ~1100 presentados); se ignora el ritmo por hardware y Reflex no espera. Desde el 26-dic `vulkan-apps.sh` lo deja activado por defecto para las apps Vulkan (`--smooth off` lo apaga); En reinicio35 el activado por defecto pasa con el programa propio (480 por 240), pero en Minecraft abierto normal está **sin validar**: con distancia 10 presentó 1000–1160/s, como la partida validada de reinicio34 (con distancia 32, 430–660/s): apunta a que generaba, sin prueba directa (Isaac lo nota «un poco»; falta repetir con límite de 50 FPS y mirar la capa con `lsof`). Medido en reinicio34 con llama.cpp Vulkan (una corrida de cada): la capa carga y no hace nada sin presentar; 18,49 tok/s con ella y 18,70 sin ella; carga del modelo 11,0 s frente a 5,2 s, sin separar de la caché; pico de VRAM sin medir. No cubre apps Metal ni OpenGL, ni el escritorio: la capa de NVIDIA solo engancha swapchains de Vulkan.
- DLSS Super Resolution tras MetalFX Temporal: **no verificado** en un juego (Isaac 25-dic). Pasa en la tarjeta con tools/nvgmetal_mfx.m, pero No Man's Sky no sirve para validarlo: su versión x86_64 se marca como equipo de gama baja en todo Mac Intel y apaga MetalFX Temporal sin condición, aunque NVGMetal responda que lo admite (reinicio27). Falta un juego Intel que use MetalFX Temporal.
- Tahoe (macOS 26): en adaptación. Metal 4: escrito, apagado y sin probar en la GPU; Ray Reconstruction depende de él.
- Límites conocidos de NVGMetal (no bloquean): un proceso con NGX arrancado (MetalFX/DLSS) no se reconstruye tras un fallo de GPU (docs/B5-RECONSTRUIR.md); `test_pkg_textures` da un SYNC-HAZARD en la sección ws solo con la capa de validación local (memoria reutilizada por el asignador; la barrera global costaría solape entre cuadros, docs/REFACTOR.md); tile shading con imageblocks de layout explícito en funciones tile se rechaza, igual que en la referencia.
- Baja latencia tipo Reflex (Linux, Windows): decidir qué hacer con `chatgpt/reflex2-desktop`.
- OpenCL (Linux, Windows): no lo exponemos; es cómputo, no está en curso.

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
| Limpieza PC2 (con PA6 paso 2) y PC10: cambian conducta y piden tarjeta (PC11 hecho; troceo de `NVGFramebuffer.cpp` y `nvga_present.cpp` hecho el 24-dic, sin validar físicamente) | Auditar y refactorizar todo el driver |
| RTD3/GC6 y ACPI (PB20), P3 | sin hilo |

El audio HDMI no tiene trabajo útil sin el Mac: el encendido automático ya está escrito.

## CUDA y motores

- PolyStrata en la tarjeta: validar 0x1204 y exp2/MUFU, repetir `gemv_parity` y muestrear `poly_mm_m3` cuando no termina.
- PolyStrata CUDA: perfilar por kernel (49,9 t/s contra 54 de llama.cpp con Qwen3.5-9B; importante para Isaac). En GPU pasan 60 de 248 pruebas con el código actual; cómo retomar: `docs/MAC_INTEL_CUDA.md` del fork (`experimental/macos-intel-cuda`).

## Tras el próximo reinicio, o solo verificable en el Mac

| Qué | Nota |
|---|---|
| Recuperación de GPU, rendimiento; desalojo de texturas frías solo si la medida lo pide | |
| Repetir la carga grande de RAM (~16 GB y corte a media carga) | ya con `revcpu=0` |
| Cuadros negros en Strata | reinicio34: validado con el rodeo; sin causa. 25-dic, reinicio28: se reproduce al cargar un modelo (4 de 4 cargas, franja en la primera columna de teselas); con `defaults write ai.strata.desktop WebKitDebugAcceleratedDrawingEnabled -bool false` no sale (0 de 3). En global (`defaults write -g ...`) tampoco sale (0 de 3, `k1-results/strata-pruebas/global/`) y `tools/reinicio.sh instalar` lo pone. Es un rodeo temporal, no el arreglo: falta la causa raíz y hay que quitarlo cuando se arregle (`k1-results/strata-pruebas/`) |
| OpenGL sin el blit de Apple (PC3, `NVGGL_LAYER=1`, c84b4e34) | 25-dic, reinicio26: en Ajedrez la capa presenta y la imagen se ve igual, 0 Xid (`k1-results/reinicio26-post/gl-pc3`). Sin medir: ritmo de cuadros, redimensionar, controles encima. Aparte: un `NSOpenGLContext` propio con `setView` queda en negro, con y sin la variable (sin present) |
| Angry Birds con `NVGVIDEO_HOST=2` activo confirmado | |
| Prueba del instalador v0.1.0 (`xnvg`) | pendiente |
| Brillo por DDC/CI: validado a ojo el 22-dic (30→80→30; la relectura tras escribir 80 dio 30. Medido el 25-dic: el valor nuevo aparece a veces 0,3-0,5 s después, y en 4 de 60 escrituras seguía el viejo tras 15,8 s hasta reescribir; sin errores I2C; falta ver a ojo si en esos casos la pantalla cambió). Desenchufar el monitor y arrancar sin él (F2, F3); gamma del login (F12) | código hecho |
| EDID provisional al despertar (F9) | sin código: hace falta el EDID real |
| Apagado de XnuNvgRM colgado (R1/PB16) y menús que no refrescaban | spindump si vuelve a pasar |
| `mediaanalysisd` retrasó un apagado (reinicio35, 26-dic 11:17: informe de apagado bloqueado, hilos esperando en `libnvg_abi`, 0,009 s de CPU) | sin causa: el informe no dice en qué esperaba; si se repite, `spindump` |
| No Man's Sky (malla y tinte) | al final |
| Motores con CUDA, paquetes publicados el 25-dic (*Release* `mac-intel-0.1` de cada fork): la app de Ollama abierta con su servidor, la app de Strata instalada desde `intel-app.tar.gz` y generando texto, su `install_app.sh`, y una instalación desde cero de cualquiera de los paquetes | llama.cpp, Ollama (con una línea cambiada), Strata, PolyStrata y Basalt generan en la RTX 5050 desde su paquete publicado, con la última versión de su autor (25-dic, pruebas cortas; cifras, enlaces y límites en [OTROS-MOTORES.md](OTROS-MOTORES.md#los-cinco-motores-de-un-vistazo-25-dic-2026)); el ejemplo y llama.cpp sin modificar pasan además su prueba completa de operaciones (seis corridas en seis arranques) |
| CUDA: código propio para la serie RTX 50 (sm_120, sm_120a) hecho con clang 20.1.7, en la tarjeta | el ejemplo y llama.cpp sin modificar, compilados con clang 23.1.7, ya pasan en la RTX 5050 con su código sm_120, el primer arranque está medido una vez y al generar van igual que los de sm_90, con las mismas capas (23-dic); falta ejecutar lo hecho con clang 20.1.7 (traerlo al Mac son 1,5 GB); [OTROS-MOTORES.md](OTROS-MOTORES.md#código-propio-para-la-serie-rtx-50-sm_120) |
| Basalt (experimental) en la tarjeta: repetir las respuestas con la colocación de expertos fijada, para confirmar por qué la misma pregunta da textos distintos; con la versión del 24-dic (`354283a`), repetir `basalt-bench`, las pruebas de núcleos y la comparación con los otros motores; ejecutarlo compilado con `--fmad=false` (compila); `basalt serve` y los demás modelos | compila y genera en la RTX 5050 con el borrador acertando (23-dic: 60, 159 y 68 tokens por segundo con `basalt-bench`; 82, 157 y 82 por su servidor); la carga del modelo grande ya no cuelga el escritorio; comparado con Strata y PolyStrata con el mismo modelo; puerto publicado en la rama [`macos-intel`](https://github.com/TheFormidable/basalt/tree/macos-intel) de un fork; con la herramienta del 24-dic, sin ninguna opción, pasan sin ninguna diferencia dos de las tres pruebas de núcleos que fallaban (24-dic, en la tarjeta) y la tercera solo falla en sus huellas guardadas; el 25-dic la versión `354283a` (rama `macos-intel-354283a`), compilada en el Mac de GitHub de la rama tal como está publicada y con la herramienta del 24-dic, generó en la tarjeta, desde su paquete publicado, a 52,4 y 74,1 t/s (una corrida; un paquete anterior, con `--expert-profile`, a 50,3 y 80,1); caso completo en [BASALT.md](BASALT.md#lo-que-queda-abierto) |
| CUDA, coma flotante: repetir la comparación de llama.cpp con otros modelos y con las 33 capas en la tarjeta; saber cuál de los dos textos escribiría `nvcc` (habría que compilar ese mismo commit con `nvcc`, en Linux o en Windows, y ejecutarlo en la misma tarjeta) | 25-dic, RTX 5050: llama.cpp `b4db4ebf` recompilado con la herramienta del 24-dic pasa `test-backend-ops` (24 832 de 24 832) y genera a 35,50 t/s, frente a 35,49 del compilado con la traducción anterior (Qwen3.5-9B, 30 de 33 capas, tres corridas alternadas); los dos escriben textos distintos, cada uno siempre el suyo. La sonda ya había confirmado en la tarjeta la traducción, las seis funciones rápidas y las fusiones (23 y 24-dic); [OTROS-MOTORES.md](OTROS-MOTORES.md#comparar-dos-compilaciones-en-la-tarjeta) |
| CUDA: medir con más repeticiones en un proceso si la memoria residente sigue subiendo con cada uso de Vulkan con CUDA | la tanda entera con la comprobación `vk-again` pasó el 25-dic en reinicio28: 49 conexiones con el driver del kernel tras la primera vez y 49 tras la segunda (48 y 48 con la fase sola, en reinicio26 y en reinicio27). Las 3 que quedan son tres bloques de memoria que la librería de Vulkan de NVIDIA mapea una vez y conserva hasta que el programa acaba: no es una fuga ni hay nada que cerrar por nuestra parte. La memoria residente subió entre las dos veces 6, 19 y 12 MB en tres corridas; [CUDA-UVM.md](CUDA-UVM.md#la-tanda-de-cuda) |
| CUPTI en la RTX 5050: probar lo que no se ha probado (los registros de núcleos y de llamadas, los avisos por llamada, el muestreo, un perfilador real) | el 25-dic quedó validado lo básico con la versión 13.0.85, que `xnvg-cuda setup` deja ya por defecto: admite la tarjeta y entrega los registros de las copias de memoria; la 12.9.79 no la admite (no conoce su chip, GB207), como contestó el propio CUPTI. Un árbol montado antes tiene la 12.9.79 hasta el siguiente `setup` (baja 13 MB y compila de nuevo el cargador); [CUDA-UVM.md](CUDA-UVM.md#cupti-y-la-rtx-5050) |

## Esperan una decisión de Isaac

Publicar la v0.1.0, identidad visual, purga de las capturas en GitHub Support, traer o no la prueba de
`chatgpt/reflex2-desktop` (si la rama se borró, se da por cerrado).

Disco interno: arranque **verificado por Isaac** (25-dic); guarda otro disco sin boot-args ni driver solo para rescate ante un fallo grave.

También: borrar las ramas `claude/{cuda-libs1,cuda-libs2,f4-sonda,mfx-mask,polystrata-repros,project-thread-8civ7w,prueba-firma,tile-msaa}` (ya traído lo útil), crear el repositorio recopilatorio de motores y lo de «Dar visibilidad al driver».

## No verificado (este PC no permite probarlo)

Regla de Isaac (22-dic): lo que no se pueda probar en su equipo (Ryzen 5 5500, RTX 5050, MSI MP242L) queda como
**no verificado** y no cuenta como completo, aunque tenga código. No está pendiente de prueba.

| Qué | Haría falta |
|---|---|
| HiDPI y cursor escalado (F7): **no testeado** | un monitor que lo permita |
| DLSS en un juego: **no verificado** (la sonda pasa en la tarjeta; No Man's Sky en Intel desactiva MetalFX Temporal; Isaac, 25-dic) | un juego que use DLSS |
| ASPM L1 | un puerto que admita L1 |
| Multimonitor, surround, ELD, perfiles de color (F10, F11, U2) | otro monitor |
| Varias tarjetas gráficas (A8) | otra tarjeta |
| CUDA compilado para RTX 20, 30 o 40 (sm_75, sm_86, sm_89) | una de esas tarjetas |
| CUDA compartiendo una cola de Vulkan (*CUDA in Graphics*, `VK_NV_external_compute_queue`): **no disponible**; el driver de Vulkan 620.85.02 de NVIDIA no ofrece la extensión y CUDA dice que no lo admite (25-dic, reinicio32). La prueba lo usa sola si un driver la trae; [CUDA-UVM.md](CUDA-UVM.md#la-tanda-de-cuda) | un driver de NVIDIA que ofrezca esa extensión |
| Más de 100 Hz: DSC y latch del flip (F4, F5) | monitor de más de 100 Hz |
| VRR | monitor con VRR |

## En pausa o descartado

- Inyección de fallos en pruebas host: más adelante.
- Descartado: laboratorio virtual, ASTC.
- Descartado (Isaac, 25-dic): Safari con GPU; exigiría modificar protecciones de macOS.
