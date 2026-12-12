# Stage 50 — notifier readback and command arena

Stage 49 at 4de1a93 passed all three physical rounds; 84/84 RM objects, 57/57 connections, index 1 accepted and nonzero token returned, 50 worker pending (59 guest). No notification contents yet verified.

Read exactly NvNotification slot 1 using 620.70.06 nvgputypes.h (16 bytes, info32 offset 8, info16 offset 12, status offset 14). Host-only mapping callback on owned 4096-byte notifier, after index and nonzero token retrieval and before scheduling. Compare two snapshots and match info32 to cached token; require in-progress bit clear, report info16/status and timestamp presence, no raw token printed. No write, no pointer export, no arbitrary offset or memory handle. RM status acceptance is distinct from readback. A mismatch is reported after safe teardown; transport ambiguity poisons root. Expected 20 connections per round.

Use a 384 KiB system allocation and full VA mapping, with fixed nonoverlapping reservations: ring [0,0x40000), command [0x40000,0x50000), semaphore [0x50000,0x51000), remaining padding. Same existing memory class and full-range DMA gate. Zero the full arena; keep 32768 GPFIFO entries. No command encoding, producer update, doorbell or fence execution. This is a reservation experiment, not distinct RM allocations or a production allocator. Expected 1,843,200 bytes verified (0x1c2000), 28 objects.

Parallel ABI: strsignal implements Linux numbering and C-locale descriptions, with thread-local unknown/real-time text; no signal delivery or handlers. Expected 49 worker / 58 guest pending. No reference-driver changes.
