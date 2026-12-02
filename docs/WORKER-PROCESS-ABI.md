# Stage 29: isolated worker termination and guest PRNG

Physical stage 28: internal=258017, legacy=619/127, guest=658/88; 22 native fixtures and 29 Python tests passed, six Linux-only skipped. Physical probe output ended after PASS caps=; complete cap value not available from that log.

Default profiles gain rand/srand: independent glibc-style degree-31 additive PRNG, 31-bit output, zero seed equivalent to one, serialized state. Not cryptographic. Tests use known vectors, 4000 concurrent calls, and a native glibc comparison on Linux. Forecast four matching relocations, guest=662/84, legacy=623/123, based on earlier inventory.

Separate explicit ABI(...,guest_fd=True,isolated_worker=True) opt-in enables exit/_exit/abort at exact libc GLIBC_2.2.5. Default profiles and native_bind.py deliberately do not expose them. This flag is a caller contract, not an OS sandbox or an independent proof of worker isolation. The eventual execution supervisor must launch a separate disposable process. exit runs guest C++ destructor registry, flushes guest streams only, then _Exit; _exit skips callbacks/flush; abort uses host abort inside worker. No host atexit callbacks. Orderly termination requires quiescent guest threads. No general glibc exit semantics, signal handlers, process spawn/fork/exec/wait or process control enabled. Tests invoke resolved termination pointers only in separate synthetic subprocesses with core dumps disabled. No proprietary code executed or NVRM changes.

Run bash run_abi_gate.sh and bash native/run_nvrm_vfd_probe.sh.
