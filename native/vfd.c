#if defined(__linux__)
#define _GNU_SOURCE 1   /* POSIX 2008 and XSI declarations under -std=c11 (CI host tests) */
#endif
/* Stage 14: internal capability-only virtual descriptor registry.
 * No syscall or ioctl forwarding. Serialize callbacks, no reentrancy. */
#include "vfd.h"
#include "vm_tag.h"
#include "blackwell_packet.h"
#include "uvm_fd.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <time.h>
#include "rm_heap_profile.h"
#include "nvg_note.h"   /* refusals reach the unified log too (WindowServer drops stderr) */
#ifndef __APPLE__
#include <sys/mman.h>
#include <unistd.h>
#endif
#ifdef __APPLE__
#include <mach/mach.h>
#include <mach/mach_vm.h>
#endif
/* A root marked uncertain refuses every later call with EBUSY (16), which the ICD reports as -2 for every allocation that
 * follows: the K1 24H241 pattern of 2026-12-10 (one failure, then all). The first mark of a root says where it came from. */
static void nvg_mark_uncertain(int *u,const char *fn,int line){
    if(!*u)fprintf(stderr,"NVG_ROOT_UNCERTAIN fn=%s line=%d: this descriptor's RM calls are refused from now on\n",fn,line);
    *u=1;
}
#define NVG_UNCERTAIN(o_) nvg_mark_uncertain(&(o_)->root_uncertain,__func__,__LINE__)
/* NVGMetal calls this (by name, dlsym) when the ICD refuses memory with no refusal of the facade's own: the facade's
 * calls that came just before go to the log. */
void nvg_vfd_note_flush(const char *why);
void nvg_vfd_note_flush(const char *why){nvg_note_flush(why);}
#define HANDLE_MAX 65536        /* descriptors (handles) open at once: Linux gives NVIDIA as many as RLIMIT_NOFILE; loops stop at handles_hw */
/* Objects outlive their descriptors: a /dev/nvidia0 description stays alive while the guest's mmap through it does,
 * exactly as Linux keeps a VMA after close(). NVIDIA's driver opens one description per mapping and closes it at once,
 * so live mappings, not open files, set how many objects exist. Only control objects carry RM roots (allocated then). */
#define OBJECT_MAX 131072   /* Linux keeps up to vm.max_map_count (65530) mappings; loops stop at objects_hw (zero pages past it) */
#define DISCOVERY_ROOT_MAX 64  /* RM clients per descriptor: RM sets no number; NVIDIA makes a handful */
#define DISCOVERY_SUBRES_MAX 5
#define DISCOVERY_HEAP_EXTRA_MAX (1u<<18)  /* a root's heap table (calloc: untouched pages cost nothing; loops stop at heaps_hw). 16384 filled up with No Man's Sky (reinicio24: 30079 allocs - 13699 frees, then every RM allocation answered ENOSPC) */
/* Tables that grow (Isaac 17-dic: reject only what the reference rejects; the reference has no table of its own between
 * NVIDIA's code and RM, so RM alone decides). A root's table is allocated on first use with room for its whole cap (zero
 * pages until touched, as the heap and sparse tables already were) and loops stop at its high-water mark: entries keep
 * their address, and the caps are far past anything RM grants one client. */
#define LT_N(r,f) ((r)->f?(r)->f##_hw:0u)
static unsigned lt_slot(void **tab,unsigned *hw,size_t elem,unsigned cap,size_t key_off){
    if(!*tab&&!(*tab=calloc(cap,elem)))return cap;
    unsigned k=0;
    for(;k<*hw;k++){uint32_t v;memcpy(&v,(const char *)*tab+(size_t)k*elem+key_off,4);if(!v)break;}
    if(k>=cap)return cap;
    if(k>=*hw)*hw=k+1;
    return k;
}
#define LT_SLOT(r,f,key,cap) lt_slot((void **)&(r)->f,&(r)->f##_hw,sizeof *(r)->f,(cap),offsetof(__typeof__(*(r)->f),key))
#define DISCOVERY_TSG_MAX 4096
#define DISCOVERY_SPARSE_BIND_MAX 16384   /* a root's sparse binds, allocated on first use (WindowServer passed 256 after Cmd+Tab, 17-dic); loops stop at sparse_hw */
#define SPARSE_N(r) ((r)->sparse_binds?(r)->sparse_hw:0u)
#define DISCOVERY_MAP_N(r) (DISCOVERY_SUBRES_MAX+(r)->heaps_hw)
#define NVG_HEAP_MAP_KIND 0xffffffffu
struct discovery_subres {uint32_t guest,native,cls,bar1;unsigned map_target,claimed,updated,guest_flags,device_ok,via_device;uint64_t fixed,whole;struct nvg_persistent_map map;uint32_t zbc_first[3],zbc_last[3],zbc_known;};
struct discovery_heap_extra {uint32_t handle,owner,bound_memory,va;int virt,sparse,osdesc,gl_image,gl_mapped,gl_sparse;uint64_t imported,gl_va,size,offset,bound_offset,bound_size,bound_phys,osdesc_va,gl_map_offset;struct discovery_subres mapping;};
#define DISCOVERY_CHANNEL_MAX 4096
#define DISCOVERY_ENGINE_MAX 32
#define DISCOVERY_SEM_MAX 4096
#define DISCOVERY_CHANNEL_SEM_MAX 64   /* semaphore surfaces bound to one channel */
#define DISCOVERY_NOTIFIER_MAX 65536
struct discovery_notifier {uint32_t guest,native,memory;uint64_t offset,limit;};
#define NVG_RM_SEMAPHORE 0xdau
/* NV_MEMORY_MAPPER (cl00fe.h): semaphore surface, queue size, notification
 * memory and offset. */
#define NVG_RM_MEMORY_MAPPER 0xfeu
struct nvg_memory_mapper_params {uint32_t semaphore,max_queue,notification,pad;uint64_t notification_offset;};
_Static_assert(sizeof(struct nvg_memory_mapper_params)==24,"NV_MEMORY_MAPPER_ALLOCATION_PARAMS");
#define NVG_MAPPER_QUEUE_MAX 65536u
struct discovery_mapper {uint32_t guest,native,semaphore,notification;};
#define DISCOVERY_MAPPER_MAX 4096  /* NV_MEMORY_MAPPER per RM client: RM sets no number, NVIDIA GL makes six in one context */
/* NV00FE_CTRL_CMD_SUBMIT_OPERATIONS (ctrl00fe.h 620.70.06): a fixed array
 * of 4096 56-byte operations queued on the paging worker of an
 * NV_MEMORY_MAPPER. This is the path of the ICD's vkQueueBindSparse. */
#define NVG_MAPPER_SUBMIT 0xfe0101u
#define NVG_MAPPER_OPS_MAX 4096u
enum {NVG_MAPPER_OP_NOP=0,NVG_MAPPER_OP_MAP=1,NVG_MAPPER_OP_UNMAP=2,NVG_MAPPER_OP_WAIT=3,NVG_MAPPER_OP_SIGNAL=4};
struct nvg_mapper_op_map {uint32_t virt,pad0;uint64_t virt_offset;uint32_t phys,pad1;uint64_t phys_offset,size;uint32_t dma_flags,kind;};
struct nvg_mapper_op_unmap {uint32_t virt,pad0;uint64_t virt_offset,size;uint32_t dma_flags,pad1;uint64_t pad2[2];};
struct nvg_mapper_op_sem {uint32_t index,pad0;uint64_t value;uint64_t pad1[4];};
struct nvg_mapper_op {uint32_t type,pad;union {struct nvg_mapper_op_map map;struct nvg_mapper_op_unmap unmap;struct nvg_mapper_op_sem sem;} data;};
struct nvg_mapper_submit {uint32_t count,pad;struct nvg_mapper_op ops[NVG_MAPPER_OPS_MAX];uint32_t processed,pad2;};
_Static_assert(sizeof(struct nvg_mapper_op_map)==48&&sizeof(struct nvg_mapper_op)==56,"NV00FE_CTRL_OPERATION");
_Static_assert(offsetof(struct nvg_mapper_op,data)==8&&offsetof(struct nvg_mapper_op_map,phys_offset)==24&&offsetof(struct nvg_mapper_op_map,dma_flags)==40,"NV00FE_CTRL_OPERATION_MAP");
_Static_assert(offsetof(struct nvg_mapper_op_unmap,dma_flags)==24&&offsetof(struct nvg_mapper_op_sem,value)==8,"NV00FE_CTRL_OPERATION_UNMAP/SEMAPHORE");
_Static_assert(sizeof(struct nvg_mapper_submit)==229392&&offsetof(struct nvg_mapper_submit,processed)==229384,"NV00FE_CTRL_SUBMIT_OPERATIONS_PARAMS");
#define NVG_SEM_BIND 0xda0002u
#define NVG_SEM_UNBIND 0xda0006u
struct nvg_worker_sem_params {uint32_t memory,max_memory;uint64_t flags;};
struct nvg_worker_sem_bind {uint32_t channel,count,indices[8];};
_Static_assert(sizeof(struct nvg_worker_sem_params)==16&&sizeof(struct nvg_worker_sem_bind)==40,"semaphore surface ABI");
struct discovery_semaphore {uint32_t guest,native,memory,max_memory;};
/* NV01_EVENT_OS_EVENT under the subdevice or an owned channel; file is the
 * pinned event file object + 1. */
struct discovery_event {uint32_t guest,native,parent_guest,parent_native,index;unsigned file;};
#define DISCOVERY_EVENT_MAX 65536   /* RM OS events per client: 32 filled with four video sessions in one process (K1 13-dic, errno 28) */
struct discovery_sem_binding {uint32_t surface;struct nvg_worker_sem_bind bind;};
/* mapped: the object's 4 KiB NVOS46 window in the legacy virtual object. */
struct discovery_engine {uint32_t guest,native,cls,mapped;uint64_t map_offset;};
struct discovery_channel {uint32_t guest,native,cls,parent_guest,parent_native,ctx,ring,ring_phys,userd,engine,error,ecc,zcull_virt;unsigned bound,scheduled,zcull_set;struct discovery_engine engines[DISCOVERY_ENGINE_MAX];struct discovery_sem_binding sem[DISCOVERY_CHANNEL_SEM_MAX];};
/* A TSG holds up to DISCOVERY_CTX_MAX FERMI_CONTEXT_SHARE subcontexts. */
#define DISCOVERY_CTX_MAX 64   /* RM: up to 64 subcontexts (VEIDs) in one TSG */
struct discovery_tsg {uint32_t guest,native,ctx_guest[DISCOVERY_CTX_MAX],ctx_native[DISCOVERY_CTX_MAX],ctx_va[DISCOVERY_CTX_MAX],zcull_virt,engine,va;unsigned zcull_set,scheduled,own_va;};
static int tsg_ctx(const struct discovery_tsg *t,uint32_t guest){
    if(guest)for(unsigned c=0;c<DISCOVERY_CTX_MAX;c++)if(t->ctx_native[c]&&t->ctx_guest[c]==guest)return (int)c;
    return -1;
}
static int tsg_has_ctx(const struct discovery_tsg *t){for(unsigned c=0;c<DISCOVERY_CTX_MAX;c++)if(t->ctx_native[c])return 1;return 0;}
/* Owned physical memory mapped into a subrange of an owned sparse reservation. */
struct discovery_sparse_bind {uint32_t sparse,memory;uint64_t offset,size;};
/* libcuda's second, private VA space on a device whose first VA space nvidia-uvm owns (flags 0, base 0x5000000). */
#define DISCOVERY_XVA_MAX 64
struct discovery_xva {uint32_t guest,native;uint64_t base,limit;uint32_t res_guest,res_native;};
/* R3: an object of a class this registry has no adapter for, allocated by RM as asked under a translated parent */
#define DISCOVERY_GENERIC_MAX 65536
struct discovery_generic {uint32_t guest,native,parent_guest,cls;};
struct discovery_root {uint32_t handle,device_instance,device_guest,device_native,subdevice_instance,subdevice_guest,subdevice_native,va_guest,va_native,heap_memory,heap_virtual,legacy_guest,legacy_native,display_guest,display_native,share_client,regmem_guest,regmem_native,fbmem_guest,fbmem_native;uint64_t va_base,va_limit;int probed,attached,attached_seen,numa_known;int32_t numa;struct discovery_subres subres[DISCOVERY_SUBRES_MAX];struct discovery_heap_extra *heaps;unsigned heaps_hw;struct discovery_tsg *tsg;unsigned tsg_hw;int tsg_known,ctx_known,channel_known;uint32_t engine_known;uint8_t engine_ids[NVG_ENGINE_MAX];struct discovery_channel *channels;unsigned channels_hw;struct discovery_semaphore *sems;unsigned sems_hw;struct discovery_notifier *notifiers;unsigned notifiers_hw;uint64_t zcull_size;uint32_t zcull_align;struct discovery_sparse_bind *sparse_binds;unsigned sparse_hw;struct discovery_event *events;unsigned events_hw;struct discovery_mapper *mappers;unsigned mappers_hw;uint32_t *released_notifiers;unsigned released_notifiers_hw;uint32_t cc_guest,cc_native;int va_uvm;uint64_t va_uvm_serial;struct discovery_xva *xva;unsigned xva_hw;int cuda_boost,multi_va,va_pending;struct discovery_generic *generic;unsigned generic_hw;};
static void root_tables_free(struct discovery_root *r){
    free(r->heaps);free(r->sparse_binds);free(r->tsg);free(r->channels);free(r->sems);free(r->notifiers);
    free(r->events);free(r->mappers);free(r->released_notifiers);free(r->xva);free(r->generic);
}
/* NVIDIA RM generates resource handles inside RsClient. The key is
 * (client, object), never object alone. Guest and native names are
 * distinct namespaces except heap and explicit native dup handles. */
static int root_native_used(const struct discovery_root *r,uint32_t h){
    if(h)for(unsigned k=0;k<LT_N(r,notifiers);k++)if(r->notifiers[k].native==h)return 1;
    if(h)for(unsigned i=0;i<LT_N(r,sems);i++)if(r->sems[i].native==h)return 1;
    if(h)for(unsigned i=0;i<LT_N(r,channels);i++){if(r->channels[i].native==h)return 1;for(unsigned k=0;k<DISCOVERY_ENGINE_MAX;k++)if(r->channels[i].engines[k].native==h)return 1;}
    if(h)for(unsigned k=0;k<LT_N(r,tsg);k++){if(r->tsg[k].native==h)return 1;for(unsigned c=0;c<DISCOVERY_CTX_MAX;c++)if(r->tsg[k].ctx_native[c]==h)return 1;}
    if(h)for(unsigned k=0;k<r->heaps_hw;k++)if(r->heaps[k].handle==h)return 1;
    if(h)for(unsigned k=0;k<DISCOVERY_SUBRES_MAX;k++)if(r->subres[k].native==h)return 1;
    if(h)for(unsigned k=0;k<LT_N(r,events);k++)if(r->events[k].native==h)return 1;
    if(h)for(unsigned k=0;k<LT_N(r,mappers);k++)if(r->mappers[k].native==h)return 1;
    if(h)for(unsigned k=0;k<LT_N(r,xva);k++)if(r->xva[k].native==h||r->xva[k].res_native==h)return 1;
    if(h)for(unsigned k=0;k<LT_N(r,generic);k++)if(r->generic[k].native==h)return 1;
    return h&&(h==r->handle||h==r->device_native||h==r->subdevice_native||
        h==r->fbmem_native||h==r->regmem_native||h==r->va_native||h==r->heap_memory||h==r->heap_virtual||h==r->legacy_native||h==r->display_native||h==r->cc_native);
}
static int root_guest_used(const struct discovery_root *r,uint32_t h){
    if(h)for(unsigned k=0;k<LT_N(r,notifiers);k++)if(r->notifiers[k].guest==h)return 1;
    if(h)for(unsigned i=0;i<LT_N(r,sems);i++)if(r->sems[i].guest==h)return 1;
    if(h)for(unsigned i=0;i<LT_N(r,channels);i++){if(r->channels[i].guest==h)return 1;for(unsigned k=0;k<DISCOVERY_ENGINE_MAX;k++)if(r->channels[i].engines[k].guest==h)return 1;}
    if(h)for(unsigned k=0;k<LT_N(r,tsg);k++){if(r->tsg[k].guest==h)return 1;for(unsigned c=0;c<DISCOVERY_CTX_MAX;c++)if(r->tsg[k].ctx_native[c]&&r->tsg[k].ctx_guest[c]==h)return 1;}
    if(h)for(unsigned k=0;k<r->heaps_hw;k++)if(r->heaps[k].handle==h)return 1;
    if(h)for(unsigned k=0;k<DISCOVERY_SUBRES_MAX;k++)if(r->subres[k].guest==h)return 1;
    if(h)for(unsigned k=0;k<LT_N(r,events);k++)if(r->events[k].guest==h)return 1;
    if(h)for(unsigned k=0;k<LT_N(r,mappers);k++)if(r->mappers[k].native&&r->mappers[k].guest==h)return 1;
    if(h)for(unsigned k=0;k<LT_N(r,xva);k++)if((r->xva[k].native&&r->xva[k].guest==h)||(r->xva[k].res_native&&r->xva[k].res_guest==h))return 1;
    if(h)for(unsigned k=0;k<LT_N(r,generic);k++)if(r->generic[k].native&&r->generic[k].guest==h)return 1;
    return h&&(h==r->handle||h==r->device_guest||h==r->subdevice_guest||
        h==r->fbmem_guest||h==r->regmem_guest||h==r->va_guest||h==r->heap_memory||h==r->heap_virtual||h==r->legacy_guest||h==r->display_guest||(r->cc_native&&h==r->cc_guest));
}
/* Native Device allocation is itself proof of access; observing the global
 * attachment list alone is never proof of an owned Device or attach action. */
static int root_access(const struct discovery_root *r){return r->attached||r->device_native;}
/* A VA space nvidia-uvm owns (FERMI_VASPACE_A IS_EXTERNALLY_OWNED|ENABLE_PAGE_FAULTING) takes a TSG, channel or
 * subcontext only while nvidia-uvm holds it registered (UVM_REGISTER_GPU_VASPACE succeeded on a UVM connection that
 * is still open): only then are its replayable faults serviced. Lock-free on the UVM side (uvm_fd.c). */
static int va_takes_channels(const struct discovery_root *r){
    if(!r->va_uvm)return 1;
    if(r->va_uvm_serial&&nvg_uvm_serial_live(r->va_uvm_serial))return 1;
    fprintf(stderr,"NVG_UVM_VA_NOT_REGISTERED client=0x%x vaspace=0x%x\n",r->handle,r->va_guest);
    return 0;
}
static int root_registration_proof(const struct discovery_root *r){return r->attached||(r->attached_seen&&r->numa_known);}
struct object {struct discovery_root *roots;   /* empty_roots until the object makes its first root */unsigned roots_hw;uintptr_t cookie,attach_cookie;int attach_pinned,export_state,map_sink;uint32_t export_gpu;uint64_t export_size,export_map_bytes;int surf_token;uint32_t surf_id,surf_plane;uint64_t surf_size;unsigned refs;int device;unsigned parent_plus_one;int registration_confirmed;uint32_t root,device_obj,subdevice_obj,va_obj,sys_obj,local_obj;uint64_t sys_size,local_size,va_base,va_end,virt_base,virt_size,notifier_size;uint32_t transfer_obj,transfer_va,transfer_bound;uint64_t transfer_base,transfer_size,transfer_va_size;int transfer_zero;uint32_t engine_objs[4],engine_known;uint32_t channel_entries,token_word,virt_obj,dma_memory,tsg_obj,ctx_obj,channel_obj,notifier_obj,notifier_dma,usermode_obj;int graphics_known,tsg_known,ctx_known,channel_known,usermode_known,channel_bound,channel_token_index,channel_token_seen,channel_scheduled,submit_attempted,packet_verified,usermode_verified,sys_zero,local_zero,notifier_zero;int root_uncertain,card_known,info_known;uint32_t gpu_id,device_instance,subdevice_instance;int event_registered;uint32_t event_client,event_device,event_index,event_seen;unsigned event_objects;};
struct handle {nvg_vfd token;unsigned object;};
static struct discovery_root empty_roots[DISCOVERY_ROOT_MAX];   /* stays all-zero: read by objects that have no roots */
static struct object objects[OBJECT_MAX];   /* slots below objects_hw start with roots=empty_roots */
static unsigned objects_hw;
static struct handle handles[HANDLE_MAX];
static int handles_hw;
static struct nvg_vfd_ops ops;
static void *context;
static nvg_version_query_fn version_query;
static nvg_card_query_fn card_query;
static nvg_device_open_fn device_open;
static nvg_index_fn index_query;
static nvg_register_fn register_query;
static nvg_root_alloc_fn root_alloc;
static nvg_root_free_fn root_free;
static nvg_gpu_info_fn gpu_info,root_discovery;
static nvg_heap_fn heap_query;
static nvg_legacy_local_fn legacy_local_query;
static nvg_legacy_local_fn system_memory_query;   /* NVOS02 NV01_MEMORY_SYSTEM, X4 */
static nvg_legacy_local_fn os_descriptor_query;   /* NVOS02 NV01_MEMORY_SYSTEM_OS_DESCRIPTOR */
static nvg_pmap_start_fn pmap_start;
static nvg_pmap_update_fn pmap_update;
static nvg_pmap_end_fn pmap_end;
static nvg_dup_fn va_dup;
static nvg_share_fn rm_share;
static nvg_surf_share_fn surface_share;
static nvg_roundtrip_fn roundtrip,zero_memory;
static nvg_notifier_fn notifier_read;
static nvg_userd_fn userd_read;
static nvg_usermode_fn usermode_map;
static nvg_packet_fn packet_stage;
static nvg_submit_fn submit_one;
static nvg_dma_map_fn dma_map;
static nvg_dma_unmap_fn dma_unmap;
static nvg_os_event_fn os_event;
static nvg_event_wait_fn event_wait;
static int ready,ever_ready;
static void release_object(unsigned);
static struct discovery_subres *mapping_at(struct discovery_root *,unsigned);
static int release_subres_mapping(struct object *,struct discovery_root *,struct discovery_subres *,int,uint32_t *);
static uint64_t next=1;
#define NVG_HEAP_PENDING UINT32_MAX   /* PA5: an extra-heap slot whose RM allocation is in flight without vfd's lock */
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
#include "lock_wait.h"
static struct nvg_lock_wait lock_wait={.name="vfd"};
__attribute__((destructor)) static void lock_wait_at_exit(void){nvg_lock_wait_report(&lock_wait);}
/* Once a GPU backend was initialized, refuse fork for this lifetime.
 * A stopped backend is not proof that host framework state is fork-safe. */
int nvg_vfd_fork_allowed(void){
    nvg_lock_timed(&lock,&lock_wait);int ok=!ever_ready;nvg_lock_release(&lock,&lock_wait);return ok;
}
static int slot(void){int i=0;for(;i<handles_hw;i++)if(!handles[i].token)return i;if(i==HANDLE_MAX)return -1;handles_hw=i+1;return i;}
static int find(nvg_vfd fd){if(fd)for(int i=0;i<handles_hw;i++)if(handles[i].token==fd)return i;return -1;}
static int issue(int i,unsigned j,nvg_vfd *out){
    if(!next)return 24;
    handles[i]=(struct handle){next++,j};objects[j].refs++;
    *out=handles[i].token;return 0;
}
int nvg_vfd_init_dma(const struct nvg_vfd_ops *o,void *ctx,nvg_version_query_fn query,nvg_card_query_fn card,nvg_device_open_fn device,nvg_index_fn index,nvg_register_fn reg,nvg_root_alloc_fn alloc,nvg_root_free_fn free_root,nvg_gpu_info_fn info,nvg_roundtrip_fn map,nvg_dma_map_fn bind,nvg_dma_unmap_fn unbind){
    if(!o||!o->open_control||!o->caps||!o->close||(device&&!index)||(reg&&(!device||!index))||(!alloc!=!free_root)||(info&&(!alloc||!card))||(map&&!info)||(!bind!=!unbind)||(bind&&!info))return 22;
    nvg_lock_timed(&lock,&lock_wait);
    int rc=ready?16:0;
    if(!rc){ops=*o;context=ctx;version_query=query;card_query=card;device_open=device;index_query=index;register_query=reg;root_alloc=alloc;root_free=free_root;gpu_info=info;roundtrip=map;dma_map=bind;dma_unmap=unbind;ready=1;ever_ready=1;}
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_init_mapping(const struct nvg_vfd_ops *o,void *ctx,nvg_version_query_fn query,nvg_card_query_fn card,nvg_device_open_fn device,nvg_index_fn index,nvg_register_fn reg,nvg_root_alloc_fn alloc,nvg_root_free_fn free_root,nvg_gpu_info_fn info,nvg_roundtrip_fn map){
    return nvg_vfd_init_dma(o,ctx,query,card,device,index,reg,alloc,free_root,info,map,NULL,NULL);
}
int nvg_vfd_init_hierarchy(const struct nvg_vfd_ops *o,void *ctx,nvg_version_query_fn query,nvg_card_query_fn card,nvg_device_open_fn device,nvg_index_fn index,nvg_register_fn reg,nvg_root_alloc_fn alloc,nvg_root_free_fn free_root,nvg_gpu_info_fn info){
    return nvg_vfd_init_mapping(o,ctx,query,card,device,index,reg,alloc,free_root,info,NULL);
}
int nvg_vfd_init_roots(const struct nvg_vfd_ops *o,void *ctx,nvg_version_query_fn query,nvg_card_query_fn card,nvg_device_open_fn device,nvg_index_fn index,nvg_register_fn reg,nvg_root_alloc_fn alloc,nvg_root_free_fn free_root){
    return nvg_vfd_init_hierarchy(o,ctx,query,card,device,index,reg,alloc,free_root,NULL);
}
int nvg_vfd_init_registration(const struct nvg_vfd_ops *o,void *ctx,nvg_version_query_fn query,nvg_card_query_fn card,nvg_device_open_fn device,nvg_index_fn index,nvg_register_fn reg){
    return nvg_vfd_init_roots(o,ctx,query,card,device,index,reg,NULL,NULL);
}
int nvg_vfd_init_devices(const struct nvg_vfd_ops *o,void *ctx,nvg_version_query_fn query,nvg_card_query_fn card,nvg_device_open_fn device,nvg_index_fn index){
    return nvg_vfd_init_registration(o,ctx,query,card,device,index,NULL);
}
int nvg_vfd_init_queries(const struct nvg_vfd_ops *o,void *ctx,nvg_version_query_fn query,nvg_card_query_fn card){
    return nvg_vfd_init_devices(o,ctx,query,card,NULL,NULL);
}
int nvg_vfd_init_version(const struct nvg_vfd_ops *o,void *ctx,nvg_version_query_fn query){
    return nvg_vfd_init_queries(o,ctx,query,NULL);
}
int nvg_vfd_init(const struct nvg_vfd_ops *o,void *ctx){
    return nvg_vfd_init_version(o,ctx,NULL);
}
int nvg_vfd_version(nvg_vfd fd,struct nvg_rm_version *out){
    if(!out)return 14;
    nvg_lock_timed(&lock,&lock_wait);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        rc=objects[handles[i].object].device?25:95;
        if(rc==95&&version_query){
            struct nvg_rm_version response={.cmd=NVG_VERSION_QUERY};
            rc=version_query(context,objects[handles[i].object].cookie,&response);
            if(!rc){
                if(response.cmd!=NVG_VERSION_QUERY||response.reply!=1||
                   !response.version[0]||!memchr(response.version,0,sizeof(response.version)))rc=5;
                else *out=response;
            }
        }
    }
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_card(nvg_vfd fd,struct nvg_rm_card *out){
    if(!out)return 14;
    nvg_lock_timed(&lock,&lock_wait);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        rc=objects[handles[i].object].device?25:95;
        if(rc==95&&card_query){
            struct nvg_rm_card card={0};
            rc=card_query(context,objects[handles[i].object].cookie,&card);
            if(!rc){
                if(card.valid!=1||card.pci.vendor_id!=0x10de||!card.pci.device_id||
                   card.pci.slot>31||card.pci.function>7||card.minor_number!=0)rc=5;
                else{
                    memset(card.pad0,0,sizeof(card.pad0));card.pci.pad0=0;
                    card.pad1=0;memset(card.pad2,0,sizeof(card.pad2));
                    struct object *o=&objects[handles[i].object];
                    if(o->card_known&&o->gpu_id!=card.gpu_id)o->info_known=0;
                    o->card_known=1;o->gpu_id=card.gpu_id;
                    *out=card;
                }
            }
        }
    }
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* A full descriptor table is a refusal the guest reports as EMFILE; say on stderr what holds the slots. Called locked. */
static void census_full(const char *path){
    static int said;if(said++>=8)return;
    unsigned h=0,obj=0,dev=0,sinks=0,sink_handleless=0,claimed=0,mapped=0,roots=0;
    for(int a=0;a<handles_hw;a++)if(handles[a].token)h++;
    for(unsigned a=0;a<objects_hw;a++)if(objects[a].refs){
        obj++;if(objects[a].device)dev++;if(objects[a].map_sink){sinks++;int held=0;for(int x=0;x<handles_hw;x++)if(handles[x].token&&handles[x].object==a)held=1;if(!held)sink_handleless++;}
        for(unsigned b=0;b<objects[a].roots_hw;b++)if(objects[a].roots[b].handle){roots++;
            for(unsigned k=0;k<DISCOVERY_MAP_N(&objects[a].roots[b]);k++){struct discovery_subres *s=mapping_at(&objects[a].roots[b],k);if(s->map_target){mapped++;if(s->claimed)claimed++;}}}
    }
    fprintf(stderr,"NVG_VFD_TABLE_FULL path=%s handles=%u/%d objects=%u/%d device_objects=%u map_sinks=%u map_sinks_without_handle=%u roots=%u mappings=%u claimed=%u\n",
        path,h,HANDLE_MAX,obj,OBJECT_MAX,dev,sinks,sink_handleless,roots,mapped,claimed);
}
int nvg_vfd_open(const char *path,int flags,nvg_vfd *out){
    if(!path||!out)return 22;
    /* Only control and Linux O_RDWR, optional O_CLOEXEC / O_LARGEFILE / O_NONBLOCK.
     * Tokens are process-local and never inherited. */
    int device=!strcmp(path,"/dev/nvidia0");
    if(!device&&strcmp(path,"/dev/nvidiactl"))return 19;
    /* O_NONBLOCK too (NVML opens the device node with it): the RM files have no blocking read to change */
    if((flags&3)!=2||(flags&~(3|0x80000|0x8000|0x800)))return 22;
    nvg_lock_timed(&lock,&lock_wait);
    int rc=0,i=slot(),j;
    for(j=0;j<(int)objects_hw&&objects[j].refs;j++){}
    if(j==(int)objects_hw&&j<OBJECT_MAX){objects[j].roots=empty_roots;objects_hw++;}
    if(!ready||(device&&!device_open))rc=19;
    else if(i<0||j==OBJECT_MAX||!next){rc=24;census_full(path);}
    else{
        uintptr_t cookie=0;rc=device?device_open(context,&cookie):ops.open_control(context,&cookie);
        if(!rc){
            objects[j].cookie=cookie;objects[j].device=device;
            rc=issue(i,(unsigned)j,out);
            if(rc){ops.close(context,cookie);objects[j].cookie=0;}
        }
    }
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_dup(nvg_vfd fd,nvg_vfd *out){
    if(!out)return 22;
    nvg_lock_timed(&lock,&lock_wait);
    int i=find(fd),j=slot(),rc;
    if(!ready||i<0)rc=9;
    else if(j<0)rc=24;
    else rc=issue(j,handles[i].object,out);
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_caps(nvg_vfd fd,uint64_t *out){
    if(!out)return 22;
    nvg_lock_timed(&lock,&lock_wait);
    int i=find(fd),rc=9;
    if(ready&&i>=0&&objects[handles[i].object].device)rc=25;
    else if(ready&&i>=0){
        uint64_t caps=0;
        rc=ops.caps(context,objects[handles[i].object].cookie,&caps);
        if(!rc)*out=caps;
    }
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_index(nvg_vfd fd,uint32_t *out){
    if(!out)return 14;
    nvg_lock_timed(&lock,&lock_wait);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        rc=95;
        if(index_query){
            uint32_t index=0;
            rc=index_query(context,objects[handles[i].object].cookie,&index);
            if(!rc){if(index>INT32_MAX)rc=5;else *out=index;}
        }
    }
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* One directed edge device -> control, never guest fd numbers in RM.
 * Pin parent even on transport failure: RM may have committed before a
 * malformed reply. Retrying on that device is refused; close to recover. */
static int discovery_registration_allowed(const struct object *p){
    if(!p->card_known||p->root_uncertain)return 0;
    for(unsigned k=0;k<p->roots_hw;k++)
        if(p->roots[k].handle&&root_registration_proof(&p->roots[k]))return 1;
    return 0;
}
/* Linux NV_ESC_ATTACH_GPUS_TO_FD holds a device reference per nonzero
 * GPU ID until the control file description is destroyed. Darwin has no
 * Linux nvidia_dev_get; retain a real registered device user client
 * against the target control connection instead. No export/mapping implied.
 * Current worker supports exactly one physical GPU and a 32-word request. */
int nvg_vfd_attach_gpus_fd(nvg_vfd fd,const struct nvg_attach_fd *arg){
    if(!arg)return 14;
    uint32_t gpu=0;
    for(unsigned k=0;k<NVG_ATTACH_FD_MAX;k++)if(arg->ids[k]){
        if(gpu)return 22;
        gpu=arg->ids[k];
    }
    if(!gpu)return 22;
    nvg_lock_timed(&lock,&lock_wait);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        if(o->device)rc=25;
        else if(!heap_query||!root_discovery||!register_query||!device_open||!card_query||!index_query)rc=95;
        else if(o->attach_pinned||o->root_uncertain)rc=16;
        else{
            int known=0;
            for(unsigned j=0;j<objects_hw;j++)if(objects[j].refs&&!objects[j].device&&
                objects[j].card_known&&objects[j].gpu_id==gpu&&discovery_registration_allowed(&objects[j])){
                for(unsigned k=0;k<objects[j].roots_hw;k++){
                    const struct discovery_root *r=&objects[j].roots[k];
                    if(r->handle&&r->attached&&r->numa_known&&r->device_native)known=1;
                }
            }
            rc=known?0:22;
            struct nvg_rm_card card={0};
            if(!rc)rc=card_query(context,o->cookie,&card);
            if(!rc&&(card.valid!=1||card.pci.vendor_id!=0x10de||!card.pci.device_id||
                       card.minor_number||card.gpu_id!=gpu||card.pci.slot>31||card.pci.function>7))rc=5;
            uint32_t index=0;
            if(!rc)rc=index_query(context,o->cookie,&index);
            if(!rc&&index>INT32_MAX)rc=5;
            uintptr_t cookie=0;
            if(!rc){
                rc=device_open(context,&cookie);
                if(!rc){
                    rc=register_query(context,cookie,index);
                    if(rc)ops.close(context,cookie);
                    else{
                        o->attach_cookie=cookie;o->attach_pinned=1;
                        o->card_known=1;o->gpu_id=gpu;
                    }
                }
            }
        }
    }
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_register(nvg_vfd child,nvg_vfd parent){
    nvg_lock_timed(&lock,&lock_wait);
    int i=find(child),j=find(parent),rc=9;
    if(ready&&i>=0&&j>=0){
        unsigned ci=handles[i].object,pi=handles[j].object;
        struct object *c=&objects[ci],*p=&objects[pi];
        if(!c->device||p->device||ci==pi)rc=22;
        else if(c->parent_plus_one)rc=16;
        else if(!register_query)rc=95;
        else if(root_discovery&&!discovery_registration_allowed(p)){
            fprintf(stderr,"NVG_REGISTER_PROOF_REFUSED card=%d uncertain=%d\n",p->card_known,p->root_uncertain);
            rc=22;
        }
        else{
            uint32_t index=0;
            rc=index_query(context,p->cookie,&index);
            if(!rc&&index>INT32_MAX)rc=5;
            if(!rc){
                c->parent_plus_one=pi+1;p->refs++;
                rc=register_query(context,c->cookie,index);
                if(!rc)c->registration_confirmed=1;
            }
        }
    }
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Darwin worker exposes no Linux GPU memory hotplug namespace.
 * Only report its disabled topology when a real owned attached root
 * has confirmed NO_NUMA_NODE. This is guest OS metadata, not a claim
 * that a physical NUMA ioctl was forwarded or succeeded. */
int nvg_vfd_numa_info(nvg_vfd fd,struct nvg_numa_info *arg){
    if(!arg)return 14;
    if(arg->count>NVG_NUMA_OFFLINE_MAX)return 22;
    nvg_lock_timed(&lock,&lock_wait);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *d=&objects[handles[i].object];
        if(!d->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(!d->registration_confirmed||!d->parent_plus_one)rc=22;
        else{
            struct object *p=&objects[d->parent_plus_one-1];
            rc=95;
            if(p->root_uncertain)rc=16;
            else if(p->card_known){
                int known=0,conflict=0;
                for(unsigned k=0;k<p->roots_hw;k++){
                    const struct discovery_root *root=&p->roots[k];
                    if(root->handle&&root_registration_proof(root)&&root->numa_known){
                        if(root->numa==-1)known=1;else conflict=1;
                    }
                }
                if(known&&!conflict){
                    struct nvg_numa_info result={.nid=-1,.status=NVG_NUMA_DISABLED};
                    *arg=result;rc=0;
                }
            }
        }
    }
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Typed query: only root GPU_GET_ID_INFO_V2, for the actual enumerated GPU.
 * Copy parameters to bounded local storage before calling IOKit. This
 * in-process guest ABI assumes valid readable/writable guest pointers. */
/* Subdevice queries use an explicit read-only allowlist and local
 * buffers, never pass the guest's raw nested pointer to the kernel. */
/* FB_INFO_V2 entries are read-only scalars (ctrl2080fb.h, all GET): RM itself refuses an index past
 * NV2080_CTRL_FB_INFO_INDEX_MAX (0x44 in 620.70.06), so that is the only bound here (was a short list). */
static int fb_index_allowed(uint32_t index){return index<=0x44u;}
static struct discovery_root *find_discovery_root(struct object *o,uint32_t handle);
/* Stage 101: output-only controls from the successful Linux reference,
 * cross-checked against 620.70.06 ctrl0080gpu, ctrl2080gpu/fb/bus.
 * No nested pointers, input indexes, exported FDs or mutable controls. */
static const struct {uint32_t cmd,size,device;} worker_readonly[]={
    {0x00800280u,4,1},   /* GPU_GET_NUM_SUBDEVICES */
    {0x00800289u,8,1},   /* GPU_GET_VIRTUALIZATION_MODE */
    {0x20800142u,4,0},   /* GPU_GET_ID */
    {0x20800119u,4,0},   /* GPU_GET_SIMULATION_INFO */
    {0x20801801u,16,0},  /* BUS_GET_PCI_INFO */
    {0x20801315u,16,0},  /* FB_GET_GPU_CACHE_INFO */
    {0x20801352u,32,0},  /* FB_GET_SEMAPHORE_SURFACE_LAYOUT */
    {0x20801803u,200,0}, /* BUS_GET_PCI_BAR_INFO (libcuda's cuInit, RTX 5050, 2026-12-03): 1..8 BARs, output only */
    {0x20802a0au,136,0}, /* CE_GET_ALL_CAPS (cuInit): 64 x 2-byte CE caps and the u64 present mask, output only */
    {0x20803601u,72,0},  /* GSP_GET_FEATURES (cuInit): feature mask, two bools, firmware version string, output only */
    {0x20800131u,4,0},   /* GPU_QUERY_COMPUTE_MODE_RULES (cuInit, 2026-12-04): u32 rules 0..3, output only */
    {0x20800111u,64,0},  /* GPU_GET_SHORT_NAME_STRING (cuInit, 2026-12-04): NUL-terminated ASCII short name, output only */
    /* libcuda before cuInit (cuc10, 2026-12-15), plain output-only blocks of 620.70.06 (sizes checked against its headers) */
    {0x2080019fu,688,0}, /* GPU_GET_SKYLINE_INFO: skyline table and validEntries */
    {0x208001a3u,320,0}, /* GET_GPU_FABRIC_PROBE_INFO: fabric state, status, cluster UUID, cliques, health */
    {0x2080182bu,28,0},  /* BUS_GET_C2C_INFO: link up/HS/encryption, link counts, mask, bandwidth */
};
#include "vfd/vfd_controls.inc"
#include "vfd/vfd_alloc.inc"
#include "vfd/vfd_map.inc"
#include "vfd/vfd_mem.inc"
#include "vfd/vfd_generic.inc"
