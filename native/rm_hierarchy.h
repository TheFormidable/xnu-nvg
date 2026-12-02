#ifndef NVG_RM_HIERARCHY_H
#define NVG_RM_HIERARCHY_H
#include <stdint.h>
#include <stddef.h>
#define NVG_ESC_RM_CONTROL 0x2au
#define NVG_IOCTL_RM_CONTROL UINT64_C(0xc020462a)
#define NVG_GPU_ID_INFO 0x205u
#define NVG_RM_DEVICE 0x80u
#define NVG_RM_SUBDEVICE 0x2080u
struct nvg_rm_control {uint32_t client,object,cmd,flags;uint64_t params;uint32_t size,status;};
struct nvg_gpu_info {uint32_t gpu_id,flags,device,subdevice,sli,board,instance;int32_t numa;};
struct nvg_device_params {uint32_t device,share,target_client,target_device,flags,pad;uint64_t va_size,va_start,va_limit;uint32_t va_mode,pad2;};
struct nvg_subdevice_params {uint32_t subdevice;};
_Static_assert(sizeof(struct nvg_rm_control)==32&&offsetof(struct nvg_rm_control,params)==16,"NVOS54");
_Static_assert(sizeof(struct nvg_gpu_info)==32,"GPU_GET_ID_INFO_V2");
_Static_assert(sizeof(struct nvg_device_params)==56&&offsetof(struct nvg_device_params,va_size)==24&&offsetof(struct nvg_device_params,va_mode)==48,"NV0080");
_Static_assert(sizeof(struct nvg_subdevice_params)==4,"NV2080");
typedef int (*nvg_gpu_info_fn)(void *,uintptr_t,struct nvg_rm_control *);
/* NVIDIA 620.70.06 read-only subdevice control ABI. */
#define NVG_ARCH_INFO 0x20801701u
#define NVG_GPU_NAME 0x20800110u
#define NVG_FB_INFO_V2 0x20801303u
#define NVG_FB_MAX 128u
struct nvg_arch_info {uint32_t architecture,implementation,revision;uint8_t subrevision,pad[3];};
struct nvg_gpu_name {uint32_t flags;char name[64];};
struct nvg_fb_entry {uint32_t index,data;};
struct nvg_fb_info {uint32_t count;struct nvg_fb_entry entries[NVG_FB_MAX];};
_Static_assert(sizeof(struct nvg_arch_info)==16,"arch info ABI");
_Static_assert(sizeof(struct nvg_gpu_name)==68,"GPU name ABI");
_Static_assert(sizeof(struct nvg_fb_info)==1028&&offsetof(struct nvg_fb_info,entries)==4,"FB INFO V2 ABI");
#endif
