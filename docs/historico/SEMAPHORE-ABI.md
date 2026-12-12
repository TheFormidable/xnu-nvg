# Stage 23: process-private semaphore ABI

Physical stage 22: internal=258017; legacy host=487 pending=259; guest host=526 pending=220. 16 native fixtures and 23 Python tests passed, six skipped; physical NVRM caps=0x7. Stage 20 inventory showed one import each of sem_init, sem_destroy and sem_post at libpthread.so.0 GLIBC_2.2.5; forecast guest=529 pending=217, legacy=490 pending=256.

Linux sem_t has a 32-byte guest footprint. Native counters and condition variables are in a bounded 4096-entry side table. The bridge uses process-private condition waits and a registry mutex; supports init/destroy/post/wait/trywait/timedwait/getvalue, positive count up to INT_MAX, realtime absolute timeout, EBUSY destruction during wait, and deferred cancellation cleanup. No native Darwin sem_init calls. The fixture exercises concurrent waiters, cancellation, canaries and overflow.

Limitations: not a futex-compatible inline representation, no named or shared-process semaphores, no async-signal-safe sem_post, no signal interruption guarantee or asynchronous cancellation. Guest code must use adapters exclusively. No vendor execution, GPU commands or la referencia modifications. Run bash run_abi_gate.sh and bash native/run_nvrm_vfd_probe.sh.
