# metal/: NVGMetal

NVGMetal is the Metal implementation of xnu-nvg for NVIDIA's proprietary driver, meant to replace the Metal plugin
derived from NullMoth (the fork `TheFormidable/nvidia-macos-driver`) with one written from behaviour specifications and
our own tests. Nothing of it runs yet; this folder holds the design and the first contracts (phase M1).

Decisions of 2026-12-03 (Isaac): NVGMetal lives here, in one canonical repository for the whole driver infrastructure
(MetalTest stays separate); one ELF runtime per process shared by graphics, CUDA, NGX/DLSS and video; the only shader
frontend is AIR -> NVVM graphics, and the SPIR-V carrier of phase S1 is provisional only; the fork's plugin may act as
a per-app selector in M6, never as a permanent dependency; transparent device rebuild is postponed; design and
research of an independent XNU kernel driver may start, but the operating kext is not replaced.

| path | what |
|---|---|
| `docs/` | the design (00-INDICE.md first): Metal contract, execution model, NGI, RMT, IOSurface/presentation, video/audio, init/recovery/telemetry, migration |
| `caps/nvgmetal-caps.json` | the single capability table: what NVGMetal may claim, what each claim requires and which test proves it |
| `../include/nvg_api.h` | NGI v1 (draft): the contract between NVGMetal and xnu-nvg |
| `../include/nvg_binding_abi.h` | NVG Binding ABI v2: the resource layout shared by nvg-core and air2nvvm |
| `../include/rmt_abi.h`, `../native/rmt_table.c` | RMT v1 (draft): what xnu-nvg needs from a kernel driver, and the allowlist of Linux RM ioctls the guest ABI takes today |
| `caps/features-620.70.06.txt` | the extensions and features the driver really announces (293 device extensions), analysed in `docs/09-capacidades-medidas.md` |
| `caps/caps-620.70.06-decoded.json` | the same driver measured on the Mac with `nvg_caps_dump`, feature bits named by `native/inproc/decode_caps.py`, queue families and memory types |
| `docs/spec/spi-census-MetalTest.json` | which Objective-C messages Apple's frameworks sent to the Metal plugin while MetalTest ran, classified by role (docs/10) |
| `../native/inproc/nvg_ngi.c` | NGI v1 first slice: `nvg_runtime_open/close/error/vk/identity/caps` over the existing facade, without changing it (`native/build_ngi.sh [--run]`, Mac) |
| `../native/inproc/nvg_s3_blob.c` | S3: the compute pipeline binary NVIDIA's ICD runs, built from an NVuc of air2nvvm's NVVM (no SPIR-V, no hook, no driver export); host test `native/test_s3_blob.sh`, GPU questions in `research/nvvm_graphics/pb/payload/blobs/README.md` (pb7) |
| `core/` | nvg-core, first slice (pure C11, Linux-testable): the MTLPixelFormat table with the driver's measured features (`gen_formats.py` -> `nvg_format_table.h`), the F0 rules that answer UNSUPPORTED with a reason for ASTC, ETC/PVRTC, tile memory, imageblocks and memoryless (`nvg_rules.c`), and the F3 sparse logic that turns Metal tile regions, the mip tail and sparse heap pages into vkQueueBindSparse binds (`nvg_sparse.c`), and the S3 pipeline-state keys of a GLVC (output mask, blend optimizations, depth/stencil writes, per-sample shading, dead outputs, vertex mode) from a Metal render pipeline, checked byte for byte against the driver's text of the 35 pb32 pipelines (`nvg_glvc_state.c`, `caps/glvc-state-pb32.txt`) |
| `shader/` | NVGMetal's shader compiler (`nvg_shader.c`): a Metal function's AIR to a VkPipeline of the proprietary driver in one call, in process, through the only production path AIR -> NVVM (libair2nvvm) -> state keys (nvg_glvc_with_state) -> NVuc (nvg_s3_compile, NVIDIA's own compiler) -> S3 pipeline (nvg_s3_pipeline): compute, vertex + fragment, mesh + fragment, object + mesh + fragment; varyings linked by name (fragment's order first). CPU test `shader/check_shader.sh <NVIDIA lib dir> <probe_stages3>`: equal byte for byte to the command chain and to the pb38 blobs the RTX 5050 drew |
| `core/nvg_exec.{h,c}` | NVGMetal M3, first slice of the execution model (design `docs/02-modelo-ejecucion.md`): 64-bit resource ids whose slot waits for the GPU timeline before reuse, automatic hazard tracking that turns each barrier point into one aggregated memory barrier plus coalesced image layout transitions (exact Vulkan sync2 bits), and the device allocator (64 MiB blocks per memory type, buddy down to 256 B, dedicated above 4 MiB). Host tests `core/test_exec.c`, run by `core/test_core.sh` |
| `core/nvg_queue.{h,c}` | NVGMetal M3: queues and command buffers on the driver (design §4, §8). A physical queue has its own timeline, a submit thread that batches contiguous command buffers into one `vkQueueSubmit2` and a completion thread on `vkWaitSemaphores`; an `MTLCommandQueue` is a timeline of its own with Metal's enqueue order; a command buffer has its own command pool (recorded on any thread), the `MTLCommandBufferStatus` states, scheduled/completed handlers, event waits/signals and a device-loss path that ends everything with an error. Each command buffer tracks hazards locally while it records (on any thread, in any order); its first uses are resolved against the queue's tracker by the submit thread in submission order (`nvg_hz_resolve`) and run as a prologue command buffer in the same `VkSubmitInfo2`. Host tests `core/test_queue.c` (a double of the Vulkan entry points; ASan and TSan) |
| `core/nvg_metallib.{h,c}` | NVGMetal M3: reads a Metal library container (a `.metallib`, or `libraryDataContents` of a library Apple's compiler built) without Apple's frameworks: picks the AIR64 slice of a universal file, lists the functions (name, kind, hash) and gives each one's wrapped AIR module for air2nvvm. Every offset is bounds-checked; a malformed container is refused with a reason. Host tests `core/test_metallib.c` (synthetic fixture, every truncation, corrupted fields); on the macOS 26.7.3 system libraries it reads SkyLight 31, QuartzCore 180 (universal), CoreImage 60/75/228/612 functions |
| `caps/formats-620.70.06.json`, `caps/sparse-formats-620.70.06.txt` | the driver's format features (n8) and sparse granularities (probe P1), the vectors of `core/test_core.c` |
| `../native/inproc/nvg_caps_dump.c` | read-only dump of the proprietary driver's extensions and features (`native/build_caps_dump.sh --run`) |

Host tests: `bash native/test_rmt_table.sh`, `python3 -I metal/caps/check_caps.py` and `sh metal/core/test_core.sh` (Linux and macOS). The behaviour specification of the frontal is `docs/spec/spi-census.md`.

New code here is Apache-2.0. Code from the fork's `plugin/` is not copied; the fork is a behaviour reference and the
recovery path while NVGMetal is built.
