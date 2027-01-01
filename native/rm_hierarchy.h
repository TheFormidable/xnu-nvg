#ifndef NVG_RM_HIERARCHY_H
#define NVG_RM_HIERARCHY_H
#include <stdint.h>
#include <stddef.h>
#define NVG_ESC_RM_CONTROL 0x2au
#define NVG_IOCTL_RM_CONTROL UINT64_C(0xc020462a)
#define NVG_GPU_ID_INFO 0x205u
#define NVG_GPU_ID_INFO_LEGACY 0x202u
#define NVG_GPU_INIT_STATUS 0x203u
#define NVG_GPU_DEVICE_IDS 0x204u
struct nvg_gpu_info_legacy {
    uint32_t gpu_id,flags,device,subdevice;
    uint64_t name;
    uint32_t sli,board,instance;int32_t numa;
};
struct nvg_gpu_init_status {uint32_t gpu_id,status;};
struct nvg_gpu_device_ids {uint32_t mask;};
_Static_assert(sizeof(struct nvg_gpu_info_legacy)==40&&offsetof(struct nvg_gpu_info_legacy,name)==16&&offsetof(struct nvg_gpu_info_legacy,sli)==24,"GPU_GET_ID_INFO");
_Static_assert(sizeof(struct nvg_gpu_init_status)==8,"GPU_GET_INIT_STATUS");
_Static_assert(sizeof(struct nvg_gpu_device_ids)==4,"GPU_GET_DEVICE_IDS");
#define NVG_GPU_PROBED_IDS 0x214u
#define NVG_GPU_ATTACHED_IDS 0x201u
#define NVG_GPU_PCI_INFO 0x21bu
#define NVG_GPU_ATTACH_IDS 0x215u
#define NVG_GPU_DETACH_IDS 0x216u
#define NVG_GPU_ALL_IDS 0xffffu
#define NVG_GPU_ACTIVE_IDS 0x288u
#define NVG_GPU_ACTIVE_MAX 256u
struct nvg_gpu_active_device {uint32_t gpu_id,gpu_instance,compute_instance;};
struct nvg_gpu_active_ids {uint32_t count;struct nvg_gpu_active_device devices[NVG_GPU_ACTIVE_MAX];};
_Static_assert(sizeof(struct nvg_gpu_active_ids)==3076&&offsetof(struct nvg_gpu_active_ids,devices)==4,"GET_ACTIVE_DEVICE_IDS");
struct nvg_gpu_attach_ids {uint32_t ids[32],failed_id;};
_Static_assert(sizeof(struct nvg_gpu_attach_ids)==132,"ATTACH_IDS");
#define NVG_GPU_IDS_MAX 32u
#define NVG_GPU_INVALID_ID UINT32_MAX
struct nvg_gpu_probed_ids {uint32_t ids[32],excluded[32],flags[32];};
struct nvg_gpu_attached_ids {uint32_t ids[32];};
struct nvg_gpu_pci_info {uint32_t gpu_id,domain;uint16_t bus,slot;};
_Static_assert(sizeof(struct nvg_gpu_probed_ids)==384&&offsetof(struct nvg_gpu_probed_ids,flags)==256,"GET_PROBED_IDS");
_Static_assert(sizeof(struct nvg_gpu_attached_ids)==128,"GET_ATTACHED_IDS");
_Static_assert(sizeof(struct nvg_gpu_pci_info)==12,"GET_PCI_INFO");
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
/* NVIDIA 620.70.06 nvos.h; experimental bounded allocations. */
#define NVG_RM_VASPACE 0x90f1u
#define NVG_VA_INDEX_DEVICE 3u   /* NV_VASPACE_ALLOCATION_INDEX_GPU_DEVICE */
#define NVG_DEFAULT_RESERVE_TYPE 6u          /* NVOS32_TYPE_DMA */
#define NVG_DEFAULT_RESERVE_FLAGS 0x84100u   /* VIRTUAL | MAP_NOT_REQUIRED | ALIGNMENT_FORCE */
#define NVG_RM_SYSTEM_MEMORY 0x3eu
#define NVG_RM_LOCAL_MEMORY 0x40u
#define NVG_VA_RETRY_SYS 2u
#define NVG_VA_BASE UINT64_C(0x200000000)
/* NV_VASPACE_ALLOCATION_FLAGS_IS_EXTERNALLY_OWNED (BIT(3)) | ENABLE_PAGE_FAULTING (BIT(6)): the VA space nvidia-uvm owns */
#define NVG_VA_UVM_OWNED 0x48u
#define NVG_VA_UVM_BASE UINT64_C(0x1000)
#define NVG_VA_CUDA_FLAGS 0u
#define NVG_VA_CUDA_BASE UINT64_C(0x5000000)
/* nvos.h NV_MEMORY_ALLOCATION_PARAMS, NV50_MEMORY_VIRTUAL's required allocation parameters (128 bytes). */
struct nvg_mem_alloc_params {uint32_t owner,type,flags,width,height;int32_t pitch;uint32_t attr,attr2,format,compr,zcull,pad;
    uint64_t range_lo,range_hi,size,alignment,offset,limit,address;uint32_t ctag,vaspace,internal,tag;int32_t numa;uint32_t pad2;};
_Static_assert(sizeof(struct nvg_mem_alloc_params)==128,"NV_MEMORY_ALLOCATION_PARAMS is 128 bytes");
/* libcuda's reservation of [0x5000000, 4 GiB) in its second VA space: VIRTUAL | LAZY | FIXED_ADDRESS_ALLOCATE |
 * MAP_NOT_REQUIRED | MEMORY_HANDLE_PROVIDED | FORCE_MEM_GROWS_DOWN | IGNORE_BANK_PLACEMENT, nothing else. */
#define NVG_CUDA_RESERVE_FLAGS 0x8c415u
#define NVG_CUDA_RESERVE_END UINT64_C(0x100000000)
#define NVG_MEM_MAX UINT64_C(1048576)
#define NVG_MEM_SYSTEM_ATTR UINT32_C(0x22800000)
#define NVG_MEM_LOCAL_ATTR UINT32_C(0x18800000)
#define NVG_MEM_PERSISTENT UINT32_C(0x10000)
struct nvg_va_params {
    uint32_t index,flags;uint64_t size,start_internal,limit_internal;
    uint32_t big_page,pad;uint64_t base;uint32_t pasid,pad2;
};
struct nvg_memory_params {
    uint32_t owner,type,flags,width,height;int32_t pitch;
    uint32_t attr,attr2,format,compr,zCull,pad;
    uint64_t range_lo,range_hi,size,alignment,offset,limit,address;
    uint32_t ctag,vaspace,internal_flags,tag;int32_t numa;uint32_t pad2;
};
_Static_assert(sizeof(struct nvg_va_params)==56&&offsetof(struct nvg_va_params,base)==40,"VASPACE ABI");
_Static_assert(sizeof(struct nvg_memory_params)==128&&offsetof(struct nvg_memory_params,size)==64&&offsetof(struct nvg_memory_params,address)==96&&offsetof(struct nvg_memory_params,numa)==120,"memory ABI");
/* 620.70.06: inline engine/class lists and channel group/context allocations. */
#define NVG_ENGINE_LIST 0x20800170u
#define NVG_CLASS_LIST 0x800292u
#define NVG_ENGINE_MAX 84u
#define NVG_CLASS_MAX 200u
#define NVG_ENGINE_GRAPHICS 1u
#define NVG_RM_TSG 0xa06cu
#define NVG_RM_CTXSHARE 0x9067u
struct nvg_engine_list {uint32_t count,ids[NVG_ENGINE_MAX];};
struct nvg_class_list {uint32_t count,ids[NVG_CLASS_MAX];};
struct nvg_tsg_params {uint32_t error,ecc,vaspace,engine;uint8_t vgpu,pad[3];uint32_t reserved,reserved2,internal_flags;};
struct nvg_ctxshare_params {uint32_t vaspace,flags,subctx,reserved;};
_Static_assert(sizeof(struct nvg_engine_list)==340,"engine list ABI");
_Static_assert(sizeof(struct nvg_class_list)==804,"class list ABI");
_Static_assert(sizeof(struct nvg_tsg_params)==32&&offsetof(struct nvg_tsg_params,reserved)==20,"channel group ABI");
_Static_assert(sizeof(struct nvg_ctxshare_params)==16,"context share ABI");
/* NVIDIA 620.70.06 alloc/alloc_channel.h, NV_MAX_SUBDEVICES=8.
 * Allocation only: a deliberately unscheduled graphics channel. */
#define NVG_RM_GPFIFO 0xca6fu
/* BLACKWELL_CHANNEL_GPFIFO_A: GB20x lists it with _B (g_gpu_class_list.c) and takes the same NV_CHANNEL_ALLOC_PARAMS;
 * libcuda asks for it (k1cuctx13), the ICD for _B */
#define NVG_RM_GPFIFO_A 0xc96fu
#define NVG_RM_COPY 0xcab5u
#define NVG_RM_OFA 0xcffau   /* NVCFFA_VIDEO_OFA (clcffa.h): the optical flow engine object */
#define NVG_RM_2D 0x902du
#define NVG_RM_3D 0xce97u
#define NVG_RM_COMPUTE 0xcec0u
/* the video decoder engine object the ICD's decode queue allocates on its NVDEC channel (RTX 5050, 620.70.06), with
 * NV_BSP_ALLOCATION_PARAMETERS {size, prohibitMultipleInstances, engineInstance} */
#define NVG_RM_NVDEC 0xcfb0u
/* the video encoder engine object of the ICD's encode queue (NVENC channel), NV_MSENC_ALLOCATION_PARAMETERS: same 12-byte form */
#define NVG_RM_NVENC 0xcfb7u
/* The constants above are the RTX 50's. Every generation NVIDIA's driver serves (Turing onwards) has its own number for the
 * same engine: 0xc000 | generation << 8 | engine. The ICD and libcuda ask for the ones the RM lists for the card in this
 * Mac, and the RM refuses the others, so the adapters go by the engine, not by one generation's numbers. */
#define NVG_CLASS_IS(c,engine) (((uint32_t)(c)&0xf000u)==0xc000u&&((uint32_t)(c)&0xffu)==(engine))
#define NVG_IS_GPFIFO(c) NVG_CLASS_IS(c,0x6fu)
#define NVG_IS_COPY(c) NVG_CLASS_IS(c,0xb5u)
#define NVG_IS_3D(c) NVG_CLASS_IS(c,0x97u)
#define NVG_IS_COMPUTE(c) NVG_CLASS_IS(c,0xc0u)
#define NVG_IS_OFA(c) NVG_CLASS_IS(c,0xfau)
#define NVG_IS_NVDEC(c) NVG_CLASS_IS(c,0xb0u)
#define NVG_IS_NVENC(c) (NVG_CLASS_IS(c,0xb7u)||(c)==0xb4b7u)   /* 0xb4b7: TU117 (GTX 1650) keeps Volta's encoder */
/* the doorbell: 0xc361, 0xc461, 0xc561 (RTX 20 to 40; no parameters), 0xc661 and 0xc761 (optional NV_HOPPER_USERMODE_A_PARAMS).
 * The RM lists several for one card and the ICD picks: 0xc361 on an RTX 4060, 0xc661 on an RTX 5050 (resource_list.h). */
#define NVG_IS_USERMODE(c) NVG_CLASS_IS(c,0x61u)
#define NVG_USERMODE_HAS_PARAMS(c) (NVG_IS_USERMODE(c)&&(uint32_t)(c)>=0xc661u)
#define NVG_IS_I2M(c) ((c)==0xa140u||(c)==0xcd40u)   /* inline to memory: Turing to Ada, and Blackwell */
#define NVG_RM_VIDEO_CLASS(c) (NVG_IS_NVDEC(c)||NVG_IS_NVENC(c))
#define NVG_BSP_PARAMS_BYTES 12u
#define NVG_RM_USERMODE 0xc461u /* TURING_USERMODE_A; the reference driver's proven fallback */
#define NVG_USERMODE_BYTES UINT64_C(4096)
/* NV_CONTEXT_DMA_ALLOCATION_PARAMS, NVOS03 MAPPING_KERNEL | HASH_TABLE_DISABLE. */
#define NVG_RM_CONTEXT_DMA 0x2u
#define NVG_NOTIFIER_FLAGS 0x20100000u
#define NVG_NOTIFIER_BYTES UINT64_C(4096)
struct nvg_context_dma {uint32_t subdevice,flags,memory,pad;uint64_t offset,limit;};
_Static_assert(sizeof(struct nvg_context_dma)==32&&offsetof(struct nvg_context_dma,offset)==16,"context DMA ABI");
#define NVG_CHANNEL_DELAY_SCHEDULE 0x40u
struct nvg_channel_mem_desc {uint64_t base,size;uint32_t address_space,cache_attr;};
struct nvg_channel_params {
    uint32_t error,buffer;uint64_t fifo_offset;
    uint32_t fifo_entries,flags,context,vaspace,handle_vaspace,userd[8];
    uint64_t userd_offset[8];
    uint32_t engine,cid,subdevice_id,ecc;
    struct nvg_channel_mem_desc instance_mem,userd_mem,ramfc_mem,method_mem;
    uint32_t phys_group,internal_flags;
    struct nvg_channel_mem_desc error_mem,ecc_mem;
    uint32_t pid,subpid,encrypt_iv[3],decrypt_iv[3],nonce[8],tpc_config;
};
_Static_assert(sizeof(struct nvg_channel_params)==376 &&
    offsetof(struct nvg_channel_params,userd)==36 &&
    offsetof(struct nvg_channel_params,userd_offset)==72 &&
    offsetof(struct nvg_channel_params,engine)==136 &&
    offsetof(struct nvg_channel_params,instance_mem)==152 &&
    offsetof(struct nvg_channel_params,tpc_config)==368,"620.70.06 channel ABI");
/* 620.70.06 ctrla06fgpfifo.h / ctrlc36f.h. Empty scheduling only; no submit. */
#define NVG_CHANNEL_SCHEDULE 0xa06f0103u
struct nvg_channel_schedule {uint8_t enable,skip_submit,skip_enable;};
_Static_assert(sizeof(struct nvg_channel_schedule)==3,"schedule ABI");
#define NVG_CHANNEL_BIND 0xa06f0104u
/* NVA06C_CTRL_CMD_GPFIFO_SCHEDULE (ctrla06c.h 620.70.06): the same 3-byte params, on a channel group (KAMPERE_CHANNEL_GPFIFO's
 * TSG); libcuda schedules its whole TSG this way after UVM_REGISTER_CHANNEL of each channel (cuc4, 2026-12-12). */
#define NVG_TSG_SCHEDULE 0xa06c0101u
#define NVG_CHANNEL_CLASS_ENGINE 0x906f0101u
struct nvg_class_engine {uint32_t object,class_engine,class_id,engine_id;};
_Static_assert(sizeof(struct nvg_class_engine)==16,"NV906F class engine ABI");
#define NVG_CHANNEL_TOKEN 0xc36f0108u
#define NVG_CHANNEL_TOKEN_INDEX 0xc36f010au
#define NVG_CHANNEL_DEFAULT_TOKEN_INDEX 1u
struct nvg_channel_control_word {uint32_t value;};
_Static_assert(sizeof(struct nvg_channel_control_word)==4,"channel control ABI");
#endif
