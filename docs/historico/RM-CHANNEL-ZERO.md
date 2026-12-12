# Stage 47 — channel memory initialization and isolated worker binding inventory

Stage 46 on 9062ca6 passed three integrated physical rounds, with 78/78 handles and 39/39 connections, engine bind and GET_WORK_SUBMIT_TOKEN accepted before scheduling. ABI 668 host bindings, 12 reviewed weak zero relocations, 66 pending. No command execution.

Add host-only zero roundtrip on owned physical allocation, using exact same checked mapping/unmapping route as stage 42; separate write/verify and remap/verify. Zero 256 KiB system GPFIFO and 512 KiB local USERD before RM channel allocation. Never zero USERD after RM initializes channel state. No arbitrary guest memory address, no new RM ioctl, no scheduling, no doorbell. VFD rejects memory probes after channel creation, unknown objects and poisoned state. Expected 1,572,864 verified bytes per round (two passes), 17/17 connections, 26/26 RM objects. The callback is not exposed in ELF resolver.

Separately produce a read-write-only worker profile in a disposable CLI process, using the existing separately tested worker termination adapters for abort/exit/_exit. Vendor text is never executable and no vendor functions are called; compare with ordinary guest profile where those bindings must remain unresolved. Expected nine additional host bindings for the worker only. Remaining inventory includes ELF binding and symbol type to distinguish optional imports from mandatory ones. No changes to production Fable.

Next: validate zero roundtrip first, then review empty-channel scheduling and disable, plus notifier/context DMA and completion. Do not interpret zero CPU readback as proof of GPU visibility or execution.
