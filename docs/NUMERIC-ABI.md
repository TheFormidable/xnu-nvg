# Numeric ABI gate

Physical macOS stage 8: 258017 internal, 174 host bindings, 572 pending; 14 Python tests passed, six skipped. All thread fixtures passed. The only remaining symbol classified as pthread is pthread_sigmask; semaphores and private aliases are separate libc debt.

This gate adds 48 libm entry points and 8 libc wrappers, plus nine reviewed pure search/wide-memory operations. All are exact GLIBC_2.2.5 mappings. Expected reduction is up to 105 entries (counted by symbol, provider and version in the physical report), subject to actual host symbol availability. No vendor execution.

Math uses native libm; floating point exception flags and domain/range errno are adapted, with previous flags preserved. This is NOT a bit-identical glibc math implementation. Subnormal results, NaNs, errno corner cases, locale-sensitive parsing and traps require differential testing before production. No glibc private locale objects, FILE layouts, setjmp buffers, signals, syscalls, or arbitrary callbacks beyond ordinary qsort/bsearch signatures are introduced. No changes to NVRM.

Run bash run_abi_gate.sh. New fixture checks numeric results, exception masks, error translation, conversion overflow, and allocator ownership. Native bindings still use RW/NX vendor mappings.

## Darwin regression

The macOS fixture failed its combined sqrt(-1) assertion. The exact failing subcondition was not logged, so the cause is not proven. This revision enables strict floating-point environment handling, disables builtin substitution, and explicitly implements Linux domain/pole semantics for sqrt/sqrtf and log variants, preserving host errno and raising actual hardware FP exceptions. No assertion is removed. The fixture logs separate result/errno/flags, checks negative zero, quiet NaN, float sqrt and log1p, and verifies overflow flags. General libm compatibility still requires differential tests. No GPU code or vendor constructors run.
