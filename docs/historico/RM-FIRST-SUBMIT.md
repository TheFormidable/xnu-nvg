# Stage 54 — one-shot hardware execution experiment

Stage 53: 3/3 packet roundtrips, 87/87 objects, 78/78 connections. Native and Python encoders pass. No prior GPU work.

Default probe remains unchanged. Explicit --execute-one retains mapped-tested USERMODE object and enables a single submit after existing staging proof, token match and empty schedule. Four simultaneous maps, initial full arena zero and GPPut=0, write only packet+entry, verify full arena, publish GPPut=1 with sequentially consistent fence, refresh token from owned notifier, one doorbell write, bounded monotonic 2-second semaphore poll. CPU never writes destination payload. On ordinary timeout, disable channel then reverse teardown, no retry. Ambiguous transport remains fail-closed. No arbitrary commands, handles, pointers or MMIO offsets supplied by caller. Expected 29 objects and 29 connections (4 extra maps, omit post-disable GPPut map).

The live GPU can hang/reset, so save work and run once only, not under sudo. This is a new experiment, not an established production path or a guarantee of GPU execution. Only actual semaphore match plus successful teardown yields final PASS. Existing intermediate lifecycle logs use gpu_execution=false for preparation observations; final NVRM_GPU_RELEASE_PROBE is authoritative. reference-driver and ELF ABI unchanged.
