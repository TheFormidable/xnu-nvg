# Stage 52 — USERMODE and offline command plan

Stage 51: 84/84 objects, 66/66 connections, 3/3 token match and 6/6 zero GPPut observations. 49 worker pending.

Use TURING_USERMODE_A (0xc461), present in RTX 5050 class list, null allocation parameters and subdevice parent, 4096-byte mapping as in reference-driver nvk/nvk-macos.patch (7ae653d). Map and immediately unmap via existing local/non-system mapping path, without touching MMIO or exporting the address. This is a new experimental class/mapping transport, not proof that doorbell writes are supported. Failure stops matrix and preserves status. Expected 29 objects and 23 connections per round.

Offline CA6F packet uses NVIDIA 620.70.06 clca6f.h semaphore methods, C46F DMA incremental header (clc46f.h) and fixed arena offsets. GPFIFO uses 40-bit address and dword count. Unit fixture checks exact values and invalid arenas. Packet never copied to GPU memory; no GPPut update, doorbell, or fence claim. No reference-driver modifications or ABI relocation changes.
