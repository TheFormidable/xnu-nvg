#ifndef NVG_VFD_H
#define NVG_VFD_H
#include <stdint.h>
#include "rm_version.h"
#include "rm_card.h"
#include "rm_register.h"
#include "rm_root.h"
#include "rm_hierarchy.h"
/* Internal tokens, not Linux int file descriptors. Backend callbacks return
 * positive Linux errno on failure; caller owns backend context for registry lifetime. */
typedef uint64_t nvg_vfd;
struct nvg_vfd_ops {
    int (*open_control)(void *,uintptr_t *);
    int (*caps)(void *,uintptr_t,uint64_t *);
    void (*close)(void *,uintptr_t);
};
int nvg_vfd_init(const struct nvg_vfd_ops *,void *);
int nvg_vfd_open(const char *,int,nvg_vfd *);
int nvg_vfd_dup(nvg_vfd,nvg_vfd *);
int nvg_vfd_caps(nvg_vfd,uint64_t *);
int nvg_vfd_close(nvg_vfd);
int nvg_vfd_shutdown(void);
/* Stage 144 read-only live registry census (no side effects). */
struct nvg_vfd_census {uint32_t handles,objects,uncertain,roots,devices,subdevices,vaspaces,fixed,subres,heaps,sparse_binds,tsgs,contexts,channels,engines,semaphores,notifiers,released_notifiers,events,mappers;};
int nvg_vfd_census(struct nvg_vfd_census *);

int nvg_vfd_fork_allowed(void);
/* Optional, typed, read-only backend callback; never generic escape. */
int nvg_vfd_init_version(const struct nvg_vfd_ops *,void *,nvg_version_query_fn);
int nvg_vfd_version(nvg_vfd,struct nvg_rm_version *);
int nvg_vfd_init_queries(const struct nvg_vfd_ops *,void *,nvg_version_query_fn,nvg_card_query_fn);
int nvg_vfd_card(nvg_vfd,struct nvg_rm_card *);
typedef int (*nvg_device_open_fn)(void *,uintptr_t *);
typedef int (*nvg_index_fn)(void *,uintptr_t,uint32_t *);
int nvg_vfd_init_devices(const struct nvg_vfd_ops *,void *,nvg_version_query_fn,nvg_card_query_fn,nvg_device_open_fn,nvg_index_fn);
int nvg_vfd_index(nvg_vfd,uint32_t *);
int nvg_vfd_init_registration(const struct nvg_vfd_ops *,void *,nvg_version_query_fn,nvg_card_query_fn,nvg_device_open_fn,nvg_index_fn,nvg_register_fn);
int nvg_vfd_register(nvg_vfd,nvg_vfd);
int nvg_vfd_attach_gpus_fd(nvg_vfd,const struct nvg_attach_fd *);
int nvg_vfd_export_fd(nvg_vfd,nvg_vfd,struct nvg_rm_control *,const struct nvg_export_fd *);
int nvg_vfd_import_fd(nvg_vfd,nvg_vfd,struct nvg_rm_control *,const struct nvg_import_fd *);
int nvg_vfd_export_info(nvg_vfd,nvg_vfd,struct nvg_rm_control *);
int nvg_vfd_import_objects(nvg_vfd,nvg_vfd,struct nvg_rm_control *);
int nvg_vfd_enable_surface_share(nvg_surf_share_fn);
int nvg_vfd_surface_token(nvg_vfd,uint32_t surface,uint32_t plane,uint64_t size);
int nvg_vfd_surface_dirty(uint32_t surface,uint32_t plane,uint32_t block,uint32_t *status);
int nvg_vfd_surface_refresh(uint32_t surface,uint32_t plane,uint64_t size,uint32_t *status,uint32_t *block);
int nvg_vfd_numa_info(nvg_vfd,struct nvg_numa_info *);
int nvg_vfd_init_roots(const struct nvg_vfd_ops *,void *,nvg_version_query_fn,nvg_card_query_fn,nvg_device_open_fn,nvg_index_fn,nvg_register_fn,nvg_root_alloc_fn,nvg_root_free_fn);
int nvg_vfd_root_alloc(nvg_vfd,struct nvg_rm_alloc *);
int nvg_vfd_context_dma39(nvg_vfd,struct nvg_context_dma39 *);
int nvg_vfd_root_free(nvg_vfd,struct nvg_rm_free *);
int nvg_vfd_enable_root_discovery(nvg_gpu_info_fn);
int nvg_vfd_enable_heap(nvg_heap_fn);
int nvg_vfd_enable_va_dup(nvg_dup_fn);
int nvg_vfd_va_dup(nvg_vfd,struct nvg_dup55 *);
int nvg_vfd_enable_rm_share(nvg_share_fn);
int nvg_vfd_rm_share(nvg_vfd,struct nvg_share57 *);
/* nvidia-uvm's RM handles (vfd.c): the client must be a live root of this process with a device and subdevice; an
 * object is translated only through tracked ownership. 0, or EINVAL. */
#define NVG_UVM_OBJ_VASPACE 1
#define NVG_UVM_OBJ_CHANNEL 2
#define NVG_UVM_OBJ_MEMORY  3
int nvg_vfd_uvm_client(uint32_t client);
int nvg_vfd_uvm_sole_client(uint32_t *client);
int nvg_vfd_uvm_object(uint32_t client,int kind,uint32_t guest,uint32_t *native);
/* UVM_REGISTER_GPU_VASPACE succeeded for the client's UVM-owned VA space on the connection with this serial
 * (uvm_fd.c); UVM_UNREGISTER_GPU_VASPACE ends every registration of that connection. */
void nvg_vfd_uvm_va_registered(uint32_t client,uint32_t guest,uint64_t serial);
void nvg_vfd_uvm_va_unregistered(uint64_t serial);
int nvg_vfd_heap(nvg_vfd,struct nvg_heap32 *);
int nvg_vfd_alloc_register_memory(nvg_vfd,struct nvg_linux_alloc_mem *);
int nvg_vfd_enable_legacy_local(nvg_legacy_local_fn);
/* default_va: the client works in its device's default VA (NVENC). */
typedef int (*nvg_system_memory_fn)(void *,uintptr_t,struct nvg_linux_alloc_mem *,int default_va);
int nvg_vfd_enable_system_memory(nvg_system_memory_fn);
int nvg_vfd_generic_alloc(nvg_vfd,struct nvg_rm_alloc *);
int nvg_vfd_alloc_system_memory(nvg_vfd,nvg_vfd,struct nvg_linux_alloc_mem *);
int nvg_vfd_enable_os_descriptor(nvg_legacy_local_fn);
int nvg_vfd_alloc_os_descriptor(nvg_vfd,struct nvg_linux_alloc_mem *);
int nvg_vfd_enable_persistent_map(nvg_pmap_start_fn,nvg_pmap_update_fn,nvg_pmap_end_fn);
int nvg_vfd_map_prepare(nvg_vfd,nvg_vfd,struct nvg_linux_map_mem *);
int nvg_vfd_map_claim(nvg_vfd,size_t,int,int,int64_t,uint64_t *);
int nvg_vfd_map_claim_fixed(nvg_vfd,size_t,int,uint64_t,int64_t);
/* what nvidia-uvm reported NV_OK for, per UVM connection serial (vfd.c uvm_heap_at) */
void nvg_vfd_uvm_range_created(uint64_t serial,uint64_t base,uint64_t length);
void nvg_vfd_uvm_mapped(uint64_t serial,uint32_t client,uint32_t memory,uint64_t base,uint64_t length,uint64_t offset);
void nvg_vfd_uvm_freed(uint64_t serial,uint64_t base);
void nvg_vfd_uvm_unmapped(uint64_t serial,uint64_t base,uint64_t length);
/* the root's physical heap that nvidia-uvm shows at [va, va+bytes) in its registered VA space, and va's offset in it */
int nvg_vfd_uvm_heap_at(uint32_t client,uint64_t va,uint64_t bytes,uint32_t *memory,uint64_t *offset);
int nvg_vfd_map_update(nvg_vfd,struct nvg_linux_update_map *);
int nvg_vfd_map_unmap(nvg_vfd,struct nvg_linux_unmap_mem *);
int nvg_vfd_map_munmap(uint64_t,size_t);
/* B5: the app's old CPU address shows the new device's mapping (vfd.c nvg_vfd_cpu_rebind) */
int nvg_vfd_cpu_rebind(uint64_t old,uint64_t now,uint64_t bytes);
int nvg_vfd_cpu_unbind(uint64_t old,uint64_t bytes);
int nvg_vfd_cpu_hold(uint64_t old,uint64_t bytes,int alias);
int nvg_vfd_worker_free_root(nvg_vfd);
int nvg_vfd_init_hierarchy(const struct nvg_vfd_ops *,void *,nvg_version_query_fn,nvg_card_query_fn,nvg_device_open_fn,nvg_index_fn,nvg_register_fn,nvg_root_alloc_fn,nvg_root_free_fn,nvg_gpu_info_fn);
int nvg_vfd_gpu_info(nvg_vfd,struct nvg_rm_control *);
#include "rm_map.h"
int nvg_vfd_init_mapping(const struct nvg_vfd_ops *,void *,nvg_version_query_fn,nvg_card_query_fn,nvg_device_open_fn,nvg_index_fn,nvg_register_fn,nvg_root_alloc_fn,nvg_root_free_fn,nvg_gpu_info_fn,nvg_roundtrip_fn);
int nvg_vfd_roundtrip(nvg_vfd,uint32_t,struct nvg_map_result *);
int nvg_vfd_enable_zero_probe(nvg_roundtrip_fn);
int nvg_vfd_zero_memory(nvg_vfd,uint32_t,struct nvg_map_result *);
int nvg_vfd_enable_notifier_probe(nvg_notifier_fn);
int nvg_vfd_notifier_read(nvg_vfd,struct nvg_notifier_result *);
int nvg_vfd_enable_userd_probe(nvg_userd_fn);
int nvg_vfd_userd_read(nvg_vfd,uint32_t *);
int nvg_vfd_enable_usermode_probe(nvg_usermode_fn);
int nvg_vfd_usermode_probe(nvg_vfd,struct nvg_map_result *);
int nvg_vfd_enable_packet_probe(nvg_packet_fn);
int nvg_vfd_packet_probe(nvg_vfd,struct nvg_map_result *);
int nvg_vfd_enable_submit_probe(nvg_submit_fn);
int nvg_vfd_submit_probe(nvg_vfd,unsigned,struct nvg_submit_result *);
#include "rm_dma.h"
#include "rm_event.h"
/* Linux OS events on a device file, backed by the reference driver's per-connection event
 * count. Only dataless readiness (POLLIN|POLLPRI) is modelled. */
int nvg_vfd_enable_os_events(nvg_os_event_fn,nvg_event_wait_fn);
int nvg_vfd_os_event(nvg_vfd,int,int,struct nvg_os_event *);
int nvg_vfd_alloc_event(nvg_vfd,nvg_vfd,struct nvg_rm_alloc *,uint64_t);
int nvg_vfd_event_poll(const nvg_vfd *,const int16_t *,int16_t *,unsigned,int,int *);
int nvg_vfd_init_dma(const struct nvg_vfd_ops *,void *,nvg_version_query_fn,nvg_card_query_fn,nvg_device_open_fn,nvg_index_fn,nvg_register_fn,nvg_root_alloc_fn,nvg_root_free_fn,nvg_gpu_info_fn,nvg_roundtrip_fn,nvg_dma_map_fn,nvg_dma_unmap_fn);
int nvg_vfd_enable_worker_dma(nvg_dma_map_fn,nvg_dma_unmap_fn);
int nvg_vfd_dma_map(nvg_vfd,struct nvg_dma_map *);
int nvg_vfd_dma_unmap(nvg_vfd,struct nvg_dma_unmap *);
#endif
