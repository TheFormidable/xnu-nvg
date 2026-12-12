/* nvg_sealed.h - whether a newBufferWithBytesNoCopy range can be copied once instead of imported.

   K1 24H241 (2026-12-10, 13:58 and 14:59 boots): WindowServer hands 4K no-copy buffers (66 MB) whose pages the
   proprietary ICD will not import (-2), and NVGMetal answered nil. The reference driver met the same ranges ("fix 4K 240 Hz
   WindowServer crash", its plugin's copy-once rule): they are mapped read only and privately, so nothing but a
   protection change can alter their bytes, and one copy made when the buffer is made stays exact.

   The rule here, written for NVGMetal: every page of [p, p + n) lies in mapping regions with no hole between them, none
   of them writable, each private or copy-on-write (not shared with another task, not mapped twice in this one, not
   "empty", which the kernel also answers for device memory), and none backed by a file or a device pager. Pure: the
   caller supplies what mach_vm_region says, so the host test proves it without a Mac's VM. */
#ifndef NVG_SEALED_H
#define NVG_SEALED_H
#include <stdint.h>
#include <stdio.h>

/* the values of <mach/vm_prot.h> and <mach/vm_region.h> (checked against them where those headers exist) */
enum { NVG_SEAL_PROT_READ = 0x01, NVG_SEAL_PROT_WRITE = 0x02 };
enum { NVG_SEAL_SM_COW = 1, NVG_SEAL_SM_PRIVATE = 2 };
enum { NVG_SEAL_MAX_REGIONS = 64 };

struct nvg_seal_region { uint64_t start, size; int protection, share_mode, external_pager; };
/* the region holding addr or the first one above it: 0 with *out filled, nonzero when there is none */
typedef int (*nvg_seal_query)(void *ctx, uint64_t addr, struct nvg_seal_region *out);

static inline int nvg_seal_region_ok(const struct nvg_seal_region *r)
{
    if (!(r->protection & NVG_SEAL_PROT_READ) || (r->protection & NVG_SEAL_PROT_WRITE) || r->external_pager) return 0;
    return r->share_mode == NVG_SEAL_SM_COW || r->share_mode == NVG_SEAL_SM_PRIVATE;
}

static inline int nvg_seal_range(uint64_t p, uint64_t n, nvg_seal_query q, void *ctx)
{
    if (!p || !n || !q || p + n < p) return 0;
    uint64_t at = p;
    const uint64_t end = p + n;
    for (unsigned k = 0; at < end; k++) {
        struct nvg_seal_region r;
        if (k >= NVG_SEAL_MAX_REGIONS || q(ctx, at, &r)) return 0;
        if (r.start > at || r.start + r.size < r.start || r.start + r.size <= at) return 0;   /* a hole */
        if (!nvg_seal_region_ok(&r)) return 0;
        at = r.start + r.size;
    }
    return 1;
}

/* Whether every page of the range is mapped, readable and not writable in this task, whatever its sharing: a range that
 * is not sealed for that reason alone (shared with another task, mapped twice, "empty", or with a pager). K1 24H241 (16:03):
 * WindowServer's 66 MB no-copy range is such a range (read only, the ICD's import wants write access, and nvg_seal_range
 * says no). The first region that fails either rule is described in why. */
static inline int nvg_seal_range_readonly(uint64_t p, uint64_t n, nvg_seal_query q, void *ctx, char *why, size_t len)
{
    if (why && len) why[0] = 0;
    if (!p || !n || !q || p + n < p) return 0;
    uint64_t at = p;
    const uint64_t end = p + n;
    for (unsigned k = 0; at < end; k++) {
        struct nvg_seal_region r;
        if (k >= NVG_SEAL_MAX_REGIONS || q(ctx, at, &r)) { if (why) snprintf(why, len, "no region at 0x%llx", (unsigned long long)at); return 0; }
        if (r.start > at || r.start + r.size < r.start || r.start + r.size <= at) {
            if (why) snprintf(why, len, "hole at 0x%llx", (unsigned long long)at);
            return 0;
        }
        if (why && !why[0] && !nvg_seal_region_ok(&r))
            snprintf(why, len, "region 0x%llx+0x%llx prot 0x%x share mode %d pager %d", (unsigned long long)r.start,
                     (unsigned long long)r.size, r.protection, r.share_mode, r.external_pager);
        if (!(r.protection & NVG_SEAL_PROT_READ) || (r.protection & NVG_SEAL_PROT_WRITE)) return 0;
        at = r.start + r.size;
    }
    return 1;
}

#if defined(__APPLE__) && !defined(NVG_SEALED_NO_MACH)
#include <mach/mach.h>
#include <mach/mach_vm.h>
_Static_assert(NVG_SEAL_PROT_READ == VM_PROT_READ && NVG_SEAL_PROT_WRITE == VM_PROT_WRITE, "vm_prot.h");
_Static_assert(NVG_SEAL_SM_COW == SM_COW && NVG_SEAL_SM_PRIVATE == SM_PRIVATE, "vm_region.h");
static inline int nvg_seal_mach_query(void *ctx, uint64_t addr, struct nvg_seal_region *out)
{
    (void)ctx;
    mach_vm_address_t a = addr;
    mach_vm_size_t sz = 0;
    vm_region_extended_info_data_t x;
    mach_msg_type_number_t cnt = VM_REGION_EXTENDED_INFO_COUNT;
    mach_port_t obj = MACH_PORT_NULL;
    if (mach_vm_region(mach_task_self(), &a, &sz, VM_REGION_EXTENDED_INFO, (vm_region_info_t)&x, &cnt, &obj) != KERN_SUCCESS)
        return 1;
    if (obj != MACH_PORT_NULL) mach_port_deallocate(mach_task_self(), obj);
    *out = (struct nvg_seal_region){ a, sz, x.protection, x.share_mode, x.external_pager };
    return 0;
}
static inline int nvg_seal_range_here(const void *p, uint64_t n)
{
    return nvg_seal_range((uint64_t)(uintptr_t)p, n, nvg_seal_mach_query, 0);
}
static inline int nvg_seal_readonly_here(const void *p, uint64_t n, char *why, size_t len)
{
    return nvg_seal_range_readonly((uint64_t)(uintptr_t)p, n, nvg_seal_mach_query, 0, why, len);
}
#endif
#endif
