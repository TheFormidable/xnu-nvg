# ABI audit

Driver baseline: [fable 7ae653db](https://github.com/TheFormidable/nvidia-macos-driver/tree/7ae653dbff8efc919f5f09c115683eba42e2ce5b).
The existing ELFHost handles six relocation types and dynamic TLS, but does not preflight all imports before constructors, resolve the initial DT_NEEDED closure, or implement full symbol-version lookup. The Linux libc shim currently rejects ioctl. Do not execute the ICD with that loader yet.

[NVRM selector table](https://github.com/TheFormidable/nvidia-macos-driver/blob/7ae653dbff8efc919f5f09c115683eba42e2ce5b/kexts/NVRM/NVRM.cpp#L3928-L3948) has type 0 control and type 1 device clients. Selectors: 1 RM escape; 2/3 fd identity and binding; 6/9 event wait/note; 7 capabilities; 8 map token release; 12 fences; 14 cached GPU capabilities. Only 7 is used in the optional probe; nothing forwards ioctls yet.

## Independent references

- [QuixiAI/nvdriver](https://github.com/QuixiAI/nvdriver/tree/f817744f57a5fdf05883d47c5ab4581c37d3b45e), MIT at repository root. A Linux Rust kernel implementation, not an ICD and not an XNU driver.
- [ioctl envelope policy](https://github.com/QuixiAI/nvdriver/blob/f817744f57a5fdf05883d47c5ab4581c37d3b45e/kernel-open/nvidia/ioctl_policy.h): validates Linux ioctl type/direction/length and nested transport. Darwin ioctl encoding differs.
- [escape rules](https://github.com/QuixiAI/nvdriver/blob/f817744f57a5fdf05883d47c5ab4581c37d3b45e/src/nvidia/src/rmapi/escape.rs): 580-specific sizes, node type and class checks.
- [CUDA trace dossier](https://github.com/QuixiAI/nvdriver/blob/f817744f57a5fdf05883d47c5ab4581c37d3b45e/analysis/closed-driver-580/rmapi-userspace.md): observed V100 CUDA workload used 1487 ioctls, 20 classes, 68 controls and 16 UVM ioctls. Not a Blackwell Vulkan trace. GPU submission may use mapped memory with no per-dispatch syscall.
- NVIDIA open GPU kernel modules: use headers pinned to the actual installed RM build, not guessed offsets.
- steelbrain/reims-vgpu and metal2vulkan: alternative API and validation architecture, not a proprietary ICD port.

Next: collect actual Linux RTX 5050 Vulkan initialization traces, compare exact version/header layouts and node semantics. No copying proprietary binaries, no license gate changes, no arbitrary kernel passthrough. UVM is a separate future gate. The diagnostic decoder is deliberately non-executing; no request is authorized for forwarding.
