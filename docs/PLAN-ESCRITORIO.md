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
2. **NVG-ACC 0.6.4 (f76aeef, rama `claude/nvga-a4-fork-reuse`) con el boot-arg `nvgadesk=1`:** arma Metal y la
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

## Ramas con trabajo sin validar (fuera de `main`)

| alias | rama @ commit | qué | falta |
|---|---|---|---|
| NVG-ACC | `claude/nvga-a4-fork-reuse` 0.6.1 c23e39d/8921ca6, 0.6.2 8b59844, 0.6.3 026adf0, 0.6.4 f76aeef (PR #50) | shapeSurface, log de perf, diagnóstico de pipes, `nvgadesk=1` | compilar en el Mac y arrancar (24.º) |
| NVG-MTL | `claude/nvgmetal-m3` después de 24aae5b (0212321…), PR #156 | imports por páginas, aviso de selectores no implementados | 24.º K1 («f4l») |
| NVG-AIR | `claude/ulp-precision` (PR #20) | precisión de Metal | u9 |
| NVG-MTL | PR #113 | README de texturas | conflicto con m3 |
