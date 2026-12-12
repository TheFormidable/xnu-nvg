# Stage 15: isolated guest integer descriptors

Physical stage 14 passed on Intel macOS: 482 native bindings, 264 pending, 19 Python tests passed, six Linux-only skipped. NVRM_VFD_PROBE PASS caps=0x7 opened=1 closed=1 error=0 gpu_execution=false.

The guest integer namespace owns native duplicates for regular files, pipes and directories, and internal VFD tokens for the exact NVIDIA control path. Integer slots, descriptor flags, duplication and close are implemented separately from host descriptor numbers. Host descriptors are always CLOEXEC; guest CLOEXEC is metadata only. Guest I/O pins native descriptions with temporary duplicates so close cannot redirect a blocking operation to a recycled native fd. A control descriptor cannot enter ordinary read/write. There is no native fd backing a control token. The namespace currently reserves 0..2 for future standard stream migration when importing or opening, but dup with an explicit minimum can allocate them. As with Linux, integer slots are reusable; stale numeric fd use after reuse is caller error. No fork/exec semantics or cancellation safety yet.

The existing physical probe now also imports a real pipe and exercises the same integer namespace with the real NVRM control backend. Only type 0 and selector 7 are used. No arbitrary ioctl, device node creation, memory mapping, or vendor execution.

This is deliberately NOT interposed into the current ELF ABI bindings. Before doing so, all stdio, fs, VM, socket and poll consumers must use the new namespace; mixing native and guest integers would corrupt descriptor identity. No new relocations claimed. Expected pending=264. Run bash run_abi_gate.sh and bash native/run_nvrm_vfd_probe.sh (without sudo).
