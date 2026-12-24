# Plan: escritorio acelerado en el monitor con nuestra pila (estado 2026-12-05, 07:45 UTC)

Isaac (07:38 UTC) pidió detener todo, subir lo funcional a GitHub y dejar escrito todo lo que falta para que funcione.
Este documento es ese plan. Lo que ya está en `main` y su validación están en [ESTADO-MAIN.md](ESTADO-MAIN.md).

Nombres: NVG-RMP (NVGRM), NVG-DSP (NVGDisplay), NVG-FBR (NVGFramebuffer), NVG-ACC (NVGAccelerator), NVG-MTL (NVGMetal),
NVG-AIR (AIR → NVVM → S3). Los nombres del código no cambian.

## Dónde estamos (validado en la tarjeta, 19.º–23.º K1)

- **Flips NVG-ACC → NVG-FBR en pantalla:** 240/240 (NVGA 0.5.11) y 271/271 (NVGFB 9a49147) a 84,9 Hz, vuelta a
  WindowServer correcta, 0 Xid.
- **WindowServer compone el escritorio con NVG-MTL sin caídas (23.º K1, «f4k»).** Pila que arrancó:
  NVG-RMP `claude/nvgrm-k1-20` 023831c (kext `k1uvm-acc`, UUID EE8A2CED, `build_kext.sh ogkm620 OUT --uvm`),
  NVG-DSP display-out16 (9fbc31f), NVG-FBR 9a49147, NVG-ACC 0.6.0 cc9290f, NVG-MTL m3 24aae5b + runtime rt-113 (5e0adc5).
- **El monitor se queda en blanco:** WindowServer compone pero nunca hace una transacción de pantalla.

## 1. Que la imagen llegue al monitor (bloqueante)

Causa (23.º): WindowServer construye su GPU y busca la salida de pantalla una sola vez, al arrancar. En el 23.º la
display pipe de NVG-ACC se creó después (`present on`), y CoreDisplay dio «Unable to find display pipe for IOFB
service 0x10000040c». Además NVG-FBR entregaba a WindowServer el modo 0x0 / displayID 0 («Setting mode 0x0 …
displayID 0x0», «Failed to obtain mode info»). El relogin no reinicia WindowServer.

Pasos:
1. **NVG-FBR:** publicar el modo (y el displayID) en `start()`, antes de que arranque WindowServer. Hipótesis sin
   confirmar del hilo NVGFB: WindowServer arrancó antes de que NVGFB abriera la GPU. Falta el log del 23.º.
2. **NVG-ACC 0.6.4 (f76aeef, rama `claude/nvga-a4-referencia-reuse`) con el boot-arg `nvgadesk=1`:** arma Metal y la
   pantalla desde el kernel antes de WindowServer. Alternativa manual: `present on` + `metal on` +
   `sudo killall WindowServer`. Falta compilarlo en el Mac.
3. CoreDisplay asocia IOFB → pipe por `IOAccelTypes`/`IOAccelIndex`/`IOAccelRevision` en el framebuffer: comprobarlo en
   el ioreg de NVGFramebuffer.

## 2. Estabilidad

- **«stalling for detach from XnuNvgRM»** (23.º): el close de XnuNvgRMT (NVG-RMP #100, `nvgRmNewClient`) se queda
  esperando. Spindump en `k1/runs/f4k-23-ws/spin.txt` en el Mac, si se sacó.
- **Caídas fuera de WindowServer** (detalle en `/mnt/project-files/hito-escritorio/f4k-23/caidas.md`):
  - iconservicesagent ×6: selector no implementado que pide CoreImage (`CI::DAGPrecompiledKernels`). Desde la punta
    de m3 cada clase `NVGMTL*` escribe «-[Clase selector]: not implemented by NVGMetal» antes de abortar: buscar
    «unrecognized selector» en el próximo arranque. Más el censo de SPI de P6.
  - mediaanalysisd: MPS recibe una textura nil porque el import de IOSurface se rechazaba (74 rechazos, granted <
    asked 64 KiB). Arreglo en m3: imports por páginas con adopción de la reserva previa (c751d1e, PR #156
    `claude/nvgmetal-grant-prior` f8b0e63, pruebas de host present 155/0, xproc 44/0). Ojo: los 50 casos 0x80000002
    pueden seguir si la reserva del driver supera 2× los bytes del plano.
  - DockHelper: `abort()` en `realloc` desde `nvg_realloc` (libnvg_abi) llamado por el cierre ELF del driver;
    probable realloc de un puntero que no vino de malloc. Lo lleva el hilo «Arreglar la caída de DockHelper en
    realloc».
- **Notificador de NVKMS que nunca dice FINISHED:** no bloquea (el flip se confirma con su evento); queda como
  pregunta de coherencia de memoria de sistema entre NVG-RMP y NVG-DSP.
- **El Mac dejó de ejecutar binarios no Apple desde ~02:33** en el 23.º: revisar antes del siguiente arranque.

## 3. Pendiente de rendimiento y formatos

- nv12 (vídeo/IOSurface biplanar) en NVG-MTL y NVG-ACC.
- Coste de CPU por fotograma de WindowServer (nvg-core D5) y el log de rendimiento de NVGA 0.6.2 (8b59844).
- FPS medidos en ventana exclusiva una vez que el escritorio se vea.

## 4. Validación en el 24.º K1

Memoria USB con: NVG-RMP `k1uvm-acc`, NVG-ACC 0.6.4 (f76aeef), NVG-FBR con el modo publicado en `start()`, NVG-MTL
«f4l» (punta de m3: imports por páginas). Arranque con `nvgadesk=1`.
Criterio: `pipe-transactions` > 0, flips con done-ok, escritorio visible en el MSI, 0 Xid, sin caídas nuevas.
Historia y comandos: `/mnt/project-files/k1-boot16/SECUENCIA.md` (secciones 18.º–23.º).

## 5. Después: juego Metal

Con el escritorio en pantalla, el siguiente paso del hito es un juego Metal (Asphalt 8+, Angry Birds Reloaded) sobre
la misma pila; el inventario de API está en el P9 de NVG-MTL.

## Plan de cada frente (lo que dejó escrito cada hilo al parar, 07:40 UTC)

Ningún hilo dejó trabajo sin subir. Todo lo de NVG-MTL está en `claude/nvgmetal-m3` @ 0212321.

- **NVG-RMP / K1:** publicar el modo en `start()` de NVG-FBR y NVG-ACC 0.6.4 con `nvgadesk=1`. Resolver el bloqueo de
  detach de XnuNvgRMT. Validar en el 24.º con `pipe-transactions` > 0, done-ok y el escritorio visible.
- **NVG-FBR:**
  1. Confirmar con el log si WindowServer arranca antes de que NVGFB abra la GPU. Si es así, abrir la GPU y encender
     el head en `start()`.
  2. Notificador KAPI sin FINISHED: revisar la coherencia y el mapeo de sysmem. No bloquea.
  3. Validar en la tarjeta el DPMS-off.
- **NVG-ACC:** compilar 0.6.4 y arrancar con `nvgadesk=1`. El arreglo manual alternativo es `present on` + `metal on`
  + `sudo killall WindowServer`. Revisar el modo 0x0 y el «stalling for detach». Tras validar la apertura RMT por
  NVGA: enganchar pixconv/shapeSurface (P7), anunciar `NVGA_CAP_RMT` y sacar #100 de borrador. Pendientes también las
  pruebas de la spec 08 §1–3 y de PerformanceStatistics.
- **NVG-MTL, integrador:** siguiente K1 con el bundle desde 0212321 + rt-113. Comprobar 0 imports rechazados y leer en
  el log los selectores que faltan. Publicar IOAccelTypes/IOAccelIndex/IOAccelRevision en el framebuffer y hacer el
  scan-out del plano de WindowServer.
- **NVG-MTL, presentación (D1):**
  - Pitch LINEAR de 128 B frente a 64 B de la IOSurface: decidir entre pitch explícito o copia (P2).
  - `presentedTime` 0: cruzarlo con los flips y el vsync de NVGFB.
  - Sonda `nvgmetal_present` en el próximo K1.
- **NVG-MTL, texturas:** compilar #139 y #155 en el Mac. En el próximo K1, ws-req y ws-ios BGRA/RGhA/l10r. Verificar
  las filas compactas de newTextureWithBytesNoCopy.
- **NVG-MTL, caps/SPI (P6):** censo en CPU de los *SPI de cada objeto NVGMTL* frente a RenderBox, QuartzCore, SkyLight,
  AppKit, CoreImage, CoreGraphics y WindowServer. Selector de CoreImage del log. PR con respuestas honestas y bits de
  MTLFPConfig.
- **NVG-MTL, sync (D6):**
  - Sección «apple» de nvgmetal_sync en la GPU, para MTLSharedEvent.
  - Objeto RM que exporta el timeline OPAQUE_FD (NVGA_HOLD_ARM_FD).
  - signalEvent/waitForEvent de MTL4, sin anunciar.
- **NVG-MTL, WindowServer (P10):** analizar los registros F4 del 19.º y repartir las causas. Repetir ws_pipelines
  con el censo real. Actualizar `docs/historico/diseno/12-windowserver-f4.md`.
- **NVG-MTL, instalación (P8):** bundle F4 desde m3 con rt-111/113 (SECUENCIA, «Bundle F4 (wt-f4c)»), y
  `nvgmetal_install.sh install` con sudo. Comprobar si WindowServer (hardened runtime) acepta la firma ad hoc.
- **NVG-AIR:**
  - pb46 (hecho, K1 24H241, 2026-12-10): tablas de saltos BRX, secciones 0x10/4624. El export del driver de un
    fragmento con switch lleva ambas secciones y el estado base de nvg_s3_state_graphics, sin palabras extra
    (`s3_states.py`: none). nvg_s3_blob acepta 16/0x1210 en fragmentos; un switch de 12 casos en la GPU dio
    896/896 y el pipeline `PBGRAXb_Xgc` de QuartzCore (`fixed_frag_lpf_cpf` genérico) ya se crea. Compute y
    vertex siguen rechazándolas: el export de compute cambia palabras aún sin atribuir.
  - Blend premultiplicado desde pb44.
  - Después, atómicos de threadgroup. Framebuffer fetch: pendiente de decidir.
- **libnvg_abi, DockHelper (D5):** PR #158 (`claude/nvg-abi-realloc` f962f68, solo host). Se detiene con
  `NVG_GUEST_HEAP_FATAL`, que nombra el puntero y quién lo llama en el driver. Compilarlo en el Mac y leerlo en el
  próximo K1. Medir D5 (#133) en la RTX.

## Ramas con trabajo sin validar (fuera de `main`)

| alias | rama @ commit | qué | falta |
|---|---|---|---|
| NVG-ACC | `claude/nvga-a4-referencia-reuse` 0.6.1 c23e39d/8921ca6, 0.6.2 8b59844, 0.6.3 026adf0, 0.6.4 f76aeef (PR #50) | shapeSurface, log de perf, diagnóstico de pipes, `nvgadesk=1` | compilar en el Mac y arrancar (24.º) |
| NVG-MTL | `claude/nvgmetal-m3` después de 24aae5b (0212321…), PR #156 | imports por páginas, aviso de selectores no implementados | 24.º K1 («f4l») |
| libnvg_abi | `claude/nvg-abi-realloc` f962f68 (PR #158) | diagnóstico de realloc del driver (DockHelper) | compilar en el Mac y K1 |
| NVG-AIR | `claude/ulp-precision` (PR #20) | precisión de Metal | u9 |
| NVG-MTL | PR #113 | README de texturas | conflicto con m3 |
