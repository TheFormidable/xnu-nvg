# NVGMetal ray tracing (package "rt")

Metal acceleration structures over the proprietary Vulkan ICD (VK_KHR_acceleration_structure + ray_query). Core:
`nvg_rt.h/.c`; frontal: `metal/frontal/NVGMTLRayTracing.m`. **Not announced**: `supportsRaytracing` stays NO (claim
RAYTRACING is off) until a run on the RTX passes `tools/nvgmetal_rt` including the shader phase.

## Opt-in
`NVGMETAL_RAYTRACING=1` makes the frontal create the device with `NVG_DEV_RAY_TRACING`. The ICD loads its CUDA module when
a device enables the AS extensions, so WindowServer and games that do not ray trace never pay it. Without the flag every
call is refused with that reason.

## Design
- An acceleration structure is a Private buffer (AS storage usage) plus a VkAccelerationStructureKHR created lazily when
  the first build tells its type (Metal's `newAccelerationStructureWithSize:` has no type).
- GPU address of the structure = address of its storage buffer; checked against `vkGetAccelerationStructureDeviceAddressKHR`
  at creation (a mismatch refuses the build). A shader receives it as a u64 in its buffer table entry
  (`setAccelerationStructure:atBufferIndex:` -> `nvg_compute_set_buffer`).
- Metal instance descriptors (64 B; user-ID 68 B) and triangle transforms are converted to Vulkan layouts on the CPU at
  build executes, by a compute kernel (`nvg_as_convert.comp`): instance and transform buffers may be Private or GPU-written.
- Winding: Metal default (clockwise front) -> Vulkan instance flip bit set; `FrontFacingWindingCounterClockwise` -> clear.
  Established on lavapipe; **to confirm on the RTX** before announcing anything.
- Indexed triangles: `maxVertex` = vertex count if given, else the buffer extent, else 3*tris-1.
- Compaction size is written as a uint32 into the app's buffer (`writeCompactedAccelerationStructureSize`).
- Hazards: stages `NVG_STAGE_AS_BUILD`/`AS_COPY`, accesses `NVG_ACCESS_AS_READ/WRITE`; buffers holding a structure add AS_READ
  to dispatch/draw uses.
- Vertex formats: Float3, Float2, Half2, Half4, Short2/4Normalized. Mask above 8 bits (0xFFFFFFFF = 0xFF) and ids above
  24 bits are refused.

## Refused with a reason (never pretended)
Motion (instances and geometry), curves, indirect instance descriptors, primitive data, Half3 vertices, structures in
heaps and argument buffers, intersection/visible function tables, GPU-written instance buffers.

## Shaders (phase 2)
air2nvvm does not translate `air.intersect.*` yet. NVIDIA lowers `rayQuery*` to `nv_rq_*` intrinsics; the rest of that ABI
is learned from the corpus `shader/nvvm_graphics/shaders/rq_*.comp` (request: `/mnt/project-files/rt/PEDIDO-MAC.md`).
The probe's shader phase reports PENDING until then.

## Tests
- `sh metal/core/test_pkg_rt.sh`: lavapipe (Mesa 25) with the Khronos validation and sync validation layers, ASan/UBSan:
  conversions, a scene (3 BLAS, 4-instance TLAS) checked against a CPU ray tracer on 384 rays, compaction, copy, refit,
  refusals. Needs `mesa-vulkan-drivers vulkan-validationlayers glslang-tools`.
- GPU: `tools/nvgmetal_rt` (+ `nvgmetal_rt.metal`), run with `NVGMETAL_RAYTRACING=1`. Last line `NVGMETAL_RT PASS k/n`.

## Default
Ray tracing is enabled per process when the application's own images (not macOS's) name a selector that makes an acceleration structure (`accelerationStructureSizesWithDescriptor:`, `newAccelerationStructureWithDescriptor:`, `newAccelerationStructureWithSize:`); never for macOS's own processes. Cost when enabled: +0.5 s device creation and +146 MiB of private memory per process (NVIDIA loads its CUDA module). `NVGMETAL_RAYTRACING=1` or `0` overrides. A library loaded after the device is made is not seen: use the variable.
