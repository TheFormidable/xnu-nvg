# NVGMetal, package "texturas": textures, samplers and heaps

Branch `claude/nvgmetal-textures`, PR against `claude/nvgmetal-m3`. Core in C11 (`metal/core`), frontal in
Objective-C (`metal/frontal/NVGMTLTextures.{h,m}`), GPU probe `metal/frontal/tools/nvgmetal_textures.{m,metal}`.

## Files

| File | What |
|---|---|
| `nvg_texture_fmt.{h,c}` | Bridge to `nvg_format_table.h` and the F0 rules (`nvg_rules.c`): a format per MTLPixelFormat, the checks of a descriptor (`NVG_TEXFMT_OK / INVALID / UNSUPPORTED / PENDING`, always with the reason). The only file that includes `nvg_core.h`. |
| `nvg_texture.c` | MTLTexture over the driver's `VkImage`: creation, views, memory (own, on memory, on a buffer), the queue's image map, CPU access, requirements. |
| `nvg_texture_blit.c` | Texture blits, `generateMipmaps`, and the argument tables of each stage (textures and samplers) through the device's argument hook. |
| `nvg_sampler.c` | `MTLSamplerDescriptor` → `VkSampler`, shared between equal descriptors, `lodMinClamp/lodMaxClamp` variants. |
| `nvg_heap.{h,c}` | MTLHeap: automatic and placement heaps, their textures and buffers. |
| `nvg_texture_ext.h` | The package's API for the frontal and the other packages (beyond the integrator's `nvg_texture.h`). |
| `nvg_texture_pkg.h` | Internal to the package. |
| `test_textures.c`, `test_pkg_textures.sh` | Host test (run by `test_core.sh`). |
| `test_texel.c`, `test_pkg_texel.sh`, `testdata/texel_kernel.comp` | Host test of texture buffers: `NVG_TEXEL_BUFFER=1`, a kernel reads one and writes another. |
| `test_texel.c`, `test_pkg_texel.sh`, `testdata/texel_kernel.comp` | Host test of texture buffers (`NVG_TEXEL_BUFFER=1`, mutable set 0 bands, a kernel reading one and writing another). |

## What it offers

- **Types**: 1D, 1D array, 2D, 2D array, 2D multisample, cube, cube array (with `imageCubeArray`), 3D; mipmaps; every
  usage (`ShaderRead`, `ShaderWrite`, `RenderTarget`, `PixelFormatView`); swizzle (`MTLTextureSwizzleChannels`).
- **Formats**: those `nvg_format_table.h` gives the driver (measured on the RTX 5050). `A8Unorm` is `R8_UNORM` read
  through a `(0, 0, 0, R)` swizzle. BC1–BC7 when the device has `textureCompressionBC`. sRGB ↔ linear views without
  `PixelFormatView` (Metal's rule) through a format list.
- **Storage**: Shared, Managed and Private, all in device-local memory with optimal tiling. `replaceRegion` /
  `getBytes` of Shared and Managed textures go through a copy on the package's own queue (staging buffer with one
  resource id, so the queue orders the copies) that completes before they return. Linear textures over a buffer
  are copied straight into the buffer's memory.
- **Views** (`newTextureViewWithPixelFormat:textureType:levels:slices:swizzle:`): share their root's image, rid and
  hazard state; the root lives until its last view is gone. Attachment views (one level and slice range) are cached.
- **Over memory**: `nvg_texture_create_on_memory_ex` (presentation: IOSurface planes imported through NVGAccelerator,
  with the external handle types); linear 2D textures over an `MTLBuffer` (`newTextureWithDescriptor:offset:bytesPerRow:`),
  whose row pitch is the app's exactly: with `VK_EXT_image_drm_format_modifier` it is given to the driver; without it
  the driver's own linear pitch must be equal, otherwise refused.
- **Hazards**: every image is declared to the queue's tracker (UNDEFINED at first) and removed in its deferred
  release. Shader access is always `VK_IMAGE_LAYOUT_GENERAL` (the set 2 heap fixes one layout), copies use
  TRANSFER_SRC / TRANSFER_DST. A 3D texture has one layer for the tracker.
- **Blits**: texture ↔ texture (any region, every level and slice), buffer ↔ texture (with
  `DepthFromDepthStencil` / `StencilFromDepthStencil`), `generateMipmapsForTexture:` (linear blit per level, exact on
  2×2 averages).
- **Argument tables**: `setTexture` / `setSamplerState` (and the ranges and lod clamps) of compute, vertex and
  fragment, kept per command buffer until the encoder ends; the device's dispatch (and the render package's draw)
  gets the hazard uses and the descriptor writes through the package's `nvg_args_hook` (slot `NVG_EXT_TEXTURE`):
  sampled view at 32+n, storage view at 480+n, sampler at 160+n (Binding ABI v2).
- **Samplers**: every field of `MTLSamplerDescriptor` (`lodBias` and `reductionMode` where the SDK has them);
  `ClampToZero` is clamp-to-border transparent black; "not mipmapped" reads the base level only; pixel coordinates
  with Metal's restrictions. Equal descriptors share one `VkSampler`.
- **Constexpr samplers** (the samplers a shader declares; they never come through the API): air2nvvm binds
  constexpr sampler k at slot 16+k of the stage's sampler band (binding 176+k) and lists AIR's packed state in the
  reflection. `nvg_sampler_desc_from_air` reads it as a `MTLSamplerDescriptor` (the encoding measured with Apple's
  compiler, `tools/constexpr-samplers`), `nvg_static_samplers_from_reflection` makes the samplers, and
  `nvg_stage_set_static_samplers` binds them when the pipeline is set (compute, vertex, fragment). The frontal makes
  them once per function (`NVGMTLAttachStaticSamplers` at pipeline creation, `NVGMTLBindStaticSamplers` in
  `setComputePipelineState` / `setRenderPipelineState`). The app's `setSamplerState` takes Metal's 16 slots (0-15).
- **Heaps**: automatic (first fit at the driver's alignment, ranges back when the GPU is done or at once on
  `makeAliasable`) and placement (the app's offsets, aliasing allowed); `usedSize`, `maxAvailableSizeWithAlignment:`,
  `heapTextureSizeAndAlignWithDescriptor:`. Heap buffers are `nvg_buffer_create_on_memory` buffers. An automatic heap
  of 256 MiB or more takes its memory in 64 MiB pieces as resources land in it (a resource stays inside one piece, a
  larger one gets whole pieces of one allocation) and gives a piece back once its last resource is gone and the GPU is
  done; `currentAllocatedSize` is the memory held (C-078).
- **gpuResourceID**: the set 2 heap index (package "argumentos") in the low 32 bits, the rid's low 32 bits above.
  Without the arguments package in the tree the index is 0.

## What it refuses (always with the reason)

- ASTC, ETC, PVRTC (decided: not supported; BC1–BC7 instead), Memoryless, lossy compression, `ShaderAtomic` usage
  (pending), `MTLTextureTypeTextureBuffer` unless the device took `NVG_TEXEL_BUFFER=1` (set 0's texture and storage bands become
  VK_EXT_mutable_descriptor_type bindings of {image, texel buffer}; pb47 measured the same layout fingerprints; opt-in until a GPU runs it), sparse textures and sparse heaps, shared textures between processes.
- Whatever needs an optional feature the device was not created with (`nvg_device_caps`): `samplerAnisotropy`,
  `imageCubeArray`, `textureCompressionBC`, `shaderStorageImageMultisample`, `samplerMirrorClampToEdge`,
  `samplerFilterMinmax`.
- Metal's own invalid cases: CPU access to Private or multisample textures, a combined depth-stencil texture's CPU
  access, regions outside the level, views of incompatible types or sizes, sRGB storage, a comparison sampler with
  min/max reduction, ClampToZero with a non-transparent border color on another axis, `setSamplerState` past index 15.
- A constexpr sampler with a value nobody measured (bicubic filter, an unknown address mode or compare function, any
  bit above 57, a second word that is not 0): the pipeline is refused with the value. `compare_func::never` is what
  every constexpr sampler without a comparison carries (MSL has no `none`), and it means no comparison, as `Never`
  does for an API sampler.

## GPU validation

The host test runs on lavapipe (Mesa) with ASan/UBSan, the validation layer and synchronization validation: 273 checks,
clean. The probe `tools/nvgmetal_textures` (built by `build_macos.sh`) covers CPU access of every type, the refusals,
blits, generateMipmaps, depth-stencil aspects, views, BC1/BC7, sampling, read / read_write / write-only access (with and
without size queries, with and without a buffer), 1D/2D/array/3D reads, linear textures over a buffer and heaps:

    nvgmetal_textures OUT/NVGMetal.bundle OUT/nvgmetal_textures.metallib [service] [--only SECTION,...]

**RTX 5050, 14th K1 (2026-12-05 03:34Z): NVGMETAL_TEXTURES PASS 82/82**, 0 Xid, no refused unmap (out30 = m3 f2d9e12
with #104 #106 #111 #112, runtime rt-109; `~/xnu-nvg-work/k1/runs/nvgm14-33`). On the way there the probe's
sections isolated three faults outside this package: storage texture size queries (AIR→NVVM), the S3 state of kernels
with no buffer (AIR→NVVM: `rw`, `sample`, `fstore-ng` failed and their `-buf` twins passed) and Private depth images
whose sparse reservation vfd refused to unmap (runtime).

The capability answers (`supportsBCTextureCompression`, `readWriteTextureSupport`, ...) still change only through
`metal/caps/nvgmetal-caps.json` and its own runs (README-caps.md): this probe is part of the evidence for BC and
read-write tier 1, not all of it.

## For the other packages

- **Render**: `nvg_stage_set_texture/sampler(c, NVG_LAYOUT_VERTEX|FRAGMENT, ...)`; uses come through the hook in
  GENERAL, so their barriers must be recorded before `vkCmdBeginRendering`. Attachments:
  `nvg_texture_attachment_view(d, t, mip, base_layer, layers)` (a 3D texture's base_layer is its depth slice).
- **Presentation**: `NVGMTLTexture -initWithDevice:texture:descriptor:`, `-core`, overridable `-destroyCore`;
  `nvg_texture_create_on_memory_ex` (the memory stays the caller's).
- **Arguments**: `-gpuResourceID` (heap index), `-nvgRid` on textures, `-nvgForEachRid:` on heaps.
- **Integrator**: `nvg_texture_package_init(d)` at device creation registers the argument hook before any recording
  (the frontal also calls it lazily on the first texture, sampler or heap).

## Later

- Reuse the reference driver's own `nvmtl_texrc.h` (texture recycling) once allocation shows up in profiles.
- Texture atomics, texture buffers on a GPU (host test only), sparse textures (nvg_sparse.c has the binds).
