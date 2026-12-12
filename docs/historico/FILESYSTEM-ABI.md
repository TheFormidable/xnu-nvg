# Filesystem ABI gate

Physical macOS stage 9: 258017 internal, 279 host addresses, 467 pending. This gate targets 34 strong relocation entries matching the exact observed libc.so.6 / GLIBC_2.2.5 tuples for 14 APIs. Forecast 433 pending if all bindings pass; not yet verified on macOS.

Linux x86-64 stat/stat64 and dirent/dirent64 layouts are explicitly marshaled; version 0 and 1 accepted for xstat family. Native device major/minor are reencoded into Linux dev_t layout, not virtual NVIDIA device identities. Directory stream objects are opaque bridge handles with per-stream record storage. scandir implements filtering, stable merge sorting, cleanup on error and allocator-compatible results. Directory offsets are opaque host cookies, not Linux filesystem offsets. Same-stream concurrent use needs caller synchronization. Native locale determines alphasort order. Ordinary host filesystem only; virtual GPU descriptors, device nodes, statfs, open flags, process isolation and the actual dynamic linker remain separate work. No vendor code runs.

Run bash run_abi_gate.sh. New fixture checks ABI sizes/offsets, stat/fstat/lstat, symlinks, filtering and sorting, canaries and errno. Reference for legacy stat version semantics: https://codebrowser.dev/glibc/glibc/sysdeps/unix/sysv/linux/xstat64.c.html . Implementation independently written.
