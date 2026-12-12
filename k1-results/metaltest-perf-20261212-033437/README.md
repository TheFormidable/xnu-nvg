# K1 24H241 12-12 03:34-03:50: MetalTest with the NVGMetal of this branch, loaded without installing

The bundle is injected with a test-only dylib (interposes MTLCopyAllDevices/MTLCreateSystemDefaultDevice). The first
runs (scene.json/math.json before 03:36) used a bundle linked with a libair2nvvm.a of 12-10: every pipeline failed with
"the reflection has no resources". Results after rebuilding libair2nvvm (bundle frontal 4dcf0db807c6d8cc):

- micro 12/12; tests: 22 PASS before metalfx_spatial (aborts the process), then 20 PASS, 2 FAIL, 4 UNSUPPORTED
  (math_precision and int64_math pass)
- texture_buffer_offsets passes with NVG_TEXEL_BUFFER=1
- tessellation_quad with NVG_TESSELLATION=1: "no measured S3 compute state for layout f3a76a5eb989f60c
  (measured 6fc0f39f6161cb8a pb40c, 0d2611a5200dfc98 pb41)" on compute pipeline tessFactors
- scene (light, even --frames 6) HANGS: main thread waits in nvg_cb_create for a free command buffer
  (cq->alive == max_alive), no Xid in the kernel log
