# Stage 12: closed ELF namespace and C++ destructor registry

Physical stage 11: 258017 internal relocations, 412 host addresses, 334 pending. Pending per image: EGL 39, GLSI 61, EGLCore 103, GPUComp 131. The new bindings target 17 libdl relocations plus eight C++ lifecycle relocations (including four exact weak __cxa_finalize imports), forecast 309 pending.

The native registry accepts only explicitly registered module basenames and DT_SONAME aliases. It never searches the host filesystem or calls Darwin dlopen. Lookup is exact within a handle, with reference counts and thread-local errors. The preflight registers unique strong unversioned exports from the actual mapped images and verifies their addresses without executing them. Versioned lookup is exercised in the native fixture only; vendor version definitions, dependency search scope, RTLD_DEFAULT/NEXT/GLOBAL, dynamic image loading, initialization order, dladdr1 and dl_iterate_phdr remain unresolved. Handles represent registered images, not initialized libraries. The registry is reset before mappings are released. No automatic unload or constructors.

Guest C++ callbacks have an explicit bounded registry, LIFO per DSO, no double invocation and no host atexit hook. Finalization must be externally serialized; guest callbacks are not executed in the report. No exceptions/unwind integration. This gate is not a complete dynamic linker and pointer binding does not establish runtime readiness.

Run bash run_abi_gate.sh; expect ELF_LINK_FIXTURE PASS. No vendor binary is executable and no kernel call is introduced.