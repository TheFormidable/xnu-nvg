# Stage 22: signal sets and restricted ppoll

Physical stage 21: legacy 482 native / 264 pending; guest 519 native / 227 pending; 258017 internal relocations; 15 native and 22 Python tests passed, six skipped. NVRM caps 0x7. The stage 20 report contains five matching signal relocations and two ppoll imports; forecast guest 526 native / 220 pending and legacy 487 native / 259 pending, subject to new physical report.

Linux x86-64 sigset_t is 128 bytes, first 64 bits meaningful. Public signal set manipulation supports 1..64 except reserved 32/33. Actual thread-mask changes translate only the named portable signals; unsupported realtime, STKFLT and PWR bits are refused. Native-only signals are preserved on SETMASK. pthread_sigmask returns positive Linux errno without modifying guest errno; sigprocmask returns -1 and sets guest errno. No handlers installed, no signal delivery emulation.

ppoll is guest-profile only. No mask or an identical effective mask is accepted; any mask transition is refused with ENOTSUP rather than performing a non-atomic change then poll. Timeouts are rounded up to native poll milliseconds, with overflow refused and input timespec unchanged. Not a full ppoll implementation, not evidence of vendor call compatibility. No GPU event synthesis, ioctl, or vendor execution. reference-driver untouched.

Reference: https://man7.org/linux/man-pages/man2/poll.2.html (atomic mask semantics). Run bash run_abi_gate.sh and bash native/run_nvrm_vfd_probe.sh.
