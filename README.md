# xnu-nvg

**Mission: become the primary proprietary NVIDIA graphics backend for TheFormidable's Fable fork of NullMoth on Intel macOS, ultimately replacing NVK and NAK in its NVIDIA production path.**

Current implementation: stage 44 physically validated on RTX 5050 (three complete matrix rounds, three GPFIFO channels and 78/78 objects freed); stage 45 physically validated engine bind; optional token-index control returned RM 0x57. Stage 46 physically passed default token retrieval in all three rounds; 668 host bindings, 12 weak zero relocations, 66 pending. Stage 47 adds verified ring/USERD zero initialization before channel allocation and isolated-worker RW binding inventory. Stage 47 passed all three rounds; stage 48 adds gated empty-channel enable/disable (no work submitted) and reviewed ZSTD trace weak relocations. Pending physical validation. RM registration, hierarchy, VA, system/local memory, CPU mapping, DMA binding, graphics TSG and context share passed. No GPU command execution or vendor ICD execution yet. NVK is a temporary development/reference and recovery path only. The final NVIDIA production dependency closure must exclude NVK and NAK, including transitive runtime and shader dependencies. No proprietary NVIDIA binaries are shipped.

See [production architecture and migration gates](docs/FABLE-PRODUCTION.md) for the governing scope, Fable integration audit and release criteria. The milestone history below describes earlier research, not current production readiness.

## Original milestone (historical)

**Milestone 0.1: static ELF inventory and read-only NVRM discovery.** This is not a working Vulkan ICD. No NVIDIA binaries are included, no kext is installed, and the existing NVK/AIR→NIR path is unchanged. Target: RTX 5050 / Blackwell on Intel macOS with TheFormidable NVRM installed.

## Run on macOS

Python 3.10+ and GNU or LLVM readelf are required for static analysis. For the optional native probe, use the Xcode command line tools. Do not run as root.

```sh
python3 nvprovk.py --host-only --output host.json
bash native/build.sh
./build/nvrm_caps | tee nvrm-caps.txt
```

The native probe opens and closes a control user client per matched NVRM service and reads selector 7. It does not issue RM escapes, initialize the GPU or map memory. Skip it if the installed kext is not from the reviewed driver family.

Obtain the official Linux x86-64 NVIDIA package matching the actual installed RM/GSP build. Verify the download and applicable license. Extract on Linux and copy the extracted directory to the Mac; do not install or execute the Linux installer on macOS. GNU binutils (greadelf) or LLVM readelf is needed.

```sh
python3 nvprovk.py --driver-dir /path/to/extracted-driver --output icd-report.json
# If more than one candidate exists, specify --icd libEGL_nvidia.so.VERSION
python3 -m unittest discover -s tests -v
```

The report records hashes, architecture, dependencies, imports, exports, GLIBC versions, relocation types, TLS, constructors and device-facing imports. STATIC_ONLY is never a claim of runtime compatibility. No dynamic linking, exact symbol-version binding, runtime dlopen closure or direct syscall inspection is performed. Exit code indicates whether inventory ran, not whether the ICD works.

## Original research gates (superseded by production architecture)

1. Audit the actual ICD binaries and RM/GSP pairing.
2. Build a strict standalone ELF loader with synthetic fixtures, reject unsupported inputs before constructors, then resolve ICD entry points in a disposable process.
3. Implement a versioned, allowlisted Linux device ABI adapter; never blindly forward ioctls or fabricate success.
4. Negotiate ICD interface; create instance; enumerate GPU; create device; buffer copy; CPU-oracle compute shader. Each is a separate gate.
5. Decouple NVMTL from NVK-specific interfaces, keep AIR→NIR on NVK and use SPIR-V for the proprietary ICD. Only after offscreen validation investigate IOSurface and presentation.

See [ABI audit](docs/ABI.md). No claimed CUDA, RT core or gaming support. No proprietary binary redistribution. The original driver's license remains independent. Native macOS probe has not been built or run on a Mac by the development environment.

## Matching NVIDIA package (620.70.06)

The reviewed fable RM/GSP pin is 620.70.06. Verify this is your installed build before attempting runtime work. The following extracts local shared libraries without executing the Linux installer. Install zstd and GNU binutils with your package manager first.

```sh
python3 prepare_driver.py --download
python3 nvprovk.py --driver-dir vendor-local/620.70.06 --output icd-report.json
```

The archive hash is pinned to the existing fable firmware-fetch pin. The extractor is experimental; validate the exact archive and local inventory before use. Nothing is installed or loaded.

Stage 49: stage 48 scheduling physically passed 3/3; add isolated notifier allocation and exact context DMA, test notification index, add fnmatch and host scheduling priority query adapters. No GPU submission.

Stage 50: verified stage 49 3/3, 50 worker pending; add fixed-slot notifier readback, combined DMA arena reservation, and Linux signal descriptions. No GPU work submission.

Stage 51: stage 50 confirmed token equality and timestamp but misclassified the intentional NVIDIA status 0xffff. Correct token-specific predicate and verify Blackwell GPPut before and after empty scheduling; no producer write or submission.

Stage 52: stage 51 passed 3/3. Probe owned TURING_USERMODE_A map/unmap without touching registers; construct and check Blackwell CA6F semaphore release packet offline. No work submission.

Stage 53: stage 52 passed all three physical rounds. Native CA6F encoder and fixed packet staging/remap/clear on owned DMA arena before channel creation; verify the entire arena and never write the semaphore payload to its destination. No producer update or GPU submission.

Stage 54: stage 53 passed 3/3. Explicit `python3 nvrm_channel_control_probe.py --execute-one` attempts a single CA6F semaphore release using simultaneous owned mappings and a bounded poll; normal matrix remains non-submitting. Save work first; experimental GPU submission can hang/reset the graphics driver. No retries.

Stage 55: stage 54 confirmed first actual CA6F release (0x13579bdf), 29/29 objects and connections. Explicit --execute-series attempts 16 distinct releases on a single channel in five waves (1,1,2,4,8); no retries. Default remains non-submitting. Save work before experimental execution.

Stage 56: stage 55 confirmed 16/16 GPU releases, five doorbells, 6.033 ms measured wall time and complete cleanup. Explicit --execute-stress adds 256 fixed releases in nine waves; adaptive polling and C/POSIX gettext domain-code bindings. Default non-submitting matrix retained.

Stage 57: stage 56 confirmed 256/256 GPU releases in 93 us observed wall time, 9 doorbells, complete cleanup, worker pending=47. Explicit --execute-wrap uses 512 ring entries and 1024 disjoint releases in four 256-entry waves. Two producer wraps, no arbitrary commands or retries. Worker-only soft resource-limit adapter and disposable fixture. Save work before execution.

Stage 58: stage 57 confirmed 1024/1024, two GPFIFO wraps, 105 us observed, complete cleanup and worker pending=46. Explicit --probe-engines tests four advertised engine classes on the owned scheduled graphics channel without submitting methods; worker wait/waitpid/wait4 bindings and isolated fixture. Fable unchanged.

Stage 59: stage 58 confirmed all four engine objects and complete cleanup; worker pending=42. Explicit --execute-copy attempts 4 KiB and 12 KiB virtual system-memory copies using owned CAB5 object, RM class-engine query, CE completion semaphores and destination/source/guard verification. Worker alarm, raise and setsid adapters isolated. Experimental: save work before execution.

Stage 60: stage 59 physically passed 16 KiB system-memory copy, 30/30 objects, 29/29 connections, worker pending=38. Explicit --execute-vram adds separate 64 KiB VRAM and VA allocation, four CAB5 copies RAM→VRAM→RAM, full data/guard checks, no retries. Experimental, save work first. ABI and Fable unchanged.

Stage 61: stage 60 validated four RAM/VRAM transfers, 32 KiB, 32/32 objects and connections. Copy timing now separates submit/poll from full verification, using aligned 64-bit VRAM allocation reads. Isolated worker opaque _setjmp/longjmp pair and __xmknod FIFO/regular subset; seven expected fewer relocations. No Fable edits.

Stage 62: stage 61 physically passed 31 pending worker relocations and four RAM/VRAM copies. Focus switches to proprietary ELF execution. Worker-only posix_spawn and four action functions use ordered actions and a translated guest descriptor snapshot; Darwin native helpers only, no Linux exec or spawn attrs. Expected 21 remaining; no new GPU methods or Fable changes.

Stage 63: stage 62 worker confirmed 709 host +16 weak +21 pending. Real ELF dladdr1 public link_map and dynamic-symbol records; Linux statfs layout with unknown Darwin-only type; bounded native file reservation. Expected 16 remaining; no new GPU work or Fable changes.

Stage 64: stage 63 confirmed 714 host +16 weak +16 pending. Worker Linux syscall allowlist (unknown numbers ENOSYS with bounded diagnostics), one-argument signal dispositions and self-only kill. Six expected fewer pending relocations. Static ELF W^X/RELRO and initialization dependency preflight plus fixed synthetic RX fixture, no vendor execution. Fable unchanged.

Stage 65: stage 64 validated 720 host +16 weak +10 pending, zero W^X conflicts and synthetic RX return 42. Explicit elf_first_exec.py attempts fixed GLSI/EGL DT_INIT and ICD negotiation in separate non-root macOS workers, resolved dependency closures only, real W^X/RELRO, no RM initialization. Default ABI gate remains non-vendor-executing. Experimental; no Fable edits.

Stage 66: stage 65 physically returned from GLSI and EGL DT_INIT, first genuine NVIDIA ELF code on Intel macOS; ICD negotiation crashed SIGSEGV. Explicit worker now captures native fault registers and module-relative offset, bounded link calls, and adds independent GIPA/API-version probes. No RM start or new ABI bindings. Fable unchanged.

Stage 67: stage 66 confirmed all three ICD paths failed identically after dlopen(libpthread.so.0,0x101) and dlopen(NULL,0x101), RIP=0. Worker-only virtual reviewed ABI providers, global/main handles, exact version lookup and ambiguity refusal. Default RW profile unchanged. No new RM or Fable edits.

Stage 68: stage 67 validated 399 dynamic symbols per provider namespace, libpthread open and pthread_self lookup successful; all three ICD paths stopped at missing pthread_equal with SIGABRT. Add 13 reviewed pthread dynamic entries, guest stderr capture and expanded fixtures. Static pending count expected unchanged at ten. No Fable or RM changes.

Stage 69: stage 68 confirmed 412 dynamic names, 21 successful pthread lookups, then explicit missing pthread_exit GLIBC_2.2.5 abort. Worker-only native thread exit with join value/TLS destructors, cleanup for interrupted pthread_once, and read-only pthread string candidate inventory. Ten static imports unchanged, no RM or Fable changes.

Stage 70: stage 69 validated 413 dynamic names and native pthread exit; the three remaining EGL pthread name candidates were all observed at runtime. Add exact worker symbols for naming, affinity and target CPU clock; self naming is native on Darwin, strict affinity and per-target clock return explicit ENOTSUP. Ten static relocations unchanged. No RM/Fable changes.

Stage 71: stage 70 verified 416 dynamic names, no missing EGL pthread names, and all three Vulkan entrypoints returned controlled failures after dlopen(EGLCORE) refused. Opt-in four-library diagnostic preloading with exact fail-stop targets for nine pending strong function relocations and standard undefined weak zero for the single reviewed __morestack slot (only absent provider). No pending counts removed or ABI implementation claims. Strict worker and RW gate unchanged; no RM/Fable changes.

Stage 72: resolve the exact GPUCOMP undefined weak __morestack in the closed worker namespace, add bounded backtrace and Linux sched_getaffinity with explicit Darwin ENOTSUP. Four relocation slots expected removed from pending (one weak, one partial backtrace, two affinity error-capable). Six strong pending remain. Four-library diagnostic remains opt-in. No RM/Fable changes.

Stage 73: four images physically mapped with W^X, GLSI/EGL returned, GPUCOMP DT_INIT aborted with libstdc++ locale creation error before any of the six fail-stop imports. Fix glibc legacy LC_ALL bit, public x86-64 C locale ctype layout, controlled C environment and bounded locale diagnostics. Six static imports unchanged. No Fable/RM changes.

Stage 74: stage 73 confirmed all four vendor DT_INIT returns in all three workers, EGLCORE dlopen and NvGlEglApiInit lookup success; negotiation returned -3 and GIPA NULL, zero pending guard calls. Add real shared-allocator memalign, exact clock_gettime GLIBC_2.17 alias, namespace readback and address-introspection diagnostics. Historical glibc hooks and ErrorF remain absent; six static imports unchanged. No Fable/RM changes.

Stage 75: stage 74 passed all native fixtures and 41 Python tests (6 skipped). Both dynamic allocation/clock symbols resolve; 4/4 constructors return. All three ICD paths query EGLCORE+0x97c750 four times via successful dladdr1, then return controlled refusal. Opt-in independent dynamic-tag normalization and canonical mapped-file pathname experiments; trace caller-relative offsets. Baseline unchanged, six pending imports unchanged.

Stage 77: prioritize the final six static imports. Add worker mallinfo 40-byte return ABI backed by native allocator statistics (Darwin aggregate projection, unsupported topology fields zero), and real OFD-backed guest lockf with independent per-inode lock owners, guest close/dup2/FILE release integration and bounded polling for blocking locks. Expected pending four. Remaining GNU identity and process replacement/fork not faked. No ICD tracing or Fable/RM changes.

Stage 78: stage 77 physically validated mallinfo and OFD lockf, 45 Python pass/6 skipped, four pending. Add worker-only execve/execv using Darwin POSIX_SPAWN_SETEXEC and existing guest fd snapshot/inheritance policy, test real same-PID replacement and failed exec preservation. Expected two remaining static imports. No fork or fabricated glibc version, no Fable/RM/ICD changes.

Stage 79: stage 78 targeted physical fixtures confirmed same-PID execv/execve, explicit/inherited environment, guest descriptor inheritance, no leaked pins and ordinary spawn. Final two imports now have worker adapters: real Darwin fork before threading/backend/record locks only, and explicit non-glibc identity 0.0-xnu-nvg (real GNU version on glibc). Expected zero pending slots, not full semantic glibc compatibility. No Fable/RM/ICD changes.

Stage 80: stage 79 physically validated 258017 internal, 729 host, 17 reviewed weak, zero pending in worker profile, 46 Python passed/6 skipped. New --full-closure executes reviewed four-library closure only after strict zero-pending gate; no pending guard installation. Optional existing import trace for comparison. Experimental ICD worker, not production compatibility, no RM start or Fable edits.

Stage 81: stage 80 physically confirmed strict 729+17/746, no guards, four constructors in all runs, 56233 traced entries across 668 slots with no overflow. Negotiation -3/GIPA NULL persists. Late GLSI access/xstat/fopen/xmknod followed by EGL vsnprintf and cleanup. Add opt-in post-constructor IO and error-message tracing, no changed return values or fake device nodes, no RM activation.

Stage 82: stage 81 captured the real EGL_BAD_ALLOC message in eglQueryDevicesEXT after Linux /dev/nvidiactl stat and xmknod failed. Opt-in strict --rm-query starts the existing physical query-only backend, requires matching RM version, card, caps and device index, closes preflight clients, projects only two guest device nodes, and logs actual vendor open/ioctl outcomes. No root allocation, DMA, submission, host device creation, Fable edits or invented proc/sys state. Static imports unchanged.

Stage 83: stage 82 physically verified actual PCI 10de:2d83, RM 620.70.06, three opens/closes, vendor open /dev/nvidiactl succeeds, first version ioctl 0xc04846d2 returns ENOTSUP. Existing guest adapter accepted only QUERY. Implement STRICT exact match against fresh physical query, preserve cmd and recognized reply, report actual version and EINVAL on mismatch, reject relaxed and unknown commands, bounded request/response trace. No allocations or new backend profile. No claim of successful Vulkan negotiation.

Stage 84: stage 83 physically confirmed STRICT version 620.70.06 and card-info ioctl 0xc90046c8; next request 0xc030462b (NVOS64, 48 bytes) refused ENOTTY. Add bounded root-only NVOS64-to-NVOS21 adapter (no rights, no params, no privileged class) and explicit --rm-roots using previously validated root backend. Trace actual class/flags/pointer presence and returned status. No child allocations or submission; no Fable changes.

Stage 85: stage 84 physically confirmed NVOS64 input in all three ICD paths: legacy root class 0, zero handles/parameters/rights/flags, refused locally ENOTSUP. Normalize that restricted guest root to the already reviewed unprivileged native 0x41 client, preserve guest class and actual RM result. Add test and fixed-header control/free diagnostics. No new backend privileges, child allocations, Fable edits or GPU submission.

Stage 86: stage 85 physical ICD allocation succeeded in all three modes, unique real RM roots and status zero. Next root control 0x214/384 refused; 3 opens and 2 closes per worker. Enable four typed discovery controls on root-only backend (probed, attached, PCI, ID info), real response only, no child allocation. Terminal worker explicitly frees owned roots and closes remaining virtual descriptors if never threaded, records cleanup and stop outcome. No arbitrary controls or Fable changes.

Stage 87: physical stage 86 verified probed/attached/ID info controls in all modes; second root EBUSY, attach/detach ENOTSUP, terminal cleanup EBUSY. Root-discovery profile now tracks eight independent real clients on each control, preserves hierarchy profile limits. Typed attach/detach restricted to one verified GPU and own client's association, never forwards wildcard. Terminal cleanup iterates owned roots but retains threaded-history refusal with diagnostic. No Fable changes or GPU submission.

Stage 88: stage 87 physically confirmed two real roots per mode and 15 ioctls. Add real GET_ACTIVE_DEVICE_IDS 0x288/3076, normalize self-parent root free and sentinel-terminated single-GPU arrays (unused tail ignored). Terminal cleanup checks current Mach thread count instead of sticky thread history; refuses unless main and exactly one live thread. No child allocations, memory, submission or Fable changes.

Stage 89: physical stage 88 verified active GPU 0x100/no MIG, second root free, attach/detach, three device open/close cycles and terminal cleanup 6/6 per mode. Next legacy GET_ID_INFO 0x202/40 refused three times; unowned free 0xfade0001 refused, no evidence allocation. Implement exact NVIDIA 620.70.06 legacy-to-V2 field copy preserving unused szName; add typed init status and device mask queries. No child allocations or submission; no Fable changes.

Stage 90: physical stage 89 validated legacy ID_INFO 0x202 in all modes, 30 vendor ioctls, opened/closed7/7, zero pending. Next REGISTER_FD 0xc00446c9 on device fd5 rejected ENOTSUP because callback disabled. Dedicated worker profile combines previously reviewed registration callback with root discovery; requires verified owned attached control, retains lifetime on ambiguous errors, no selector3 bind, child allocation, DMA or submission. Root probe unchanged. No Fable changes.

Stage 91: stage 90 physical REGISTER_FD succeeds three times per mode; 33 ioctls, cleanup 9/9, zero pending. Next NV_ESC_NUMA_INFO 0xc23046d7/560 refused ENOTTY. Add explicit Linux guest disabled NUMA memory topology only on confirmed registration and attached root with fresh real GPU ID info numa=-1, no contradictory known nodes. No host memory hotplug, no physical NUMA escape, no SET_NUMA_STATUS, no child allocations. Fable unchanged.

Stage 93: stage 92 physical diagnostic captured the same NV0080 parameters nine times: 56 bytes, device0, share=owned root, flags4 (RETRY_PTE_ALLOC_IN_SYS), other fields zero. Worker-only ALLOC64 adapter uses a bounded local copy and exact typed native allocation, stores generated native handle per owned root and preserves requested guest handle. Real native RM status is preserved; no fake success. Device free uses mapped handle, duplicate/unowned free and detach with live device refused; terminal cleanup frees device before root. No subdevice, GPU submission, DMA or Fable changes. Native compile and physical result pending.

Stage 94: stage 93 physical results confirm nine native NV0080 allocations and corresponding frees across all three modes, 54 ioctls each, cleanup 12/12, zero faults or pending calls. Next NV2080 ALLOC64 requests guest parent fade0001 and object fade0002, zero size/flags/rights. Add exact four-byte subdevice payload, verified physical instance from root ID_INFO, native parent translation and separate guest/native handles; free child before device and root. No arbitrary controls, DMA, submission or Fable changes. Compile and physical validation pending.

Stage 95: stage 94 physical report confirms one successful NV0080 and NV2080 allocation in each of three strict modes, 30 ioctls each, terminal cleanup 6/6, no faults or pending imports. Next NV90F1 ALLOC64 requests object fade0003 under fade0001. Capture all 56-byte VA parameters; allow only the previously reviewed private VASPACE profile (index0, flags2, base 8GiB, default size and other fields zero). Real status and returned range; copy output to caller on success. Unknown profiles remain refused. Track guest/native VA handle; free VA before device in terminal cleanup. Guest parent free while children live remains refused. No DMA, submission or Fable changes. Compile and physical validation pending.

Stage 96: stage 95 physical report repeats NV0080/NV2080 success in all three modes, 30 ioctls and terminal cleanup 6/6 each. NV90F1 payload is index0 flags2 size0 start0 limit0 bigPage0 base0 pasid0; the old explicit 8GiB base policy rejected it before RM. NVIDIA 620.70.06 nvos.h documents vaBase=0 as requesting the default usable base, with zero reserved for NULL absent ALLOW_ZERO_ADDRESS. Permit exactly this additional input in the worker profile, pass zero unmodified, require nonzero page-aligned returned base/end and increasing range, copy back actual RM output. Preserve explicit-base fixture and add default-base and unsupported-base cases. Attempt typed free if guest copyback fails. No new mapping/submission or Fable changes. Compile and physical validation pending.

Stage 97: stage 96 physical report confirms default private VA allocation in all three modes (base 0x100000, size 0x1fffffffff00000, native status 0); 31 imported ioctls per mode and terminal cleanup 6/6. First unsupported control is NV2080 architecture info 0x20801701 (16 bytes) on guest subdevice fade0002. Reuse the existing typed read-only architecture/name/FB V2/engine list/class list validation in discovery worker, translating only owned guest handles to native object handles. Keep probe capability flags separate; no DMA or submission enabled in worker. Test all five schemas with wrong handle/size/index refusal; trace real architecture result. Parent free with live children remains refused, terminal cleanup still child-first. Compile and physical validation pending.

Stage 98: stage 97 physical trace confirms architecture 0x1b0 implementation 7 revision a1 and GPU name control status 0 in all three modes. Next ioctl 0xc0b8464a is NV_ESC_RM_VID_HEAP_CONTROL / 184-byte NVOS32. Subfunction is not known yet. Capture fixed header and selected scalar INFO/ALLOC_SIZE/GET_MEM_ALIGNMENT fields using safe local Mach read; no heap forwarding or modification. Correct observed ICD device-only free by explicitly freeing tracked VA and subdevice first; preserve foreign-handle refusal and stop on real child errors. Add fixture for diagnostic refusal and recursive cleanup. Compile and physical validation pending. No Fable changes.


## Stage 99 — Linux reference and subsystem batching

Stop treating the first failing ioctl as the complete implementation plan. On the same RTX 5050 (10de:2d83) with native Linux x86-64 NVIDIA driver 620.70.06, install the distribution's compiler, strace and Vulkan loader development headers (Ubuntu/Debian: build-essential strace libvulkan-dev vulkan-tools). Do not install Linux driver packages on macOS. Run as an ordinary user:

    python3 linux_reference.py --out linux-reference-99

The runner observes ioctl calls on NVIDIA device fds through a small Linux-only preload and independently saves strace output when available. It captures direct EGL negotiation, the isolated EGL loader path and the official NVIDIA manifest path; smoke tests create instance/device, submit a 4 KiB fill and verify the actual result against a CPU oracle. No graphics presentation, shaders or performance claims. No driver binaries are bundled. Exact driver and GPU are required by default; mismatches are explicitly diagnostic. A successful official manifest is not proof that the EGL path works. The raw strace may contain addresses, local paths and environment-specific data; share reference.json first, review raw files before sharing. The preload observes libc ioctl calls only; direct syscalls must be reconciled with strace. Do not infer that every operation present only in a successful Linux run is unsupported on macOS.

On the Mac, keep the existing strict full-closure run with stage 98 heap diagnostic; then compare:

    python3 compare_reference.py linux-reference-99/reference.json elf-full-closure-trace-io-rm-roots.json

The comparison groups by request, class/control/subfunction, size and flags, retains real RM status when recorded, and distinguishes not observed from rejected. Use the matching EGL negotiation as the initial oracle; subsequent smoke gates expose memory and channel families, which can be implemented in batches using existing native probes, with negative tests and physical validation. No automatic ioctl passthrough, new kext, or Fable change. Linux hardware validation and C smoke compilation pending.


Stage 100: stage 98 Mac report confirms 63 ioctls/mode, 56,615 imports and 12/12 connections closed per mode. First attempt NVOS32 function2 requests 4KiB PCI noncontiguous image, MAP_NOT_REQUIRED (0x8000), attr 0x0a000000; subsequent two attempts reach NVOS55 DUP_OBJECT (0xc01c4634). Fable NVRM.cpp forwards the reviewed selector1 escape to rm_ioctl; NVIDIA 620.70.06 deprecated vidheapctrl translates AllocSize to RM alloc and generates handle if none provided. Enable only the observed allocation profile with real output/status, typed owned free and terminal cleanup; no mappings, other heap functions or DUP forwarding. Trace NVOS55 scalar fields safely. Linux reference still outstanding. No Fable changes. Compile/physical validation pending.

Stage 101: Linux 620.73.04 reference on 10de:2d83 passed direct EGL negotiation (557 calls / 100 distinct keys), EGL smoke (1361 / 109), official smoke (1000 / 107), both 1024-word GPU readbacks. Version mismatch is diagnostic, not exact ABI proof. First 27 calls include the same 4 KiB heap profile seen on macOS. Next critical namespace work is export object to FD (0x3d05, 24 bytes), ioctl 0xc08046d4, class 0x70/0x73 and NVOS55 duplication. Add seven output-only device/subdevice controls verified against 620.70.06 headers; class list may run before subdevice. Extend reference with ownership handles, DUP status, FD export typed scalars; trace export on macOS without forwarding guest fd. No blind forwarding or GPU submission. Native compile and physical validation pending. No Fable changes.

Stage 102: enriched Linux reference confirms both 1024-word readbacks again; direct negotiation 557 calls, EGL smoke 1361, official smoke 1000. NVOS55 duplicates the original VASPACE into other clients (two aliases for EGL, one for official), not the initial heap allocation. Add real RM 0x34 duplication only for a uniquely tracked live source VASPACE and a verified destination device on the same physical GPU, including separately opened control connections. Translate source and parent, preserve requested destination handle, track alias as independent RM-owned reference and free before device. Reject foreign handles, flags, duplicates, unknown state. Fixture tests two roots on one control connection; cross-connection and physical validation pending. FD export is a separate lifetime problem: Linux first exports a 4KiB allocation then frees the original handle. No fake FD or raw export forwarding. No Fable modifications.

Stage 103: stage 102 Mac build and fixtures passed (57 Python tests, six platform skips); real NVOS32 4 KiB allocation/free succeeded in all three modes, 68 ioctls and 56,625 imports/mode, terminal cleanup 13/13 each. First remaining transport refusal 0xc08046d4 = Linux NV_ESC_ATTACH_GPUS_TO_FD, 32 GPU IDs, zero entries ignored (620.70.06 kernel-open/nvidia/nv.c). The same-client/self VASPACE duplicates only appear after original initialization failure and free: do not bypass ownership. Implement exact single GPU association with native card verification and a real registered device user-client retained by target control file description until last alias closes. This is a Darwin lifetime adaptation, not the Linux kernel nvidia_dev_get implementation, and is not object export. Add diagnostic and fixture; no fake export status, no raw Linux fd passed to RM. Export 0x3d05 remains unsupported pending actual request and lifetime validation. Stage 103 compilation and physical validation pending.

Stage 104: stage 103 passed build/fixtures (57 tests, six platform skips), native NVOS32 and ATTACH_GPUS_TO_FD succeeded in 3/3 physical modes. The next refusal is root control 0x3d05, type=1, device/parent=0xfade0001, heap object=0xcaf00003, guest fd=7, flags=0. NVIDIA 620.70.06 os.c cliresCtrlCmdOsUnixExportObjectToFd_IMPL calls RmExportObject and attaches its native retained reference to a control nvfp; Fable os-xnu2.cpp nv_get_file_private and NVRM.cpp nv_xnu_lookup_fd implement same-PID unbound client-index lookup. Translate only the observed owned heap object, destination pinned control and exact 24-byte schema, then use existing native RM control callback. Preserve guest fd, native status; reject foreign object, duplicate export, wrong role/flags, and uncertain destination until final close. Native cleanup owns exported reference. Fixture covers explicit RM error then success and original handle free before final destination alias close; does not prove native lifetime until physical run. No import, mapping, generic ioctl or Fable modifications. Stage 104 pending physical compilation/validation.

Stage 105: stage 104 native export 0x3d05 status=0 and original handle free status=0 in all three modes, 40 ioctls/mode, 9/9 terminal connections each, 51 passing Python tests and six platform skips. New observed blockers: UUID_FROM_GPU_ID 0x275 (268 bytes), NV01_MEMORY_VIRTUAL class 0x70 (legacy size-zero alloc64, 24-byte class layout from cl0070.h), and second device 0x80 with hClientShare pointing to original owned root, no explicit attach on second root. Add typed UUID, exact legacy virtual allocation/cleanup, and live same-control shared client device semantics. Keep explicit GPU attachment distinct from access through a native shared device. Class 0x70 inputs not yet physically observed: accepts reviewed default or owned explicit VA and bounded ranges; records actual input. Native compile/physical test pending. No Fable modifications.

Stage 106: physical 105 UUID, heap, attach and export succeeded 3/3. Class 0x70 input offset=0 limit=0 vaspace=0xfade0003; guest EIO then uncertain-state EBUSY and terminal cleanup warning despite 8/8 native connections closed per mode. Root cause strongly indicated by NVIDIA 620.70.06 src/nvidia/src/kernel/gpu/mem_mgr/vaspace_api.c: returned vaSize = vasLimit - vaBase + 1; src/nvidia/src/kernel/mem_mgr/virt_mem_range.c returns inclusive limit=maxVA-1. Our bound incorrectly treated vaSize as an address. Store checked inclusive absolute end, allow exact boundary, preserve native payload, log rejected native responses, roll back uniquely owned allocations if payload invalid and free confirmed. Fixture now uses physical base 0x100000 and length 0x1fffffffff00000, expected limit 0x1ffffffffffffff, rejects one-past-end. Shared device and dup not reached physically in 105. Stage 106 build/physical validation pending; no Fable changes.

Stage 107: physical 106 class 0x70 succeeds 3/3 (limit=0x1ffffffffffffff), second client alloc/probe/register succeeds, but shared Device alloc EIO with last_io_status=0; 27/27 native connections closed, cleanup_rc=16. NVIDIA rs_client.c clientGenResourceHandle_IMPL generates handles per RsClient. Previous validation incorrectly rejected numerical equality across roots. Replace global child-handle uniqueness with exact per-root native and guest namespace checks; retain root identity checks and diagnostic shared device native handle. Add fixture returning the same native device and subdevice handles for two clients. Prepare next Linux reference operations: bounded inline GPU_GET_INFO_V2 (0x20800102, 588 bytes, ordinary indexes 0..72, sanitize GSP reserved bit only), and class NV04_DISPLAY_COMMON (0x73, RS_NONE, no modeset controls), with real callback and teardown tests. Not compiled or physically validated in 107; shared-device cause still inferred until trace confirms. No Fable edits.

Stage 108: 107 physically validated shared Device, GPU_GET_INFO_V2, Display Common, NVOS55 VASPACE duplication and second legacy virtual object in 3/3 modes. 54 ioctls, 57185 imports/mode, cleanup_rc=0, stop_rc=0, 10/10 connections per mode. First remaining unsupported 0x80180d (DMA_GET_CAPS). Implement six verified NVIDIA 620.70.06 Device controls: inline DMA caps (12), VA caps (192 with owned VA translation), FB/FIFO caps legacy via documented inline V2 equivalents, GR caps and indexed GR info via local bounce tables. Bound lengths, indexes, preserve pointers, copy via mach_vm on Darwin, native status only. Fixture covers all six. Build/physical validation pending; no Fable edits. Next Linux reference controls include bus/FB queries and further capabilities.

Stage 109: 108 validated all six Device caps controls in all three modes; 61 ioctls, 57199 imports, cleanup_rc=stop_rc=0, 10/10 native connections per mode. First remaining control 0x20801823 (BUS_GET_INFO_V2, 420 bytes). Add eight typed operations from Linux reference and NVIDIA 620.70.06 headers: BUS_GET_INFO_V2, FB_GET_INFO via inline V2, ECC query, subdevice GR_GET_INFO, ZCULL, global SM order, Display Common caps and GPU timer. Reject PCIe counter-clear indexes 0x20..0x23/0x28..0x2b and nondefault GR routes, preserve native status; nested pointers bounded and copied. Fixture covers all eight. Exact physical requested bus indexes unknown; diagnostic logs any rejected index. Build and physical validation pending, no Fable changes.

Stage 110: physical 109 validated bus, FB, ECC native status 0x56, GR info, ZCULL, SM order, Display caps and timer; 84 ioctl imports and 61121 total imports per mode, 11/11 connections per mode, cleanup_rc=stop_rc=0. Third control root now reaches 0x301 (GSYNC attached IDs). Add exact 16-byte GSYNC enumeration and 108-byte CPU information (0x102) from NVIDIA 620.70.06 headers, preserve actual native status, check root ownership. Prepare distinct-control device sharing by resolving only a unique live owned source root on same GPU, and query implicit VA capabilities (hVASpace=0) before explicit duplication, per Linux reference order. Existing same-control share fixture remains; new root and implicit VA fixtures. Cross-control path not yet independently exercised. Linux reference next includes 0xc0106d00 modeset, 0xc0384627, class 0xc661, 0xd01, 0xc038464e and 0xc028465e; these are not forwarded without audited ABI/ownership. No Fable edits. Build and physical validation pending.

Stage 111: stage 110 physically validates 0x301 in all modes, third control opens its device, but REGISTER_FD returns guest EINVAL before native callback. 12/12 connections each mode, cleanup_rc=stop_rc=0. NVIDIA client_resource.c cliresCtrlCmdGpuGetAttachedIds_IMPL delegates to global gpumgrGetAttachedGpuIds, so a new client can discover an already attached GPU without explicitly attaching again. Track native attached-list observation separately from owned attach; require validated card and fresh matching ID_INFO after observation for registration, preserve own-attach-only detach policy, invalidate observations on explicit detach. Native Device allocation remains a separate owned operation; allow self share with verified registration proof and actual registered device. Add independent regression covering empty list, stale identity, successful register, NUMA, rejected detach and native Device cleanup. No Fable changes. Build and physical validation pending.
