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
/* Public NVOS32/55 fixed outer ABI. Only the reviewed alloc/free variant is
 * enabled; all unused union bytes are zeroed before entering RM. */
#define NVG_IOCTL_HEAP32 UINT64_C(0xc0b8464a)
#define NVG_ESC_HEAP32 0x4au
#define NVG_IOCTL_ATTACH_GPUS_FD UINT64_C(0xc08046d4)
#define NVG_ATTACH_FD_MAX 32u
struct nvg_attach_fd {uint32_t ids[NVG_ATTACH_FD_MAX];};
_Static_assert(sizeof(struct nvg_attach_fd)==128,"attach GPU fd ABI");
#define NVG_IOCTL_DUP_OBJECT UINT64_C(0xc01c4634)
struct nvg_heap_alloc {
    uint32_t owner,memory,type,flags,attr,format,compr,zcull,stride,width,height,pad;
    uint64_t size,alignment,offset,limit,address,range_begin,range_end;
    uint32_t attr2,ctag;int32_t numa;uint32_t pad2;
};
struct nvg_heap32 {
    uint32_t root,parent,function,vaspace;
    int16_t ivc;uint16_t pad;uint32_t status;
    uint64_t total,free;
    union {struct nvg_heap_alloc alloc;struct {uint32_t owner,memory,flags;} release;unsigned char raw[144];} data;
};
#define NVG_EXPORT_OBJECT_FD 0x3d05u
struct nvg_export_fd {uint32_t type,device,parent,object;int32_t fd;uint32_t flags;};
_Static_assert(sizeof(struct nvg_export_fd)==24&&offsetof(struct nvg_export_fd,fd)==16,"RM export fd ABI");
#define NVG_GPU_UUID_FROM_ID 0x275u
struct nvg_gpu_uuid {uint32_t gpu_id,flags;unsigned char uuid[256];uint32_t length;};
_Static_assert(sizeof(struct nvg_gpu_uuid)==268,"GPU UUID ABI");
#define NVG_RM_DISPLAY_COMMON 0x73u
#define NVG_GPU_INFO_V2 0x20800102u
#define NVG_GPU_INFO_V2_MAX 73u
struct nvg_gpu_info_v2 {uint32_t count;struct {uint32_t index,data;} entries[NVG_GPU_INFO_V2_MAX];};
_Static_assert(sizeof(struct nvg_gpu_info_v2)==588,"GPU_GET_INFO_V2 ABI");
#define NVG_RM_LEGACY_VIRTUAL 0x70u
struct nvg_legacy_virtual {uint64_t offset,limit;uint32_t vaspace,pad;};
_Static_assert(sizeof(struct nvg_legacy_virtual)==24,"NV01_MEMORY_VIRTUAL ABI");
struct nvg_dup55 {uint32_t client,parent,object,source_client,source_object,flags,status;};
_Static_assert(sizeof(struct nvg_heap32)==184&&offsetof(struct nvg_heap32,data)==40,"NVOS32");
_Static_assert(sizeof(struct nvg_heap_alloc)==120&&offsetof(struct nvg_heap_alloc,size)==48&&offsetof(struct nvg_heap_alloc,attr2)==104,"NVOS32 AllocSize");
_Static_assert(sizeof(struct nvg_dup55)==28,"NVOS55");
typedef int (*nvg_dup_fn)(void *,uintptr_t,struct nvg_dup55 *);
typedef int (*nvg_heap_fn)(void *,uintptr_t,struct nvg_heap32 *);
typedef int (*nvg_root_alloc_fn)(void *,uintptr_t,struct nvg_rm_alloc *);
typedef int (*nvg_root_free_fn)(void *,uintptr_t,struct nvg_rm_free *);
#endif
