# Stage 20: experimental unified descriptor relocation profile

Physical stage 19: internal 258017, host 482, pending 264; 15 native fixtures, 19 Python tests passed, six Linux-only skipped. Real NVRM control lifecycle passed.

The ABI library now links guest descriptor, stream, VM and socket adapters together. A separate guest profile redirects all previously bound descriptor producers/consumers as a group, and adds reviewed Linux x86-64 provider/version tuples for open/openat, socket operations, poll/select and messaging. Variadic open/fcntl use explicit C ABI entry points. No native-descriptor fallback for migrated names. Existing legacy profile remains unchanged. Tests compare addresses and exercise resolved function pointers against synthetic ordinary files, including FILE ownership.

run_abi_gate.sh writes both full-bind-abi.json (legacy) and full-bind-guest.json (experimental) in separate processes. Both use nonexecutable RW vendor images; neither invokes vendor functions or opens NVRM. The hardware probe remains independent. New binding count must be measured, not predicted without the physical pending-symbol inventory.

Limitations: standard streams are still native opaque FILE pointers; guest fileno on them and integer fd 0/1/2 initialization are not implemented. Guest fd profile is not ready for actual execution. No inline glibc FILE layout, dynamic linker completion, arbitrary ioctl/syscall, NVRM event or device mapping, or full Linux filesystem/network semantics. The hardware backend is not initialized inside the ABI library. No claim of GPU execution or reference-driver modification. The native descriptor profile is kept for comparison only, not as an execution fallback.
