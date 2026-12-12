# Medidas 12-dic ~03:34 (K1, RTX 5050, solo código de usuario)

- bench_frame.sh: "skipped: no Vulkan headers"; bench_render.sh: no compila en macOS (vulkan_core.h). Solo corren en Linux/lavapipe.
- GPU: MetalTest micro 03:32 en ../metaltest-perf-20261212-033250 (antes de reinstalar): commit->completed vacío 145 us, 1 dispatch 137 us,
  27196 CB/s, encode 2,06 us/dispatch, draw 0,35-0,93 us CPU, subida 6,4 GB/s (x8 Gen3), lectura 6,6, VRAM 295, replaceRegion 3,38 GB/s (CPU).
- Sin medir: reparto nvg-core / libnvg_abi / XnuNvgRMT por command buffer; escritura CPU directa a BAR1.
- ioreg.txt: PAT entrada 6 = UC-, xnvg-pat-wc=0, PCIe x8 8 GT/s.

## Error: el NVGMetal instalado a las 03:33:57 rompe todos los pipelines
"<fn>: the reflection has no resources" (MetalTest micro 1/12; math y scene igual). air2nvvm_translate devuelve r=0 con
reflect vacío y error basura al llamarlo con el air2nvvm_api.h actual: compatible con build/libair2nvvm.a antiguo (anterior
al campo nuevo de ea9c8474) enlazado con un frontal nuevo (inferido). La librería se reconstruyó a las 03:35; hay que
reconstruir e instalar el bundle. Un SIGSEGV de MetalTest en libnvidia-eglcore (03:34:11) ocurrió con ese bundle.
