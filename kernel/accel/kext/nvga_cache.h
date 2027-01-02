// SPDX-License-Identifier: GPL-3.0-only
// NVGAccelerator A4, increment 2b (2508c38b:docs/historico/diseno/NVGA-A4-superficies.md §9): NVGA as the device cache of an IOSurface. What
// NVGAResource and NVGAVidMemory keep (plain types: NVGAccelerator.h is also compiled without IOKit, host_check.sh),
// and the calls between nvga_surf.cpp (the planes, the user client) and nvga_cache.cpp (the family's slots).
#pragma once
#include <stdint.h>
#include "nvga_cache_model.h"

class OSObject;
class NVGAccelerator;
class NVGAResource;
class IOAccelResource2;
class IOMemoryDescriptor;
class IODeviceMemory;

// An IOSurface device cache resource of NVGA (type 0xc0): the plane of the core it stands for.
struct nvga_cache_res {
    OSObject *surf;                 // the device cache's IOSurface, read in slot 62; not retained: used only inside
                                    // slot 62 (cache_bind takes the IOSurface from its caller)
    uint32_t plane;                 // the device cache's plane index
    uint32_t id;                    // the core plane's surface id while bound (nvga_surf.cpp side table), 0 otherwise
    uint64_t bytes, bpr;            // slot 62's answer: video memory bytes and bytes per row of the plane
    uint64_t sys_off;               // P6: the plane's offset in the IOSurface's memory (getBackingLevelOffset)
    nvga_copy_timeline copies;      // local tickets for successful copies made by this resource
    uint64_t seen;                  // the IOSurface's CPU counters when NVGA last made its video memory current
    uint32_t seen_valid;
    uint16_t bit;                   // the bit of the family's validity words for this plane (nvga_po_valid_bit)
    void *sys_aperture;             // IOMemoryDescriptor * (retained) of the resource's system memory while added to
                                    // the aperture (addToAperture): what a CPU lock maps when the family fell back
};

// NVGA's IOAccelVidMemory: the resource it was made for (slot 60) and what allocPhysical backed it with.
struct nvga_cache_vid {
    void *res;                      // IOAccelResource2 *, not retained (the resource owns its video memory)
    uint64_t backed;                // bytes of the core plane's video memory behind it, 0 when not backed
    uint32_t fbres;                 // a display pipe's framebuffer resource: wired and mapped in the family's books only
    void *fb;                       // its IOFramebuffer (retained while this memory lives), for a CPU lock's aperture
    void *aperture;                 // IODeviceMemory * of the framebuffer's front buffer (retained) while added to the
                                    // aperture: what a CPU lock of the framebuffer resource maps (the software compositor)
};

// 0.6.45 (K1 17-dic, Angry Birds after Cmd+Tab: 77 binds refused at the old 2 GiB): no fixed share of the card. The RM
// decides, as in the reference driver; when it refuses, NVGA evicts the planes it can page off and tries once more.
#define NVGA_A4_BUDGET (1ull << 62)
// The family's video memory capacity (accel +0x20 at start): what it was before 0.6.45, not the planes' limit any more.
#define NVGA_FAM_VRAM (2ull << 30)

namespace nvgak {
// ---- nvga_surf.cpp ----
// The plane geometry NVGA registers (the IOSurface's own, page rounded within its memory): bytes, 0 when NVGA cannot
// use the plane; *bpr its bytes per row. Takes no lock.
uint64_t a4_plane_bytes(OSObject *surf, uint32_t plane, uint64_t *bpr, uint64_t *vram = nullptr);   // vram: what the core allocates
// P6: the plane's offset in the IOSurface's memory descriptor (what the family's system memory of the resource covers),
// 0 when NVGA cannot use the plane. Takes no lock.
uint64_t a4_plane_offset(OSObject *surf, uint32_t plane);
// Under the family's lock: plane `plane` of `surf` registered in the core (NVGA's RM opened if needed), without
// retaining the IOSurface, and bound to `res`: from now on the resource owns the plane's life. NVGA_ST_OK and *id.
uint32_t a4_bind(NVGAccelerator *a, OSObject *surf, uint32_t plane, NVGAResource *res, uint32_t *id);
// Under the family's lock: the resource goes. Its plane is paged off if its video memory is the newest copy, then
// dropped from the core.
void a4_unbind(NVGAccelerator *a, NVGAResource *res);
// Under the family's lock: the resource bound to plane `plane` of the core surface `id`, retained, or NULL (no plane,
// no resource, or a resource already let go). For a page-off that also brings the other planes of its IOSurface.
NVGAResource *a4_res_of(NVGAccelerator *a, uint32_t id, uint32_t plane);
// The family's lock without NVGA's pin: only for a page-off that lets the lock go while it waits for the holds.
bool fam_lock_unpinned(NVGAccelerator *a);
void fam_unlock_unpinned(NVGAccelerator *a);

// ---- nvga_cache.cpp ----
// NVGA's device cache for plane `plane` of `surf` (IOGraphicsAccelerator2::deviceCacheForIOSurface: made with its
// resource and video memory on first use), retained, or NULL; without the family's lock (it takes IOSurface's).
OSObject *cache_get(NVGAccelerator *a, OSObject *surf, uint32_t plane);
// Why the last cache_get gave nothing, when NVGA refused it (allocPhysical: no video memory, the RM...), else
// NVGA_ST_UNSUPPORTED (the family refused). Advisory: another thread may have made a cache since.
uint32_t cache_refusal();
// The NVGA resource of a device cache, or NULL when it is not one of NVGA's or not bound to a core plane.
NVGAResource *cache_resource(OSObject *cache);
// The device cache of an NVGA resource, retained, or NULL.
OSObject *cache_of(NVGAResource *res);
// Under the family's lock: the resource's validity words after the core plane's state; the CPU writer check (the
// IOSurface's counters moved since NVGA last made its video memory current: page on). NVGA_ST_OK or the refusal.
uint32_t cache_acquire(NVGAccelerator *a, NVGAResource *res, OSObject *surf);
// The IOSurface's counters: +0xc (processorDataUpdated, set_current_device_cache) low, +0x10 (the unlock seed) high.
uint64_t cache_counters(OSObject *surf);
// The IOSurface of a resource's device cache; NULL without one. Under the family's lock.
OSObject *cache_surface(NVGAResource *res);
void cache_words(NVGAccelerator *a, NVGAResource *res);
// Under the family's lock: the resource bound to its core plane and the plane given video memory (allocPhysical's
// work). On 25G342 the family wires the video memory only on GPU use, so a grant or an export binds first. `surf` is
// the device cache's IOSurface, held by the caller (NULL only for a resource bound already). NVGA_ST_OK or why not.
uint32_t cache_bind(NVGAccelerator *a, NVGAResource *res, OSObject *surf);
// Under the family's lock, after cache_bind: the resource's video memory wired in the family (IOAccelVidMemory::wire),
// without which the family never pages it off on a CPU lock (25G342). Never from allocPhysical (wire calls it).
uint32_t cache_wire(NVGAResource *res);
// Without the family's lock: make NVGA's cache the IOSurface's current one, so that the next CPU lock of the
// IOSurface pages it off (IOSurfaceDeviceCache::setCurrent). Counters are captured in cache_acquire only.
void cache_current(OSObject *cache, OSObject *surf);
// The family's lock: NVGA's own paths pin it (a page-off they cause may not let it go under them).
void owner_pin();
void owner_unpin();
// Whether the calling thread holds the family's lock (P7: the legacy blits run only inside the family's own hold).
bool owner_held();
// 0.6.48 (macOS 27 without IOPresentment): under the family's lock. The system memory of a resource the family moved
// there (the descriptor addToAperture hands out; not retained: it lives as long as the resource's memory), or NULL.
IOMemoryDescriptor *cache_sys_memory(IOAccelResource2 *res);
// The front buffer of a display pipe's framebuffer resource (its IOFramebuffer's system aperture), retained, or NULL.
IODeviceMemory *cache_front_buffer(IOAccelResource2 *res);
}
