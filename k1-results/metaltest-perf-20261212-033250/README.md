# K1 24H241 12-12 03:32: MetalTest micro + scene (NVGA 0.6.29, NVGFB 0.1.11, installed NVGMetal before 16615cb9)

bench_frame/bench_render (metal/core) do not run on macOS (they need Linux Vulkan headers and --wrap), so these are
MetalTest's GPU numbers instead.

- commit to completion handler: empty 145 us, one dispatch 137 us (p50 of 200); 27196 command buffers/s
- serial dispatch: CPU encode 2.06 us, GPU 1.26 us
- 32 MB upload 6.4 GB/s, readback 6.6, VRAM copy 295; replaceRegion 3.38 GB/s (CPU), buffer-to-texture blit 6.67 GB/s
- FP32 17168 GFLOPS, fill rgba8 92 Gpix/s
- micro 12/12 PASS. scene FAILS: fragment opcode 0xe2a unknown to nvg_s3_opclass.h (words 12007e2a 00000006 08f21000
  001e2400), the same opcode as math_precision's compute failure (word 14007e2a 00000006 09741000 001e2400)
