# Stage 49 — notifier context DMA

Stage 48 physical evidence: enable/disable returned NV_OK in all three rounds, 78/78 RM objects, 51/51 connections, 53 worker pending. No GPU work submitted.

Use a distinct 4096-byte system memory object for error notifier (second system allocation only in owned context preparation), zero it before creating DMA, allocate class 0x2 with 32-byte NV_CONTEXT_DMA_ALLOCATION_PARAMS from NVIDIA 620.70.06 nvos.h, flags 0x20100000 (kernel mapping, disabled hash table), offset 0, limit 4095, assign to channel hObjectError. Keep DMA and memory live until channel freed. Test index 1 before token retrieval. On explicit RM index refusal continue default token and empty schedule, then return failure after cleanup. Never expose notifier memory to guest code, write after context DMA, or submit work. This tests object creation and index acceptance, not notification contents or fence completion. Expected 28/28 objects and 19/19 connections per round. No new command/fence storage yet.

Parallel ABI: fnmatch supports only base Linux flags 0–7 in a temporary thread-local C locale; unsupported GNU flags return explicit failure. Priority queries translate Linux OTHER/FIFO/RR to corresponding Darwin host policy limits, not Linux scheduling range emulation. Expect 50 worker / 59 ordinary pending. No vendor execution or reference-driver modifications.
