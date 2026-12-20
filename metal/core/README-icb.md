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

- Encoding from the GPU: an ICB in an argument buffer (`setIndirectCommandBuffer:`), the ICB's `gpuResourceID` (0, logged).
- `executeCommandsInBuffer:indirectBuffer:indirectBufferOffset:` (a range the GPU reads): the command buffer fails.
- Patch and mesh command types (nil at creation), ray tracing and dynamic attribute strides in the descriptor.
- In a command: raster state (depth-stencil, depth bias, clip mode, cull, winding, fill), attribute strides, stage-in
  regions, imageblocks, a pipeline made without `supportIndirectCommandBuffers` or not NVGMetal's. The command is
  marked; executing it fails the command buffer with that reason.
- CPU encoding of a private-storage ICB (Metal's rule too); executions over Metal's 16384 commands; ranges past the end.

## Capabilities (README-caps.md)

Claim `ICB` = phase 1; `FAMILY_COMMON3` also needs `ICB_GPU` (phase 2), so it stays NO until then. Evidence comes from
`nvgmetal_icb` on the RTX: one line per section (`cpu-render`, `cpu-compute`, `cpu-range`, `blit-reset-copy-optimize`,
`cpu-modified-after-encode`, `refusals`, `raster`, `gpu-range`), then `NVGMETAL_ICB PASS k/n`; `gpu-encode` is icbgpu's. The run is never skipped because of what the device answers.

`ICB` is **on** since nvgm14-35 (14th K1 boot, 05-dic): out30 = m3 f2d9e12 + runtime rt-109, `NVGMETAL_ICB PASS 39/39`,
rc 0, no Xid, with pixel readback in `cpu-render`. `ICB_GPU`, Common3 and Mac2 stay NO.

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
GPU: tools/tanda/sondas/icbgpu.m PASS, nvgmetal_icb 52/52 (k1-results/icbrange-20261220). Claim `ICB_GPU` on. The DGC
design below is kept for reference; it was not needed.

### Original design (13-dic)

GPU encoding and GPU-read ranges map to `VK_EXT_device_generated_commands` (the ICD has `deviceGeneratedCommands` and
`dynamicGeneratedPipelineLayout`; lavapipe 25.2 has it too, so the runtime half can be tested in the cloud).
Design (13-dic): an ICB is a buffer of DGC sequences, one per command, in a layout fixed per ICB:
`[EXECUTION_SET pipeline index] [PUSH_CONSTANT: address of the command's own buffer table] [INDEX_BUFFER] [DRAW | DRAW_INDEXED | DISPATCH]`;
air2nvvm lowers `air.set_pipeline_state_*_command`, `air.set_{vertex,fragment,kernel}_buffer_*_command`,
`air.draw_*_render_command`, `air.concurrent_dispatch_*_compute_command` and `air.reset_*_command` to stores into that
sequence; `executeCommandsInBuffer` becomes `vkCmdExecuteGeneratedCommandsEXT` (a GPU-read range: `sequenceCountAddress`).

Why it is not built yet (each needs a K1 oracle, not a guess):
1. Buffers reach shaders through the address table at set 0 binding 640, a dynamic uniform buffer; DGC cannot change a
   descriptor offset per sequence. The table address must come by push constant in ICB pipelines, and air2nvvm has no
   push-constant read: how the driver lowers one to NVVM and which S3 constant-bank rule it takes must be measured
   (oracle pb53: the graphics/compute oracle with a push-constant table pointer, same layout fingerprint expected).
2. Pipelines made from the driver's binaries under donated keys: whether `VK_PIPELINE_CREATE_2_INDIRECT_BINDABLE_BIT_EXT`
   (needed for execution sets) changes the keys, and whether `vkCreateIndirectExecutionSetEXT` accepts them
   (oracle pb54).
Until both answer, `ICB_GPU`, Common3 and Mac2 stay NO and the refusals keep their reason.
