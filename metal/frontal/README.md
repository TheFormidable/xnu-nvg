# NVGMetal frontal (M3: compute)

> **Nota (22-dic-2026):** Describe el hito M3 (solo compute). Hoy el frontal cubre render, presentación, texturas, ICB y ray tracing (sin anunciar). El estado actual está en el [README](../../README.md) y lo que falta en [PENDIENTES](../../docs/PENDIENTES.md).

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

What M3 does not offer yet fails visibly (nil with an `NSError`, or the command buffer ends in
`MTLCommandBufferStatusError` with the reason) and is logged: textures, samplers, render, events, presentation,
argument buffers, indirect dispatch, `newBufferWithBytesNoCopy`, and struct/array function constants. Scalar and fixed
vector function constants are supported by air2nvvm; see `metal/core/README-args.md`. The device
answers `supportsFamily:` only for what it honours (Common1, Mac2).

Function constants (by index or by name, scalar types) reach air2nvvm as `--fc`. A compute pipeline's
`staticThreadgroupMemoryLength` and the kernel's `[[max_total_threads_per_threadgroup]]` come from air2nvvm's
reflection (`own_shared_bytes`, `max_total_threads`), read with a translation without templates when the pipeline is made.

Open before the first run on the GPU: the kernel layout (set 0 binding 640, dynamic uniform buffer; 48 bytes of push)
needs the record words NVIDIA's compiler resolves for it; the AIR -> NVVM thread is deriving them with two GPU rounds.
They go in `metal/frontal/compute-layout/` (`rules.txt`, `layout.txt`), which the bundle carries as
`Resources/compute-layout` and the device hands to `nvg_shader_set_compute_layout`. Until that directory exists the
device opens but refuses every compute pipeline with that reason (a kernel without those words reaches no buffer).
