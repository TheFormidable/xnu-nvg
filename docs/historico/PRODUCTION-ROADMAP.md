# Production execution roadmap

This is a binding engineering objective, not a claim that a proprietary NVIDIA driver has already been ported.

## Definition of done

On supported Intel macOS and NVIDIA hardware, the reference driver's normal NVIDIA production path uses xnu-nvg and the official NVIDIA Vulkan user-mode ICD/compiler, connected to the existing authorized NVRM/GSP infrastructure. Metal applications enter through NVMTL; native Vulkan applications enter through a Mach-O ICD facade. No NVK/NAK dependency, private hook, shader compilation, fallback, dynamic loading or runtime transitive dependency is required for NVIDIA production. Other GPU vendors are unaffected. A separate development/reference package may retain NVK until release gates pass; the final production artifact must pass a clean installation and launch with NVK/NAK absent. A supported recovery route is required even after removing the reference backend.

## Independent workstreams

| Stream | Next deliverables | Acceptance |
|---|---|---|
| RM | Validate stage 44; owned notifier/context DMA, USERD, channel controls, work tokens, synchronization and actual vendor multi-object lifetime semantics | Direct GPU proof via bounded submission, independently verified readback; no privileged shortcuts or unchecked kernel forwarding |
| ELF/ABI | Resolve remaining required symbols by observed call path, exact TLS and constructors, native callback ABI, dynamic dependencies, Linux syscalls and error semantics; isolate execution in disposable supervised process | Actual vendor modules initialize; no blanket stubs, synthetic success or unsafe execution fallback |
| Vulkan | Mach-O facade, loader negotiation, instance, physical device, logical device, queue, copy and compute, then graphics | NVIDIA binary provenance and actual dispatch verified; CPU oracle and offscreen image checks |
| Shader | Separate shared AIR semantic decode/reflection from backend emission; preserve existing AIR-to-SPIR-V as correctness baseline | Vendor consumes standard SPIR-V with correct resource layout and specialization; never consumes Mesa-private NIR; remove NAK from production |
| reference-driver | Inventory private NVK hooks; introduce backend-neutral interface for surfaces, buffers, queues, fences, sparse, capabilities, recovery and diagnostics | Standard Vulkan or proven native replacement per hook, explicit unsupported status otherwise; no silent fallback |
| OS | IOSurface, coherency, synchronization, WSI, multi-process resource ownership, desktop and media interoperability | Offscreen first, explicit copies before proven zero-copy; stable presentation and failure recovery |
| Release | Reproducible versioned packaging, local vendor acquisition, licensing review, clean dependency audit, comparative benchmarks | Default NVIDIA backend only after correctness, stability and release gates pass |

Run streams in parallel where dependencies permit; only serial, isolated physical probes on the active display GPU. Use stage-based evidence, no invented progress percentages. Direct RM test execution and vendor ICD execution are distinct evidence levels. Do not delay independent vendor loader work solely to implement an entire hand-written GPU submission stack.

## Shader/compiler direction

Initial supported route: AIR -> validated SPIR-V -> proprietary Vulkan compiler. Keep shared AIR decoding, reflection, specialization and portable optimizations. Do not force AIR -> NIR -> SPIR-V unless that emitter is independently correct and demonstrably beneficial. AIR -> NVVM IR is a separate research branch: a public compatible NVVM input interface and supported compilation/graphics integration would need proof; it is not a dependency or assumed shortcut for the Vulkan backend.

## Production performance gates

Prioritize gaming. Compare identical hardware, resolution, settings, driver versions and repeatable scenes against existing ref/NVK and Windows NVIDIA, where comparable. Record CPU/GPU frame time, median FPS, 1% lows, pipeline cold/warm behavior, VRAM peak/residency, upload latency, shader compile stalls, artifacts and faults. Native FPS excludes frame generation. Performance parity with Windows is a target, not promised. Optimize only after correctness and stable baselines, including batching, allocator reuse, pipeline cache and presentation without sacrificing isolation or correctness. Test graphics/compute/copy concurrency and long sessions.

## Evidence and release policy

Each gate records exact commit, driver/GSP version, platform, device ID, commands, raw logs, status and known skips. Track fixtures separately from real RM and real proprietary execution; count no fake results. A GPU buffer copy alone does not establish graphics, Metal or gaming compatibility. No automatic fallback mid-device; recovery requires teardown/restart. Production switch requires review of the supported feature matrix, targeted Vulkan conformance and real Metal/game corpus, repeated desktop and multi-process stability, license and signing compliance, and clean production package audit (Mach-O imports, transitive libraries, dynamic loading, shader dispatch telemetry and absence of NVK/NAK files). Proprietary binaries obtained locally from official sources, never committed or redistributed absent permission. No modification of the reference driver's production selection until a reviewed integration gate.
