# K1-37 — reuse the reference driver's independent presentation queue

K1-36 host CI run 48004021815 completed successfully before this change.

## Direct import (MIT)

From the reference driver reference-driver 7ae653dbff8efc919f5f09c115683eba42e2ce5b. The three source/test files were introduced as new files in Claude-coauthored commit 51976f7db6eb2817b298c2d8c5c30a1d2701b4c8 and have identical Git blob IDs at the pinned reference-driver head. Original MIT notices and Dino Zink license retained. No Mesa/Zink/NAK runtime dependency.

| Donor | Blob SHA |
|---|---|
| zink/nvk_present_queue.c | b3e7420610b7cf1b326d46e28d0193fa8762cb6d |
| zink/nvk_present_queue.h | 8d62285906abb463b7d5466fb35361500c485ad3 |
| tools/zink_present_queue_fixture.c | 1cb3975e0670ae92c62be8baf23ad71f19daa3d1 |
| licenses/Dino-Zink-MIT.txt | c35ce2f1762fbbab863031c3075d376e9b4a22ac |

The queue tracks one in-flight frame per context, delegates completion to a process worker, supports ownership and teardown, and does not authorize freeing uncertain GPU work. The original fixture covers thread contention, ownership, timeout and fork behavior. Host CI builds it with the donor's 400 ms test timeout, also under ASan/UBSan without the fork case.

This is a reusable user-space module, **not** an active Metal/WSI path. Before enabling it, define ownership of command buffers and drawables, handle queue submission failures, avoid a blocking worker on WindowServer, and verify teardown, FIFO vs mailbox semantics, and the GPU fence. No performance claim for xnu-nvg.

## NVGA page-off

A page-off that loses its resource or exhausts four rechecks cannot report done. Recheck both surface and plane identity (in addition to block). The page-off ticket algorithm now lives in the local `kernel/accel/kext/nvga_copy_timeline.h` and is exercised by
`kernel/accel/host/test_pageoff_timeline.c`; no reference-driver page-off helper is imported by the kext. The donor's unlocked DMA copy is not enabled: NVGA still needs a pinned allocation lifetime, its own staging memory and write-generation validation before releasing the family lock around the transfer. Also the family's ABI may set validity words independently of the slot answer; this change alone does not fix that behavior.

No EFI, installation or hardware changes. The new queue is only built in tests.
