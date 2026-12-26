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
