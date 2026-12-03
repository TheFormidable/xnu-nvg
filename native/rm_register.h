#ifndef NVG_RM_REGISTER_H
#define NVG_RM_REGISTER_H
#include <stdint.h>
#include <stddef.h>
#define NVG_ESC_REGISTER_FD 201u
#define NVG_IOCTL_REGISTER_FD UINT64_C(0xc00446c9)
struct nvg_rm_register {int32_t ctl_fd;};
_Static_assert(sizeof(struct nvg_rm_register)==4,"Linux register fd ABI");
/* Linux-only NUMA memory namespace, not a physical RM escape. */
#define NVG_IOCTL_NUMA_INFO UINT64_C(0xc23046d7)
#define NVG_NUMA_DISABLED 0
#define NVG_NUMA_OFFLINE_MAX 64u
struct nvg_numa_info {
    int32_t nid,status;
    uint64_t memblock_size,mem_addr,mem_size;
    uint8_t auto_online,pad[7];
    uint64_t offline_addresses[NVG_NUMA_OFFLINE_MAX];
    uint32_t count,pad2;
};
_Static_assert(sizeof(struct nvg_numa_info)==560&&
    offsetof(struct nvg_numa_info,auto_online)==32&&
    offsetof(struct nvg_numa_info,offline_addresses)==40&&
    offsetof(struct nvg_numa_info,count)==552,"Linux NUMA info ABI");
typedef int (*nvg_register_fn)(void *,uintptr_t,uint32_t);
#endif
