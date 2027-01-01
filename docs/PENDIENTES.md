# Pendientes (30-dic-2026)

Solo lo abierto. El detalle fila a fila frente a la referencia está en [AUDITORIA-REFERENCIA.md](AUDITORIA-REFERENCIA.md);
lo ya hecho, en [CHANGELOG.md](../CHANGELOG.md) y en el historial de git.

## Estado

El Mac de referencia corre macOS 26.7.5 con el paquete `cand14` (`1146d540`), instalado con el `.pkg` el 31-dic y
arrancado a las 17:12: 4 kexts y NVGMetal de `cand14`, 0 Xid, 0 `present stall`, 0 nvme, sin pánicos nuevos, sondas de
Metal y DLSS (con Frame Generation y `reflect`) pasan, `xnvg estado` «Todo bien», captura activa, TRIM apagado y el
ayudante de ventiladores en marcha. Lo de CUDA y el vsync de OpenGL posteriores a `1146d540` no van en él. En Sequoia lo último validado es reinicio37; el
paquete actual, no verificado.

En este Mac el TRIM de arranque de macOS cuelga el SSD (no es el driver): `SetApfsTrimTimeout=0`, no reactivarlo.

## Antes del release

| Qué | Estado |
|---|---|
| Fondo transparente del menú del Dock | visto en `cand2`; sin confirmar después |
| Varios iconos en macOS 26 | vistos en `cand2`; arreglo sin confirmar |
| Sin verificar tras instalar | Strata, NVMetrics, No Man's Sky; NVDEC, NVENC, Optical Flow y OpenCL; una caída en Ajustes vista en `cand10`, sin mirar |
| Lo reescrito el 30-dic sin comprobar | vibrancia y DSR (a ojo), HiDPI (otro boot-arg), guardia de arranque (no está en el arranque por USB), `matmad` (Winograd no usó sus kernels especiales) |
| Rotación reescrita | validada a ojo por Isaac el 31-dic con `cand12` |
| 154 avisos `gpu_vaspace.c:1801` (vistos en `cand10`) | sin causa |
| Sequoia 24H241 con el paquete actual | no verificado; así figura en el primer lanzamiento |
| *Resizable BAR* en Auto | causa probable: macOS deja BAR1 de 8 GiB sin dirección y la consola de arranque (`-v`) sigue escribiendo donde el driver la coloca. Arreglo en `nvxnu_device.c` (silencia la consola), sin probar en tarjeta. Alternativa sin paquete: OpenCore `Booter > Quirks > ResizeAppleGpuBars` = `0` |
| Congelación de pantalla (reinicio37, 26-dic, sin Xid) | causa sin saber; guardia `cc53957` sin probar (`present stall` en el registro) |
| Mapas: cuadro de ruido sobre el marcador | arreglos instalados; el cuadro no se ha confirmado expresamente |
| Reposo en macOS 26 | funciona, confirmado por el usuario el 28-dic (`tools/comprobar_reposo.sh` si falla) |
| Instalar, volver atrás y desinstalar como un usuario nuevo | instalar con `.pkg` sobre `cand12`: hecho (31-dic, al segundo intento); volver atrás y desinstalar, sin probar en el Mac; en un Mac limpio, sin hacer |
| Excepción de licencia para NVIDIA | borrador sin conceder ([PREGUNTAS-ABOGADO](legal/PREGUNTAS-ABOGADO.md)) |

## Fallos abiertos

- Sonda `reflect` (`kdepth`): **corregido** (31-dic, `a563aa32`, en `cand14`): con macOS 26, leer una textura de profundidad en un shader no compilaba. Probado en la tarjeta con valores.
- Cuadros que se regresan en OpenGL: abierto.
- Pantalla «fluida pero lenta» en Minecraft y al arrastrar ventanas, según Isaac: sin reproducir; falta un vídeo a cámara lenta.
- Grabar la pantalla baja los FPS (−23 % OpenGL, −38 % Vulkan en Minecraft): macOS codifica por CPU y no deja usar NVENC ahí sin tocar la protección del sistema.
- DLSS en apps del sistema: **no es un fallo** (registro del Mac, 29 y 30-dic). `libnvg_ngx_probe.so` faltaba en el paquete (mensajes hasta el 29-dic); desde cand12 no hay ningún fallo de carga. El resto es la puerta a propósito (`metal/frontal/nvg_frontal.c`): cuentas del sistema (compositor) y procesos donde solo los frameworks de Apple enlazan MetalFX (`NVG_NGX=1` la fuerza).
- Apps de doble clic de llama.cpp y Basalt: no abrían en reinicio34; sin repetir.
- Cuadros negros en Strata: rodeo puesto (`WebKitDebugAcceleratedDrawingEnabled` en falso); falta la causa y quitar el rodeo (`k1-results/strata-pruebas/`).
- No Man's Sky: con MetalFX en «ultra quality» los FPS bajan demasiado.
- VRAM llena: los fallos de la prueba de 2 h de reinicio36 tienen arreglo (`dee7dfba`, `214a3921`) y la prueba corta pasa en reinicio37 y `cand1`; la larga no se ha repetido.
- Detach: sin causa; tras un reinicio, `tools/pruebas/apagado.sh`. Borrado de VRAM entre apps Metal: `tools/pruebas/vram_limpia.sh`, sin ejecutar.
- Apagado/detach colgado (R1/PB16) y timeouts de GSP (R5): sin causa; hace falta `spindump`.
- `mediaanalysisd` retrasó un apagado una vez (reinicio35), sin causa.
- El ratón USB puede no volver solo al despertar (controlador USB de la placa, no el driver).

## Por hacer

| Qué | Nota |
|---|---|
| Probar en el Mac la instalación completa de serie (`ff605cd3`: CUDA y HDR sin preguntas) | HiDPI sigue apagado (no testeado) |
| Captura de pantalla sin frenar WindowServer (A1) | activa en el Mac (`nvgapounlocked=1`), arranca sana; no cambia los FPS al grabar ([diseño](A1-pageoff-sin-cerrojo.md)) |
| OpenGL sin la copia extra (PC3) | apagado (`NVGGL_LAYER=1`); Ajedrez se ve igual, sin medir ([PC3](PC3-PRESENTAR-SIN-BLIT.md)) |
| Frame Generation por MetalFX (Metal 3 y 4) | validado en la tarjeta y encendido por defecto, con la interfaz compuesta (31-dic, en `cand14`); falta probarlo con un juego ([METAL4](METAL4.md)) |
| Probar en el Mac los arreglos del 31-dic (audio HDMI con VSDB corto, `trylock`/`timedlock`) | solo pruebas de host, sin instalar |
| Potencia, relojes, ventilador y app de monitorización | hoy `tools/nvg-smi` solo lee |
| Brillo desde macOS (DDC/CI) | solo con `tools/pruebas/brillo.sh`; a veces la escritura no se aplica |
| Enlace HDMI a 10 bits | sin confirmar |
| Monitor apagado o ausente al arrancar (F2, F3), gamma del login (F12), EDID provisional al despertar (F9) | sin probar |
| Limpiezas de conducta (PC2, PC10, PA6 paso 2) y RTD3/ACPI (PB20) | sin prisa |

Límites conocidos de la recuperación (no bloquean): el escritorio queda parado ~19 s; no se recuperan las apps con
MetalFX/DLSS cargado, con trazado de rayos en uso, con un evento compartido con otro proceso o que hayan llenado la VRAM
([B5-RECONSTRUIR](B5-RECONSTRUIR.md)).

## CUDA y motores

- PolyStrata en la tarjeta: validar 0x1204 y exp2/MUFU, repetir `gemv_parity` y muestrear `poly_mm_m3` cuando no termina.
- PolyStrata CUDA: perfilar por kernel (49,9 t/s contra 54 de llama.cpp con Qwen3.5-9B; importante para Isaac). En GPU pasan 60 de 248 pruebas con el código actual; cómo retomar: `docs/MAC_INTEL_CUDA.md` del fork (`experimental/macos-intel-cuda`).

| Qué | Nota |
|---|---|
| Motores con CUDA, paquetes publicados el 25-dic (*Release* `mac-intel-0.1` de cada fork): la app de Ollama abierta con su servidor, la app de Strata instalada desde `intel-app.tar.gz` y generando texto, su `install_app.sh`, y una instalación desde cero de cualquiera de los paquetes | llama.cpp, Ollama (con una línea cambiada), Strata, PolyStrata y Basalt generan en la RTX 5050 desde su paquete publicado, con la última versión de su autor (25-dic, pruebas cortas; cifras, enlaces y límites en [OTROS-MOTORES.md](OTROS-MOTORES.md#los-cinco-motores-de-un-vistazo-25-dic-2026)); el ejemplo y llama.cpp sin modificar pasan además su prueba completa de operaciones (siete corridas en siete arranques) |
| CUDA en macOS 26: las apps de escritorio de los motores generando texto; ver en la tarjeta que el filtro de avisos (`tools/cuinit/avisos.sh`) aparta uno repetido | en `cand13` (31-dic) la tanda pasa entera, con la parte `img` (68 PASS, 0 FAIL y 1 SKIP, una extensión que el Vulkan de NVIDIA no ofrece), y la memoria gestionada se estrena en 0,5 ms (442 con `cand2`); llama.cpp pasa `test-backend-ops` (24 832 de 24 832) y va a 54,2 t/s con las 33 capas de Qwen3.5-9B (53,7 en Sequoia); Ollama, a 52,7 (54,7); Strata, PolyStrata y Basalt generaron el 30-dic; [CUDA-UVM.md](CUDA-UVM.md#la-tanda-de-cuda), [OTROS-MOTORES.md](OTROS-MOTORES.md#macos-26) |
| CUDA: código propio para la serie RTX 50 (sm_120, sm_120a) hecho con clang 20.1.7, en la tarjeta | el ejemplo y llama.cpp sin modificar, compilados con clang 23.1.7, ya pasan en la RTX 5050 con su código sm_120, el primer arranque está medido una vez y al generar van igual que los de sm_90, con las mismas capas (23-dic); falta ejecutar lo hecho con clang 20.1.7 (traerlo al Mac son 1,5 GB); [CUDA-COMPILADOR.md](CUDA-COMPILADOR.md#lo-medido-con-código-propio-para-la-serie-rtx-50) |
| CUDA instalada en el Mac de un usuario (`xnvg cuda`, sin reiniciar): que cualquier app la encuentre en `/usr/local/cuda` | hecho en la rama y probado desde una carpeta de pruebas en la RTX 5050 (31-dic): llama.cpp y Ollama, con el código de su autor sin tocar y solo su opción de CUDA, generan a 54,3 y 39,6 t/s; falta instalarla de verdad en ese Mac; [OTROS-MOTORES.md](OTROS-MOTORES.md) |
| llama.cpp con Metal y CUDA a la vez se cierra al abrir | con `cand14`, el compilador de NVIDIA se cae con 20 de los núcleos de Metal de llama.cpp tal como se los da NVGMetal (31-dic); arreglado en `9b6e987e` y [probado en la tarjeta](../k1-results/cuda-20261231-estandar/RESUMEN.md#1-motores-originales) con ese NVGMetal cargado solo para la prueba: abre y va a 54,2 t/s. Falta que entre en un paquete. Mientras, `-DGGML_METAL=OFF` |
| Abrir CUDA tarda 1,5 s por programa | medido el 31-dic en la RTX 5050 ([partes y causa](../k1-results/cuda-20261231-estandar/RESUMEN.md#3-por-qué-abrir-cuda-tarda-15-s)): 0,8 s eran dos búsquedas de memoria en páginas de 2 MiB que macOS no da nunca; `139a4caf` las quita, **no validado en la tarjeta**, entra con el próximo paquete. Los otros 0,54 son de nuestro cargador: con el cambio ya hecho bajan a 0,23 en la misma tarjeta, y la RAM por programa, de 313 a 33 MB; se sube cuando `cand15` esté empaquetado. Ollama abre tres programas seguidos en 3 s y, al pasarse, usa la memoria libre de antes |
| CUDA: `-rdc=true` (enlazar código de tarjeta entre archivos), `__cluster_dims__` en un núcleo y un toolkit CUDA 13 | no están; [qué pasa con cada uno](OTROS-MOTORES.md#lo-que-todavía-no-se-puede). El primero se haría con `libnvJitLink`, que sí tenemos |
| CUDA: ver en la tarjeta las `__nv_atomic_*`, con su orden y su alcance | compilan y salen como con `nvcc` (31-dic, sin tarjeta); las ejecuta y mira lo que dan `build/sdk_feat_gpu atomic`, que aún no ha corrido. Las demás funciones de la cabecera, bien en la tarjeta (1-ene, `given`) |
| CUDA desde apps aisladas (*sandbox*, las de la App Store) | `cuInit` da 999 ([31-dic](../k1-results/cuda-20261231-estandar/RESUMEN.md#2-otros-tipos-de-app)): macOS no las deja abrir `XnuNvgUVM`. El RM ya lo abren por `NVGAccelerator`, y por ahí mismo va también UVM en el arreglo, ya escrito y **no validado en la tarjeta**: para el paquete que siga a `cand15`. Las librerías ya están donde pueden leerlas (`/Library`, `40e6be63`). Con *hardened runtime* ya funciona |
| Basalt (experimental) en la tarjeta: repetir las respuestas con la colocación de expertos fijada, para confirmar por qué la misma pregunta da textos distintos; con la versión del 24-dic (`354283a`), repetir `basalt-bench`, las pruebas de núcleos y la comparación con los otros motores; ejecutarlo compilado con `--fmad=false` (compila); `basalt serve` y los demás modelos | compila y genera en la RTX 5050 con el borrador acertando (23-dic: 60, 159 y 68 tokens por segundo con `basalt-bench`; 82, 157 y 82 por su servidor); la carga del modelo grande ya no cuelga el escritorio; comparado con Strata y PolyStrata con el mismo modelo; puerto publicado en la rama [`macos-intel`](https://github.com/TheFormidable/basalt/tree/macos-intel) de un fork; con la herramienta del 24-dic, sin ninguna opción, pasan sin ninguna diferencia dos de las tres pruebas de núcleos que fallaban (24-dic, en la tarjeta) y la tercera solo falla en sus huellas guardadas; el 25-dic la versión `354283a` (rama `macos-intel-354283a`), compilada en el Mac de GitHub de la rama tal como está publicada y con la herramienta del 24-dic, generó en la tarjeta, desde su paquete publicado, a 52,4 y 74,1 t/s (una corrida; un paquete anterior, con `--expert-profile`, a 50,3 y 80,1); caso completo en [BASALT.md](BASALT.md#lo-que-queda-abierto) |
| CUDA, coma flotante: repetir la comparación de llama.cpp con otros modelos y con las 33 capas en la tarjeta; saber cuál de los dos textos escribiría `nvcc` (habría que compilar ese mismo commit con `nvcc`, en Linux o en Windows, y ejecutarlo en la misma tarjeta) | 25-dic, RTX 5050: llama.cpp `b4db4ebf` recompilado con la herramienta del 24-dic pasa `test-backend-ops` (24 832 de 24 832) y genera a 35,50 t/s, frente a 35,49 del compilado con la traducción anterior (Qwen3.5-9B, 30 de 33 capas, tres corridas alternadas); los dos escriben textos distintos, cada uno siempre el suyo. La sonda ya había confirmado en la tarjeta la traducción, las seis funciones rápidas y las fusiones (23 y 24-dic); [CUDA-COMPILADOR.md](CUDA-COMPILADOR.md#comparar-dos-compilaciones-en-la-tarjeta) |
| CUDA: medir con más repeticiones en un proceso si la memoria residente sigue subiendo con cada uso de Vulkan con CUDA | la tanda entera con la comprobación `vk-again` pasó el 25-dic en reinicio28: 49 conexiones con el driver del kernel tras la primera vez y 49 tras la segunda (48 y 48 con la fase sola, en reinicio26 y en reinicio27). Las 3 que quedan son tres bloques de memoria que la librería de Vulkan de NVIDIA mapea una vez y conserva hasta que el programa acaba: no es una fuga ni hay nada que cerrar por nuestra parte. La memoria residente subió entre las dos veces 6, 19 y 12 MB en tres corridas; [CUDA-UVM.md](CUDA-UVM.md#la-tanda-de-cuda) |
| CUPTI en la RTX 5050: probar lo que no se ha probado (los registros de núcleos y de llamadas, los avisos por llamada, el muestreo, un perfilador real) | el 25-dic quedó validado lo básico con la versión 13.0.85, que `xnvg-cuda setup` deja ya por defecto: admite la tarjeta y entrega los registros de las copias de memoria; la 12.9.79 no la admite (no conoce su chip, GB207), como contestó el propio CUPTI. Un árbol montado antes tiene la 12.9.79 hasta el siguiente `setup` (baja 13 MB y compila de nuevo el cargador); [CUDA-UVM.md](CUDA-UVM.md#cupti-y-la-rtx-5050) |

## Decide Isaac

Publicar la v0.1.0, identidad visual, purga de las capturas en GitHub Support, ramas viejas de GitHub, repositorio
recopilatorio de motores, OpenCL y baja latencia tipo Reflex.

## No verificado (este PC no permite probarlo)

Regla de Isaac (22-dic): lo que no se pueda probar en su equipo (Ryzen 5 5500, RTX 5050, MSI MP242L) queda como
**no verificado** y no cuenta como completo, aunque tenga código. No está pendiente de prueba.

| Qué | Haría falta |
|---|---|
| Máscara reactiva de MetalFX temporal: **no hace nada**, se entrega a DLSS pero sus modelos *transformer* la ignoran por diseño de NVIDIA (guía de DLSS 3.15) | que NVIDIA la vuelva a leer |
| HiDPI y cursor escalado (F7): **no testeado** | un monitor que lo permita |
| DLSS en un juego: **no verificado** (la sonda pasa en la tarjeta; No Man's Sky en Intel desactiva MetalFX Temporal; Isaac, 25-dic) | un juego que use DLSS |
| DLSS Ray Reconstruction en un juego: **no verificado**. Pasa en la tarjeta (MetalTest dlss_rr_* 4/4, 28-dic) y se sirve tras MTLFXTemporalDenoisedScaler de macOS 26 (64fcfd262, 705fbdf97) | un juego con trazado de rayos y MetalFX en macOS 26 |
| ASPM L1 | un puerto que admita L1 |
| Multimonitor, surround, ELD, perfiles de color (F10, F11, U2) | otro monitor |
| Varias tarjetas gráficas (A8) | otra tarjeta |
| CUDA compilado para RTX 20, 30 o 40 (sm_75, sm_86, sm_89) | una de esas tarjetas |
| CUDA compartiendo una cola de Vulkan (*CUDA in Graphics*, `VK_NV_external_compute_queue`): **no disponible**; el driver de Vulkan 620.85.02 de NVIDIA no ofrece la extensión y CUDA dice que no lo admite (25-dic, reinicio32). La prueba lo usa sola si un driver la trae; [CUDA-UVM.md](CUDA-UVM.md#la-tanda-de-cuda) | un driver de NVIDIA que ofrezca esa extensión |
| Más de 100 Hz: DSC y latch del flip (F4, F5) | monitor de más de 100 Hz |
| VRR | monitor con VRR |
| Audio HDMI en Sequoia con VoodooHDA: **no verificado**. La validación en Sequoia (25-dic) fue con el audio anterior | arrancar Sequoia con el paquete actual |
| Audio por DisplayPort | un monitor por DisplayPort |

## En pausa o descartado

- Inyección de fallos en pruebas host: más adelante (`virtual_lab/` solo simula en el host).
- Descartado: ASTC.
- Descartado (Isaac, 25-dic): Safari con GPU; exigiría modificar protecciones de macOS.
