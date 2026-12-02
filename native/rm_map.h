#ifndef NVG_RM_MAP_H
#define NVG_RM_MAP_H
#include <stdint.h>
#include <stddef.h>
#define NVG_ESC_MAP 0x4eu
#define NVG_ESC_UNMAP 0x4fu
struct nvg_map_request {uint32_t root,device,memory,pad;uint64_t offset,length,linear;uint32_t status,flags;int32_t fd;uint32_t pad2;};
struct nvg_unmap_request {uint32_t root,device,memory,pad;uint64_t linear;uint32_t status,flags;};
struct nvg_map_result {uint32_t phase,status;uint64_t bytes,verified;};
_Static_assert(sizeof(struct nvg_map_request)==56&&offsetof(struct nvg_map_request,fd)==48,"NVOS33 with fd");
_Static_assert(sizeof(struct nvg_unmap_request)==32&&offsetof(struct nvg_unmap_request,linear)==16,"NVOS34");
_Static_assert(sizeof(struct nvg_map_result)==24,"probe result");
/* 620.70.06 nvgputypes.h: slot 1 contains a 16-byte NvNotification. */
struct nvg_notification {uint32_t timestamp[2],info32;uint16_t info16,status;};
_Static_assert(sizeof(struct nvg_notification)==16&&offsetof(struct nvg_notification,info32)==8,"NvNotification ABI");
struct nvg_notifier_result {uint32_t token_match,timestamp_nonzero,info16,status;};
/* Blackwell B clca6f.h: GPPut is the only documented USERD field. */
#define NVG_USERD_GPPUT_OFFSET 0x8cu
#define NVG_TOKEN_NOTIFY_STATUS 0xffffu
/* Single fixed release experiment; flags are observations, never guest inputs. */
struct nvg_submit_result {uint32_t phase,published,doorbell,completed,value,put,token_match,timed_out,expected,waves,failure,reserved;uint64_t elapsed_ns,min_wave_ns,max_wave_ns,submit_ns,verify_ns;};
_Static_assert(sizeof(struct nvg_submit_result)==88,"submit result ABI");
typedef int (*nvg_submit_fn)(void*,uintptr_t,uint32_t,uint32_t,uint32_t,uint32_t,uint32_t,uint32_t,uint64_t,uint64_t,uint64_t,uint32_t,unsigned,uint32_t,uint32_t,uint64_t,struct nvg_submit_result*);
typedef int (*nvg_packet_fn)(void*,uintptr_t,uint32_t,uint32_t,uint32_t,uint64_t,uint64_t,struct nvg_map_result*);
typedef int (*nvg_usermode_fn)(void*,uintptr_t,uint32_t,uint32_t,uint32_t,struct nvg_map_result*);
typedef int (*nvg_userd_fn)(void*,uintptr_t,uint32_t,uint32_t,uint32_t,uint64_t,uint32_t*);
typedef int (*nvg_notifier_fn)(void*,uintptr_t,uint32_t,uint32_t,uint32_t,uint64_t,struct nvg_notification*);
typedef int (*nvg_roundtrip_fn)(void*,uintptr_t,uint32_t,uint32_t,uint32_t,int,uint64_t,struct nvg_map_result*);
#endif
