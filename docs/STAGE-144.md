# Stage 144: first offscreen rendering and VkDevice lifecycle gate

Physical results on the RTX 5050 (10de:2d83, RM 620.70.06), proprietary
NVIDIA Vulkan ICD running in the strict five-module disposable worker.

## Commands

```sh
bash run_abi_gate.sh
python3 elf_first_exec.py --mode egl-instance --with-spirv --device-probe --fill-probe \
  --full-closure --rm-query --rm-roots --graphics-probe --render-dir render-out \
  --cycles 100 --output stage144-cycles100.json
```

`--graphics-probe` and `--cycles N` run only after the Stage 142 fill probe
passes in the same worker (Stage 142 stays the functional reference).

## Offscreen triangle (Vulkan 1.0 render pass path)

1. `VkImage` 256x256 `R8G8B8A8_UNORM`, optimal tiling, device-local memory.
2. Vertex and fragment shaders as SPIR-V 1.0 from `spirv_asm.py` (a small,
   deterministic assembler with structural validation; the Mac has no
   glslang). The NVIDIA ICD compiles them (`libnvidia-glvkspirv` +
   `libnvidia-gpucomp`); NAK is not involved.
3. `vkCreateGraphicsPipelines` through NVIDIA: 10-18 ms per pipeline.
4. `vkCmdDraw(3)` inside a render pass (clear, store, final layout
   TRANSFER_SRC), `vkCmdCopyImageToBuffer` into host-coherent memory that was
   pre-filled with a 0x5a sentinel, then a transfer-to-host barrier.
5. Every pixel farther than 1.5 px from an edge is checked against a CPU
   oracle: 17,672 interior + 45,836 exterior pixels, 0 mismatches, 0
   sentinel pixels left, for both a solid and a per-vertex interpolated
   triangle. PNGs are written to `--render-dir`.

Evidence that the GPU produced the image: the first attempt, while the
device-local image mapping was still refused locally, ended in
`VK_ERROR_DEVICE_LOST` on the fence (a GPU fault on unmapped memory, the
desktop was unaffected) and the worker exited without freeing anything.

## Depth-tested cube (vertex input, UBO, push constants, D32)

Indexed cube (24 vertices, 36 `uint16` indices) from a host-visible vertex
buffer (`R32G32B32_SFLOAT` position and color), MVP from a uniform buffer
through a descriptor set (std140 column-major `mat4`), a `vec4` tint from
push constants, `D32_SFLOAT` depth attachment with `LESS`, culling disabled so
that hidden faces are resolved by the depth test. CPU oracle with per-pixel
nearest-depth search: 57,277 pixels checked, 0 mismatches, exactly 3 visible
faces, NVIDIA pipeline compile 12 ms.

## Textured quad (image upload, sampler, layout barriers)

64x64 RGBA8 texture uploaded from a staging buffer with
`vkCmdCopyBufferToImage` between explicit image barriers
(UNDEFINED -> TRANSFER_DST -> SHADER_READ_ONLY), nearest sampler, combined
image sampler descriptor, `OpImageSampleImplicitLod` in the fragment
shader. 65,020 pixels checked against exact texel lookup, 0 mismatches. No
new RM profile was needed.

## Lit instanced scene with indirect draws

Four cubes from one mesh: per-vertex position/normal binding plus a
per-instance offset/color binding (`inputRate INSTANCE`), view-projection
and light direction in a UBO, Lambert lighting with `GLSL.std.450 FMax`,
depth test, and two `vkCmdDrawIndexedIndirect` calls (two instances each).
53,402 pixels checked (tolerance 2/255), 0 mismatches, 8 distinct lit
colors.

## Compute, storage buffers, specialization and pipeline cache

One SPIR-V compute module (`local_size_x=64`, `constant_id=0` K) over a
device storage buffer, specialized with K=3 and K=5: 0 wrong values in
either. Pipeline cache round trip: `vkGetPipelineCacheData` gives about
6.9 KB with a valid header (size 32, version 1, vendor 0x10de, device
0x2d83); a cache seeded from it cuts the compile from about 10 ms (cold) to
0.013 ms (warm).

## PBR materials (Cook-Torrance GGX)

Six quads with distinct albedo, metallic (0/1) and roughness (0.3, 0.55,
0.85), a point light and a per-pixel fragment shader with GGX distribution,
Smith-Schlick geometry, Schlick Fresnel with `F0=mix(0.04,albedo,metallic)`,
Lambert diffuse, ambient and Reinhard tone mapping (`GLSL.std.450`
Normalize/FMax/FMix). The quads face the camera, so the world position of
every pixel is an exact unprojection and the CPU oracle (`pbr_shade`)
evaluates the same equations in double precision: 60,688 pixels checked,
0 outside tolerance 3/255, maximum channel error 1/255, 821 distinct colors.

## Vulkan 1.3: timeline semaphores and dynamic rendering

The physical device reports Vulkan 1.4.357. A second instance with
`apiVersion 1.3` is created only for these tests (the Stage 142 reference
instance stays 1.0), and the device enables `timelineSemaphore` and
`dynamicRendering` through their feature structs.

- Timeline semaphores, one queue, submitted in order: A fills VRAM and
  signals 1; B waits 1, copies to host memory and signals 2; the host waits
  for 2 (all 16,384 words correct). C then waits for 3, which only the host
  can signal: a zero-timeout wait for 4 returns `VK_TIMEOUT`, the counter
  stays 2 and the target half of the buffer is untouched, proving the GPU
  really blocked. After `vkSignalSemaphore(3)`, C completes, the counter
  reads 4 and C's fill is verified.
- Dynamic rendering: the interpolated triangle with `vkCmdBeginRendering`,
  no `VkRenderPass`/`VkFramebuffer`, pipeline created with
  `VkPipelineRenderingCreateInfo`, explicit layout barriers: 63,508 pixels,
  0 mismatches.

A first version of the timeline test submitted the waiter before its
signaler on the same queue and timed out (`VK_TIMEOUT` after 5 s): a
same-queue wait-before-signal cannot make progress. The worker followed the
uncertain policy and exited without freeing anything; the desktop was
unaffected. The test was corrected, not the validation.

`vkSignalSemaphore` makes the ICD call `NV2080_CTRL_CMD_EVENT_SET_TRIGGER_FIFO`
(0x20800308) to wake host waiters. It is now forwarded only when `hEvent` is
one of the worker's own live `NV01_EVENT` objects under its subdevice,
translated to the native handle. `hEvent 0` is refused because RM would then
notify every client's HOST non-stall events on the GPU. RM matches events by
handle value only, so a handle collision with another client could produce a
spurious wake-up there; OS-event waiters re-check their semaphores, so this
is benign, but it is noted.

## New exact RM profiles (native/vfd.c)

Device-local `VkDeviceMemory` and optimal-tiling images required, decoded
against `nvos.h` 620.70.06:

- NVOS32 physical: flags `0xc10d` (provided name, map not required,
  forced 64 KiB alignment), attr `0x1000000`/`0x1002000`
  (PAGE_SIZE_BIG, VIDMEM, COMPR NONE/ANY), attr2 4 (GPU cacheable).
- NVOS32 virtual: the existing `0xa0100`/`0x11000000` family with attr2 6
  (PREFER_ZBC) at 64 KiB alignment.
- NVOS32 sparse VA reservation typed `NVOS32_TYPE_TEXTURE` with attr
  `0x1022004` (DEPTH_32, COMPR_ANY, BLOCK_LINEAR, BIG). The NVOS32 type is
  now passed to RM instead of being dropped.
- Typed image VA reservations are field-decoded (`typed_sparse_attr`):
  TEXTURE or DEPTH, single sample, block linear, BIG pages, VIDMEM,
  compression NONE/ANY, Z type and ZS packing only for DEPTH. DEPTH
  reservations may carry the surface width/height (passed to RM for ZCULL).
- CPU-mappable VIDMEM (`0x400d`, attr 0) for the ICD's upload pool, mapped
  through BAR1, and its 2 MiB huge-page VA (attr `0x11800000`, attr2
  `0x100005`). Before this the ICD retried 9 times and fell back to sysmem.
- NVOS46 `ENABLE_FORCE_COMPRESSED_MAP` (bit 30), accepted only together with
  `PAGE_KIND_VIRTUAL` as the header documents, for ordinary and sparse maps.

Everything else (ownership, ranges, sizes, sparse overlap, rollback) is
unchanged. Refused DMA profiles now log `NVG_WORKER_DMA_PROFILE_REFUSED`.

## 100-cycle lifecycle gate

Each cycle: `vkCreateDevice`, three buffers (host, device-local, host),
host->VRAM copy, GPU fill of the last quarter in VRAM, VRAM->host copy,
full byte verification, `vkDeviceWaitIdle`, reverse-order destruction,
`vkDestroyDevice`. Sizes rotate 4 KiB, 64 KiB, 1 MiB, 8 MiB.

- 100/100 verified (227 MiB moved), 19-20 s in one worker. Re-run after all
  scenes above in the same worker: 100/100, census identical to baseline,
  4999/4999 RM descriptors closed, cleanup rc 0.
- `nvg_vfd_census` (new, read-only) counts every tracked RM object after
  each cycle: identical to the pre-cycle baseline in all 100 cycles (no
  growth of roots, heaps, channels, events, sparse binds, notifiers...).
- RM descriptors: 4676 opened / 4676 closed, terminal cleanup rc 0.
- Mach thread count stable (2).
- Median submit+fence: 0.09 ms (4 KiB), 0.11 ms (64 KiB), 0.46 ms (1 MiB),
  2.7 ms (8 MiB, about 3 GB/s each way including the fill).

### Residual guest heap growth (open)

The new guest allocation accounting (`nvg_guest_heap_stats`, optional
call-site table `nvg_guest_heap_mark/sites`) shows the ICD retains exactly
4 x 256 B + 4 x 32 B per VkDevice lifecycle, all through eglcore's
allocator wrapper (`eglcore+0x981605`, callers near `+0x9c6b30`). It does
not scale with memory objects or sizes, no RM object, descriptor or thread
leaks with it, and process resident size plateaus after ~100 cycles. It is
reported, not hidden; root cause inside eglcore is still to be identified.

## Recovery policy

A failed `vkQueueSubmit` or fence wait (including `VK_ERROR_DEVICE_LOST`)
never frees or reuses possibly in-flight objects: the worker emits
`stage144_uncertain` and exits 3. Recovery is a fresh worker process.

## Still pending in Phase 01

Controls `0x20808159` (332 B, NV2080 GPU legacy category, message 0x59) and
`0x20810107` (2 B, class 0x2081) are not defined in the 620.70.06 open SDK
headers. They are refused once per process and the ICD continues; every
scene and cycle passes without them, so no need has been shown yet; NVOS02 class 0x3e; memfd sealing; mixed
RM/ordinary poll; multi-consumer events; sparse 4 KiB/BOTH page sizes.
