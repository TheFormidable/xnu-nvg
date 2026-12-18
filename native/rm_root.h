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
/* NVOS32_FUNCTION_ALLOC_OS_DESCRIPTOR (27), nvos.h AllocOsDesc: memory the caller already has (here only
 * NVOS32_DESCRIPTOR_TYPE_VIRTUAL_ADDRESS, a page-aligned address of this process) made an RM memory object. */
#define NVG_HEAP32_ALLOC_OS_DESCRIPTOR 27u
struct nvg_heap_osdesc {uint32_t memory,type,flags,attr,attr2,pad;uint64_t descriptor,limit;uint32_t descriptor_type,pad2;};
_Static_assert(sizeof(struct nvg_heap_osdesc)==48&&offsetof(struct nvg_heap_osdesc,descriptor)==24&&offsetof(struct nvg_heap_osdesc,descriptor_type)==40,"NVOS32 AllocOsDesc");
struct nvg_heap32 {
    uint32_t root,parent,function,vaspace;
    int16_t ivc;uint16_t pad;uint32_t status;
    uint64_t total,free;
    union {struct nvg_heap_alloc alloc;struct {uint32_t owner,memory,flags;} release;struct nvg_heap_osdesc osdesc;unsigned char raw[144];} data;
};
#define NVG_EXPORT_OBJECT_FD 0x3d05u
struct nvg_export_fd {uint32_t type,device,parent,object;int32_t fd;uint32_t flags;};
_Static_assert(sizeof(struct nvg_export_fd)==24&&offsetof(struct nvg_export_fd,fd)==16,"RM export fd ABI");
/* NV0000_CTRL_CMD_OS_UNIX_IMPORT_OBJECT_FROM_FD (ctrl0000unix.h 620.70.06): NvS32 fd, then the export object
 * {type, hDevice, hParent, hObject}; hObject is the new name in the calling client. */
#define NVG_IMPORT_OBJECT_FD 0x3d06u
/* NV0000_CTRL_CMD_OS_UNIX_GET_EXPORT_OBJECT_INFO: NvS32 fd first, the rest is RM's answer about the export on that
 * file (device instance, object count, metadata). What a second client (CUDA importing Vulkan memory) asks first. */
#define NVG_EXPORT_OBJECT_INFO 0x3d08u
#define NVG_EXPORT_OBJECT_INFO_MAX 256u
/* NV0000_CTRL_CMD_OS_UNIX_IMPORT_OBJECTS_FROM_FD (ctrl0000unix.h 620.70.06): the import a second client makes
 * (libcuda's cuImportExternalMemory / cuImportExternalSemaphore): up to 128 objects of the export on `fd`, dupped
 * under hParent with the caller's names; RM writes each object's type. */
#define NVG_IMPORT_OBJECTS_FD 0x3d0cu
struct nvg_import_objects_fd {int32_t fd;uint32_t parent;uint32_t objects[128];uint8_t types[128];uint16_t count,index;};
_Static_assert(sizeof(struct nvg_import_objects_fd)==652&&offsetof(struct nvg_import_objects_fd,count)==648,"RM import objects fd ABI");
struct nvg_import_fd {int32_t fd;uint32_t type,device,parent,object;};
_Static_assert(sizeof(struct nvg_import_fd)==20&&offsetof(struct nvg_import_fd,object)==16,"RM import fd ABI");
#define NVG_GPU_UUID_FROM_ID 0x275u
struct nvg_gpu_uuid {uint32_t gpu_id,flags;unsigned char uuid[256];uint32_t length;};
_Static_assert(sizeof(struct nvg_gpu_uuid)==268,"GPU UUID ABI");
#define NVG_RM_HOPPER_USERMODE 0xc661u
#define NVG_RM_RUSD 0xdeu
#define NVG_RM_ZBC 0x9096u
#define NVG_ZBC_TABLE_SIZE 0x90960106u
#define NVG_ZBC_TABLE_ENTRY 0x90960107u
struct nvg_zbc_entry {uint32_t value[10],format,index;uint8_t valid,pad[3];uint32_t type;};
_Static_assert(sizeof(struct nvg_zbc_entry)==56&&offsetof(struct nvg_zbc_entry,type)==52,"ZBC entry ABI");
struct nvg_zbc_table_size {uint32_t start,end,type;};
_Static_assert(sizeof(struct nvg_zbc_table_size)==12,"ZBC range ABI");
#define NVG_ENGINE_LIST_LEGACY 0x20800123u
#define NVG_RM_BINAPI 0x2081u
/* NV_CONFIDENTIAL_COMPUTE (clcb33.h): client-level query object, NV_CONFIDENTIAL_COMPUTE_ALLOC_PARAMS
 * {NvHandle hClient}. libcuda's cuInit allocates one under its root client. */
#define NVG_RM_CONF_COMPUTE 0xcb33u
#define NVG_ENGINE_PARTNERS 0x20800147u
#define NVG_CE_CAPS_V2 0x20802a03u
#define NVG_CE_PCE_MASK 0x20802a02u
#define NVG_VIDMEM_PERSISTENCE 0x20803d07u
struct nvg_engine_partners {uint32_t engine,cls,runqueue,count,ids[32];};
struct nvg_ce_caps_v2 {uint32_t engine;uint8_t caps[2],pad[2];};
struct nvg_ce_pce_mask {uint32_t engine,mask;};
_Static_assert(sizeof(struct nvg_engine_partners)==144&&sizeof(struct nvg_ce_caps_v2)==8&&sizeof(struct nvg_ce_pce_mask)==8,"engine query ABI");
#define NVG_ADDR_SPACE_TYPE 0xd01u
#define NVG_DEVICE_ADVANCED_FLAGS 0x100cu
#define NVG_DEVICE_VAMODE_MULTIPLE 2u   /* NV_DEVICE_ALLOCATION_VAMODE_MULTIPLE_VASPACES */
#define NVG_DEVICE_ADVANCED_VA UINT64_C(0x10000000000)
struct nvg_usermode_params {uint8_t bar1,priv;};
struct nvg_rusd_params {uint64_t mask;};
/* NV2081_ALLOC_PARAMETERS (cl2081.h). resource_list.h gives NV2081_BINAPI RS_OPTIONAL params: RM ignores the caller's
 * paramsSize and copies these 4 bytes whenever the pointer is non-NULL (rmapiGetClassAllocParamSize). */
struct nvg_binapi_params {uint32_t reserved;};
struct nvg_addr_space {uint32_t object,map_flags,type;};
_Static_assert(sizeof(struct nvg_usermode_params)==2&&sizeof(struct nvg_rusd_params)==8&&sizeof(struct nvg_addr_space)==12&&sizeof(struct nvg_binapi_params)==4,"discovery resource ABI");
/* Diagnostic-only Linux wrapper layouts, never forwarded as raw ioctls. */
#define NVG_RM_REGISTER_MEMORY 0x3fu
#define NVG_RM_LEGACY_LOCAL_USER 0x40u
#define NVG_RM_DEBUGGER 0x83deu   /* GT200_DEBUGGER (cl83de.h): NV83DE_ALLOC_PARAMETERS, 12 bytes */
#define NVG_RM_OS_DESCRIPTOR 0x71u   /* NV01_MEMORY_SYSTEM_OS_DESCRIPTOR (cl0071.h) */
#define NVG_ESC_ALLOC_MEMORY_FD 0x27u
#define NVG_IOCTL_ALLOC_MEMORY_FD UINT64_C(0xc0384627)
#define NVG_IOCTL_CONTEXT_DMA39 UINT64_C(0xc0384654)
struct nvg_context_dma39 {uint32_t root,subdevice,object,cls,flags,selector,memory,pad;uint64_t offset,limit;uint32_t status,pad2;};
_Static_assert(sizeof(struct nvg_context_dma39)==56&&offsetof(struct nvg_context_dma39,offset)==32,"NVOS39 ABI");
#define NVG_IOCTL_MAP_MEMORY_FD UINT64_C(0xc038464e)
#define NVG_IOCTL_UPDATE_MAPPING UINT64_C(0xc028465e)
#define NVG_IOCTL_UNMAP_MEMORY UINT64_C(0xc020464f)
struct nvg_linux_alloc_mem {uint32_t root,parent,object,cls,flags,pad;uint64_t memory,limit;uint32_t status,pad2;int32_t fd;uint32_t pad3;};
typedef int (*nvg_legacy_local_fn)(void *,uintptr_t,struct nvg_linux_alloc_mem *);
struct nvg_linux_map_mem {uint32_t root,device,memory,pad;uint64_t offset,length,linear;uint32_t status,flags;int32_t fd;uint32_t pad2;};
struct nvg_linux_update_map {uint32_t root,device,memory,pad;uint64_t old_address,new_address;uint32_t status,pad2;};
struct nvg_linux_unmap_mem {uint32_t root,device,memory,pad;uint64_t linear;uint32_t status,flags;};
_Static_assert(sizeof(struct nvg_linux_alloc_mem)==56&&offsetof(struct nvg_linux_alloc_mem,fd)==48,"NVOS02 fd ABI");
_Static_assert(sizeof(struct nvg_linux_map_mem)==56&&offsetof(struct nvg_linux_map_mem,fd)==48,"NVOS33 fd ABI");
_Static_assert(sizeof(struct nvg_linux_update_map)==40&&sizeof(struct nvg_linux_unmap_mem)==32,"NVOS56/34 ABI");
/* One nonprivileged USERMODE mapping per destination open-file description.
 * The guest sees an opaque page-aligned offset, never a physical address. */
#define NVG_WORKER_MAP_BYTES UINT64_C(65536)
#define NVG_WORKER_RUSD_BYTES UINT64_C(0xc70)
#define NVG_WORKER_RUSD_PAGE UINT64_C(4096)
/* Worker resource limits, not an assertion that all such allocations exist.
 * The registry must separately prove the exact object, length and mapping mode. */
/* Bound of one physical allocation / ordinary VA / CPU mapping: the whole user address space (2^47), so a size
 * that cannot exist is still refused here. Below it RM owns admission, as on Linux: it answers NV_ERR_NO_MEMORY
 * for what does not fit and the vendor library turns that into its own error (CUDA_ERROR_OUT_OF_MEMORY). This was
 * 1 GiB until 18-dic (ox13): cuMemAlloc of 1 GiB with 5.7 GiB free failed with CUDA_ERROR_OPERATING_SYSTEM.
 * Sparse VA has an independent limit below. */
#define NVG_WORKER_HEAP_MAX UINT64_C(0x800000000000)
/* Sparse GPU VA reservations back no memory; they are bounded separately.
 * vkCreateDevice reserves 0x7f5c0000 bytes (just under 2 GiB); allow 4 GiB. */
#define NVG_WORKER_SPARSE_VA_MAX UINT64_C(0x100000000)
static inline int nvg_worker_map_profile(uint64_t length,uint32_t flags){
    return (length==NVG_WORKER_RUSD_BYTES&&flags==1)||
        (length&&length<=NVG_WORKER_HEAP_MAX&&(!(length&4095u)||length==512)&&(flags==0||flags==0x8000u));
}
#define NVG_WORKER_MAP_OFFSET UINT64_C(65536)
/* libcuda maps its USERMODE (doorbell) object with NVOS33 ACCESS=WRITE_ONLY and RESERVE_ON_UNMAP (cuInit, RTX 5050,
 * 2026-12-03). x86 pages cannot be write-only, and the CPU range is already held as an inaccessible reservation from the RM
 * unmap until the guest's munmap (what RESERVE_ON_UNMAP asks). RM is sent the reviewed USERMODE request (flags 0); the
 * guest gets RM's MAPPING output with its own access bits back. */
#define NVG_MAP_USERMODE_CUDA_FLAGS 0x80002u
/* libcuda maps its 2 MiB VIDMEM (cuda_vidmem_profile) READ_WRITE|MAP_FIXED|RESERVE_ON_UNMAP (k1cuctx7): both bits are
 * for the CPU side only (NVIDIA's kernel module never reads them; nvos.h: "Implemented on Unix", by the client's own mmap
 * MAP_FIXED). RM gets the reviewed heap request (flags 0); the guest's MAP_FIXED mmap aliases the mapping at its address,
 * inside a range it holds, and RESERVE_ON_UNMAP keeps that range reserved when the mapping ends. */
#define NVG_MAP_FIXED_CUDA_FLAGS 0xc0000u
/* and its 2 MiB CACHED sysmem (cuda_cached_sysmem_profile) the same way plus MAPPING_DIRECT (bits 16:15 = 1, cuc3
 * 2026-12-12): RM is sent MAPPING_DIRECT alone (0x8000, the documented input the ICD's heaps already use); the MAP_FIXED
 * and RESERVE_ON_UNMAP bits stay on the CPU side as above. Only on a heap that RM placed in system memory (device_ok). */
#define NVG_MAP_FIXED_DIRECT_CUDA_FLAGS 0xc8000u
static inline int nvg_map_cuda_fixed_flags(uint32_t f){return f==NVG_MAP_FIXED_CUDA_FLAGS||f==NVG_MAP_FIXED_DIRECT_CUDA_FLAGS;}
/* and its RUSD page READ_ONLY|RESERVE_ON_UNMAP: RM gets the reviewed RUSD request (flags 1) */
#define NVG_MAP_RUSD_CUDA_FLAGS 0x80001u
struct nvg_persistent_map {
    uint64_t linear,address,bytes;
    uint32_t rm_live,io_live,reply_flags,safe_failure,request_flags;
    uint64_t offset;   /* NVOS33 offset into the memory object (R7) */
};
/* NVIDIA NVOS33_FLAGS_MAPPING is an IN/OUT two-bit field (16:15).
 * Input policy stays flags=0; accept only the documented output modes. */
static inline int nvg_map_reply_flags_valid(uint32_t flags){
    return flags==0||flags==0x8000u||flags==0x10000u;
}
static inline int nvg_map_reply_profile_valid(uint32_t flags,uint32_t requested){
    if(requested==0x8000u)return nvg_map_reply_flags_valid(flags);
    return requested<=1&&(flags&3u)==requested&&nvg_map_reply_flags_valid(flags&~3u);
}
typedef int (*nvg_pmap_start_fn)(void *,uintptr_t,uintptr_t,uint32_t,uint32_t,uint32_t,struct nvg_persistent_map *,uint32_t *);
typedef int (*nvg_pmap_update_fn)(void *,uintptr_t,uint32_t,uint32_t,uint32_t,struct nvg_persistent_map *,uint32_t *);
typedef int (*nvg_pmap_end_fn)(void *,uintptr_t,uintptr_t,uint32_t,uint32_t,uint32_t,struct nvg_persistent_map *,int,uint32_t *);
#define NVG_GSYNC_ATTACHED_IDS 0x301u
#define NVG_SYSTEM_CPU_INFO 0x102u
#define NVG_SYSTEM_FEATURES 0x1f0u          /* NV0000_CTRL_CMD_SYSTEM_GET_FEATURES: u32 featuresMask, output only */
#define NVG_SYSTEM_P2P_CAPS_MATRIX 0x13au   /* NV0000_CTRL_CMD_SYSTEM_GET_P2P_CAPS_MATRIX: 1352 bytes, GPU ids in */
struct nvg_gsync_ids {uint32_t ids[4];};
struct nvg_cpu_info {
    uint32_t type,caps,clock,l1,l2,line,logical,physical;
    uint8_t name[52];
    uint32_t family,model;
    uint8_t stepping,pad[3];
    uint32_t cores;
    uint8_t cc,pad2[3];
    uint32_t soc;
};
_Static_assert(sizeof(struct nvg_gsync_ids)==16,"GSYNC attached IDs ABI");
_Static_assert(sizeof(struct nvg_cpu_info)==108&&offsetof(struct nvg_cpu_info,cores)==96&&offsetof(struct nvg_cpu_info,soc)==104,"CPU info ABI");
/* NV0000_CTRL_CMD_SYSTEM_GET_BUILD_VERSION (deprecated, embedded pointers) and
 * its V2 form with inline strings. RM 620.70.06 serves the former only through
 * its own V1->V2 converter (interface/deprecated/rmapi_deprecated_control.c). */
#define NVG_SYSTEM_BUILD_VERSION 0x101u
#define NVG_SYSTEM_BUILD_VERSION_V2 0x13eu
struct nvg_build_version {uint32_t size_of_strings,pad;uint64_t driver_version,version,title;uint32_t changelist,official_changelist;};
struct nvg_build_version_v2 {char driver_version[256],version[256],branch[256],title[256];uint32_t changelist,official_changelist;};
_Static_assert(sizeof(struct nvg_build_version)==40&&offsetof(struct nvg_build_version,changelist)==32,"build version ABI");
_Static_assert(sizeof(struct nvg_build_version_v2)==1032,"build version V2 ABI");
/* NV0000_CTRL_CMD_CLIENT_SET_INHERITED_SHARE_POLICY (deprecated alias of SHARE_OBJECT on the client).
 * Only same-process policies are admitted: RS_SHARE_TYPE_PID with DUP_OBJECT or DEBUG, plain or COMPOSE.
 * RM ignores the target for PID policies. */
/* NV0000_CTRL_CMD_SYNC_GPU_BOOST_GROUP_INFO: read-only list of synchronized GPU-boost groups (cuInit asks it after the
 * UVM handshake). On this single-GPU worker RM may only report groups made of this GPU; anything else is a fault. */
#define NVG_SYNC_BOOST_GROUP_INFO 0xa04u
/* NV0000_CTRL_CMD_GPU_GET_MEMOP_ENABLE (ctrl0000gpu.h): RM's CUDA MemOp enablement mask, output only. Bit 0
 * (NV0000_CTRL_GPU_FLAGS_MEMOP_ENABLE) is the only defined feature. */
#define NVG_GPU_MEMOP_ENABLE 0x27bu
struct nvg_sync_boost_info {uint32_t count;struct {uint32_t gpus,ids[32],group;uint8_t bridgeless,pad[3];} groups[16];};
_Static_assert(sizeof(struct nvg_sync_boost_info)==2244,"NV0000_SYNC_GPU_BOOST_GROUP_INFO_PARAMS");
#define NVG_CLIENT_INHERITED_SHARE 0xd04u
struct nvg_share_policy {uint32_t target,access_mask;uint16_t type;uint8_t action,pad;};
_Static_assert(sizeof(struct nvg_share_policy)==12,"RS_SHARE_POLICY ABI");
#define NVG_BUS_INFO_V2 0x20801823u
#define NVG_FB_INFO_LEGACY 0x20801301u
#define NVG_ECC_STATUS 0x2080012fu
#define NVG_SUB_GR_INFO 0x20801201u
#define NVG_ZCULL_INFO 0x20801206u
/* NV2080_CTRL_CMD_GR_CTXSW_ZCULL_BIND / NV2080_CTRL_GR_CTXSW_ZCULL_BIND_PARAMS */
#define NVG_GR_ZCULL_BIND 0x20801208u
/* NV0090_CTRL_CMD_SET_LG_SECTOR_PROMOTION on a channel's graphics context:
 * one NV0090_CTRL_SET_LG_SECTOR_PROMOTION_TYPE word (NONE, 64B, 128B). */
#define NVG_GR_LG_SECTOR_PROMOTION 0x90010bu
/* NV2080_CTRL_CMD_GR_SET_CTXSW_PREEMPTION_MODE: flags (CILP bit0, GFXP bit1),
 * hChannel, graphics and compute modes, NV2080_CTRL_GR_ROUTE_INFO. */
#define NVG_GR_PREEMPTION_MODE 0x20801210u
#define NVG_GR_CTX_BUFFER_SIZE 0x20801218u   /* NV2080_CTRL_CMD_GR_GET_CTX_BUFFER_SIZE: {hChannel, pad, NvU64 totalBufferSize} */
struct nvg_gr_preemption_mode {uint32_t flags,channel,gfxp,cilp,route_flags,route_pad;uint64_t route;};
_Static_assert(sizeof(struct nvg_gr_preemption_mode)==32,"NV2080_CTRL_GR_SET_CTXSW_PREEMPTION_MODE_PARAMS");
struct nvg_zcull_bind {uint32_t client,channel;uint64_t va;uint32_t mode,pad;};
_Static_assert(sizeof(struct nvg_zcull_bind)==24,"NV2080_CTRL_GR_CTXSW_ZCULL_BIND_PARAMS");
#define NVG_GLOBAL_SM_ORDER 0x2080121bu
#define NVG_DISPLAY_CAPS 0x730101u
#define NVG_TIMER_TIME 0x20800403u
struct nvg_bus_info_v2 {uint32_t count;struct {uint32_t index,data;} entries[52];};
struct nvg_gr_route {uint32_t flags,pad;uint64_t route;};
struct nvg_sub_gr_info {uint32_t count,pad;uint64_t pointer;struct nvg_gr_route route;};
struct nvg_ecc_status {uint64_t units[225];uint8_t fatal,uncorrectable;uint16_t pad;uint32_t flags;struct nvg_gr_route route;};
struct nvg_sm_order {uint16_t ids[512][10];uint16_t num_sm,num_tpc;uint32_t pad;struct nvg_gr_route route;};
/* NV2080_CTRL_CMD_GR_GET_GPC_MASK (ctrl2080gr.h): enabled GPCs of the GR engine; only the default route (TYPE_NONE). */
#define NVG_GR_GPC_MASK 0x2080122au
struct nvg_gpc_mask {struct nvg_gr_route route;uint32_t mask,pad;};
_Static_assert(sizeof(struct nvg_gpc_mask)==24,"NV2080_CTRL_GR_GET_GPC_MASK_PARAMS");
/* NV2080_CTRL_CMD_GR_GET_TPC_MASK: enabled TPCs of one GPC (gpcId < 32, the width of the GPC mask); default route only */
#define NVG_GR_TPC_MASK 0x2080122bu
struct nvg_tpc_mask {struct nvg_gr_route route;uint32_t gpc,mask;};
_Static_assert(sizeof(struct nvg_tpc_mask)==24,"NV2080_CTRL_GR_GET_TPC_MASK_PARAMS");
/* NV2080_CTRL_CMD_GR_GET_CAPS_V2 (= NV0080_CTRL_GR_GET_CAPS_V2_PARAMS): the 23-byte GR caps table. RM fills it only when
 * bCapsPopulated is false on entry, so the guest's table never reaches RM: zero in, populated out; default route only. */
#define NVG_SUB_GR_CAPS_V2 0x20801227u
struct nvg_gr_caps_v2 {uint8_t caps[23],pad;struct nvg_gr_route route;uint8_t populated,pad2[7];};
_Static_assert(sizeof(struct nvg_gr_caps_v2)==48,"NV0080_CTRL_GR_GET_CAPS_V2_PARAMS");
/* NV2080_CTRL_CMD_CE_GET_LCE_SHIM_INFO (ctrl2080ce.h): the shim and local LCE index of one copy engine. Only a copy
 * engine type (NV2080_ENGINE_TYPE_IS_COPY: COPY0..9 = 0x09..0x12, COPY10..19 = 0x34..0x3d). */
#define NVG_CE_LCE_SHIM_INFO 0x20802a0cu
struct nvg_lce_shim {uint32_t engine,shim,local;};
#define NVG_ENGINE_IS_COPY(e) (((e)>=0x09u&&(e)<=0x12u)||((e)>=0x34u&&(e)<=0x3du))
/* NV2080_CTRL_CMD_GR_GET_SM_ISSUE_RATE_MODIFIER (ctrl2080gr.h): nine output speed selects (0..6 in 620.70.06's header);
 * default route only. */
#define NVG_GR_SM_ISSUE_RATE 0x20801230u
struct nvg_sm_issue_rate {struct nvg_gr_route route;uint8_t rate[9],pad[7];};
_Static_assert(sizeof(struct nvg_sm_issue_rate)==32,"NV2080_CTRL_GR_GET_SM_ISSUE_RATE_MODIFIER_PARAMS");
/* NV2080_CTRL_CMD_GRMGR_GET_GR_FS_INFO (ctrl2080grmgr.h): up to 96 batched floorsweeping queries of 20 bytes (queryType,
 * reserved, per-query status, a 12-byte union). Only the non-MIG queries about this GPU's own GPCs: GPC_COUNT (1),
 * CHIPLET_GPC_MAP (2), TPC_MASK (3), PPC_MASK (4), CHIPLET_SYSPIPE_MASK (6), ROP_MASK (10) and
 * CHIPLET_GRAPHICS_SYSPIPE_MASK (11). Partition, swizzId and profiler queries are not part of it. */
#define NVG_GRMGR_FS_INFO 0x20803801u
#define NVG_GRMGR_FS_MAX 96u
struct nvg_gr_fs_query {uint16_t type;uint8_t reserved[2];uint32_t status;uint32_t data[3];};
struct nvg_gr_fs_info {uint16_t count;uint8_t reserved[6];struct nvg_gr_fs_query q[NVG_GRMGR_FS_MAX];};
_Static_assert(sizeof(struct nvg_gr_fs_query)==20&&sizeof(struct nvg_gr_fs_info)==1928,"NV2080_CTRL_GRMGR_GET_GR_FS_INFO_PARAMS");
_Static_assert(sizeof(struct nvg_bus_info_v2)==420,"bus info ABI");
_Static_assert(sizeof(struct nvg_sub_gr_info)==32,"subdevice GR info ABI");
_Static_assert(sizeof(struct nvg_ecc_status)==1824&&offsetof(struct nvg_ecc_status,flags)==1804,"ECC ABI");
_Static_assert(sizeof(struct nvg_sm_order)==10264&&offsetof(struct nvg_sm_order,route)==10248,"SM order ABI");
/* NV0080_CTRL_CMD_HOST_GET_CAPS_V2: NvU8 capsTbl[3], inline */
#define NVG_HOST_CAPS_V2 0x801402u
/* NV2080_CTRL_CMD_GPU_GET_GID_INFO (ctrl2080gpu.h, 620.70.06): the GPU's UUID, read-only. index is ignored for the GPU
 * UUID; flags select ASCII (0) or binary (2) SHA-1 of the whole GPU (MODE_GPU, no uGPU). */
#define NVG_GPU_GID_INFO 0x2080014au
#define NVG_GID_FLAGS_ASCII 0u
#define NVG_GID_FLAGS_BINARY 2u
struct nvg_gid_info {uint32_t index,flags,length;uint8_t data[256];};
_Static_assert(sizeof(struct nvg_gid_info)==268,"NV2080_CTRL_GPU_GET_GID_INFO_PARAMS");
/* NV2080_CTRL_CMD_BUS_GET_PCIE_SUPPORTED_GPU_ATOMICS (ctrl2080bus.h): which GPU atomics PCIe carries to coherent sysmem
 * (capType 0) or GPU memory (capType 1). P2P (capType 2, with a peer dbdf) is not part of this profile. */
#define NVG_BUS_GPU_ATOMICS 0x2080182au
struct nvg_gpu_atomics {uint32_t cap_type,dbdf;struct {uint8_t supported,pad[3];uint32_t attributes;} op[13];};
_Static_assert(sizeof(struct nvg_gpu_atomics)==112,"NV2080_CTRL_CMD_BUS_GET_PCIE_SUPPORTED_GPU_ATOMICS_PARAMS");
#define NVG_DMA_CAPS 0x80180du
#define NVG_DMA_VA_CAPS 0x801806u
#define NVG_FB_CAPS_LEGACY 0x801301u
/* NV0080_CTRL_CMD_FB_GET_CAPS_V2: the same 3-byte FB caps table inline (libcuda's cuInit calls it directly) */
#define NVG_FB_CAPS_V2 0x801307u
#define NVG_FIFO_CAPS_LEGACY 0x801701u
#define NVG_GR_CAPS_LEGACY 0x801102u
#define NVG_GR_INFO_LEGACY 0x801104u
struct nvg_dma_caps {uint32_t count;uint8_t caps[8];};
struct nvg_va_caps {
    uint32_t va_bits,pde_bits,formats,big_page,compression_page,dual_page,ideal_vram_page;
    struct {uint32_t size,coverage;} big,small[16];
    uint32_t vaspace;
    uint64_t range_lo;
    uint32_t va_id,pad;
    uint64_t page_mask;
};
struct nvg_count_pointer {uint32_t count,pad;uint64_t pointer;};
struct nvg_info_pair {uint32_t index,data;};
_Static_assert(sizeof(struct nvg_dma_caps)==12,"DMA caps ABI");
_Static_assert(sizeof(struct nvg_va_caps)==192&&offsetof(struct nvg_va_caps,vaspace)==164&&offsetof(struct nvg_va_caps,range_lo)==168&&offsetof(struct nvg_va_caps,page_mask)==184,"VA caps ABI");
_Static_assert(sizeof(struct nvg_count_pointer)==16&&offsetof(struct nvg_count_pointer,pointer)==8,"legacy table ABI");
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
/* NV_ESC_RM_SHARE (NVOS57_PARAMETERS, nvos.h 620.70.06): the share policy of one object of the caller's client.
 * libcuda sends it from cuIpcGetMemHandle / cuIpcGetEventHandle, before another process duplicates the object. */
#define NVG_IOCTL_RM_SHARE UINT64_C(0xc0184635)
struct nvg_share57 {uint32_t client,object;struct nvg_share_policy policy;uint32_t status;};
_Static_assert(sizeof(struct nvg_share57)==24,"NVOS57");
typedef int (*nvg_share_fn)(void *,uintptr_t,struct nvg_share57 *);
/* NVRM's surface share escapes (cardsrc kexts/NVRM/nvrm_surfshare_abi.h, version 2), sent on an RM control connection:
 * 0xE2 SURF_VRAM gives the RM client hClient DUP access to the video memory of an IOSurface the calling task holds
 * (out: hSrcClient, hSrcMemory, size, pad = the block); 0xE3 SURF_DIRTY says the caller's completed GPU writes made that
 * video memory the newest copy of the surface (pad: 0, or the block the caller imported). Status 0 or 0x8000000N. */
#define NVG_ESC_SURF_VRAM 0xe2u
#define NVG_ESC_SURF_DIRTY 0xe3u
#define NVG_SURF_SHARE_VERSION 2u
struct nvg_surf_share {uint32_t version,surface,plane,client,source_client,source_memory,status,block;uint64_t size;};
_Static_assert(sizeof(struct nvg_surf_share)==40&&offsetof(struct nvg_surf_share,size)==32,"NVRMSurfShareEsc v2");
typedef int (*nvg_surf_share_fn)(void *,uintptr_t,uint32_t,struct nvg_surf_share *);
typedef int (*nvg_heap_fn)(void *,uintptr_t,struct nvg_heap32 *);
typedef int (*nvg_root_alloc_fn)(void *,uintptr_t,struct nvg_rm_alloc *);
typedef int (*nvg_root_free_fn)(void *,uintptr_t,struct nvg_rm_free *);
#endif
