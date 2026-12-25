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
