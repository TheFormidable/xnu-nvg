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
#endif
