# Production architecture contract — xnu-nvg for reference-driver

Status: binding production architecture, implementation incomplete. Physical baseline stage 43, xnu-nvg 161ea10: 3/3 matrix rounds; 34 Python passes, six toolchain-dependent skips; 667/746 external bindings and 258017 internal relocations; 10 reported engines, 123 classes, nine TSG/context pairs, 66/66 RM objects and 39/39 connections in channel-prep probes. Actual RM 620.70.06, PCI 0000:01:00.0, 10de:2d83; physical VRAM reported 8546942976 bytes. Stage 44 physically passed on commit 4974683 (3/3 channels, 78/78 RM objects and 39/39 connections in GPFIFO probes); stage 46 physically passed engine bind and default token retrieval in 3/3 rounds (78/78 objects, 39/39 connections), 668 host bindings plus 12 weak zero relocations; 66 pending. Stage 47 is unvalidated; gpu_execution=false. reference-driver audit snapshot 7ae653dbff8efc919f5f09c115683eba42e2ce5b; current reference-driver plugin/nvmtl_vk.c was also inspected and still resolves NVK-specific hooks.

## Mission and boundary

Become the reference driver's primary production NVIDIA graphics backend, using the official proprietary NVIDIA Linux x86-64 Vulkan ICD/compiler on Intel XNU, not NVK or NAK. Native macOS integration, not a Linux VM or remote GPU. Preserve the reference driver's Metal API/OS integration, NVRM, GSP, display, surface and media components where applicable. Vulkan applications may enter a native ICD facade directly; Metal apps go through NVMTL. No claim of CUDA, native Metal driver binary compatibility, or proprietary feature parity. No promise of Windows performance until measured. During development retain NVK as a separately selected recovery/reference backend; final NVIDIA production package and dependency graph must not need NVK/NAK. No removal of unrelated AMD/Intel drivers implied.

No proprietary binaries in Git or redistributable packages without permission. Obtain official payload locally, verify provenance, hash and exact supported RM/GSP version; review license and distribution conditions before production. Do not bypass licenses, kernel authorization, AMFI or system protections. Never fake success or advertise untested features.

## Target interfaces

1. Native ICD facade: Mach-O x86-64 library with versioned ABI, native Vulkan loader negotiation and proc-address dispatch, correct loader dispatchable handles, extension enumeration, pNext and allocator callback semantics; local ELF modules remain private. Experimental initialization supervised in separate disposable process. Choose production placement after measuring; a worker is not by itself a security sandbox. If worker transport is required, design typed handle tables, bounded message validation, batching and shared memory; never marshal raw host pointers. In-process production is contingent on proving TLS, direct Linux syscall handling, signals, callbacks, constructors, W^X and failure containment. Do not map vendor text executable before a reviewed execution gate.
2. Linux runtime: exact GLIBC/provider versions, ELF relocations and dependency closure, TLS, loader metadata, syscalls (including inline instructions), resource/descriptor semantics. Unknown requests explicitly fail; don't equate resolving relocations with correct behavior. Inspect actual vendor paths; weak undefined symbols need reviewed ELF semantics. No blanket stubs.
3. RM bridge: typed per-command policy, exact layout/size/role/ownership/lifetime. Stage 43 physically passed the dedicated register-fd probe and bounded RM root/device/subdevice, allocation, mapping, DMA and TSG/context tests. This establishes those tested shapes only, not the entire vendor Linux ABI. Extend the typed bridge to the actual vendor workload, including concurrent owned allocations, channels, event waits, mappings and submission; distinguish synthetic, direct RM and proprietary ICD evidence. Audit pointer-bearing structures and nested payloads against matching headers; preserve authorization. No arbitrary kernel command forwarding.
4. Shader path: share AIR decoding, semantic validation, resource reflection and specialization with ref. Use current AIR-to-SPIR-V translator as initial correctness reference; preserve useful AIR-to-NIR work via portable semantic IR or validated SPIR-V emission. Never pass Mesa NIR/private structures to proprietary ICD. Vendor compiles SPIR-V, not our NAK. No claim that NIR->SPIR-V emission already exists or that compiler internals are accessible. Cache keys include shader, specialization, pipeline layout, device UUID, driver/build and backend. Validate against real shaders, not just tiny kernels.
5. macOS integration: implement backend-neutral buffer/image lifetime, external memory import/export, IOSurface and explicit fences via documented/verified mechanisms. Linux fd/dma-buf and macOS Mach/IOSurface handles are not interchangeable. Start with explicit copies and offscreen output; require correct cross-process sharing, cache coherency and ownership before zero-copy. Build native WSI/presentation route with actual frame pacing and no fake VK_EXT_metal_surface support. Keep existing macOS video/audio stack unless separately ported.
6. Backend selection: explicit dev selection, backend ID and capability report; separate NVK/proprietary objects, caches and handles. Never switch existing VkDevice resources across backends. Rollback only by restarting/reinitializing with alternate backend, not per-call fallback. Do not activate experimental backend in WindowServer or system-wide by default.

## reference-driver audit and migration seams

Reviewed snapshot:
- plugin/nvmtl_vk.c:90-146,1196-1225 chooses native libvulkan_nouveau.dylib, resolves ICD and loader entry points. Create backend-neutral selector and facade; no symlink-only substitution.
- plugin/nvmtl_vk.c:1208-1216 resolves private hooks: nvmtl_nvk_stage_import, nvmtl_nvk_surface_dirty, nvmtl_nvk_fence_v1, nvmtl_nvk_sample_depth_contract_v1, nvmtl_nvk_sample_depth_image_v1, nvmtl_nvk_sparse_bind_v1, nvmtl_nvk_tsg_reprioritise_v1, nvmtl_nvk_fence_dropped_v1, nvmtl_nvk_recover_stats_v1. Each requires supported standard API, verified RM/macOS equivalent, or explicit unsupported capability. No fake success. Surface import is gated on private hook + external fd + DRM modifier support (2940-2952).
- plugin/nvmtl_vk.h includes nvmtl_nvk_layout.h and NVK-specific resource assumptions. Audit layout/tiling, memory pools, hazards and synchronization. Do not reuse private NVK image metadata for proprietary resources.
- plugin/NVMTLDevice.m:872-921 NVK_ACCEL_ID selection; replace NVIDIA device selection with matching PCI identity/UUID. AMD/Intel unaffected.
- plugin/NVMTLLibraryLoad.m:144-175 existing shader translator dynamic loading. Verify current reference-driver frontend contracts before changing AIR output. The audited remote snapshot may lag other ongoing branches.
- package/stage_vulkan_loader.sh stages Khronos loader opt-in; native facade packaging, signing, version manifest and ICD JSON need separate gates.

Reference: https://github.com/the reference driver/tree/7ae653dbff8efc919f5f09c115683eba42e2ce5b

## Ordered acceptance gates (not estimates)

| Gate | Required evidence |
|---|---|
| P0 | Passed for the stage 43 tested lifecycle; version/card/descriptor role verified |
| P1 | Partial: bounded stage 43 probes passed; general vendor workload semantics, concurrency, channel creation and lifetime, matched Linux oracle or reviewed equivalent remain |
| P2 | Disposable execution supervisor; reviewed closure, TLS, constructors, inline syscall policy; actual ICD negotiation and vkCreateInstance; failure diagnostics |
| P3 | Enumerate matching physical GPU, create device/queue, copy buffer and dispatch real compute with CPU oracle; zero fake results |
| P4 | Offscreen triangle, texture/depth/blend, graphics pipelines and shader reflection; targeted Vulkan CTS plus real AIR shader corpus |
| P5 | reference-driver backend facade, shader SPIR-V route, private hook migration and capability negotiation; Metal resource and synchronization parity tests |
| P6 | IOSurface/presentation, multiple processes, desktop recovery, video/screen capture interoperability; long-run resource and fault checks |
| P7 | Opt-in game testing with repeatable 1080p workloads, cold/warm pipeline caches, CPU/GPU frame times, 1% lows, VRAM, artifacts, hangs; same settings and hardware NVK/Windows baseline. No frame generation counted as native FPS |
| P8 | Release decision: validated feature matrix, stable desktop/games, audited packaging/licensing, safe recovery and no NVK/NAK imports, link/runtime dependencies or shader compilation in NVIDIA production path. Test clean install without NVK/NAK. Only then retire NVK fallback from NVIDIA production. |

P2/P1 may overlap in synthetic or supervised diagnostics; no unreviewed hardware execution. P3 is proof of GPU execution, not readiness for production. Add gates when real traces demand them. Gaming first, compute/AI beyond graphics afterward. Benchmark targets are goals, not guaranteed gains.

## Immediate next work

Validate stage 45 engine bind, default token index and work token retrieval while scheduling remains disabled; then exact owned notifier/context DMA, safe ring initialization, USERD, scheduling, submission and completion proof. In parallel, finish actual vendor ELF execution closure, Linux reference traces and backend-neutral reference-driver contract design. Do not require direct RM command submission as an artificial prerequisite for independent supervised ICD initialization. Batch independent synthetic tests and hardware-safe sequential probes; stop dependent physical operations on ambiguous failure. See [execution roadmap and production exit criteria](PRODUCTION-ROADMAP.md). No reference-driver code or installed driver changed by this architecture update.
