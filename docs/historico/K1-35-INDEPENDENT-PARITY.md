# K1-35: independent graphics contracts, first migration batch

Reference behavior reviewed at reference-driver 7ae653dbff8efc919f5f09c115683eba42e2ce5b (NVRMFB-HOTPLUG-LIFECYCLE, SURFACE-FENCE, nvaccel_plane_range.h, nvmtl_nocopy_once.h). The reference driver's PolyForm Noncommercial license differs from this project's Apache-2.0 intent; no donor source imported in this batch. Independent implementations over existing XNU, NVIDIA KAPI and Metal contracts. No Mesa/NVK/NAK dependency added.

Framebuffer (0.1.4): reject invalid allocation geometry before freeing old memory; bound mapped CPU clear/read by pitch, extent and allocation; diagnostic readback no longer writes markers into live memory; protect front-buffer indexing and physical-range addition. Not a proof of DMA isolation.

Accelerator (0.6.8): count jump poisons registration, verified primary required for mode broadcasts; no broadcast on a failed registration status or an unverified sweep with no primary. Recovery still needs actual CoreDisplay association and proper pipe ownership/termination, including rechecking previously registered pipes; no new private offsets. The prior spec allowed broadcasts based on count growth alone; this deliberately tightens it.

Metal: reject geometry and plane indexes before narrowing to 32 bits; reject wrapping host-memory spans before vendor import. No fabricated IOSurface layout and no writable no-copy snapshot. Actual memory import, multi-plane synchronization, and Metal feature coverage still need physical validation.

## Parity exit gates (not a percentage estimate)

| Area | Required remaining evidence |
|---|---|
| Framebuffer | Repeated cold/warm boot, stable mode IDs, monitor unplug/replug, DPMS, resolution changes, EDID, aperture lifetime, multiple outputs, vblank/flip completion |
| Accelerator | CoreDisplay verified pipe ownership, IOSurface memory and plane range, system-memory mapping with correct DMA ownership, completion/teardown, no loss or stale grants |
| Metal | WindowServer desktop, CoreAnimation and login, resource lifetime and memory import, shader stage/linked functions, MetalTest and real games, accurate feature claims |
| Cross-cutting | isolated test volume, no reference driver installed, build from pinned vendor archive and OGKM, diagnostics, no APFS or DMA errors |

The host tests exercise only their stated contracts; they cannot establish desktop or gaming parity. No installation or GPU execution in this change.
