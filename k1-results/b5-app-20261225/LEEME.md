# B5: recuperación en una app, preparación (25-dic, sin fallo de GPU)

Árbol: `aaef035c0` (contiene 4a67a1351 y c7e175766). Nada instalado.

- **Bundle de prueba:** `~/xnu-nvg-work/b5/app-head/install/NVGMetal.bundle` (native/build_inproc.sh + build_ngi.sh +
  air2nvvm + metal/frontal/build_macos.sh + metal/install/make_bundle.sh: «NVGMETAL_PACK PASS … driver 620.85.02»).
- **Pasada A** (`rebuild_core_probe --runtime` ese bundle, sin fallo): «46 checks, 0 failed: PASS»; dos reconstrucciones
  «4 no-copy buffers imported again (4 from the core's own mapping of their pages), 0 at a new GPU address»;
  NVG_HEAP_FREE_PINNED, NVG_FREE_REFUSED, NVG_DMA_UNMAP_REFUSED, NVG_HEAP_FREE_UNBOUND, NVG_DMA_UNMAP_UNTRACKED,
  NVG_OSDESC_REFUSED: 0 cada una. Xid 0/0.
- **Reproductor sin fallo:** ningún registro del Mac (k1-results, CUDA, vkcube, /Users/Shared/xnu-nvg/live) tiene
  NVG_HEAP_FREE_PINNED ni NVG_DMA_UNMAP_REFUSED fuera de la caída de WindowServer del 25-dic (`b5-ws-fallo-20261225`).
- **Sonda nueva** `metal/frontal/tools/nvgmetal_recover.m` (build_macos.sh la compila con el resto de tools/nvgmetal_*.m;
  sin avisos con sus opciones). Pasada en seco (`--frames 300`, sin ventana): «NVGMETAL_RECOVER PASS 6/6», 300 cuadros
  buenos, la escritura por los punteros viejos en el cuadro 150 llega a la GPU (149 cuadros buenos después), las seis
  marcas 0, Xid 0/0.
- **Guion** `tools/pruebas/recuperacion-app.sh` (no ejecutado): provoca UN fallo real en el canal de la sonda.

## Pasada con fallo real en la sonda (reinicio34, Isaac, 25-dic 22:56 local)

Crudos en el Mac: `~/xnu-nvg-work/k1-results/b5-app-20261225/20261225-225629.{out,err,log,resumen.txt}` (no se suben).

- Sonda rc=139 (SIGSEGV). Último .out: «frame 120: status 5: the GPU device was lost …»; «fault: command buffer status
  99 error not completed in 10 s». No llega al resumen de cuadros.
- Kernel: `Xid 109, pid=11543, name=nvgmetal_recover, channel 0x55, CTX SWITCH TIMEOUT` (22:56:54.568); el único del
  arranque. WindowServer 159 antes y después (el escritorio no cae).
- Desmontaje: 8× `NVG_HEAP_FREE_UNBOUND … rc=0 status=0x0`, 1× `NVG_DMA_UNMAP_UNTRACKED dma=0xbeef0202 at=0x12037f000
  status=0x57`; 0 PINNED, 0 DMA_UNMAP_REFUSED, 0 OSDESC_REFUSED.
- Reconstrucción: «2 no-copy buffers imported again (2 from the core's own mapping of their pages), 0 at a new GPU
  address», 2× NVG_CPU_REBIND rc=0. Las IOSurface se reimportan en orden inverso y en direcciones nuevas (los huecos
  0xdefd410000/400000/3f0000 de las surfaces 14/21/22 los toman antes kind=4/kind=3 del núcleo): 31→0xdefd3e0000 (era
  3a0000) … 22→390000; la 21 hace GRANT/DUP/DMA rc=0 y entonces «an IOSurface plane could not be imported again»;
  la 14 no se intenta.
- «device lost, not rebuilt: package slot 3: rebuild failed» (NVG_EXT_PRESENT) y en 0,2 s la sonda cae: rip=0x28 en el
  hilo principal (vuelta 0x129f2eb4d fuera de toda imagen Mach-O: .so de NVIDIA). Informe de macOS:
  `nvgmetal_recover-2026-12-25-225659.ips`, un solo marco «? 0x28».

## Sin fallo, con el arreglo 1075fb191 (26-dic)

Sin fallo de GPU: la sonda da su dispositivo por perdido (`recuperacion-app.sh sinfallo` = `--lose-at 120 --frames
900`) y la reconstrucción que sigue es la real. Bundle de la cabeza 1075fb191 en `~/xnu-nvg-work/b5/app-fix/install`
(sin instalar). Los dos bundles exportan `_nvg_device_mark_lost` y `_nvg_device_generation`. Sonda: 0 avisos.
WindowServer 159 y Xid del kernel 1 (el de la prueba de las 22:56) en todas las pasadas.

| pasada | bundle | sonda | resultado | reconstrucción |
|---|---|---|---|---|
| 1 (233557) | app-fix | la de build_macos.sh (enlaza MetalFX) | FAIL 6/9 | «device lost, not rebuilt: DLSS (NGX) features live on the lost device» |
| 1b (233751) | app-fix | la misma sin `-framework MetalFX` | PASS 9/9 | primer cuadro bueno 0,22 s; «device rebuilt (generation 1, 3 memories, 7 buffers, 0 CPU mappings moved, 0 handle values seen before)» |
| 2 (233908) | app-fix | sin MetalFX | PASS 9/9 | **«2 of 8 textures on imports had a handle whose value is a memory of the new device now»** (err:3125); primer cuadro bueno 0,24 s |
| 3 (234035) control | instalado (reinicio34) | sin MetalFX | PASS 9/9 | sin fallo real no se reproduce el «package slot 3» |
| 3b (234141) control | instalado | sin MetalFX | PASS 9/9 | igual |
| 4 | app-fix | rebuild_core_probe | 46 checks, 0 failed: PASS | 2× «4 no-copy buffers imported again (4 from the core's own mapping…), 0 at a new GPU address» |

- En 1b–3b: «2 no-copy buffers imported again (2 from the core's own mapping of their pages), 0 at a new GPU address»,
  8× NVG_HEAP_FREE_UNBOUND, 0 PINNED/FREE_REFUSED/DMA_UNMAP_REFUSED/DMA_UNMAP_UNTRACKED/OSDESC_REFUSED; «device rebuilt
  after a GPU fault (generation 1)» en el registro unificado.
- La pasada 1 falla por otra puerta: la sonda que compila build_macos.sh enlaza MetalFX y, con el bundle de la cabeza,
  NVGMetal arranca NGX en ese proceso (frontal ngx_wanted: MetalFX cargado); `nvg_frontal_recover` no reconstruye un
  dispositivo con NGX vivo. Con el bundle de reinicio34 y la misma clase de sonda (prueba de Isaac) NGX no arrancaba.
- El guion cuenta el registro unificado por nombre de proceso; con la sonda renombrada (`nvgmetal_recover.nomfx`) su
  `.log` salió vacío y se recogió a mano.

Segunda tanda (6861325ad: la sonda ya no enlaza MetalFX; recompilada, `otool -L` sin MetalFX, en b5/app-head y
b5/app-fix; la de MetalFX guardada en b5/mfx/). WindowServer 159 y Xid 1 en todas.

- **Control, bundle instalado (reinicio34), `recuperacion-app.sh sinfallo`:** pasada 234655 PASS 9/9; pasada 234757
  **FAIL, rc=139**: «nvg: rebuild: an IOSurface plane could not be imported again», «device lost, not rebuilt: package
  slot 3: rebuild failed», la sonda cae con «signal 11 at 0x16e0». Reproduce sin fallo real la prueba de Isaac.
- **Bundle arreglado, `recuperacion-app.sh arreglo sinfallo`, 6 pasadas (234902–235409): 6/6 PASS 9/9**, «device
  rebuilt after a GPU fault» en las 6; en 1 (235310) «2 of 8 textures on imports had a handle whose value is a memory
  of the new device now»; «new memories had the handle value…» en ninguna.

## Con fallo real y el arreglo 1075fb191 (reinicio34, Isaac, 26-dic 00:03 local): PASS 9/9

`recuperacion-app.sh arreglo` (bundle `b5/app-fix`, sin instalar). Crudos en el Mac: `20261226-000355.*`.

- Sonda rc=0, «NVGMETAL_RECOVER PASS 9/9»; 120 cuadros buenos antes del fallo, 2 perdidos.
- Primer error a los 19,99 s; primer cuadro bueno (el 122) a los 20,37 s.
- Reconstruido 1 vez, «rebuild failed» 0; «2 no-copy buffers imported again (2 from the core's own mapping of their
  pages), 0 at a new GPU address».
- NVG_HEAP_FREE_UNBOUND 8, NVG_DMA_UNMAP_UNTRACKED 2; PINNED, FREE_REFUSED, DMA_UNMAP_REFUSED y OSDESC_REFUSED 0.
- WindowServer 159 antes y después; Xid del kernel 1 a 2 (el provocado).
