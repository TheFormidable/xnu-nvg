# NVGMetal frontal

The Objective-C side of NVGMetal: the classes Metal talks to. Metal loads `NVGMetal.bundle` for the accelerator whose
`MetalPluginName` names it (NVGAccelerator) and creates `NVGMTLDevice` with `-initWithAcceleratorPort:`.

| file | what |
|---|---|
| `NVGMetal.h` | the classes and the one private base, `MTLIOAccelDevice` (spec/spi-census.md §1) |
| `NVGMTLDevice.m` | the device: limits, families, buffers, queues, libraries (metallib, file, URL, source through Apple's compiler and `libraryDataContents`), compute pipelines, fences |
| `NVGMTLResources.m` | buffers, libraries (`nvg_metallib`), functions (their AIR), compute pipelines (a variant per threadgroup size and threadgroup memory, built by `nvg_shader_compute_pipeline`: AIR -> NVVM -> S3) |
| `NVGMTLPipelineCache.m` | package 7: the app's pipeline cache (every stage's NVuc kept per app and identity), `MTLBinaryArchive`, creation with completion handlers on NVGMetal's compile queue, refusals of linked functions and dynamic libraries (`metal/shader/README-pipeline-cache.md`) |
| `NVGMTLCommands.m` | command queues, command buffers (Metal's states, handlers, waits, retained references), compute and blit encoders |
| `nvg_frontal.{h,c}`, `nvg_frontal_rt.c` | the device's start in C: NGI (runtime, Vulkan entry, NVIDIA's compiler), `nvg_device`, `nvg_shader`, the S3 context, all or nothing |
| `build_macos.sh OUT` | builds `OUT/NVGMetal.bundle` on the Mac, CPU only; installs nothing |

The frontal also covers render, mesh, tile shading, presentation, textures, argument buffers, ICB, events and ray
tracing; each has its own `NVGMTL*.m` and a `metal/core/README-*.md`. What it cannot do fails visibly (nil with an
`NSError`, or the command buffer ends in `MTLCommandBufferStatusError`) and is logged. `supportsFamily:` answers come from
`metal/caps/nvgmetal-caps.json`.

Function constants (by index or by name) reach air2nvvm as `--fc`. The compute and graphics layouts the bundle carries are
in `compute-layout/` and `graphics-layout/`; without them the device refuses the pipeline with that reason.
