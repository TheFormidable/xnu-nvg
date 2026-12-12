# Stage 26: host facts and resource layouts

Physical stage 25: internal=258017; legacy host=569 pending=177; guest host=608 pending=138. 19 native fixtures, 26 Python tests passed, six skipped. Physical control probe caps=0x7. Full guest inventory: EGL 8, GLSI 15, EGLCore 41, GPUComp 74 unresolved; 100 libc_review, 12 process_abi, 12 weak_optional_unresolved, 5 filesystem_layout, 4 device_fd_memory, 3 syscall, 2 dynamic_linker.

Eleven exact libc interfaces: sysconf, get_nprocs, getenv, uname, gethostname, getlogin_r, getrlimit, getrusage, getpwuid_r, getpwnam_r, __sched_cpucount (GLIBC_2.6). Expected 17 matching relocations (guest 625/121), to be checked against the next physical report.

Linux x86-64 structures: utsname 390, rlimit 16, rusage 144, passwd 48 bytes. Translate selected Linux sysconf and resource identifiers. Darwin physical memory uses hw.memsize divided by native page size; available pages and thread rusage are refused on Darwin. uname reflects actual host identity, not an invented Linux version; Darwin domainname empty. Darwin ru_maxrss converted from bytes to KiB. Account queries use caller storage and native reentrant APIs. getenv reflects host environment; caller must serialize environment mutation. No process-wide mutations or CPU affinity fabrication. __sched_cpucount counts complete native-sized words of guest CPU bitmap, not actual affinity.

No glibc version fabrication, no setrlimit, no NVRM escapes or vendor execution. la referencia untouched. Run bash run_abi_gate.sh and bash native/run_nvrm_vfd_probe.sh.
