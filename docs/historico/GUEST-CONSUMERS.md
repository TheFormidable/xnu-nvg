# Stage 17: isolated descriptor consumers

Physical stage 16: 258017 internal, 482 host, 264 pending; 19 Python tests passed, six skipped. Guest IO and physical NVRM probe passed.

Add guest adapters for fstat, file-backed mmap, fopen/fdopen/fileno/fclose, and opendir/dirfd/closedir. Existing native stat layout and VM protection checks are reused through temporary native pins. FILE and DIR keep native handles internally and exclusively claim their corresponding guest slots. Closing or replacing a claimed slot directly returns EBUSY; the stream's close consumes the slot. This deliberate restriction differs from arbitrary Linux close/dup2 semantics and avoids closing a reused descriptor. Stream operations must be serialized by the caller. Native FILE data access remains unsupported, standard stream migration and socket/poll consumers remain pending. No virtual device metadata or GPU mappings are fabricated. Control descriptors are refused by fstat, mmap, fdopen and fopen. Native path checking is not a sandbox. The host-only adapters are not yet used for ELF relocation bindings, so the expected pending count remains 264. No vendor execution, no new kernel selectors, no changes to Fable.

Run bash run_abi_gate.sh and bash native/run_nvrm_vfd_probe.sh. New test checks ownership, shared mmap lifetime after closing fd, openat on guest DIR and device refusal.
