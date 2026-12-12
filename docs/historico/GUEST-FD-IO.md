# Stage 16: guest fd IO primitives

Physical stage 15: NVRM_GUEST_FD_PROBE PASS caps=0x7 opened=1 closed=1 error=0 gpu_execution=false. 258017 internal, 482 host bindings, 264 pending. All native fixtures passed and 19 Python tests passed, six Linux-only skipped.

Add guest open/openat with explicit Linux flag translation, exact control-path routing, regular file and directory support, dup2 with replacement across descriptor kinds, pipe2, seek, truncate, integer fcntl and a host-only native pin API. Linux dirfd -100 is translated to AT_FDCWD. Native descriptors remain private; pin returns an owned native duplicate solely for internal host consumers. No guest control descriptor can be pinned. Guest status flags and CLOEXEC are handled separately. No new ELF bindings: the old ABI still uses native descriptors, and must not mix with this namespace until fs, stdio, mmap, socket, and polling adapters migrate together.

Limitations: ordinary paths use pre/post type checks, not a security sandbox or race-proof path resolution. FIFO opens, special devices, O_PATH/O_TMPFILE, executable mappings, GPU ioctls and unrestricted flags are not supported. Pipe creation is not atomic CLOEXEC on native Darwin; fork/exec and cancellation are not supported. dup2 uses a spare VFD token before replacing destination, and may fail at capacity rather than replace in place. Guest open has an explicit mode argument in this internal API, not yet the ELF variadic ABI. No new GPU execution. No change to Fable. Expected pending=264.

Run bash run_abi_gate.sh and bash native/run_nvrm_vfd_probe.sh. New fixture checks cross-kind dup2, shared offsets, openat, flag conversion, truncation, pipes, error and cleanup paths.
