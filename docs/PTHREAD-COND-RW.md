# Condition variables and RW locks

Owner's macOS result at 4d4f2a0: 258017 internal, 136 native, 610 pending (39 pthread). The new 14 APIs cover 22 pending entries in the supplied report. Prediction: 588 pending; only a new physical run can confirm.

Native cond and rw objects use bounded registries (48/56-byte guest storage), pinned across calls. Cond waits reuse the native mutex and atomically release/reacquire it. Darwin monotonic deadlines translate to relative waits; Linux uses the native condition clock. Realtime uses native absolute deadlines. Default process-private rwlock only. Unsupported rw attributes, direct futex, cancellation, guest inline object inspection, process sharing and invalid lock ownership are outside this implementation. No fairness equivalence is promised. Tests cover wakeup, both clocks, lifetime and concurrent readers/writers. No proprietary executable mappings or GPU commands.

Run bash run_abi_gate.sh. Expected new line PTHREAD_COND_RW_FIXTURE PASS.