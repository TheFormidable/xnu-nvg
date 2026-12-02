# Process-private pthread mutex gate

The owner's macOS ABI gate passed: 258017 internal relocations, 109 native addresses, 637 pending. Of those, 66 are pthread relocations. This revision covers nine named mutex/attribute APIs at their exact observed GLIBC versions (26 relocation entries expected from the report).

Native pthread mutex objects are held in a bounded address-keyed table, not cast into Linux's 40-byte mutex storage. Four-byte guest attributes support normal, recursive and error-check types; priority protocols other than NONE are refused. Static initializers with zero fields and kind 0..2 are recognized. Normal mutexes use native error-check mutexes to reject undefined misuse; normal same-thread relock therefore differs from Linux's deadlock behavior. No robust, adaptive, process-shared, priority inheritance, cancellation/futex integration, direct guest field manipulation or arbitrary copying of mutex objects. Table lookup is linear and this is not a performance-tuned runtime. Conditions, rwlocks, thread creation, TLS keys and once are still unimplemented. No vendor code executes.

Tests exercise four threads and 80,000 increments, recursive locking, busy destruction, reuse, error codes and canaries. Run the existing bash run_abi_gate.sh. The report remains RW/NX. Do not infer a usable pthread implementation from pointer bindings alone.
