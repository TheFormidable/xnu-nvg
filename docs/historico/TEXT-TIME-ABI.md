# Stage 24: C locale text, Linux errno strings and clocks

Physical stage 23: internal=258017; legacy host=490 pending=256; guest host=529 pending=217. 17 native fixtures, 24 Python tests passed and six skipped. NVRM control probe passed. The stage 20 guest inventory is the latest supplied full symbol report; forecast derived from the exact imported tuples, not a claim of vendor execution.

Adds 25 interfaces for C-locale classification, case conversion/comparison, collation, byte/wide character conversion, tokenization, GNU strerror_r and strerror, nanosleep/usleep, sched_yield and process CPU clock. Linux error numbers use a dedicated C-locale message table (0..133 with unused holes); GNU strerror_r returns char*, not XSI int. Unknown errors use per-thread storage or caller buffer. Tokenization cursor is thread-local, unlike glibc's process-static cursor. Character operations assume the C locale, not UTF-8 or arbitrary locale settings. Extended locale handles, iconv, time zone conversion and formatting remain pending.

Sleep translates Linux LP64 timespec, validates input, writes remainder only on EINTR, and preserves host errno. CPU clock reports microseconds, independent of the native CLOCKS_PER_SEC. Tests cover all 256 byte values, GNU error string semantics, bounds, cancellation-independent signal interruption and exact provider/version binding.

No changes to reference-driver, no new NVRM selectors or GPU commands. No proprietary constructors or functions executed. Run bash run_abi_gate.sh and bash native/run_nvrm_vfd_probe.sh.
