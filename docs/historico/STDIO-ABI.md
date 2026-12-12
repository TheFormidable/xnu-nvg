# Stage 11: stdio and data relocations

Physical stage 10: 258017 internal, 313 native, 433 pending. 16 Python tests passed, six Linux-only skipped. New target: 40 stdio function interfaces and three standard-stream data slots. The supplied report contains 99 matching strong relocations (91 function, eight data); forecast 334 pending.

Intel SysV va_list is checked at compile time. Native FILE pointers are opaque handles only; this is NOT a glibc FILE layout emulator. A binary performing inline _IO_FILE access cannot safely execute against these wrappers. Data symbols bind to the address of a native pointer slot, not to the FILE object or a function. Only strong GLOB_DAT object imports for stdin/stdout/stderr, exact libc/GLIBC_2.2.5 and pointer-sized or unspecified symbol size are eligible.

Format support is a conservative standard subset: no GNU %m, %n, positional arguments, grouping, legacy scanf %a or allocating conversions. No claim of identical locale/formatting semantics. fopen modes are restricted to portable standard modes. Host descriptors are not NVIDIA virtual descriptors. No proprietary execution; the bindings are provisional until direct ELF FILE field accesses and format call sites are audited. Tests verify native variadic calls, errno, stream slots, read/write/seek and rejection of unsupported formats.

Run bash run_abi_gate.sh.
Legacy sprintf/vsprintf keep the caller-owned buffer contract; the bridge cannot infer buffer capacity. They use native vsnprintf with INT_MAX to avoid Darwin's deprecated vsprintf entry point. Reassigning standard stream slots does not redirect host stdout functions; stream replacement and inline FILE layout are not supported.
