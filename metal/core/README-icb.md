# NVGMetal: indirect command buffers (MTLIndirectCommandBuffer)

Package "argumentos". Core: `nvg_icb.h` / `nvg_icb.c`. Frontal: `metal/frontal/NVGMTLIndirect.m`.
Host tests: `test_icb.c` (`test_pkg_icb.sh`, run by `test_core.sh`). GPU probe: `metal/frontal/tools/nvgmetal_icb.{m,metal}`.

## What works (phase 1: encoded by the CPU)

| Metal | NVGMetal |
|---|---|
| `newIndirectCommandBufferWithDescriptor:maxCommandCount:options:` | render ICBs (Draw, DrawIndexed) or compute ICBs (ConcurrentDispatch, ConcurrentDispatchThreads); inherited or own pipeline and buffers; up to 31 buffers per stage |
| `indirectRenderCommandAtIndex:` / `indirectComputeCommandAtIndex:` | pipeline, vertex/fragment/kernel buffers, draws, indexed draws, both dispatch kinds, threadgroup memory, barriers, `reset` |
| `resetWithRange:` | yes |
| `executeCommandsInBuffer:withRange:` (render and compute encoders) | the range is replayed into the encoder when it is encoded, through the encoder's own paths (`nvg_render_*`, `nvg_compute_*`): same hazards, barriers, validation and pipelines. The encoder's pipeline and buffers are put back afterwards (`nvg_render_save/restore`, saved compute state) |
| blit `copyIndirectCommandBuffer`, `resetCommandsInBuffer`, `optimizeIndirectCommandBuffer` | applied when encoded, in the command buffer's order with the executions; copies follow memmove order inside one ICB; optimize keeps the contents' meaning (the replay already skips empty commands and unchanged bindings) |

Each execution keeps the ICB and every object its range uses until the command buffer completes.

## The one difference from Apple's driver, made visible

Metal reads an ICB when the GPU executes it; NVGMetal records its commands when the execution is encoded. A CPU write
to an ICB after one of its executions was encoded and before that command buffer was committed would otherwise run
stale commands, so the commit fails with the reason ("written by the CPU after an execution of it was encoded"). Writes
before the encoding or after the commit are fine. The blit encoder's writes are ordered like Metal's and do not count.

## Refused with the reason (never pretended)

- Patch and mesh command types (nil at creation), ray tracing and dynamic attribute strides in the descriptor.
- In a command: raster state (depth-stencil, depth bias, clip mode, cull, winding, fill), attribute strides, stage-in
  regions, imageblocks, a pipeline made without `supportIndirectCommandBuffers` or not NVGMetal's. The command is
  marked; executing it fails the command buffer with that reason.
- CPU encoding of a private-storage ICB (Metal's rule too); executions over Metal's 16384 commands; ranges past the end.

## Capabilities (README-caps.md)

Claims `ICB` (encoded by the CPU) and `ICB_GPU` (encoded by the GPU) are **on**, with their runs in
`metal/caps/nvgmetal-caps.json` (nvgm14-35, 05-dic; icbgpu PASS, 20-dic). Evidence comes from `nvgmetal_icb` on the RTX:
one line per section, then `NVGMETAL_ICB PASS k/n`; `gpu-encode` is icbgpu's.

Run (GPU window, after the bundle is built): `nvgmetal_icb OUT/NVGMetal.bundle OUT/nvgmetal_icb.metallib`; with `-`
instead of the bundle it runs on Apple's driver as the reference.

## Phase 2: encoded by kernels (done 20-dic)

`nvg_icb_gpu.h` records; air2nvvm lowers the encode intrinsics to them; two gather kernels in metal/shader/builtin
turn them into indirect commands on the GPU.
- Render (`nvg_icb_gather`, `nvg_icb_execute_render_gpu`): one indirect draw per candidate pipeline, primitive type and
  kind. With inheritBuffers NO, each command draws with its own vertex and fragment tables.
- Compute (`nvg_icb_gather_compute`, `nvg_icb_execute_compute_gpu`): one indirect dispatch per candidate kernel and
  threadgroup shape (size + threadgroup memory). A Vulkan dispatch fixes both when it is recorded, so the shapes are
  the frontal's (a warp, the maximum) plus every shape the records hold when the execution is encoded. Commands run in
  slot order, and with inheritBuffers NO each one gets its own kernel table. A command of an unseen shape does not run
  that time.
- GPU-read range (`executeCommandsInBuffer:indirectBuffer:`, render and compute): the gather skips the slots outside
  {location, length}. A CPU-encoded ICB is mirrored first; in render, commands with raster state, attribute strides or
  mesh draws are refused there.
GPU: tools/tanda/sondas/icbgpu.m PASS, nvgmetal_icb 52/52 (k1-results/icbrange-20261220). Claim `ICB_GPU` on.

### Original design (13-dic)
