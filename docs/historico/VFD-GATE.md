# Stage 14: capability-only NVRM descriptor registry

Physical stage 13 report: internal=258017, host=482, pending=264. Vendor execution, constructors and GPU execution remain false. Pending per library: EGL 27, GLSI 44, EGLCore 81, GPUComp 112.

This gate creates an internal 64-bit descriptor token namespace, independent of ordinary host int descriptors. It supports only the exact control node name and a restricted open flag set. Dup shares a backend object; final close releases it. Tokens are monotonically issued and never reused, including across registry shutdown. Operations and backend callbacks are serialized. The portable test covers failure propagation, 128-handle limit, stale tokens, 4000 concurrent queries, reference counts and shutdown. No callbacks may reenter the registry.

The separate macOS probe uses the already reviewed NVRM type-0 open and selector 7 capability read. It refuses root and ambiguous service matching. It tests two queries through aliases of a single connection, then verifies one successful close. It does not send RM escapes, ioctl, allocation, mapping, or GPU commands. No driver changes. The probe is intentionally separate from run_abi_gate.sh so CI and offline ABI testing do not open hardware clients. Run:
 
    bash run_abi_gate.sh
    bash native/run_nvrm_vfd_probe.sh

No new vendor relocation bindings in this stage. The expected pending count stays 264. Linux integer descriptors, open/openat interposition, device client type 1, poll events, mmap tokens and ioctl dispatch remain unimplemented. The next integration must ensure a unified fd namespace across stdio/fs/socket/VM wrappers and compare the installed NVRM ABI with exact pinned source before enabling any RM requests. A capability success is not proof of proprietary Vulkan or GPU execution.
