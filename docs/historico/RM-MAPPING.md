# Stage 41: owned-memory CPU mapping and remap matrix

Stages 39–40 validated physically: three rounds, 18/18 system/local allocations, 30/30 memory-probe RM objects freed. No GPU execution.

Host-only explicit mapping profile, not guest mmap or production. Fixed NVOS33+fd (56 bytes) and NVOS34 (32 bytes), RM map/unmap escapes 0x4e/0x4f. Use separate physical mapping connection for each pass, same-process unbound index, token type 0x80000001, require selector 7 bit0, IOKit map/unmap and selector 8 token release. Only owned live allocation of <=1MiB; exact length, no raw address exported, no MMIO, no arbitrary commands. Write deterministic pattern, verify every byte, unmap, close, remap read-only verification (mapping itself may be writable). Two passes each size/class, six cycles. No GPU coherence or execution claims. On ambiguous failure poison root and stop; connection teardown is fallback, not proven explicit cleanup. Test synthetic ownership/size callback; physical validation pending. Mapping connection count 12 plus control = 13. No reference-driver changes.

Matrix adds mapping, elapsed time, skipped states and copies binding reports only on successful ABI gate. Run python3 run_matrix.py --repeat 3. Separate non-root child processes sequentially. No hardware test on other OS.

Sources: NVIDIA 620.70.06 nvos.h, nv_escape.h, escape.c; reference-driver 7ae653d NVRM.cpp token mapping selectors 7/8 and nv_xnu_lookup_fd, nvk/nvk-macos.patch 8653–8753. No dependency on NVK runtime.
