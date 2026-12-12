# Stage 53 — physical command staging

Stage 52 passed 3/3, 87/87 objects, 69/69 connections, USERMODE 4 KiB map-only accepted.

Use the actual returned GPU VA to construct the native six-dword packet and one eight-byte GPFIFO entry, cross-checked against stage 52 Python encoder by fixed native fixture. In an exact 384 KiB owned, DMA-bound, zero-proven system arena BEFORE channel allocation, verify initial zeros, write fixed packet and entry, verify entire arena; unmap/remap, verify entire arena again, clear, verify zero, unmap/remap, verify zero again. The semaphore destination is always zero. Total verified 1,572,864 bytes per round, 3 extra map connections; expect 29 objects and 26 connections. No write to USERD or MMIO, no execution. Any ambiguous transport poisons root. Refuse unknown allocation, wrong size, and live channel. Existing scheduling and cleanup regression still runs. No ABI changes or reference-driver edits.
