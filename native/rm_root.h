#ifndef NVG_RM_ROOT_H
#define NVG_RM_ROOT_H
#include <stdint.h>
#include <stddef.h>
/* NVIDIA 620.70.06 NVOS21 and NVOS00. Only unprivileged root objects,
 * no nested guest pointers or other classes in this stage. */
#define NVG_ESC_RM_ALLOC 0x2bu
#define NVG_ESC_RM_FREE 0x29u
#define NVG_IOCTL_RM_ALLOC UINT64_C(0xc020462b)
#define NVG_IOCTL_RM_ALLOC64 UINT64_C(0xc030462b)
#define NVG_ALLOC64_FINN_SERIALIZED 1u
#define NVG_IOCTL_RM_FREE UINT64_C(0xc0104629)
#define NVG_ROOT_LEGACY 0x0u
#define NVG_ROOT_CLIENT 0x41u
struct nvg_rm_alloc {uint32_t root,parent,object,cls;uint64_t params;uint32_t size,status;};
/* Public NVOS64 layout. Rights requests and serialized nonempty
 * allocation payloads are not translated by this restricted adapter. */
struct nvg_rm_alloc64 {
    uint32_t root,parent,object,cls;
    uint64_t params,rights;
    uint32_t size,flags,status,pad;
};
_Static_assert(sizeof(struct nvg_rm_alloc64)==48 &&
    offsetof(struct nvg_rm_alloc64,params)==16 &&
    offsetof(struct nvg_rm_alloc64,rights)==24 &&
    offsetof(struct nvg_rm_alloc64,size)==32 &&
    offsetof(struct nvg_rm_alloc64,flags)==36 &&
    offsetof(struct nvg_rm_alloc64,status)==40,"NVOS64");
struct nvg_rm_free {uint32_t root,parent,object,status;};
_Static_assert(sizeof(struct nvg_rm_alloc)==32&&offsetof(struct nvg_rm_alloc,params)==16&&offsetof(struct nvg_rm_alloc,status)==28,"NVOS21");
_Static_assert(sizeof(struct nvg_rm_free)==16&&offsetof(struct nvg_rm_free,status)==12,"NVOS00");
typedef int (*nvg_root_alloc_fn)(void *,uintptr_t,struct nvg_rm_alloc *);
typedef int (*nvg_root_free_fn)(void *,uintptr_t,struct nvg_rm_free *);
#endif
