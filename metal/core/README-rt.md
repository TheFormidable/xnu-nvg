# NVGMetal ray tracing (package "rt")

Metal acceleration structures and intersection over the proprietary Vulkan ICD (VK_KHR_acceleration_structure +
ray_query). Core: `nvg_rt.h/.c`; frontal: `metal/frontal/NVGMTLRayTracing.m`. **On by default** in apps that create
acceleration structures (see "Default"); ray tracing probes 58/58 on the RTX 5050 (reinicio16-24, see the README).

## Opt-in and opt-out
`NVGMETAL_RAYTRACING=1` forces the device with `NVG_DEV_RAY_TRACING`, `0` refuses it. The ICD loads its CUDA module when a
device enables the AS extensions, so processes that do not ray trace never pay it.

## Design
- An acceleration structure is a Private buffer (AS storage usage) plus a VkAccelerationStructureKHR created lazily when
  the first build tells its type (Metal's `newAccelerationStructureWithSize:` has no type).
- GPU address of the structure = address of its storage buffer; checked against `vkGetAccelerationStructureDeviceAddressKHR`
  at creation (a mismatch refuses the build). A shader receives it as a u64 in its buffer table entry
  (`setAccelerationStructure:atBufferIndex:` -> `nvg_compute_set_buffer`).
- Metal instance descriptors (64 B; user-ID 68 B) and triangle transforms are converted to Vulkan layouts on the CPU at
  build executes, by a compute kernel (`nvg_as_convert.comp`): instance and transform buffers may be Private or GPU-written.
- Winding: Metal default (clockwise front) -> Vulkan instance flip bit set; `FrontFacingWindingCounterClockwise` -> clear.
  Established on lavapipe.
- Indexed triangles: `maxVertex` = vertex count if given, else the buffer extent, else 3*tris-1.
- Compaction size is written as a uint32 into the app's buffer (`writeCompactedAccelerationStructureSize`).
- Hazards: stages `NVG_STAGE_AS_BUILD`/`AS_COPY`, accesses `NVG_ACCESS_AS_READ/WRITE`; buffers holding a structure add AS_READ
  to dispatch/draw uses.
- Vertex formats: Float3, Float2, Half2, Half4, Short2/4Normalized. Mask above 8 bits (0xFFFFFFFF = 0xFF) and ids above
  24 bits are refused.

## Shaders
air2nvvm translates `air.intersect.*`, intersection queries and intersection function tables. Curve geometry is converted
by NVGMetal (control points, radii, index buffers).

## Motion (emulated, announced)
Keyframed geometry (`NVG_AS_GEOM_MOTION_*`): boxes over all keyframes, resolved at the ray's time (`mathlib/motion_rt.c`,
`mathlib/curve_rt.c`). Moving instances (`NVG_AS_INSTANCE_*MOTION`): mask 0 in the hardware's structure, listed by
`nvg_as_convert.comp` and traced one by one after the main query (`__nvg_minstance`). Probe: `tools/nvgmetal_motion`.

## Refused with a reason (never pretended)
Unknown motion transform types; motion transforms outside their buffer.

## Tests
- `sh metal/core/test_pkg_rt.sh`: lavapipe (Mesa 25) with the Khronos validation and sync validation layers, ASan/UBSan:
  conversions, a scene (3 BLAS, 4-instance TLAS) checked against a CPU ray tracer on 384 rays, compaction, copy, refit,
  refusals. Needs `mesa-vulkan-drivers vulkan-validationlayers glslang-tools`.
- GPU: `tools/nvgmetal_rt` (+ `nvgmetal_rt.metal`), run with `NVGMETAL_RAYTRACING=1`. Last line `NVGMETAL_RT PASS k/n`.

## Default
Ray tracing is enabled per process when the application's own images (not macOS's) name a selector that makes an acceleration structure (`accelerationStructureSizesWithDescriptor:`, `newAccelerationStructureWithDescriptor:`, `newAccelerationStructureWithSize:`); never for macOS's own processes. Cost when enabled: +0.5 s device creation and +146 MiB of private memory per process (NVIDIA loads its CUDA module). `NVGMETAL_RAYTRACING=1` or `0` overrides. A library loaded after the device is made is not seen: use the variable.
