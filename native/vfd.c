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
#define DISCOVERY_HEAP_EXTRA_MAX 16384  /* capacity of a root's heap table, allocated on first use; loops stop at heaps_hw */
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
struct discovery_root {uint32_t handle,device_instance,device_guest,device_native,subdevice_instance,subdevice_guest,subdevice_native,va_guest,va_native,heap_memory,heap_virtual,legacy_guest,legacy_native,display_guest,display_native,share_client,regmem_guest,regmem_native,fbmem_guest,fbmem_native;uint64_t va_base,va_limit;int probed,attached,attached_seen,numa_known;int32_t numa;struct discovery_subres subres[DISCOVERY_SUBRES_MAX];struct discovery_heap_extra *heaps;unsigned heaps_hw;struct discovery_tsg *tsg;unsigned tsg_hw;int tsg_known,ctx_known,channel_known;uint32_t engine_known;uint8_t engine_ids[NVG_ENGINE_MAX];struct discovery_channel *channels;unsigned channels_hw;struct discovery_semaphore *sems;unsigned sems_hw;struct discovery_notifier *notifiers;unsigned notifiers_hw;uint64_t zcull_size;uint32_t zcull_align;struct discovery_sparse_bind *sparse_binds;unsigned sparse_hw;struct discovery_event *events;unsigned events_hw;struct discovery_mapper *mappers;unsigned mappers_hw;uint32_t *released_notifiers;unsigned released_notifiers_hw;uint32_t cc_guest,cc_native;int va_uvm;uint64_t va_uvm_serial;struct discovery_xva *xva;unsigned xva_hw;int cuda_boost,multi_va;struct discovery_generic *generic;unsigned generic_hw;};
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
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
/* Once a GPU backend was initialized, refuse fork for this lifetime.
 * A stopped backend is not proof that host framework state is fork-safe. */
int nvg_vfd_fork_allowed(void){
    pthread_mutex_lock(&lock);int ok=!ever_ready;pthread_mutex_unlock(&lock);return ok;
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
    pthread_mutex_lock(&lock);
    int rc=ready?16:0;
    if(!rc){ops=*o;context=ctx;version_query=query;card_query=card;device_open=device;index_query=index;register_query=reg;root_alloc=alloc;root_free=free_root;gpu_info=info;roundtrip=map;dma_map=bind;dma_unmap=unbind;ready=1;ever_ready=1;}
    pthread_mutex_unlock(&lock);return rc;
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
    pthread_mutex_lock(&lock);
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
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_card(nvg_vfd fd,struct nvg_rm_card *out){
    if(!out)return 14;
    pthread_mutex_lock(&lock);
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
    pthread_mutex_unlock(&lock);return rc;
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
    pthread_mutex_lock(&lock);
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
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_dup(nvg_vfd fd,nvg_vfd *out){
    if(!out)return 22;
    pthread_mutex_lock(&lock);
    int i=find(fd),j=slot(),rc;
    if(!ready||i<0)rc=9;
    else if(j<0)rc=24;
    else rc=issue(j,handles[i].object,out);
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_caps(nvg_vfd fd,uint64_t *out){
    if(!out)return 22;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0&&objects[handles[i].object].device)rc=25;
    else if(ready&&i>=0){
        uint64_t caps=0;
        rc=ops.caps(context,objects[handles[i].object].cookie,&caps);
        if(!rc)*out=caps;
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_index(nvg_vfd fd,uint32_t *out){
    if(!out)return 14;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        rc=95;
        if(index_query){
            uint32_t index=0;
            rc=index_query(context,objects[handles[i].object].cookie,&index);
            if(!rc){if(index>INT32_MAX)rc=5;else *out=index;}
        }
    }
    pthread_mutex_unlock(&lock);return rc;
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
    pthread_mutex_lock(&lock);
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
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_register(nvg_vfd child,nvg_vfd parent){
    pthread_mutex_lock(&lock);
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
    pthread_mutex_unlock(&lock);return rc;
}
/* Darwin worker exposes no Linux GPU memory hotplug namespace.
 * Only report its disabled topology when a real owned attached root
 * has confirmed NO_NUMA_NODE. This is guest OS metadata, not a claim
 * that a physical NUMA ioctl was forwarded or succeeded. */
int nvg_vfd_numa_info(nvg_vfd fd,struct nvg_numa_info *arg){
    if(!arg)return 14;
    if(arg->count>NVG_NUMA_OFFLINE_MAX)return 22;
    pthread_mutex_lock(&lock);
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
    pthread_mutex_unlock(&lock);return rc;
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
static int worker_readonly_slot(uint32_t cmd){
    for(unsigned k=0;k<sizeof(worker_readonly)/sizeof(worker_readonly[0]);k++)
        if(worker_readonly[k].cmd==cmd)return (int)k;
    return -1;
}
/* libcuda's cuInit (RTX 5050, 2026-12-04) asks the Subdevice for 0x20808159 (332 bytes): NV2080 GPU legacy
 * non-privileged message 0x59, not in the 620.70.06 open headers or g_subdevice_nvoc.c. libcuda fills it as an
 * NVXXXX_CTRL_XXX_INFO list (ctrlxxxx.h): u32 count 2, then {index 0x0c, data 0} and {index 0x25, data 0}, the
 * rest of the 41 entries zero (libcuda 620.70.06 at 0x51ed10). Only that exact input reaches RM, from a local copy;
 * on success only the two data words are returned, after RM kept the count and both indexes. */
static int generic_control(nvg_vfd fd,struct nvg_rm_control *arg);
static int worker_status_only(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->cmd!=0x20808159u)return -1;
    if(arg->flags||arg->size!=332)return 95;
    if(!arg->params)return 14;
    union {uint64_t align;uint32_t words[83];unsigned char bytes[332];} local={0},input;
    memcpy(&input,(const void*)(uintptr_t)arg->params,sizeof(input));
    for(unsigned k=0;k<83;k++){
        const uint32_t want=k==0?2u:k==1?0x0cu:k==3?0x25u:0u;
        if(input.words[k]!=want){
            return generic_control(fd,arg);   /* other info lists: RM validates (inline) */
        }
    }
    local=input;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->device_native||!r->subdevice_native||
                arg->object!=r->subdevice_guest)rc=22;
        else{
            struct nvg_rm_control q={.client=r->handle,.object=r->subdevice_native,.cmd=arg->cmd,
                .params=(uintptr_t)&local,.size=arg->size,.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->subdevice_native||q.cmd!=arg->cmd||q.flags||
                      q.params!=(uintptr_t)&local||q.size!=arg->size||q.status==UINT32_MAX))rc=5;
            if(!rc&&!q.status){
                if(local.words[0]!=2||local.words[1]!=0x0cu||local.words[3]!=0x25u)rc=5;
                else{
                    uint32_t *out=(uint32_t*)(uintptr_t)arg->params;
                    out[2]=local.words[2];out[4]=local.words[4];
                }
            }
            if(!rc)arg->status=q.status;
            fprintf(stderr,"NVG_CONTROL_INFO_LIST cmd=0x%x rc=%d status=0x%x data=0x%x,0x%x\n",arg->cmd,rc,q.status,
                    q.status?0:local.words[2],q.status?0:local.words[4]);
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* libcuda's interop context (export table be80[7] -> 0x2e8a40, RTX 5050, 2026-12-04) takes the GPU's compute-mode
 * reservation on its own Subdevice: GPU_ACQUIRE_COMPUTE_MODE_RESERVATION 0x20800145 and, at teardown,
 * GPU_RELEASE_COMPUTE_MODE_RESERVATION 0x20800146 (g_subdevice_nvoc.c: no parameters). RM grants it to the
 * calling client under the GPU's compute-mode rules (always under RULES_NONE, once under the exclusive rules) and
 * releases it only for the holder. Forwarded only as RM defines them: no flags, no parameter buffer, the
 * guest's own Subdevice under its own root; RM's status is returned unchanged. */
static int worker_reservation(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->cmd!=0x20800145u&&arg->cmd!=0x20800146u)return -1;
    if(arg->flags||arg->size||arg->params)return 95;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->device_native||!r->subdevice_native||
                arg->object!=r->subdevice_guest)rc=22;
        else{
            struct nvg_rm_control q={.client=r->handle,.object=r->subdevice_native,.cmd=arg->cmd,.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->subdevice_native||q.cmd!=arg->cmd||q.flags||q.params||q.size||
                      q.status==UINT32_MAX))rc=5;
            if(!rc)arg->status=q.status;
            fprintf(stderr,"NVG_COMPUTE_RESERVATION cmd=0x%x rc=%d status=0x%x\n",arg->cmd,rc,rc?0:q.status);
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* The ICD's NVENC session object (libnvidia-eglcore 620.70.06 at 0xd83aa0..0xd83c8f, RTX 5050, 2026-12-12: without these
 * vkCreateVideoSessionKHR returns -10, "AuthorizeEncoderSession: Failed to authorize this encoder instance"). On Linux they
 * go to RM like any control; here only the forms the ICD builds do, on the guest's own Subdevice, from a local copy. RM
 * grants or refuses the session: its status and its answer go back unchanged, none is made up.
 *   0x20808165  out u8     the GPU encodes without a license
 *   0x20808163  in u32 0   take an encoder license (types 1 and 2 belong to other callers and stay refused)
 *   0x20808164  in u32 0   give it back
 *   0x2080016c  in u32 codec 0..2, out u32 capacity   GPU_GET_ENCODER_CAPACITY (ctrl2080gpu.h)
 *   0x2080a006  in {0, 1} or {0, 2}   NV2080 perf, legacy non-privileged message 6; the ICD reads only the status
 * The 0x81 and 0xa0 categories are not in the open headers. */
static int worker_encoder_size(uint32_t cmd){
    return cmd==0x20808165u?1:cmd==0x20808163u||cmd==0x20808164u?4:cmd==0x2080016cu||cmd==0x2080a006u?8:0;
}
static int worker_encoder(nvg_vfd fd,struct nvg_rm_control *arg){
    const uint32_t size=(uint32_t)worker_encoder_size(arg->cmd);
    if(arg->flags||!size||arg->size!=size)return 95;
    if(!arg->params)return 14;
    union {uint64_t align;uint32_t w[2];unsigned char b[8];} in={0},local;
    memcpy(&in,(const void*)(uintptr_t)arg->params,size);
    const int ok=arg->cmd==0x20808165u?!in.b[0]:arg->cmd==0x2080016cu?in.w[0]<=2&&!in.w[1]:
        arg->cmd==0x2080a006u?!in.w[0]&&(in.w[1]==1||in.w[1]==2):!in.w[0];
    if(!ok)return generic_control(fd,arg);   /* other inline inputs: RM validates */
    local=in;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->device_native||!r->subdevice_native||
                arg->object!=r->subdevice_guest)rc=22;
        else{
            struct nvg_rm_control q={.client=r->handle,.object=r->subdevice_native,.cmd=arg->cmd,
                .params=(uintptr_t)&local,.size=size,.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->subdevice_native||q.cmd!=arg->cmd||q.flags||
                      q.params!=(uintptr_t)&local||q.size!=size||q.status==UINT32_MAX))rc=5;
            if(!rc&&!q.status){
                if(arg->cmd==0x20808165u){if(local.b[0]>1)rc=5;else memcpy((void*)(uintptr_t)arg->params,local.b,1);}
                else if(arg->cmd==0x2080016cu){if(local.w[0]!=in.w[0]||local.w[1]>100)rc=5;else memcpy((void*)(uintptr_t)(arg->params+4),&local.w[1],4);}
            }
            if(!rc)arg->status=q.status;
            fprintf(stderr,"NVG_ENCODER_CONTROL cmd=0x%x rc=%d status=0x%x in=0x%x,0x%x out=0x%x,0x%x\n",arg->cmd,rc,q.status,
                    in.w[0],in.w[1],local.w[0],local.w[1]);
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
static int worker_readonly_query(nvg_vfd fd,struct nvg_rm_control *arg,int slot){
    if(arg->flags||arg->size!=worker_readonly[slot].size)return 95;
    if(!arg->params)return 14;
    union {uint64_t align;uint32_t words[172];unsigned char bytes[688];} local={0};
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        int device=worker_readonly[slot].device;
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->device_native||
                (!device&&!r->subdevice_native)||
                arg->object!=(device?r->device_guest:r->subdevice_guest))rc=22;
        else{
            uint32_t native=device?r->device_native:r->subdevice_native;
            struct nvg_rm_control q={.client=r->handle,.object=native,.cmd=arg->cmd,
                .params=(uintptr_t)&local,.size=arg->size,.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=native||q.cmd!=arg->cmd||q.flags||
                      q.params!=(uintptr_t)&local||q.size!=arg->size||q.status==UINT32_MAX))rc=5;
            if(!rc&&!q.status){
                if(arg->cmd==0x00800280u&&local.words[0]!=1)rc=5;
                else if(arg->cmd==0x20800142u&&local.words[0]!=o->gpu_id)rc=5;
                else if(arg->cmd==0x00800289u){
                    if(local.bytes[4]>1)rc=5;
                    memset(local.bytes+5,0,3);
                }else if(arg->cmd==0x20801352u)memset(local.bytes+28,0,4);
                else if(arg->cmd==0x20803601u){
                    /* NV2080_CTRL_GSP_GET_FEATURES_PARAMS: u32 features, bValid, bDefaultGspRmGpu, char[64], 2 pad bytes */
                    if(local.bytes[4]>1||local.bytes[5]>1||(local.bytes[6]&&!memchr(local.bytes+6,0,64)))rc=5;
                    else local.bytes[70]=local.bytes[71]=0;
                }else if(arg->cmd==0x20800131u){
                    if(local.words[0]>3)rc=5;   /* NV2080_CTRL_GPU_COMPUTE_MODE_RULES_NONE..EXCLUSIVE_COMPUTE_PROCESS */
                }else if(arg->cmd==0x20800111u){
                    /* NV2080_CTRL_GPU_GET_SHORT_NAME_STRING_PARAMS: NvU8 gpuShortNameString[64] */
                    unsigned char *z=memchr(local.bytes,0,64);
                    if(!local.bytes[0]||!z)rc=5;
                    else memset(z,0,(size_t)(local.bytes+64-z));
                }else if(arg->cmd==0x20801803u){
                    /* NV2080_CTRL_BUS_GET_PCI_BAR_INFO_PARAMS: count, 4 pad bytes, 8 x {flags,barSize,u64 size,u64 offset} */
                    uint32_t bars=local.words[0];
                    if(!bars||bars>8)rc=5;
                    else{memset(local.bytes+4,0,4);memset(local.bytes+8+24*bars,0,24*(8-bars));}
                }
                if(!rc)memcpy((void*)(uintptr_t)arg->params,&local,arg->size);
            }
            if(!rc)arg->status=q.status;
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* NV2080_CTRL_CMD_GPU_GET_GID_INFO on the owned subdevice (libcuda's cuInit, RTX 5050, 2026-12-03). Only index 0 and the
 * plain MODE_GPU/SHA1 flags (ASCII or binary). RM's answer is checked: binary is exactly 16 bytes, ASCII is one
 * NUL-terminated "GPU-" string inside the buffer; bytes past the length are zeroed. */
static int caps_copyin(void *dst,uint64_t src,size_t n);
static int caps_copyout(uint64_t dst,const void *src,size_t n);
/* NV2080_CTRL_CMD_BUS_GET_PCIE_SUPPORTED_GPU_ATOMICS on the owned subdevice (libcuda's cuInit, RTX 5050, 2026-12-03):
 * capType SYSMEM or GPU with dbdf 0; RM's answer keeps the caller's inputs, bSupported is 0/1, padding is zeroed. */
static int worker_gpu_atomics(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->flags||arg->size!=sizeof(struct nvg_gpu_atomics))return 95;
    if(!arg->params)return 14;
    struct nvg_gpu_atomics input,local={0};
    int rc=caps_copyin(&input,arg->params,sizeof(input));if(rc)return rc;
    if(input.cap_type>1||input.dbdf){
        return generic_control(fd,arg);}   /* other capType/dbdf: RM validates */
    local.cap_type=input.cap_type;
    pthread_mutex_lock(&lock);
    int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||
            !r->device_native||!r->subdevice_native||arg->object!=r->subdevice_guest)rc=22;
        else{
            struct nvg_rm_control q={.client=r->handle,.object=r->subdevice_native,
                .cmd=NVG_BUS_GPU_ATOMICS,.params=(uintptr_t)&local,.size=sizeof(local),.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->subdevice_native||
                q.cmd!=NVG_BUS_GPU_ATOMICS||q.flags||q.params!=(uintptr_t)&local||
                q.size!=sizeof(local)||q.status==UINT32_MAX))rc=5;
            if(!rc&&!q.status){
                if(local.cap_type!=input.cap_type||local.dbdf)rc=5;
                for(unsigned k=0;!rc&&k<13;k++){
                    if(local.op[k].supported>1)rc=5;
                    memset(local.op[k].pad,0,sizeof(local.op[k].pad));
                }
                if(!rc)rc=caps_copyout(arg->params,&local,sizeof(local));
            }
            if(!rc)arg->status=q.status;
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
static int worker_gid_info(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->flags||arg->size!=sizeof(struct nvg_gid_info))return 95;
    if(!arg->params)return 14;
    struct nvg_gid_info input,local={0};
    int rc=caps_copyin(&input,arg->params,sizeof(input));if(rc)return rc;
    if(input.index||(input.flags!=NVG_GID_FLAGS_ASCII&&input.flags!=NVG_GID_FLAGS_BINARY)){
        return generic_control(fd,arg);}   /* other index/flags: RM validates */
    local.flags=input.flags;
    pthread_mutex_lock(&lock);
    int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||
            !r->device_native||!r->subdevice_native||arg->object!=r->subdevice_guest)rc=22;
        else{
            struct nvg_rm_control q={.client=r->handle,.object=r->subdevice_native,
                .cmd=NVG_GPU_GID_INFO,.params=(uintptr_t)&local,.size=sizeof(local),.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->subdevice_native||
                q.cmd!=NVG_GPU_GID_INFO||q.flags||q.params!=(uintptr_t)&local||
                q.size!=sizeof(local)||q.status==UINT32_MAX))rc=5;
            if(!rc&&!q.status){
                if(local.index||local.flags!=input.flags)rc=5;
                else if(input.flags==NVG_GID_FLAGS_BINARY&&local.length!=16)rc=5;
                else if(input.flags==NVG_GID_FLAGS_ASCII&&(!local.length||local.length>sizeof(local.data)||
                    memcmp(local.data,"GPU-",4)||!memchr(local.data,0,local.length)))rc=5;
                if(!rc){
                    memset(local.data+local.length,0,sizeof(local.data)-local.length);
                    rc=caps_copyout(arg->params,&local,sizeof(local));
                }
            }
            if(!rc)arg->status=q.status;
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Inline scalar GPU information array. NVIDIA validates 1..73 entries
 * and indexes <73; allow only ordinary index type (no partition IDs).
 * RM's GSP forwarding may mark the reserved high bit internally;
 * only accept an otherwise identical index and restore caller's index. */
static int worker_gpu_info_v2(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->flags||arg->size!=sizeof(struct nvg_gpu_info_v2))return 95;
    if(!arg->params)return 14;
    struct nvg_gpu_info_v2 input,local={0};
    memcpy(&input,(const void*)(uintptr_t)arg->params,sizeof(input));
    if(!input.count||input.count>NVG_GPU_INFO_V2_MAX)return 22;
    local.count=input.count;
    for(unsigned k=0;k<input.count;k++){
        if(input.entries[k].index>=NVG_GPU_INFO_V2_MAX)return 95;
        local.entries[k].index=input.entries[k].index;
    }
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||
            !r->device_native||!r->subdevice_native||arg->object!=r->subdevice_guest)rc=22;
        else{
            struct nvg_rm_control q={.client=r->handle,.object=r->subdevice_native,
                .cmd=NVG_GPU_INFO_V2,.params=(uintptr_t)&local,.size=sizeof(local),.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->subdevice_native||
                q.cmd!=NVG_GPU_INFO_V2||q.flags||q.params!=(uintptr_t)&local||
                q.size!=sizeof(local)||q.status==UINT32_MAX))rc=5;
            if(!rc&&!q.status){
                if(local.count!=input.count)rc=5;
                for(unsigned k=0;!rc&&k<input.count;k++){
                    if((local.entries[k].index&0x7fffffffu)!=input.entries[k].index)rc=5;
                    else local.entries[k].index=input.entries[k].index;
                }
                if(!rc){
                    memset(local.entries+local.count,0,(NVG_GPU_INFO_V2_MAX-local.count)*sizeof(local.entries[0]));
                    memcpy((void*)(uintptr_t)arg->params,&local,sizeof(local));
                }
            }
            if(!rc)arg->status=q.status;
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Reviewed legacy controls use either a fixed inline buffer or one bounded
 * table. Do not forward guest pointers to the kernel. Both the outer
 * argument and nested table are copied using task VM on Darwin. */
static int caps_copyin(void *dst,uint64_t src,size_t n){
    if(!src||n>UINT64_MAX-src)return 14;
#ifdef __APPLE__
    mach_vm_size_t done=0;
    kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),src,n,(mach_vm_address_t)(uintptr_t)dst,&done);
    return kr==KERN_SUCCESS&&done==n?0:14;
#else
    memcpy(dst,(const void*)(uintptr_t)src,n);return 0;
#endif
}
static int caps_copyout(uint64_t dst,const void *src,size_t n){
    if(!dst||n>UINT64_MAX-dst)return 14;
#ifdef __APPLE__
    return mach_vm_write(mach_task_self(),dst,(vm_offset_t)(uintptr_t)src,(mach_msg_type_number_t)n)==KERN_SUCCESS?0:14;
#else
    memcpy((void*)(uintptr_t)dst,src,n);return 0;
#endif
}
static int worker_caps_command(uint32_t cmd){
    return cmd==NVG_DMA_CAPS||cmd==NVG_DMA_VA_CAPS||cmd==NVG_FB_CAPS_LEGACY||
        cmd==NVG_FIFO_CAPS_LEGACY||cmd==NVG_GR_CAPS_LEGACY||cmd==NVG_GR_INFO_LEGACY||cmd==NVG_HOST_CAPS_V2||cmd==NVG_FB_CAPS_V2;
}
static int worker_device_caps(nvg_vfd fd,struct nvg_rm_control *arg){
    union {struct nvg_dma_caps dma;struct nvg_va_caps va;struct nvg_count_pointer table;uint8_t host[3];} in={0},local={0};
    union {uint8_t bytes[63*8];struct nvg_info_pair pairs[63];} nested={0},indices={0};
    int dma=arg->cmd==NVG_DMA_CAPS,va=arg->cmd==NVG_DMA_VA_CAPS,gr=arg->cmd==NVG_GR_INFO_LEGACY,host=arg->cmd==NVG_HOST_CAPS_V2||arg->cmd==NVG_FB_CAPS_V2;
    size_t size=dma?sizeof(in.dma):va?sizeof(in.va):host?sizeof(in.host):sizeof(in.table),n=0;
    if(arg->flags||arg->size!=size)return 95;
    int rc=caps_copyin(&in,arg->params,size);
    if(rc)return rc;
    if(dma){
        if(in.dma.count!=8)return 95;
        local.dma.count=8;
    }else if(host){
        /* NV0080_CTRL_HOST_GET_CAPS_V2 / FB_GET_CAPS_V2: an inline 3-byte output table, nothing read from the guest's bytes */
    }else if(!va){
        unsigned expected=arg->cmd==NVG_FB_CAPS_LEGACY?3:arg->cmd==NVG_FIFO_CAPS_LEGACY?2:23;
        if(gr){
            if(!in.table.count||in.table.count>63)return 95;
            n=in.table.count*sizeof(struct nvg_info_pair);
        }else{
            if(in.table.count!=expected)return 95;
            n=expected;
        }
        if(!in.table.pointer||n>UINT64_MAX-in.table.pointer)return 14;
        /* No aliasing with the outer parameter block. */
        if(in.table.pointer<arg->params+size&&arg->params<in.table.pointer+n)return 22;
        if(gr){
            rc=caps_copyin(&indices,in.table.pointer,n);if(rc)return rc;
            for(unsigned k=0;k<in.table.count;k++){
                if(indices.pairs[k].index>=63)return 95;
                nested.pairs[k].index=indices.pairs[k].index;
            }
        }
        local.table.count=in.table.count;local.table.pointer=(uintptr_t)&nested;
    }
    pthread_mutex_lock(&lock);
    int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||
                !r->device_native||arg->object!=r->device_guest)rc=22;
        else if(va&&in.va.vaspace&&(!r->va_native||in.va.vaspace!=r->va_guest))rc=22;
        else{
            if(va)local.va.vaspace=in.va.vaspace?r->va_native:0;
            uint32_t native_va=va?local.va.vaspace:0;
            /* FB and FIFO have identical inline V2 results per NVIDIA
             * header; use these to avoid kernel-side nested pointers.
             * GR legacy controls retain their exact ABI and bounce buffer. */
            uint32_t cmd=arg->cmd;
            void *payload=&local;size_t bytes=size;
            if(cmd==NVG_FB_CAPS_LEGACY){cmd=0x801307u;payload=&nested;bytes=n;}
            if(cmd==NVG_FIFO_CAPS_LEGACY){cmd=0x801713u;payload=&nested;bytes=n;}
            struct nvg_rm_control q={.client=r->handle,.object=r->device_native,
                .cmd=cmd,.params=(uintptr_t)payload,.size=(uint32_t)bytes,.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->device_native||q.cmd!=cmd||
                q.flags||q.params!=(uintptr_t)payload||q.size!=bytes||q.status==UINT32_MAX))rc=5;
            if(!rc&&!q.status){
                if(host)rc=caps_copyout(arg->params,local.host,sizeof(local.host));
                else if(dma){
                    if(local.dma.count!=8)rc=5;
                    else rc=caps_copyout(arg->params,&local.dma,sizeof(local.dma));
                }else if(va){
                    if(local.va.vaspace!=native_va||!local.va.va_bits||local.va.va_bits>64||
                       local.va.formats>16)rc=5;
                    else{
                        local.va.vaspace=in.va.vaspace;local.va.pad=0;
                        rc=caps_copyout(arg->params,&local.va,sizeof(local.va));
                    }
                }else{
                    if(local.table.count!=in.table.count||local.table.pointer!=(uintptr_t)&nested)rc=5;
                    if(gr)for(unsigned k=0;!rc&&k<in.table.count;k++)
                        if(nested.pairs[k].index!=indices.pairs[k].index)rc=5;
                    if(!rc)rc=caps_copyout(in.table.pointer,&nested,n);
                    /* Count and pointer are inputs. Leave guest outer
                     * bytes intact, including padding and original pointer. */
                }
            }
            if(!rc)arg->status=q.status;
            else fprintf(stderr,"NVG_DEVICE_CAPS_REJECT cmd=0x%x native_cmd=0x%x rc=%d status=0x%x\n",arg->cmd,cmd,rc,q.status);
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* The reference's next read-only subdevice controls, checked against
 * NVIDIA 620.70.06 ctrl2080bus/fb/gpu/gr/tmr and ctrl0073system.
 * BUS_GET_INFO_V2 also has clear-counter indexes: these are deliberately
 * not forwarded. No arbitrary routes, handles or nested guest pointers. */
static int worker_extended_command(uint32_t cmd){
    return cmd==NVG_BUS_INFO_V2||cmd==NVG_FB_INFO_LEGACY||cmd==NVG_ECC_STATUS||
        cmd==NVG_SUB_GR_INFO||cmd==NVG_ZCULL_INFO||cmd==NVG_GLOBAL_SM_ORDER||
        cmd==NVG_DISPLAY_CAPS||cmd==NVG_TIMER_TIME||cmd==NVG_GR_GPC_MASK||cmd==NVG_GR_TPC_MASK||cmd==NVG_SUB_GR_CAPS_V2||cmd==NVG_CE_LCE_SHIM_INFO||cmd==NVG_GR_SM_ISSUE_RATE||cmd==NVG_GRMGR_FS_INFO;
}
static int worker_extended_query(nvg_vfd fd,struct nvg_rm_control *arg){
    union payload {struct nvg_bus_info_v2 bus;struct nvg_fb_info fb;
        struct nvg_count_pointer table;struct nvg_sub_gr_info gr;
        struct nvg_ecc_status ecc;struct nvg_sm_order sm;struct nvg_gpc_mask gpc;struct nvg_tpc_mask tpc;struct nvg_gr_caps_v2 grcaps;struct nvg_lce_shim shim;struct nvg_sm_issue_rate rate;struct nvg_gr_fs_info fs;
        uint32_t zcull[10];uint8_t display[2];uint64_t timer;} in={0},local={0};
    struct nvg_info_pair entries[128]={0},original[128]={0};
    uint32_t cmd=arg->cmd,native_cmd=cmd,count=0;
    size_t size=0,native_size=0,nested_bytes=0;
    uint64_t nested_ptr=0;
    switch(cmd){
        case NVG_BUS_INFO_V2:size=sizeof(in.bus);break;
        case NVG_FB_INFO_LEGACY:size=sizeof(in.table);break;
        case NVG_SUB_GR_INFO:size=sizeof(in.gr);break;
        case NVG_ECC_STATUS:size=sizeof(in.ecc);break;
        case NVG_GLOBAL_SM_ORDER:size=sizeof(in.sm);break;
        case NVG_ZCULL_INFO:size=sizeof(in.zcull);break;
        case NVG_DISPLAY_CAPS:size=sizeof(in.display);break;
        case NVG_TIMER_TIME:size=sizeof(in.timer);break;
        case NVG_GR_GPC_MASK:size=sizeof(in.gpc);break;
        case NVG_GR_TPC_MASK:size=sizeof(in.tpc);break;
        case NVG_SUB_GR_CAPS_V2:size=sizeof(in.grcaps);break;
        case NVG_CE_LCE_SHIM_INFO:size=sizeof(in.shim);break;
        case NVG_GR_SM_ISSUE_RATE:size=sizeof(in.rate);break;
        case NVG_GRMGR_FS_INFO:size=sizeof(in.fs);break;
        default:return 95;
    }
    if(arg->flags||arg->size!=size)return 95;
    int rc=caps_copyin(&in,arg->params,size);
    if(rc)return rc;
    native_size=size;
    if(cmd==NVG_BUS_INFO_V2){
        count=in.bus.count;
        if(!count||count>52)return 22;
        local.bus.count=count;
        for(unsigned k=0;k<count;k++){
            uint32_t x=in.bus.entries[k].index;
            if(x>=52||(x>=0x20&&x<=0x23)||(x>=0x28&&x<=0x2b)){
                fprintf(stderr,"NVG_BUS_INFO_INDEX_REFUSED slot=%u index=0x%x count=%u\n",k,x,count);
                return 95;
            }
            local.bus.entries[k].index=x;
        }
    }else if(cmd==NVG_FB_INFO_LEGACY||cmd==NVG_SUB_GR_INFO){
        count=cmd==NVG_FB_INFO_LEGACY?in.table.count:in.gr.count;
        nested_ptr=cmd==NVG_FB_INFO_LEGACY?in.table.pointer:in.gr.pointer;
        if(!count||count>(cmd==NVG_FB_INFO_LEGACY?128u:63u))return 95;
        nested_bytes=count*sizeof(entries[0]);
        if(!nested_ptr||nested_bytes>UINT64_MAX-nested_ptr)return 14;
        if(nested_ptr<arg->params+size&&arg->params<nested_ptr+nested_bytes)return 22;
        rc=caps_copyin(original,nested_ptr,nested_bytes);if(rc)return rc;
        for(unsigned k=0;k<count;k++){
            uint32_t x=original[k].index;
            if(x>(cmd==NVG_FB_INFO_LEGACY?0x44u:0x3eu)){
                fprintf(stderr,"NVG_EXTENDED_INDEX_REFUSED cmd=0x%x slot=%u index=0x%x\n",cmd,k,x);return 95;
            }
            entries[k].index=x;
        }
        if(cmd==NVG_FB_INFO_LEGACY){
            native_cmd=NVG_FB_INFO_V2;native_size=sizeof(local.fb);local.fb.count=count;
            for(unsigned k=0;k<count;k++)local.fb.entries[k].index=entries[k].index;
        }else{
            if(in.gr.route.flags||in.gr.route.route)return 95;
            local.gr.count=count;local.gr.pointer=(uintptr_t)entries;
        }
    }else if(cmd==NVG_ECC_STATUS){
        if(in.ecc.flags>1||in.ecc.route.flags||in.ecc.route.route)return 95;
        local.ecc.flags=in.ecc.flags;
    }else if(cmd==NVG_GLOBAL_SM_ORDER){
        if(in.sm.route.flags||in.sm.route.route)return 95;
    }else if(cmd==NVG_GR_GPC_MASK){
        /* libcuda's cuInit (RTX 5050, 2026-12-03): default route only */
        if(in.gpc.route.flags||in.gpc.route.route)return 95;
    }else if(cmd==NVG_GR_TPC_MASK){
        if(in.tpc.route.flags||in.tpc.route.route||in.tpc.gpc>=32)return 95;
        local.tpc.gpc=in.tpc.gpc;
    }else if(cmd==NVG_SUB_GR_CAPS_V2){
        if(in.grcaps.route.flags||in.grcaps.route.route||in.grcaps.populated)return 95;
    }else if(cmd==NVG_CE_LCE_SHIM_INFO){
        if(!NVG_ENGINE_IS_COPY(in.shim.engine)){fprintf(stderr,"NVG_LCE_SHIM_REFUSED engine=0x%x\n",in.shim.engine);return 95;}
        local.shim.engine=in.shim.engine;
    }else if(cmd==NVG_GR_SM_ISSUE_RATE){
        if(in.rate.route.flags||in.rate.route.route)return 95;
    }else if(cmd==NVG_GRMGR_FS_INFO){
        /* only the query types and their GPC id inputs reach RM; everything else goes as zero */
        count=in.fs.count;
        if(!count||count>NVG_GRMGR_FS_MAX)return 22;
        local.fs.count=in.fs.count;
        for(unsigned k=0;k<count;k++){
            uint16_t t=in.fs.q[k].type;
            int gpc=t==2||t==3||t==4||t==10;
            if((t!=1&&t!=6&&t!=11&&!gpc)||(gpc&&in.fs.q[k].data[0]>=32)){
                return generic_control(fd,arg);   /* other query types: RM validates (inline, no handles) */
            }
            local.fs.q[k].type=t;if(gpc)local.fs.q[k].data[0]=in.fs.q[k].data[0];
        }
    }
    pthread_mutex_lock(&lock);
    int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        int display=cmd==NVG_DISPLAY_CAPS;
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||
            !r->device_native||!(display?r->display_native:r->subdevice_native)||
            arg->object!=(display?r->display_guest:r->subdevice_guest))rc=22;
        else{
            uint32_t obj=display?r->display_native:r->subdevice_native;
            struct nvg_rm_control q={.client=r->handle,.object=obj,.cmd=native_cmd,
                .params=(uintptr_t)&local,.size=(uint32_t)native_size,.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=obj||q.cmd!=native_cmd||
                q.flags||q.params!=(uintptr_t)&local||q.size!=native_size||q.status==UINT32_MAX))rc=5;
            if(!rc&&!q.status){
                if(cmd==NVG_BUS_INFO_V2){
                    if(local.bus.count!=count)rc=5;
                    for(unsigned k=0;!rc&&k<count;k++)if(local.bus.entries[k].index!=in.bus.entries[k].index)rc=5;
                    if(!rc)memset(local.bus.entries+count,0,(52-count)*sizeof(local.bus.entries[0]));
                }else if(cmd==NVG_FB_INFO_LEGACY){
                    if(local.fb.count!=count)rc=5;
                    for(unsigned k=0;!rc&&k<count;k++){
                        if(local.fb.entries[k].index!=original[k].index)rc=5;
                        else entries[k].data=local.fb.entries[k].data;
                    }
                }else if(cmd==NVG_SUB_GR_INFO){
                    if(local.gr.count!=count||local.gr.pointer!=(uintptr_t)entries||
                       local.gr.route.flags||local.gr.route.route)rc=5;
                    for(unsigned k=0;!rc&&k<count;k++)if(entries[k].index!=original[k].index)rc=5;
                }else if(cmd==NVG_ECC_STATUS){
                    if(local.ecc.flags!=in.ecc.flags||local.ecc.route.flags||local.ecc.route.route||local.ecc.fatal>1)rc=5;
                    local.ecc.pad=0;local.ecc.route.pad=0;
                }else if(cmd==NVG_GLOBAL_SM_ORDER){
                    if(local.sm.num_sm>512||local.sm.num_tpc>512||local.sm.route.flags||local.sm.route.route)rc=5;
                    local.sm.pad=0;local.sm.route.pad=0;
                }else if(cmd==NVG_GR_GPC_MASK){
                    if(!local.gpc.mask||local.gpc.route.flags||local.gpc.route.route)rc=5;
                    local.gpc.pad=0;local.gpc.route.pad=0;
                }else if(cmd==NVG_GR_TPC_MASK){
                    if(local.tpc.gpc!=in.tpc.gpc||local.tpc.route.flags||local.tpc.route.route)rc=5;
                    local.tpc.route.pad=0;
                }else if(cmd==NVG_SUB_GR_CAPS_V2){
                    if(local.grcaps.populated!=1||local.grcaps.route.flags||local.grcaps.route.route)rc=5;
                    local.grcaps.pad=0;local.grcaps.route.pad=0;memset(local.grcaps.pad2,0,sizeof(local.grcaps.pad2));
                }else if(cmd==NVG_CE_LCE_SHIM_INFO){
                    if(local.shim.engine!=in.shim.engine||local.shim.shim>=64||local.shim.local>=64)rc=5;
                }else if(cmd==NVG_GR_SM_ISSUE_RATE){
                    if(local.rate.route.flags||local.rate.route.route)rc=5;
                    for(unsigned k=0;!rc&&k<9;k++)if(local.rate.rate[k]>6)rc=5;
                    local.rate.route.pad=0;memset(local.rate.pad,0,sizeof(local.rate.pad));
                }else if(cmd==NVG_GRMGR_FS_INFO){
                    /* RM keeps each query's type and input; the answer is one u32 after any input; the rest is zeroed */
                    if(local.fs.count!=count)rc=5;
                    memset(local.fs.reserved,0,sizeof(local.fs.reserved));
                    for(unsigned k=0;!rc&&k<count;k++){
                        struct nvg_gr_fs_query *x=&local.fs.q[k];
                        int gpc=x->type==2||x->type==3||x->type==4||x->type==10;
                        if(x->type!=in.fs.q[k].type||(gpc&&x->data[0]!=in.fs.q[k].data[0]))rc=5;
                        memset(x->reserved,0,sizeof(x->reserved));
                        x->data[2]=0;if(!gpc)x->data[1]=0;
                    }
                    if(!rc)memset(local.fs.q+count,0,(NVG_GRMGR_FS_MAX-count)*sizeof(local.fs.q[0]));
                }
                if(!rc)rc=nested_bytes?caps_copyout(nested_ptr,entries,nested_bytes):caps_copyout(arg->params,&local,size);
            }
            if(!rc)arg->status=q.status;
            else fprintf(stderr,"NVG_EXTENDED_QUERY_REJECT cmd=0x%x native_cmd=0x%x rc=%d status=0x%x\n",cmd,native_cmd,rc,q.status);
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Fixed-layout, read-only initialization queries from Linux reference.
 * No private BINAPI selector or PERF_BOOST forwarding. */
static int worker_engine_query(nvg_vfd fd,struct nvg_rm_control *arg){
    union {struct nvg_engine_partners partners;struct nvg_ce_caps_v2 ce;struct nvg_ce_pce_mask mask;uint8_t persistent;} in={0},out={0};
    size_t size=arg->cmd==NVG_ENGINE_PARTNERS?sizeof(in.partners):
        arg->cmd==NVG_CE_CAPS_V2?sizeof(in.ce):arg->cmd==NVG_CE_PCE_MASK?sizeof(in.mask):1;
    if(arg->flags||arg->size!=size)return 95;
    int rc=caps_copyin(&in,arg->params,size);if(rc)return rc;
    if(arg->cmd==NVG_ENGINE_PARTNERS){
        if(in.partners.engine>=0x54||!in.partners.cls||in.partners.runqueue>3)return 95;
        out.partners.engine=in.partners.engine;out.partners.cls=in.partners.cls;out.partners.runqueue=in.partners.runqueue;
    }else if(arg->cmd==NVG_CE_CAPS_V2||arg->cmd==NVG_CE_PCE_MASK){
        if(!in.mask.engine||in.mask.engine>=0x54)return 95;
        out.mask.engine=in.mask.engine;
    }
    pthread_mutex_lock(&lock);int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->subdevice_native||arg->object!=r->subdevice_guest)rc=22;
        else{
            struct nvg_rm_control q={.client=r->handle,.object=r->subdevice_native,.cmd=arg->cmd,.params=(uintptr_t)&out,.size=(uint32_t)size,.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->subdevice_native||q.cmd!=arg->cmd||q.flags||q.params!=(uintptr_t)&out||q.size!=size||q.status==UINT32_MAX))rc=5;
            if(!rc&&!q.status){
                if(arg->cmd==NVG_ENGINE_PARTNERS){
                    if(out.partners.engine!=in.partners.engine||out.partners.cls!=in.partners.cls||out.partners.runqueue!=in.partners.runqueue||out.partners.count>32)rc=5;
                    else{for(unsigned k=0;k<out.partners.count;k++)if(out.partners.ids[k]>=0x54)rc=5;
                        memset(out.partners.ids+out.partners.count,0,(32-out.partners.count)*sizeof(uint32_t));}
                }else if(arg->cmd==NVG_VIDMEM_PERSISTENCE){if(out.persistent>1)rc=5;}
                else if(out.mask.engine!=in.mask.engine)rc=5;
                if(arg->cmd==NVG_CE_CAPS_V2)memset(out.ce.pad,0,sizeof(out.ce.pad));
                if(!rc)rc=caps_copyout(arg->params,&out,size);
            }
            if(!rc)arg->status=q.status;
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* X5/R2: NV2081 (BINAPI, the unprivileged class; 2082 is the privileged one) controls on this client's own BINAPI
 * object. On Linux they go to RM untouched (escape.c), and the reference forwards RM_CONTROL with only the client's
 * ownership checked. Norma (Isaac 18-dic): the NVIDIA driver decides. Every payload goes to RM as a bounded local copy
 * (RM's own copy limit), with only the BINAPI object translated; RM validates the payload (cuc13: libcuda's 0x20810108,
 * 1376 bytes, was refused here with 95). */
static struct discovery_subres *find_subres(struct discovery_root *r,uint32_t guest);
#define NVG_BINAPI_PARAMS_MAX (2u<<20)   /* RMAPI_PARAM_COPY_MAX_PARAMS_SIZE: RM's own limit for a control's parameters */
static int worker_binapi_query(nvg_vfd fd,struct nvg_rm_control *arg){
    const uint32_t size=arg->size;
    if(arg->flags||!size)return 95;
    if(size>NVG_BINAPI_PARAMS_MAX)return 22;
    if(!arg->params)return 14;
    unsigned char *local=calloc(1,size);if(!local)return 12;
    int rc=caps_copyin(local,arg->params,size);if(rc){free(local);return rc;}
    pthread_mutex_lock(&lock);int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];struct discovery_root *r=find_discovery_root(o,arg->client);
        struct discovery_subres *b=r?find_subres(r,arg->object):NULL;
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!b||b->cls!=NVG_RM_BINAPI)rc=22;
        else{
            struct nvg_rm_control q={.client=r->handle,.object=b->native,.cmd=arg->cmd,.params=(uintptr_t)local,.size=size,.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=b->native||q.cmd!=arg->cmd||q.flags||q.params!=(uintptr_t)local||q.size!=size||q.status==UINT32_MAX))rc=5;
            if(!rc&&!q.status)rc=caps_copyout(arg->params,local,size);
            if(!rc)arg->status=q.status;
            fprintf(stderr,"NVG_BINAPI_NATIVE cmd=0x%x size=%u rc=%d status=0x%x\n",arg->cmd,size,rc,q.status);
        }
    }
    pthread_mutex_unlock(&lock);free(local);return rc;
}
/* X7: NV2080_CTRL_CMD_FIFO_DISABLE_CHANNELS (ctrl2080fifo.h, 536 bytes): the ICD disables/enables its own channels by
 * (hClient, hChannel). RM takes it from any client for channels it may reach; here every pair must be a channel of a
 * root of this process, and is sent as RM's names (clients are the same in both namespaces). pRunlistPreemptEvent is a
 * kernel-client pointer and must be NULL. The rest goes to RM as asked. */
static struct discovery_channel *worker_find_channel(struct discovery_root *r,uint32_t h);
struct nvg_fifo_disable {uint8_t disable,pad[3];uint32_t count;uint8_t only_sched,rewind,pad2[6];uint64_t event;uint32_t clients[64],channels[64];};
_Static_assert(sizeof(struct nvg_fifo_disable)==536&&offsetof(struct nvg_fifo_disable,event)==16&&offsetof(struct nvg_fifo_disable,channels)==280,"FIFO_DISABLE_CHANNELS");
static int worker_fifo_disable(nvg_vfd fd,struct nvg_rm_control *arg){
    struct nvg_fifo_disable in,p;
    if(arg->flags||arg->size!=sizeof(in))return 95;
    if(!arg->params)return 14;
    int rc=caps_copyin(&in,arg->params,sizeof(in));if(rc)return rc;
    if(in.count>64||in.event||in.disable>1||in.only_sched>1||in.rewind>1)return 95;
    pthread_mutex_lock(&lock);int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->subdevice_native||arg->object!=r->subdevice_guest)rc=22;
        else{
            memset(&p,0,sizeof(p));p.disable=in.disable;p.count=in.count;p.only_sched=in.only_sched;p.rewind=in.rewind;rc=0;
            for(uint32_t k=0;k<in.count&&!rc;k++){
                struct discovery_root *cr=find_discovery_root(o,in.clients[k]);
                struct discovery_channel *ch=cr?worker_find_channel(cr,in.channels[k]):NULL;
                if(!ch){fprintf(stderr,"NVG_FIFO_DISABLE_REFUSED slot=%u client=0x%x channel=0x%x reason=not_own_channel\n",k,in.clients[k],in.channels[k]);rc=22;}
                else{p.clients[k]=cr->handle;p.channels[k]=ch->native;}
            }
            if(!rc){
                struct nvg_rm_control q={.client=r->handle,.object=r->subdevice_native,.cmd=arg->cmd,.params=(uintptr_t)&p,.size=sizeof(p),.status=UINT32_MAX};
                rc=root_discovery(context,o->cookie,&q);
                if(!rc&&(q.client!=r->handle||q.object!=r->subdevice_native||q.cmd!=arg->cmd||q.flags||q.params!=(uintptr_t)&p||q.size!=sizeof(p)||q.status==UINT32_MAX))rc=5;
                if(!rc)arg->status=q.status;   /* nothing is written back: the control has no outputs */
                fprintf(stderr,"NVG_FIFO_DISABLE_NATIVE disable=%u count=%u rc=%d status=0x%x\n",in.disable,in.count,rc,q.status);
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
static int subdevice_query(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->cmd==0x2080110bu)return worker_fifo_disable(fd,arg);
    if((arg->cmd>>16)==0x2081u)return worker_binapi_query(fd,arg);
    if(arg->cmd==NVG_ENGINE_PARTNERS||arg->cmd==NVG_CE_CAPS_V2||arg->cmd==NVG_CE_PCE_MASK||arg->cmd==NVG_VIDMEM_PERSISTENCE)return worker_engine_query(fd,arg);
    if(worker_extended_command(arg->cmd))return worker_extended_query(fd,arg);
    if(worker_caps_command(arg->cmd))return worker_device_caps(fd,arg);
    if(arg->cmd==NVG_GPU_INFO_V2)return worker_gpu_info_v2(fd,arg);
    if(arg->cmd==NVG_GPU_GID_INFO)return worker_gid_info(fd,arg);
    if(arg->cmd==NVG_BUS_GPU_ATOMICS)return worker_gpu_atomics(fd,arg);
    int extra=worker_readonly_slot(arg->cmd);
    if(extra>=0)return worker_readonly_query(fd,arg,extra);
    if(arg->cmd==0x20808159u)return worker_status_only(fd,arg);
    if(worker_encoder_size(arg->cmd))return worker_encoder(fd,arg);
    if(arg->cmd==0x20800145u||arg->cmd==0x20800146u)return worker_reservation(fd,arg);
    union {struct nvg_arch_info arch;struct nvg_gpu_name name;struct nvg_fb_info fb;struct nvg_engine_list engines;struct nvg_class_list classes;} local;
    memset(&local,0,sizeof(local));
    size_t size;
    switch(arg->cmd){
        case NVG_ARCH_INFO:size=sizeof(local.arch);break;
        case NVG_GPU_NAME:size=sizeof(local.name);break;
        case NVG_FB_INFO_V2:size=sizeof(local.fb);break;
        case NVG_ENGINE_LIST:size=sizeof(local.engines);break;
        case NVG_CLASS_LIST:size=sizeof(local.classes);break;
        default:return generic_control(fd,arg);
    }
    if(arg->flags||arg->size!=size)return 95;
    if(!arg->params)return 14;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        /* Stage 97: the worker uses guest handles, the standalone probe
         * uses native handles. Share only the reviewed read-only schemas. */
        int worker=root_discovery!=NULL;
        struct discovery_root *r=worker?find_discovery_root(o,arg->client):NULL;
        nvg_gpu_info_fn query=worker?root_discovery:gpu_info;
        int device_query=arg->cmd==NVG_CLASS_LIST;
        uint32_t client=worker?(r?r->handle:0):o->root;
        uint32_t native=worker?(r?(device_query?r->device_native:r->subdevice_native):0):
            (device_query?o->device_obj:o->subdevice_obj);
        uint32_t guest=worker?(r?(device_query?r->device_guest:r->subdevice_guest):0):native;
        if(o->device)rc=25;
        else if(!query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!worker&&(arg->cmd==NVG_ENGINE_LIST||arg->cmd==NVG_CLASS_LIST)&&!dma_map)rc=95;
        else if(worker&&(!register_query||!r||!root_access(r)||!r->numa_known||!o->card_known||
                         !r->device_native||(!device_query&&!r->subdevice_native)))rc=22;
        else if(!worker&&!o->subdevice_obj)rc=22;
        else if(!client||!native||!guest||arg->client!=client||arg->object!=guest)rc=22;
        else{
            rc=0;
            const void *input=(const void*)(uintptr_t)arg->params;
            uint32_t indices[NVG_FB_MAX]={0},count=0;
            if(arg->cmd==NVG_GPU_NAME){
                uint32_t flags;memcpy(&flags,input,sizeof(flags));
                if(flags)rc=95;
            }else if(arg->cmd==NVG_FB_INFO_V2){
                struct nvg_fb_info request;
                memcpy(&request,input,sizeof(request));
                count=request.count;
                if(!count||count>NVG_FB_MAX)rc=22;
                else{
                    local.fb.count=count;
                    for(uint32_t j=0;j<count;j++){
                        indices[j]=request.entries[j].index;
                        if(!fb_index_allowed(indices[j])){fprintf(stderr,"NVG_FB_INFO_REFUSED_INDEX index=0x%x slot=%u count=%u all=",indices[j],j,count);
                            for(uint32_t m=0;m<count;m++){fprintf(stderr,"%s0x%x",m?",":"",request.entries[m].index);}fputc('\n',stderr);rc=95;break;}
                        local.fb.entries[j].index=indices[j];
                    }
                }
            }
            if(!rc){
                uint32_t object=native;
                struct nvg_rm_control q={.client=client,.object=object,.cmd=arg->cmd,
                    .params=(uintptr_t)&local,.size=(uint32_t)size,.status=UINT32_MAX};
                uint64_t pointer=q.params;
                rc=query(context,o->cookie,&q);
                if(!rc&&(q.client!=client||q.object!=object||q.cmd!=arg->cmd||
                         q.flags||q.params!=pointer||q.size!=size||q.status==UINT32_MAX))rc=5;
                if(!rc&&!q.status){
                    if(arg->cmd==NVG_GPU_NAME&&
                       (local.name.flags||!local.name.name[0]||!memchr(local.name.name,0,sizeof(local.name.name))))rc=5;
                    else if(arg->cmd==NVG_ARCH_INFO){
                        if(!local.arch.architecture)rc=5;
                        memset(local.arch.pad,0,sizeof(local.arch.pad));
                    }else if(arg->cmd==NVG_ENGINE_LIST){
                        if(!local.engines.count||local.engines.count>NVG_ENGINE_MAX)rc=5;
                        else{
                            int found=0;
                            for(uint32_t j=0;j<local.engines.count;j++){
                                if(!local.engines.ids[j]||local.engines.ids[j]>=NVG_ENGINE_MAX){rc=5;break;}
                                if(local.engines.ids[j]==NVG_ENGINE_GRAPHICS)found=1;
                            }
                            if(!rc&&worker){memset(r->engine_ids,0,sizeof(r->engine_ids));for(unsigned k=0;k<local.engines.count;k++)r->engine_ids[local.engines.ids[k]]=1;}
                            if(!rc&&!worker)o->graphics_known=found;
                            memset(local.engines.ids+local.engines.count,0,(NVG_ENGINE_MAX-local.engines.count)*sizeof(uint32_t));
                        }
                    }else if(arg->cmd==NVG_CLASS_LIST){
                        if(!local.classes.count||local.classes.count>NVG_CLASS_MAX)rc=5;
                        else{
                            int tsg=0,ctx=0,channel=0,usermode=0;uint32_t engine_mask=0;
                            for(uint32_t j=0;j<local.classes.count;j++){
                                if(local.classes.ids[j]==NVG_RM_TSG)tsg=1;
                                if(local.classes.ids[j]==NVG_RM_CTXSHARE)ctx=1;
                                if(local.classes.ids[j]==NVG_RM_GPFIFO)channel|=1;
                                if(local.classes.ids[j]==NVG_RM_GPFIFO_A)channel|=2;
                                if(local.classes.ids[j]==NVG_RM_USERMODE)usermode=1;
                                if(local.classes.ids[j]==NVG_RM_COPY)engine_mask|=1u;
                                if(local.classes.ids[j]==NVG_RM_2D)engine_mask|=2u;
                                if(local.classes.ids[j]==NVG_RM_3D)engine_mask|=4u;
                                if(local.classes.ids[j]==NVG_RM_COMPUTE)engine_mask|=8u;
                                if(local.classes.ids[j]==0x9072u)engine_mask|=16u;
                                if(local.classes.ids[j]==0xcd40u)engine_mask|=32u;
                                if(local.classes.ids[j]==NVG_RM_OFA)engine_mask|=64u;
                                if(local.classes.ids[j]==NVG_RM_NVDEC)engine_mask|=128u;
                                if(local.classes.ids[j]==NVG_RM_NVENC)engine_mask|=256u;
                            }
                            if(worker){r->tsg_known=tsg;r->ctx_known=ctx;r->channel_known=channel;r->engine_known=engine_mask;}
                            if(!worker){o->tsg_known=tsg;o->ctx_known=ctx;o->channel_known=channel&1;o->usermode_known=usermode;o->engine_known=engine_mask;}
                            memset(local.classes.ids+local.classes.count,0,(NVG_CLASS_MAX-local.classes.count)*sizeof(uint32_t));
                        }
                    }else if(arg->cmd==NVG_FB_INFO_V2){
                        if(local.fb.count!=count)rc=5;
                        for(uint32_t j=0;!rc&&j<count;j++)if(local.fb.entries[j].index!=indices[j])rc=5;
                        memset(local.fb.entries+count,0,(NVG_FB_MAX-count)*sizeof(local.fb.entries[0]));
                    }
                }
                if(!worker&&(rc||q.status)){
                    if(arg->cmd==NVG_ENGINE_LIST)o->graphics_known=0;
                    if(arg->cmd==NVG_CLASS_LIST){o->tsg_known=o->ctx_known=o->channel_known=o->usermode_known=0;o->engine_known=0;}
                }
                if(!rc){
                    if(!q.status)memcpy((void*)(uintptr_t)arg->params,&local,size);
                    arg->status=q.status;
                }
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* The only new mutable channel controls are typed and restricted to the
 * owned, delayed-scheduling graphics channel. No enable or doorbell path. */
static int worker_channel_command(nvg_vfd fd,struct nvg_rm_control *arg);
static int worker_sem_control(nvg_vfd fd,struct nvg_rm_control *arg);
static int worker_mapper_submit(nvg_vfd fd,struct nvg_rm_control *arg);
static int worker_zcull_bind(nvg_vfd fd,struct nvg_rm_control *arg);
static int worker_preemption_mode(nvg_vfd fd,struct nvg_rm_control *arg);
static int worker_ctx_buffer_size(nvg_vfd fd,struct nvg_rm_control *arg);
static const char *handle_kind(struct discovery_root *r,uint32_t h);
static struct discovery_heap_extra *worker_heap(struct discovery_root *r,uint32_t h);
static int worker_event_notification(nvg_vfd fd,struct nvg_rm_control *arg);
static int worker_event_trigger_fifo(nvg_vfd fd,struct nvg_rm_control *arg);
static int worker_tsg_schedule(nvg_vfd fd,struct nvg_rm_control *arg);
static int channel_control(nvg_vfd fd,struct nvg_rm_control *arg){
    if(root_discovery)return worker_channel_command(fd,arg);
    if(arg->flags||arg->size!=sizeof(struct nvg_channel_control_word))return 95;
    if(!arg->params)return 14;
    struct nvg_channel_control_word input;
    memcpy(&input,(const void*)(uintptr_t)arg->params,sizeof(input));
    uint32_t expected=arg->cmd==NVG_CHANNEL_BIND?NVG_ENGINE_GRAPHICS:
        arg->cmd==NVG_CHANNEL_TOKEN_INDEX?NVG_CHANNEL_DEFAULT_TOKEN_INDEX:0;
    if(input.value!=expected)return 95;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        if(o->device)rc=25;
        else if(!gpu_info||!dma_map)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!o->channel_obj||arg->client!=o->root||arg->object!=o->channel_obj)rc=22;
        else if(arg->cmd==NVG_CHANNEL_BIND&&o->channel_bound)rc=16;
        else if(arg->cmd!=NVG_CHANNEL_BIND&&!o->channel_bound)rc=22;
        else if(arg->cmd==NVG_CHANNEL_TOKEN_INDEX&&o->channel_token_index)rc=16;
        else{
            struct nvg_channel_control_word word={expected};
            struct nvg_rm_control q={.client=o->root,.object=o->channel_obj,.cmd=arg->cmd,
                .params=(uintptr_t)&word,.size=sizeof(word),.status=UINT32_MAX};
            uint64_t pointer=q.params;
            rc=gpu_info(context,o->cookie,&q);
            if(!rc&&(q.client!=o->root||q.object!=o->channel_obj||q.cmd!=arg->cmd||
                q.flags||q.params!=pointer||q.size!=sizeof(word)||q.status==UINT32_MAX||
                (!q.status&&arg->cmd!=NVG_CHANNEL_TOKEN&&word.value!=expected)))rc=5;
            if(rc)NVG_UNCERTAIN(o);
            else{
                if(!q.status){
                    if(arg->cmd==NVG_CHANNEL_BIND)o->channel_bound=1;
                    if(arg->cmd==NVG_CHANNEL_TOKEN_INDEX)o->channel_token_index=1;
                    if(arg->cmd==NVG_CHANNEL_TOKEN){o->channel_token_seen=1;o->token_word=word.value;memcpy((void*)(uintptr_t)arg->params,&word,sizeof(word));}
                }
                arg->status=q.status;
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Exact empty-channel runlist lifecycle. No producer/doorbell path exists.
 * Scheduling is legal only after both fresh allocations were zero-verified
 * and the owned delayed channel was bound and returned a work token. */
static int channel_schedule(nvg_vfd fd,struct nvg_rm_control *arg){
    if(root_discovery)return worker_channel_command(fd,arg);
    if(arg->flags||arg->size!=sizeof(struct nvg_channel_schedule))return 95;
    if(!arg->params)return 14;
    struct nvg_channel_schedule input;
    memcpy(&input,(const void*)(uintptr_t)arg->params,sizeof(input));
    if(input.enable>1||input.skip_submit||input.skip_enable)return 95;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        if(o->device)rc=25;
        else if(!gpu_info||!dma_map||!zero_memory)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!o->channel_obj||arg->client!=o->root||arg->object!=o->channel_obj)rc=22;
        else if(!o->channel_bound||!o->channel_token_seen||!o->sys_zero||!o->local_zero)rc=22;
        else if(input.enable==o->channel_scheduled)rc=16;
        else{
            struct nvg_channel_schedule payload={input.enable,0,0};
            struct nvg_rm_control q={.client=o->root,.object=o->channel_obj,.cmd=NVG_CHANNEL_SCHEDULE,
                .params=(uintptr_t)&payload,.size=sizeof(payload),.status=UINT32_MAX};
            uint64_t pointer=q.params;
            rc=gpu_info(context,o->cookie,&q);
            if(!rc&&(q.client!=o->root||q.object!=o->channel_obj||q.cmd!=NVG_CHANNEL_SCHEDULE||
                q.flags||q.params!=pointer||q.size!=sizeof(payload)||q.status==UINT32_MAX||
                (!q.status&&memcmp(&payload,&input,sizeof(payload)))))rc=5;
            if(rc)NVG_UNCERTAIN(o);
            else{
                if(!q.status)o->channel_scheduled=input.enable;
                arg->status=q.status;
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Additional read-only controls on the existing root-only profile.
 * No child allocation callback or raw user-selected escape is enabled. */
int nvg_vfd_enable_root_discovery(nvg_gpu_info_fn fn){
    pthread_mutex_lock(&lock);
    int rc=(!ready||!root_alloc||!card_query||gpu_info||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&root_discovery)rc=16;
    if(!rc)root_discovery=fn;
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_enable_worker_dma(nvg_dma_map_fn bind,nvg_dma_unmap_fn unbind){
    pthread_mutex_lock(&lock);
    int rc=(!ready||!root_discovery||!register_query||!bind||!unbind)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&(dma_map||dma_unmap))rc=16;
    if(!rc){dma_map=bind;dma_unmap=unbind;}
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_enable_heap(nvg_heap_fn fn){
    pthread_mutex_lock(&lock);
    int rc=(!ready||!root_discovery||!register_query||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&heap_query)rc=16;
    if(!rc)heap_query=fn;
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_enable_legacy_local(nvg_legacy_local_fn fn){
    pthread_mutex_lock(&lock);
    int rc=(!ready||!root_discovery||!register_query||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&legacy_local_query)rc=16;
    if(!rc)legacy_local_query=fn;
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_enable_os_descriptor(nvg_legacy_local_fn fn){
    pthread_mutex_lock(&lock);
    int rc=(!ready||!root_discovery||!register_query||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&os_descriptor_query)rc=16;
    if(!rc)os_descriptor_query=fn;
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_enable_system_memory(nvg_legacy_local_fn fn){
    pthread_mutex_lock(&lock);
    int rc=(!ready||!root_discovery||!register_query||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&system_memory_query)rc=16;
    if(!rc)system_memory_query=fn;
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_enable_persistent_map(nvg_pmap_start_fn start,nvg_pmap_update_fn update,nvg_pmap_end_fn end){
    pthread_mutex_lock(&lock);
    int rc=(!ready||!root_discovery||!register_query||!start||!update||!end)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&pmap_start)rc=16;
    if(!rc){pmap_start=start;pmap_update=update;pmap_end=end;}
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_enable_va_dup(nvg_dup_fn fn){
    pthread_mutex_lock(&lock);
    int rc=(!ready||!root_discovery||!register_query||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&va_dup)rc=16;
    if(!rc)va_dup=fn;
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_enable_rm_share(nvg_share_fn fn){
    pthread_mutex_lock(&lock);
    int rc=(!ready||!root_discovery||!register_query||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&rm_share)rc=16;
    if(!rc)rm_share=fn;
    pthread_mutex_unlock(&lock);return rc;
}
static int validate_ids(const uint32_t *ids,uint32_t gpu,unsigned *count){
    unsigned n=0;
    while(n<NVG_GPU_IDS_MAX&&ids[n]!=NVG_GPU_INVALID_ID){
        if(ids[n]!=gpu||n)return 5;
        n++;
    }
    for(unsigned i=n;i<NVG_GPU_IDS_MAX;i++)if(ids[i]!=NVG_GPU_INVALID_ID)return 5;
    *count=n;return 0;
}
static struct discovery_root *find_discovery_root(struct object *o,uint32_t handle){
    if(handle)for(unsigned k=0;k<o->roots_hw;k++)
        if(o->roots[k].handle==handle)return &o->roots[k];
    return NULL;
}
static int discover_root(nvg_vfd fd,struct nvg_rm_control *arg){
    union {struct nvg_gpu_probed_ids probed;struct nvg_gpu_attached_ids attached;
           struct nvg_gpu_pci_info pci;struct nvg_gpu_info info;struct nvg_gpu_attach_ids attach;struct nvg_gpu_active_ids active;struct nvg_gpu_init_status init;struct nvg_gpu_device_ids devices;struct nvg_gpu_uuid uuid;struct nvg_gsync_ids gsync;struct nvg_cpu_info cpu;struct nvg_sync_boost_info boost;uint32_t memop;uint32_t features;uint32_t p2p[338];} data;
    memset(&data,0,sizeof(data));
    size_t bytes;
    switch(arg->cmd){
        case NVG_GPU_PROBED_IDS:bytes=sizeof(data.probed);break;
        case NVG_GPU_ATTACHED_IDS:bytes=sizeof(data.attached);break;
        case NVG_GPU_PCI_INFO:bytes=sizeof(data.pci);break;
        case NVG_GPU_ID_INFO:bytes=sizeof(data.info);break;
        case NVG_GPU_ATTACH_IDS:bytes=sizeof(data.attach);break;
        case NVG_GPU_DETACH_IDS:bytes=sizeof(data.attached);break;
        case NVG_GPU_ACTIVE_IDS:bytes=sizeof(data.active);break;
        case NVG_GPU_INIT_STATUS:bytes=sizeof(data.init);break;
        case NVG_GPU_DEVICE_IDS:bytes=sizeof(data.devices);break;
        case NVG_GPU_UUID_FROM_ID:bytes=sizeof(data.uuid);break;
        case NVG_GSYNC_ATTACHED_IDS:bytes=sizeof(data.gsync);break;
        case NVG_SYSTEM_CPU_INFO:bytes=sizeof(data.cpu);break;
        case NVG_SYNC_BOOST_GROUP_INFO:bytes=sizeof(data.boost);break;
        case NVG_GPU_MEMOP_ENABLE:bytes=sizeof(data.memop);break;
        case NVG_SYSTEM_FEATURES:bytes=sizeof(data.features);break;
        case NVG_SYSTEM_P2P_CAPS_MATRIX:bytes=sizeof(data.p2p);break;
        default:return 95;
    }
    if(arg->flags||arg->size!=bytes)return 95;
    if(!arg->params)return 14;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        if(o->device)rc=25;
        else if(!root_discovery)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!o->card_known||arg->client!=arg->object||!find_discovery_root(o,arg->client))rc=22;
        else{
            struct discovery_root *root=find_discovery_root(o,arg->client);
            rc=0;
            if(arg->cmd==NVG_GPU_ATTACH_IDS||arg->cmd==NVG_GPU_DETACH_IDS){
                uint32_t ids[32];memcpy(ids,(const void*)(uintptr_t)arg->params,sizeof(ids));
                /* Only one verified GPU. Never send a wildcard to RM.
                 * A wildcard is expanded only after this client has seen
                 * a successful real probe. */
                if(ids[0]!=o->gpu_id&&ids[0]!=NVG_GPU_ALL_IDS)rc=22;
                /* NVIDIA defines the first INVALID_ID as the terminator.
                 * Ignore unused tail after it, not additional live IDs.
                 * Canonicalize all unused entries before RM sees them. */
                if(ids[1]!=NVG_GPU_INVALID_ID)rc=22;
                if(!rc&&arg->cmd==NVG_GPU_ATTACH_IDS&&(!root->probed||root->attached))rc=16;
                /* A detach goes to RM whether or not this client attached and whether or not it still holds a
                 * Device: RM decides (ctrl0000gpu.h: a GPU still referenced is detached when its last
                 * reference goes). NVIDIA's NVML detaches at shutdown without an attach of its own. */
                if(!rc){
                    ids[0]=o->gpu_id;
                    for(unsigned k=1;k<32;k++)ids[k]=NVG_GPU_INVALID_ID;
                    if(arg->cmd==NVG_GPU_ATTACH_IDS){
                        memcpy(data.attach.ids,ids,sizeof(ids));data.attach.failed_id=NVG_GPU_INVALID_ID;
                    }else memcpy(data.attached.ids,ids,sizeof(ids));
                }
            }
            if(arg->cmd==NVG_GPU_UUID_FROM_ID){
                uint32_t in[2];memcpy(in,(const void*)(uintptr_t)arg->params,sizeof(in));
                /* UUID lookup is read-only: an actual owned native Device also
                 * proves access, without a second explicit attach. */
                if(!root_access(root)||in[0]!=o->gpu_id)rc=22;
                else if(in[1]!=0&&in[1]!=2&&in[1]!=4&&in[1]!=6)rc=95;
                else{data.uuid.gpu_id=in[0];data.uuid.flags=in[1];}
            }
            if(arg->cmd==NVG_SYSTEM_P2P_CAPS_MATRIX){
                /* {grpACount, grpBCount, gpuIdGrpA[8], gpuIdGrpB[8], 5 x u32[8][8] out}: only our GPU against itself */
                uint32_t in[18];memcpy(in,(const void*)(uintptr_t)arg->params,sizeof(in));
                /* grpBCount 0 = group B is group A (the header's fast form, libcuda's in cuc12) */
                if(in[0]!=1||in[1]>1||in[2]!=o->gpu_id||(in[1]&&in[10]!=o->gpu_id))rc=22;
                else{data.p2p[0]=1;data.p2p[1]=in[1];data.p2p[2]=o->gpu_id;if(in[1])data.p2p[10]=o->gpu_id;}
            }
            if(arg->cmd==NVG_GPU_PCI_INFO||arg->cmd==NVG_GPU_ID_INFO||arg->cmd==NVG_GPU_INIT_STATUS){
                uint32_t id;memcpy(&id,(const void*)(uintptr_t)arg->params,sizeof(id));
                if(id!=o->gpu_id)rc=22;
                else if(arg->cmd==NVG_GPU_PCI_INFO)data.pci.gpu_id=id;
                else if(arg->cmd==NVG_GPU_INIT_STATUS)data.init.gpu_id=id;
                else data.info.gpu_id=id;
            }
            if(!rc){
                struct nvg_rm_control q={.client=root->handle,.object=root->handle,.cmd=arg->cmd,
                    .params=(uintptr_t)&data,.size=(uint32_t)bytes,.status=UINT32_MAX};
                rc=root_discovery(context,o->cookie,&q);
                if(!rc&&(q.client!=root->handle||q.object!=root->handle||q.cmd!=arg->cmd||q.flags||
                         q.params!=(uintptr_t)&data||q.size!=bytes||q.status==UINT32_MAX))rc=5;
                int transition=arg->cmd==NVG_GPU_ATTACH_IDS||arg->cmd==NVG_GPU_DETACH_IDS;
                if(rc&&transition)NVG_UNCERTAIN(o);
                if(!rc&&!q.status){
                    unsigned n=0,m=0;
                    if(arg->cmd==NVG_GPU_PROBED_IDS){
                        rc=validate_ids(data.probed.ids,o->gpu_id,&n);
                        if(!rc)rc=validate_ids(data.probed.excluded,o->gpu_id,&m);
                        if(!rc&&n+m>1)rc=5;
                        if(!rc)root->probed=n==1;
                    }else if(arg->cmd==NVG_GPU_ACTIVE_IDS){
                        /* Current worker is a single plain GPU, not MIG.
                         * Do not synthesize an active device from PCI data. */
                        if(data.active.count>1)rc=5;
                        else if(data.active.count==1&&
                           (data.active.devices[0].gpu_id!=o->gpu_id||
                            data.active.devices[0].gpu_instance!=NVG_GPU_INVALID_ID||
                            data.active.devices[0].compute_instance!=NVG_GPU_INVALID_ID))rc=5;
                        if(!rc)memset(data.active.devices+data.active.count,0,
                            (NVG_GPU_ACTIVE_MAX-data.active.count)*sizeof(data.active.devices[0]));
                    }else if(arg->cmd==NVG_GPU_ATTACHED_IDS){
                        rc=validate_ids(data.attached.ids,o->gpu_id,&n);
                        if(!rc){
                            root->attached_seen=n==1;
                            /* Require ID_INFO after this observation before
                             * accepting a new observer-only registration. */
                            if(!root->attached&&!root->device_native)root->numa_known=0;
                        }
                    }
                    else if(arg->cmd==NVG_GPU_PCI_INFO&&
                            (data.pci.gpu_id!=o->gpu_id||data.pci.bus>255||data.pci.slot>31))rc=5;
                    else if(arg->cmd==NVG_GPU_ID_INFO&&data.info.gpu_id!=o->gpu_id)rc=5;
                    else if(arg->cmd==NVG_GPU_INIT_STATUS&&data.init.gpu_id!=o->gpu_id)rc=5;
                    else if(arg->cmd==NVG_GPU_DEVICE_IDS&&(data.devices.mask&(data.devices.mask-1u)))rc=5;
                    else if(arg->cmd==NVG_SYSTEM_P2P_CAPS_MATRIX&&(data.p2p[0]!=1||data.p2p[1]>1||data.p2p[2]!=o->gpu_id||(data.p2p[1]&&data.p2p[10]!=o->gpu_id)))rc=5;
                    if(!rc&&arg->cmd==NVG_GPU_UUID_FROM_ID){
                        uint32_t in[2];memcpy(in,(const void*)(uintptr_t)arg->params,sizeof(in));
                        if(data.uuid.gpu_id!=in[0]||data.uuid.flags!=in[1]||
                           !data.uuid.length||data.uuid.length>sizeof(data.uuid.uuid))rc=5;
                        else memset(data.uuid.uuid+data.uuid.length,0,sizeof(data.uuid.uuid)-data.uuid.length);
                    }
                    if(!rc&&arg->cmd==NVG_GSYNC_ATTACHED_IDS){
                        int ended=0;
                        for(unsigned k=0;k<4;k++){
                            if(data.gsync.ids[k]==UINT32_MAX){ended=1;continue;}
                            if(ended){rc=5;break;}
                            for(unsigned j=0;j<k;j++)if(data.gsync.ids[j]==data.gsync.ids[k])rc=5;
                        }
                    }
                    if(!rc&&arg->cmd==NVG_SYSTEM_CPU_INFO){
                        memset(data.cpu.pad,0,sizeof(data.cpu.pad));
                        memset(data.cpu.pad2,0,sizeof(data.cpu.pad2));
                        if(data.cpu.cc>1)rc=5;
                    }
                    if(!rc&&arg->cmd==NVG_SYNC_BOOST_GROUP_INFO){
                        /* Only groups of this one GPU can exist here; unused entries go back zeroed. */
                        if(data.boost.count>16)rc=5;
                        for(unsigned k=0;!rc&&k<data.boost.count;k++){
                            if(!data.boost.groups[k].gpus||data.boost.groups[k].gpus>32||data.boost.groups[k].bridgeless>1)rc=5;
                            for(unsigned j=0;!rc&&j<data.boost.groups[k].gpus;j++)if(data.boost.groups[k].ids[j]!=o->gpu_id)rc=5;
                            memset(data.boost.groups[k].pad,0,sizeof(data.boost.groups[k].pad));
                        }
                        if(!rc)memset(data.boost.groups+data.boost.count,0,(16-data.boost.count)*sizeof(data.boost.groups[0]));
                    }
                    if(!rc&&arg->cmd==NVG_GPU_MEMOP_ENABLE&&(data.memop&~1u))rc=5;
                    if(!rc&&!transition){
                        if(arg->cmd==NVG_SYSTEM_FEATURES||arg->cmd==NVG_SYSTEM_P2P_CAPS_MATRIX||arg->cmd==NVG_GSYNC_ATTACHED_IDS||arg->cmd==NVG_SYSTEM_CPU_INFO||arg->cmd==NVG_SYNC_BOOST_GROUP_INFO||arg->cmd==NVG_GPU_MEMOP_ENABLE)
                            rc=caps_copyout(arg->params,&data,bytes);
                        else memcpy((void*)(uintptr_t)arg->params,&data,bytes);
                    }
                    if(getenv("NVG_CONTROL_DUMP")){
                        /* diagnostics: what RM gave back (ids, excluded, flags for PROBED_IDS: 8 of each) */
                        const uint32_t *w=(const uint32_t*)&data;
                        fprintf(stderr,"NVG_CONTROL_DUMP root cmd=0x%x rc=%d status=0x%x",arg->cmd,rc,q.status);
                        for(unsigned k=0;k<bytes/4&&k<96;k++)if(arg->cmd!=NVG_GPU_PROBED_IDS||k%32<8)fprintf(stderr," %08x",w[k]);
                        fputc('\n',stderr);
                    }
                    if(!rc&&arg->cmd==NVG_GPU_ID_INFO){
                        root->numa_known=1;root->numa=data.info.numa;root->device_instance=data.info.device;root->subdevice_instance=data.info.subdevice;
                    }
                    if(!rc&&transition){
                        /* RM's detach only checks that the GPU is in the attached list and changes nothing
                         * (cliresCtrlCmdGpuDetachIds); this client's own attach is what it ends here. */
                        root->attached=arg->cmd==NVG_GPU_ATTACH_IDS;
                        /* Require a fresh physical ID result after reattach. */
                        if(root->attached)root->numa_known=0;
                    }
                }
                if(!rc){
                    if(arg->cmd==NVG_GPU_ATTACH_IDS){
                        struct nvg_gpu_attach_ids *out=(void*)(uintptr_t)arg->params;
                        out->failed_id=data.attach.failed_id;
                    }
                    arg->status=q.status;
                }
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Read-only queries on the owned NV_CONFIDENTIAL_COMPUTE object (ctrlcb33.h), outputs only:
 * GET_CAPABILITIES (six NvU8), GET_GPUS_STATE and GET_GPUS_TDISP_STATE (one NvBool). The guest's
 * object name is translated to RM's; nothing of the guest's buffer is sent. */
static int cc_control(nvg_vfd fd,struct nvg_rm_control *arg){
    size_t size=arg->cmd==0xcb330101u?6:(arg->cmd==0xcb330104u||arg->cmd==0xcb33010du)?1:0;
    if(!size||arg->flags||arg->size!=size)return 95;
    if(!arg->params)return 14;
    uint8_t out[8]={0};
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!r->cc_native||arg->object!=r->cc_guest)rc=22;
        else{
            struct nvg_rm_control q={.client=r->handle,.object=r->cc_native,.cmd=arg->cmd,
                .params=(uintptr_t)out,.size=(uint32_t)size,.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->cc_native||q.cmd!=arg->cmd||q.flags||
                     q.params!=(uintptr_t)out||q.size!=size||q.status==UINT32_MAX))rc=5;
            if(!rc&&!q.status&&size==1&&out[0]>1)rc=5;   /* NvBool */
            if(!rc&&!q.status)rc=caps_copyout(arg->params,out,size);
            if(!rc)arg->status=q.status;
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* SET_INHERITED_SHARE_POLICY on an owned discovery root, forwarded unchanged to the real RM, only for
 * same-process policies (RS_SHARE_TYPE_PID, which RM evaluates as source ProcID == destination ProcID):
 * DUP_OBJECT (RM's own global default) or DEBUG, plain or COMPOSE. Other types, rights or REVOKE/REQUIRE
 * are refused. libcuda's cuInit sets exactly these two. */
static int root_share_policy(nvg_vfd fd,struct nvg_rm_control *arg){
    struct nvg_share_policy in;
    if(arg->flags||arg->size!=sizeof(in))return 95;
    if(!arg->params)return 14;
    int rc=caps_copyin(&in,arg->params,sizeof(in));if(rc)return rc;
    if(in.type!=4||(in.access_mask!=1&&in.access_mask!=4)||(in.action&~4u)||in.pad||in.target!=arg->client)return 95;
    pthread_mutex_lock(&lock);
    int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *root=arg->client==arg->object?find_discovery_root(o,arg->client):NULL;
        if(o->device)rc=25;
        else if(!root_discovery)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!root)rc=22;
        else{
            struct nvg_share_policy p=in;
            struct nvg_rm_control q={.client=root->handle,.object=root->handle,.cmd=NVG_CLIENT_INHERITED_SHARE,
                .params=(uintptr_t)&p,.size=sizeof(p),.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=root->handle||q.object!=root->handle||q.cmd!=NVG_CLIENT_INHERITED_SHARE||q.flags||
                     q.params!=(uintptr_t)&p||q.size!=sizeof(p)||q.status==UINT32_MAX))rc=5;
            if(!rc)arg->status=q.status;
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* GET_BUILD_VERSION (0x101) carries three guest string pointers. Never forward
 * them: ask the real RM for the V2 form on this owned discovery root, then apply
 * RM's own legacy converter rules: any NULL pointer only reports the largest
 * string size; otherwise sizeOfStrings must cover it, each string is copied with
 * its terminator and the changelist numbers follow. A failed copy is
 * NV_ERR_INVALID_PARAM_STRUCT, as in RM. */
static int root_build_version(nvg_vfd fd,struct nvg_rm_control *arg){
    struct nvg_build_version in;
    if(arg->flags||arg->size!=sizeof(in))return 95;
    if(!arg->params)return 14;
    int rc=caps_copyin(&in,arg->params,sizeof(in));if(rc)return rc;
    struct nvg_build_version_v2 v2;memset(&v2,0,sizeof(v2));
    uint32_t status=UINT32_MAX;
    pthread_mutex_lock(&lock);
    int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *root=arg->client==arg->object?find_discovery_root(o,arg->client):NULL;
        if(o->device)rc=25;
        else if(!root_discovery)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!root)rc=22;
        else{
            struct nvg_rm_control q={.client=root->handle,.object=root->handle,.cmd=NVG_SYSTEM_BUILD_VERSION_V2,
                .params=(uintptr_t)&v2,.size=sizeof(v2),.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=root->handle||q.object!=root->handle||q.cmd!=NVG_SYSTEM_BUILD_VERSION_V2||q.flags||
                     q.params!=(uintptr_t)&v2||q.size!=sizeof(v2)||q.status==UINT32_MAX))rc=5;
            if(!rc)status=q.status;
        }
    }
    pthread_mutex_unlock(&lock);
    if(rc)return rc;
    if(status){arg->status=status;return 0;}
    size_t a=strnlen(v2.driver_version,256),b=strnlen(v2.version,256),c=strnlen(v2.title,256);
    if(a==256||b==256||c==256)return 5;   /* RM always terminates these strings */
    a++;b++;c++;
    uint32_t largest=(uint32_t)(a>b?(a>c?a:c):(b>c?b:c));
    if(!in.driver_version||!in.version||!in.title){
        in.size_of_strings=largest;
        rc=caps_copyout(arg->params,&in,sizeof(in));if(!rc)arg->status=0;return rc;
    }
    if(in.size_of_strings<largest){arg->status=0x3au;return 0;}
    if(caps_copyout(in.driver_version,v2.driver_version,a)||caps_copyout(in.version,v2.version,b)||
       caps_copyout(in.title,v2.title,c)){arg->status=0x3au;return 0;}
    in.changelist=v2.changelist;in.official_changelist=v2.official_changelist;
    rc=caps_copyout(arg->params,&in,sizeof(in));if(!rc)arg->status=0;return rc;
}
/* NVIDIA 620.70.06 gpumgrGetGpuIdInfo delegates to V2 and copies
 * seven output fields, leaving the deprecated szName pointer untouched.
 * Never forward, dereference or overwrite that nested guest pointer. */
static int legacy_gpu_info(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->flags||arg->size!=sizeof(struct nvg_gpu_info_legacy))return 95;
    if(!arg->params)return 14;
    struct nvg_gpu_info_legacy old;
    memcpy(&old,(const void*)(uintptr_t)arg->params,sizeof(old));
    struct nvg_gpu_info data={.gpu_id=old.gpu_id};
    struct nvg_rm_control q=*arg;
    q.cmd=NVG_GPU_ID_INFO;q.params=(uintptr_t)&data;q.size=sizeof(data);
    int rc=discover_root(fd,&q);
    if(rc)return rc;
    if(!q.status){
        old.flags=data.flags;old.device=data.device;old.subdevice=data.subdevice;
        old.sli=data.sli;old.board=data.board;old.instance=data.instance;old.numa=data.numa;
        memcpy((void*)(uintptr_t)arg->params,&old,sizeof(old));
    }
    arg->status=q.status;return 0;
}
/* NV0000_CTRL_CLIENT_GET_ADDR_SPACE_TYPE: query only owned memory
 * or Subdevice resources; never reinterpret raw native handles. */
static int worker_addr_space(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->flags||arg->size!=sizeof(struct nvg_addr_space))return 95;
    struct nvg_addr_space in;
    int rc=caps_copyin(&in,arg->params,sizeof(in));if(rc)return rc;
    /* NVOS33 access modes and direct mapping only; no skip checks. RESERVE_ON_UNMAP (bit 19, libcuda's cuInit asks
     * with it for its USERMODE object) only describes a later unmap; this query maps nothing. MAP_FIXED (bit 18, libcuda's
     * cuDevicePrimaryCtxRetain with RESERVE_ON_UNMAP: 0xc0000, k1cuctx6) likewise: RM reads only the MAPPING field
     * (16:15) of these flags for the address space (kbusGetEffectiveAddressSpace_GM107, kbusIsDirectMappingAllowed_GA100);
     * the fixed address it would describe belongs to a later NVOS33 map, which is checked on its own. */
    /* 17-dic: RM reads only the MAPPING field of these flags for this query; other bits go to it unchanged */
    pthread_mutex_lock(&lock);
    int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||arg->object!=r->handle||!root_access(r)||!r->numa_known||!o->card_known||!in.object)rc=22;
        else{
            uint32_t native=0;
            if(r->heap_memory==in.object)native=r->heap_memory;
            if(r->heap_virtual==in.object)native=r->heap_virtual;
            for(unsigned k=0;k<r->heaps_hw;k++)if(r->heaps[k].handle==in.object)native=in.object;
            if(r->regmem_guest==in.object)native=r->regmem_native;
            if(r->fbmem_guest==in.object)native=r->fbmem_native;
            for(unsigned k=0;k<DISCOVERY_SUBRES_MAX;k++)if(r->subres[k].native&&r->subres[k].guest==in.object)native=r->subres[k].native;
            if(!native)rc=22;
            else{
                struct nvg_addr_space local={.object=native,.map_flags=in.map_flags};
                struct nvg_rm_control q={.client=r->handle,.object=r->handle,.cmd=NVG_ADDR_SPACE_TYPE,
                    .params=(uintptr_t)&local,.size=sizeof(local),.status=UINT32_MAX};
                rc=root_discovery(context,o->cookie,&q);
                if(!rc&&(q.client!=r->handle||q.object!=r->handle||q.cmd!=NVG_ADDR_SPACE_TYPE||
                    q.flags||q.params!=(uintptr_t)&local||q.size!=sizeof(local)||q.status==UINT32_MAX))rc=5;
                if(!rc&&!q.status){
                    if(local.object!=native||local.map_flags!=in.map_flags||local.type<1||local.type>5)rc=5;
                    else{local.object=in.object;rc=caps_copyout(arg->params,&local,sizeof(local));}
                }
                if(!rc)arg->status=q.status;
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Read-only ZBC range query on an owned class 0x9096 resource. */
/* The ICD requests a documented, client-scoped two-second P-state
 * boost. No custom clock, voltage or power setting.
 * The one other request seen is forwarded too (NVG_CUDA_PERF_BOOST=0 turns it off; s148/cuda-perf-boost.md): libcuda's
 * at cuDevicePrimaryCtxRetain: flags 0x12 (BOOST_TO_MAX | CUDA) with duration NV2080_CTRL_PERF_BOOST_DURATION_INFINITE,
 * the same request it makes on Linux, and its CLEAR (flags 0x0 or 0x10). RM tracks boosts per client (ctrl2080perf.h);
 * the runtime adds its own guarantee: a client that still holds a CUDA boost gets an explicit CLEAR on its subdevice
 * before that subdevice is freed. Every other flags/duration pair is refused as before. */
/* On by default since 18-dic (ox13): refused, cuDevicePrimaryCtxRetain failed (304) in any program that did not set the
 * variable, and Linux does not refuse it. */
static int cuda_perf_boost_on(void){const char *e=getenv("NVG_CUDA_PERF_BOOST");return !(e&&e[0]=='0'&&!e[1]);}
static int worker_perf_boost(nvg_vfd fd,struct nvg_rm_control *arg){
    uint32_t in[2]={0};
    if(arg->flags||arg->size!=sizeof(in))return 95;
    int rc=caps_copyin(in,arg->params,sizeof(in));if(rc)return rc;
    int icd=in[0]==2&&in[1]==2;
    int cuda=cuda_perf_boost_on()&&in[0]==0x12u&&in[1]==0xffffffffu;
    int clear=cuda_perf_boost_on()&&(in[0]==0x0u||in[0]==0x10u)&&!in[1];
    if(!icd&&!cuda&&!clear)return 95;
    uint32_t p[2]={in[0],in[1]};
    pthread_mutex_lock(&lock);int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->subdevice_native||arg->object!=r->subdevice_guest)rc=22;
        else{
            struct nvg_rm_control q={.client=r->handle,.object=r->subdevice_native,.cmd=arg->cmd,.params=(uintptr_t)p,.size=sizeof(p),.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->subdevice_native||q.cmd!=arg->cmd||q.flags||q.params!=(uintptr_t)p||q.size!=sizeof(p)||q.status==UINT32_MAX))rc=5;
            if(!rc)arg->status=q.status;
            if(!rc&&!q.status&&cuda)r->cuda_boost=1;
            if(!rc&&!q.status&&clear)r->cuda_boost=0;
            fprintf(stderr,"NVG_PERF_BOOST_NATIVE rc=%d status=0x%x flags=0x%x duration=%u kind=%s\n",rc,q.status,in[0],in[1],
                    icd?"icd-2s":cuda?"cuda-until-clear":"clear");
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
static int worker_zbc_range(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->flags||arg->size!=sizeof(struct nvg_zbc_table_size))return 95;
    struct nvg_zbc_table_size in={0};
    int rc=caps_copyin(&in,arg->params,sizeof(in));if(rc)return rc;
    if(in.type<1||in.type>3)return 95;
    struct nvg_zbc_table_size out={.type=in.type};
    pthread_mutex_lock(&lock);int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        uint32_t native=0;struct discovery_subres *z=NULL;
        if(r)for(unsigned k=0;k<DISCOVERY_SUBRES_MAX;k++)
            if(r->subres[k].guest==arg->object&&r->subres[k].cls==NVG_RM_ZBC){z=&r->subres[k];native=z->native;}
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!native)rc=22;
        else{
            struct nvg_rm_control q={.client=r->handle,.object=native,.cmd=arg->cmd,.params=(uintptr_t)&out,.size=sizeof(out),.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=native||q.cmd!=arg->cmd||q.flags||q.params!=(uintptr_t)&out||q.size!=sizeof(out)||q.status==UINT32_MAX))rc=5;
            if(!rc&&!q.status){
                if(out.type!=in.type||out.end<out.start||out.end>4095)rc=5;
                else{z->zbc_first[in.type-1]=out.start;z->zbc_last[in.type-1]=out.end;z->zbc_known|=1u<<(in.type-1);rc=caps_copyout(arg->params,&out,sizeof(out));}
            }
            if(!rc)arg->status=q.status;
            fprintf(stderr,"NVG_ZBC_RANGE_NATIVE type=%u rc=%d status=0x%x start=%u end=%u\n",in.type,rc,q.status,out.start,out.end);
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Legacy nested engine-list pointer is never passed to RM: use V2. */
static int worker_zbc_entry(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->flags||arg->size!=sizeof(struct nvg_zbc_entry))return 95;
    struct nvg_zbc_entry in={0};
    int rc=caps_copyin(&in,arg->params,sizeof(in));if(rc)return rc;
    if(in.type<1||in.type>3)return 95;
    struct nvg_zbc_entry out={.index=in.index,.type=in.type};
    pthread_mutex_lock(&lock);int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        struct discovery_subres *z=NULL;
        if(r)for(unsigned k=0;k<DISCOVERY_SUBRES_MAX;k++)
            if(r->subres[k].guest==arg->object&&r->subres[k].cls==NVG_RM_ZBC)z=&r->subres[k];
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!z||!z->native)rc=22;
        else if(!(z->zbc_known&(1u<<(in.type-1)))||in.index<z->zbc_first[in.type-1]||in.index>z->zbc_last[in.type-1])rc=95;
        else{
            struct nvg_rm_control q={.client=r->handle,.object=z->native,.cmd=arg->cmd,.params=(uintptr_t)&out,.size=sizeof(out),.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=z->native||q.cmd!=arg->cmd||q.flags||q.params!=(uintptr_t)&out||q.size!=sizeof(out)||q.status==UINT32_MAX))rc=5;
            if(!rc&&!q.status){
                if(out.type!=in.type||out.index!=in.index||out.valid>1)rc=5;
                else{memset(out.pad,0,sizeof(out.pad));rc=caps_copyout(arg->params,&out,sizeof(out));}
            }
            if(!rc)arg->status=q.status;
            fprintf(stderr,"NVG_ZBC_ENTRY_NATIVE type=%u index=%u valid=%u rc=%d status=0x%x\n",in.type,in.index,out.valid,rc,q.status);
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* NVIDIA ctrl9096.h: client-owned ZBC clear values, no raw register writes.
 * RM chooses the table entry, enforces capacity, and owns its lifetime. */
static int worker_zbc_set(nvg_vfd fd,struct nvg_rm_control *arg){
    const uint32_t color_formats[]={0,1,2,4,8,12,16,20,22,24,28,32,36,40,44,48,52,56,60,64};
    unsigned type=arg->cmd==0x90960101u?1:arg->cmd==0x90960102u?2:3;
    uint32_t size=type==1?40:12,fmt=type==1?8:1,skip=type==1?36:8;
    if(arg->flags||arg->size!=size)return 95;
    uint32_t p[10]={0};
    int rc=caps_copyin(p,arg->params,size);if(rc)return rc;
    /* bSkipL2Table is a verification-platform feature, not a client option. */
    if(((uint8_t*)p)[skip])return 95;
    memset((uint8_t*)p+skip,0,4);
    int format_ok=0;
    if(type==1){
        for(unsigned k=0;k<sizeof(color_formats)/sizeof(color_formats[0]);k++)if(p[fmt]==color_formats[k])format_ok=1;
    }else format_ok=p[fmt]==1;
    if(!format_ok||(type==3&&p[0]>255))return 95;
    pthread_mutex_lock(&lock);int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        struct discovery_subres *z=NULL;
        if(r)for(unsigned k=0;k<DISCOVERY_SUBRES_MAX;k++)
            if(r->subres[k].guest==arg->object&&r->subres[k].cls==NVG_RM_ZBC)z=&r->subres[k];
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!z||!z->native)rc=22;
        else if(!(z->zbc_known&(1u<<(type-1))))rc=95;
        else{
            struct nvg_rm_control q={.client=r->handle,.object=z->native,.cmd=arg->cmd,.params=(uintptr_t)p,.size=size,.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=z->native||q.cmd!=arg->cmd||q.flags||q.params!=(uintptr_t)p||q.size!=size||q.status==UINT32_MAX))rc=5;
            if(!rc)arg->status=q.status;
            fprintf(stderr,"NVG_ZBC_SET_NATIVE type=%u rc=%d status=0x%x\n",type,rc,q.status);
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Public NVDEC/NVENC capability ABIs. Legacy encode uses the inline V2
 * request, so the kernel never sees the nested guest pointer. */
static int worker_video_caps(nvg_vfd fd,struct nvg_rm_control *arg){
    int enc=arg->cmd!=0x801c02u,legacy=arg->cmd==0x801b01u;
    struct nvg_count_pointer in={0};
    struct {uint8_t caps[8];uint32_t instance;} p={0};
    if(arg->flags||arg->size!=(legacy?sizeof(in):sizeof(p)))return 95;
    int rc;
    if(legacy){
        rc=caps_copyin(&in,arg->params,sizeof(in));if(rc)return rc;
        if(in.count!=6||!in.pointer||in.pointer>UINT64_MAX-6)return 95;
        if(in.pointer<arg->params+sizeof(in)&&arg->params<in.pointer+6)return 22;
    }else{
        rc=caps_copyin(&p,arg->params,sizeof(p));if(rc)return rc;
        if(p.instance>=32)return 95;
        memset(p.caps,0,sizeof(p.caps));
    }
    uint32_t instance=p.instance,cmd=enc?0x801b02u:0x801c02u;
    pthread_mutex_lock(&lock);int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->device_native||arg->object!=r->device_guest)rc=22;
        else{
            struct nvg_rm_control q={.client=r->handle,.object=r->device_native,.cmd=cmd,.params=(uintptr_t)&p,.size=sizeof(p),.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->device_native||q.cmd!=cmd||q.flags||q.params!=(uintptr_t)&p||q.size!=sizeof(p)||q.status==UINT32_MAX))rc=5;
            if(!rc&&!q.status){
                if(p.instance!=instance)rc=5;
                else{
                    if(enc)p.caps[6]=p.caps[7]=0;
                    rc=legacy?caps_copyout(in.pointer,p.caps,6):caps_copyout(arg->params,&p,sizeof(p));
                }
            }
            if(!rc)arg->status=q.status;
            fprintf(stderr,"NVG_VIDEO_CAPS_NATIVE cmd=0x%x rc=%d status=0x%x\n",cmd,rc,q.status);
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
static struct discovery_channel *worker_find_channel(struct discovery_root *r,uint32_t h);
/* NV0080_CTRL_CMD_FIFO_GET_CHANNELLIST (0x80170d, ctrl0080fifo.h): {numChannels, pChannelHandleList, pChannelList}, two
 * user lists of numChannels words. libcuda asks for its channel's ChID right after creating it (k1cuctx16). The
 * handles are read, each of this root's channels becomes its RM handle and anything else the null handle (RM answers
 * INVALID_CHANNEL for it, as for any unknown handle: kernel_fifo_ctrl.c), RM fills the ChIDs into our own list, and only
 * that list is written back. Read-only for RM. */
static int worker_channel_list(nvg_vfd fd,struct nvg_rm_control *arg){
    struct {uint32_t count,pad;uint64_t handles,list;} in={0},local={0};
    _Static_assert(sizeof(in)==24,"NV0080_CTRL_FIFO_GET_CHANNELLIST_PARAMS");
    if(arg->flags||arg->size!=sizeof(in))return 95;
    int rc=caps_copyin(&in,arg->params,sizeof(in));if(rc)return rc;
    /* RM's own checks (kernel_fifo_ctrl.c): count 0 or a null list is INVALID_ARGUMENT; no upper bound */
    if(!in.count||!in.handles||!in.list){arg->status=0x1f;return 0;}
    const uint64_t n=(uint64_t)in.count*4;
    if(in.handles>UINT64_MAX-n||in.list>UINT64_MAX-n)return 14;
    if((in.list<arg->params+sizeof(in)&&arg->params<in.list+n)||(in.handles<arg->params+sizeof(in)&&arg->params<in.handles+n))return 22;
    uint32_t *guest=calloc(in.count,4),*native=calloc(in.count,4),*chid=calloc(in.count,4);
    if(!guest||!native||!chid){free(guest);free(native);free(chid);return 12;}
    rc=caps_copyin(guest,in.handles,n);if(rc){free(guest);free(native);free(chid);return rc;}
    pthread_mutex_lock(&lock);int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->device_native||arg->object!=r->device_guest)rc=22;
        else{
            unsigned known=0;
            for(unsigned k=0;k<in.count;k++){struct discovery_channel *c=worker_find_channel(r,guest[k]);native[k]=c?c->native:0;known+=!!c;}
            local.count=in.count;local.handles=(uintptr_t)native;local.list=(uintptr_t)chid;
            struct nvg_rm_control q={.client=r->handle,.object=r->device_native,.cmd=0x80170du,.params=(uintptr_t)&local,.size=sizeof(local),.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->device_native||q.cmd!=0x80170du||q.flags||q.params!=(uintptr_t)&local||q.size!=sizeof(local)||
                q.status==UINT32_MAX||local.count!=in.count||local.handles!=(uintptr_t)native||local.list!=(uintptr_t)chid))rc=5;
            if(!rc&&!q.status)rc=caps_copyout(in.list,chid,n);
            if(!rc)arg->status=q.status;
            fprintf(stderr,"NVG_CHANNEL_LIST_NATIVE rc=%d status=0x%x count=%u known=%u chid0=0x%x\n",rc,q.status,in.count,known,chid[0]);
        }
    }
    pthread_mutex_unlock(&lock);free(guest);free(native);free(chid);return rc;
}
/* NV0080_CTRL_FIFO_GET_ENGINE_CONTEXT_PROPERTIES: typed read-only
 * request on this client's device. The selector is not an NV2080 engine ID. */
static struct discovery_heap_extra *find_extra_heap(struct discovery_root *r,uint32_t h);
static void where_heap_known(const char *why,uint32_t root,uint32_t h,uint64_t at);
/* NV0041_CTRL_CMD_GET_MEM_PAGE_SIZE (ctrl0041.h 620.70.06): {NvU64 pageSize} out. NVIDIA's GL asks it of the memory it
 * imported (GL-E2, glImportMemoryFdEXT of an IOSurface plane) before it reserves the VA. Read-only, and only on a
 * physical memory object this client owns. */
#define NVG_MEM_PAGE_SIZE 0x410118u
static int worker_mem_page_size(nvg_vfd fd,struct nvg_rm_control *arg){
    uint64_t page=0;
    if(arg->flags||arg->size!=sizeof(page)||!arg->params)return 95;
    pthread_mutex_lock(&lock);int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r))rc=22;
        else{
            struct discovery_heap_extra *m=find_extra_heap(r,arg->object);
            if(!m||m->virt)rc=22;
            else{
                struct nvg_rm_control q={.client=r->handle,.object=m->handle,.cmd=NVG_MEM_PAGE_SIZE,.params=(uintptr_t)&page,.size=sizeof(page),.status=UINT32_MAX};
                rc=root_discovery(context,o->cookie,&q);
                if(!rc&&(q.client!=r->handle||q.object!=m->handle||q.cmd!=NVG_MEM_PAGE_SIZE||q.flags||q.params!=(uintptr_t)&page||q.size!=sizeof(page)||q.status==UINT32_MAX))rc=5;
                if(!rc&&!q.status)rc=caps_copyout(arg->params,&page,sizeof(page));
                if(!rc)arg->status=q.status;
                fprintf(stderr,"NVG_MEM_PAGE_SIZE_NATIVE rc=%d status=0x%x page=0x%llx\n",rc,q.status,(unsigned long long)page);
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
static int worker_context_properties(nvg_vfd fd,struct nvg_rm_control *arg){
    struct {uint32_t engine,alignment,size;} p={0};
    if(arg->flags||arg->size!=sizeof(p))return 95;
    int rc=caps_copyin(&p,arg->params,sizeof(p));if(rc)return rc;
    if(p.engine>=0x1au)return 95;
    uint32_t engine=p.engine;p.alignment=p.size=0;
    pthread_mutex_lock(&lock);int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->device_native||arg->object!=r->device_guest)rc=22;
        else{
            struct nvg_rm_control q={.client=r->handle,.object=r->device_native,.cmd=arg->cmd,.params=(uintptr_t)&p,.size=sizeof(p),.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->device_native||q.cmd!=arg->cmd||q.flags||q.params!=(uintptr_t)&p||q.size!=sizeof(p)||q.status==UINT32_MAX))rc=5;
            if(!rc&&!q.status){
                if(p.engine!=engine)rc=5;
                else rc=caps_copyout(arg->params,&p,sizeof(p));
                /* Remember the native GRAPHICS_ZCULL requirement: a later
                 * SEPARATE_BUFFER bind must point at an owned mapping this large. */
                if(!rc&&engine==8){r->zcull_size=p.size;r->zcull_align=p.alignment;}
            }
            if(!rc)arg->status=q.status;
            fprintf(stderr,"NVG_CONTEXT_PROPERTIES_NATIVE engine=%u alignment=0x%x size=0x%x rc=%d status=0x%x\n",engine,p.alignment,p.size,rc,q.status);
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Enable, soft-disable or release this client's recovery watchdog request, never hard-disable it (0x2080220a, which
 * blocks other clients' enables). SOFT_DISABLE (libcuda's cuInit, 2026-12-04) never overrides an enable request:
 * kwdtWatchdogChangeState (620.70.06 kernel_watchdog.c) only counts it, and disables the watchdog only when no
 * client holds an enable or disable request, which is the state RM initializes the watchdog to. Released with the
 * Subdevice (RM_CLIENT_DESTRUCTION). */
static int worker_watchdog(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->flags||arg->params||arg->size)return 95;
    pthread_mutex_lock(&lock);int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->subdevice_native||arg->object!=r->subdevice_guest)rc=22;
        else{
            struct nvg_rm_control q={.client=r->handle,.object=r->subdevice_native,.cmd=arg->cmd,.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->subdevice_native||q.cmd!=arg->cmd||q.flags||q.params||q.size||q.status==UINT32_MAX))rc=5;
            if(!rc)arg->status=q.status;
            fprintf(stderr,"NVG_WATCHDOG_NATIVE cmd=0x%x rc=%d status=0x%x\n",arg->cmd,rc,q.status);
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
static int worker_legacy_engines(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->flags||arg->size!=sizeof(struct nvg_count_pointer))return 95;
    struct nvg_count_pointer in={0};
    int rc=caps_copyin(&in,arg->params,sizeof(in));if(rc)return rc;
    if(in.pointer&&(!in.count||in.count>NVG_ENGINE_MAX))return 95;
    struct nvg_engine_list data={0};
    struct nvg_rm_control q=*arg;q.cmd=NVG_ENGINE_LIST;q.params=(uintptr_t)&data;q.size=sizeof(data);
    rc=subdevice_query(fd,&q);if(rc)return rc;
    if(!q.status){
        if(in.pointer){
            if(in.count<data.count)return 22;
            rc=caps_copyout(in.pointer,data.ids,data.count*sizeof(data.ids[0]));if(rc)return rc;
        }
        in.count=data.count;in.pad=0;
        rc=caps_copyout(arg->params,&in,sizeof(in));if(rc)return rc;
    }
    arg->status=q.status;return 0;
}
int nvg_vfd_gpu_info(nvg_vfd fd,struct nvg_rm_control *arg){
    if(!arg)return 14;
    if(arg->cmd==0x2080200au)return worker_perf_boost(fd,arg);
    if(arg->cmd==0x801b01u||arg->cmd==0x801b02u||arg->cmd==0x801c02u)return worker_video_caps(fd,arg);
    if(arg->cmd==0x801707u)return worker_context_properties(fd,arg);
    if(root_discovery&&arg->cmd==NVG_MEM_PAGE_SIZE)return worker_mem_page_size(fd,arg);
    if(root_discovery&&arg->cmd==0x80170du)return worker_channel_list(fd,arg);
    if(root_discovery&&arg->cmd==NVG_GR_ZCULL_BIND)return worker_zcull_bind(fd,arg);
    if(root_discovery&&arg->cmd==NVG_GR_LG_SECTOR_PROMOTION)return worker_channel_command(fd,arg);
    if(root_discovery&&arg->cmd==NVG_GR_PREEMPTION_MODE)return worker_preemption_mode(fd,arg);
    if(root_discovery&&arg->cmd==NVG_GR_CTX_BUFFER_SIZE)return worker_ctx_buffer_size(fd,arg);
    if(root_discovery&&arg->cmd==NVG_EVENT_SET_NOTIFICATION)return worker_event_notification(fd,arg);
    if(root_discovery&&arg->cmd==NVG_EVENT_SET_TRIGGER_FIFO)return worker_event_trigger_fifo(fd,arg);
    if(arg->cmd==0x2080220bu||arg->cmd==0x2080220cu||arg->cmd==0x20802210u)return worker_watchdog(fd,arg);
    if(arg->cmd==NVG_ZBC_TABLE_SIZE)return worker_zbc_range(fd,arg);
    if(arg->cmd==NVG_ZBC_TABLE_ENTRY)return worker_zbc_entry(fd,arg);
    if(arg->cmd==0x90960101u||arg->cmd==0x90960102u||arg->cmd==0x90960105u)return worker_zbc_set(fd,arg);
    if(arg->cmd==NVG_ENGINE_LIST_LEGACY)return worker_legacy_engines(fd,arg);
    if(arg->cmd==NVG_ADDR_SPACE_TYPE)return worker_addr_space(fd,arg);
    if(arg->cmd==NVG_GPU_ID_INFO_LEGACY)return legacy_gpu_info(fd,arg);
    if(arg->cmd==NVG_SYSTEM_BUILD_VERSION)return root_build_version(fd,arg);
    if(arg->cmd==NVG_CLIENT_INHERITED_SHARE)return root_share_policy(fd,arg);
    if((arg->cmd>>16)==0xcb33u)return cc_control(fd,arg);
    if(arg->cmd==NVG_SYSTEM_FEATURES||arg->cmd==NVG_SYSTEM_P2P_CAPS_MATRIX||arg->cmd==NVG_GSYNC_ATTACHED_IDS||arg->cmd==NVG_SYSTEM_CPU_INFO||arg->cmd==NVG_SYNC_BOOST_GROUP_INFO||arg->cmd==NVG_GPU_MEMOP_ENABLE||arg->cmd==NVG_GPU_UUID_FROM_ID||arg->cmd==NVG_GPU_PROBED_IDS||arg->cmd==NVG_GPU_ATTACHED_IDS||arg->cmd==NVG_GPU_PCI_INFO||arg->cmd==NVG_GPU_ATTACH_IDS||arg->cmd==NVG_GPU_DETACH_IDS||arg->cmd==NVG_GPU_ACTIVE_IDS||arg->cmd==NVG_GPU_INIT_STATUS||arg->cmd==NVG_GPU_DEVICE_IDS)
        return discover_root(fd,arg);
    if(arg->cmd==NVG_GPU_ID_INFO){
        pthread_mutex_lock(&lock);int discovery=root_discovery!=NULL;pthread_mutex_unlock(&lock);
        if(discovery)return discover_root(fd,arg);
    }
    if(root_discovery&&(arg->cmd==NVG_SEM_BIND||arg->cmd==NVG_SEM_UNBIND))return worker_sem_control(fd,arg);
    if(root_discovery&&arg->cmd==NVG_MAPPER_SUBMIT)return worker_mapper_submit(fd,arg);
    if(root_discovery&&arg->cmd==NVG_CHANNEL_CLASS_ENGINE)return worker_channel_command(fd,arg);
    if(root_discovery&&arg->cmd==NVG_TSG_SCHEDULE)return worker_tsg_schedule(fd,arg);
    if(arg->cmd==NVG_CHANNEL_SCHEDULE)return channel_schedule(fd,arg);
    if(arg->cmd==NVG_CHANNEL_BIND||arg->cmd==NVG_CHANNEL_TOKEN_INDEX||arg->cmd==NVG_CHANNEL_TOKEN)return channel_control(fd,arg);
    if(arg->cmd!=NVG_GPU_ID_INFO)return subdevice_query(fd,arg);
    if(arg->flags||arg->size!=sizeof(struct nvg_gpu_info))return 95;
    if(!arg->params)return 14;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        if(o->device)rc=25;
        else if(!gpu_info)rc=95;
        else if(o->root_uncertain||o->device_obj||o->subdevice_obj)rc=16;
        else if(!o->root||!o->card_known||arg->client!=o->root||arg->object!=o->root)rc=22;
        else{
            struct nvg_gpu_info input;
            memcpy(&input,(const void*)(uintptr_t)arg->params,sizeof(input));
            if(input.gpu_id!=o->gpu_id)rc=22;
            else{
                struct nvg_gpu_info result={.gpu_id=input.gpu_id};
                struct nvg_rm_control q={.client=o->root,.object=o->root,.cmd=NVG_GPU_ID_INFO,
                    .params=(uintptr_t)&result,.size=sizeof(result),.status=UINT32_MAX};
                uint64_t pointer=q.params;
                rc=gpu_info(context,o->cookie,&q);
                if(!rc&&(q.client!=o->root||q.object!=o->root||q.cmd!=NVG_GPU_ID_INFO||q.flags||
                         q.params!=pointer||q.size!=sizeof(result)||q.status==UINT32_MAX||
                         result.gpu_id!=o->gpu_id))rc=5;
                if(!rc){
                    arg->status=q.status;
                    if(!q.status){
                        o->info_known=1;o->device_instance=result.device;o->subdevice_instance=result.subdevice;
                        memcpy((void*)(uintptr_t)arg->params,&result,sizeof(result));
                    }else o->info_known=0;
                }else o->info_known=0;
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Only one device and one subdevice under this generated root. No shared
 * clients, arbitrary VA settings, caller-selected handles or nested pointers. */
static int engine_slot(uint32_t cls){
    switch(cls){case NVG_RM_COPY:return 0;case NVG_RM_2D:return 1;case NVG_RM_3D:return 2;case NVG_RM_COMPUTE:return 3;default:return -1;}
}
static int has_engine_objects(const struct object *o){
    return o->engine_objs[0]||o->engine_objs[1]||o->engine_objs[2]||o->engine_objs[3];
}
static int alloc_child(struct object *o,struct nvg_rm_alloc *arg){
    if(!gpu_info||!root_alloc)return 95;
    if(o->root_uncertain)return 16;
    if(!o->root||!o->info_known||arg->root!=o->root||arg->object)return 22;
    int slot=engine_slot(arg->cls);
    if(!arg->params&&arg->cls!=NVG_RM_USERMODE&&slot<0)return 14;
    struct nvg_device_params d={0};
    struct nvg_subdevice_params s={0};
    struct nvg_va_params va={0};
    struct nvg_memory_params mem={0};
    struct nvg_tsg_params tsg={0};
    struct nvg_ctxshare_params ctx={0};
    struct nvg_channel_params channel={0};
    struct nvg_context_dma notifier={0};
    uint64_t requested_size=0;
    uint32_t *target;
    uint32_t parent;
    void *params;
    size_t size;
    if(slot>=0){
        if(!dma_map||!(o->engine_known&(1u<<slot)))return 95;
        if(o->engine_objs[slot]||o->submit_attempted)return 16;
        parent=o->channel_obj;target=&o->engine_objs[slot];size=0;params=NULL;
        if(!parent||!o->channel_bound||!o->channel_scheduled||arg->parent!=parent||arg->params||arg->size)return 22;
    }else if(arg->cls==NVG_RM_DEVICE){
        if(o->device_obj)return 16;
        parent=o->root;target=&o->device_obj;size=sizeof(d);params=&d;
        if(arg->size!=size||arg->parent!=parent)return 22;
        struct nvg_device_params input;
        memcpy(&input,(const void*)(uintptr_t)arg->params,sizeof(input));
        if(input.device!=o->device_instance||input.share!=o->root||input.target_client||
           input.target_device||input.flags||input.va_size||input.va_start||input.va_limit||input.va_mode)return 95;
        d.device=input.device;d.share=input.share;
    }else if(arg->cls==NVG_RM_SUBDEVICE){
        if(o->subdevice_obj)return 16;
        parent=o->device_obj;target=&o->subdevice_obj;size=sizeof(s);params=&s;
        if(!parent||arg->size!=size||arg->parent!=parent)return 22;
        memcpy(&s,(const void*)(uintptr_t)arg->params,sizeof(s));
        if(s.subdevice!=o->subdevice_instance)return 22;
    }else if(arg->cls==NVG_RM_VASPACE){
        if(o->va_obj)return 16;
        parent=o->device_obj;target=&o->va_obj;size=sizeof(va);params=&va;
        if(!parent||!o->subdevice_obj||arg->size!=size||arg->parent!=parent)return 22;
        struct nvg_va_params input;
        memcpy(&input,(const void*)(uintptr_t)arg->params,sizeof(input));
        if(input.index||input.flags!=NVG_VA_RETRY_SYS||input.size||input.start_internal||
           input.limit_internal||input.big_page||input.base!=NVG_VA_BASE||input.pasid)return 95;
        va.flags=input.flags;va.base=input.base;
    }else if(arg->cls==NVG_RM_TSG){
        if(!dma_map||!o->graphics_known||!o->tsg_known)return 95;
        if(o->tsg_obj)return 16;
        parent=o->device_obj;target=&o->tsg_obj;size=sizeof(tsg);params=&tsg;
        if(!parent||!o->subdevice_obj||!o->va_obj||arg->parent!=parent||arg->size!=size)return 22;
        struct nvg_tsg_params input;
        memcpy(&input,(const void*)(uintptr_t)arg->params,sizeof(input));
        if(input.error||input.ecc||input.vaspace!=o->va_obj||input.engine!=NVG_ENGINE_GRAPHICS||
           input.vgpu||input.reserved||input.reserved2||input.internal_flags)return 95;
        tsg.vaspace=o->va_obj;tsg.engine=NVG_ENGINE_GRAPHICS;
    }else if(arg->cls==NVG_RM_CTXSHARE){
        if(!dma_map||!o->ctx_known)return 95;
        if(o->ctx_obj)return 16;
        parent=o->tsg_obj;target=&o->ctx_obj;size=sizeof(ctx);params=&ctx;
        if(!parent||!o->va_obj||arg->parent!=parent||arg->size!=size)return 22;
        struct nvg_ctxshare_params input;
        memcpy(&input,(const void*)(uintptr_t)arg->params,sizeof(input));
        if(input.vaspace!=o->va_obj||input.flags||input.subctx||input.reserved)return 95;
        ctx.vaspace=o->va_obj;
    }else if(arg->cls==NVG_RM_USERMODE){
        if(!usermode_map||!o->usermode_known)return 95;
        if(o->usermode_obj||o->channel_scheduled)return 16;
        parent=o->subdevice_obj;target=&o->usermode_obj;size=0;params=NULL;
        if(!parent||arg->parent!=parent||arg->params||arg->size)return 22;
    }else if(arg->cls==NVG_RM_CONTEXT_DMA){
        if(!dma_map||!zero_memory)return 95;
        if(o->notifier_dma||o->channel_obj)return 16;
        parent=o->device_obj;target=&o->notifier_dma;size=sizeof(notifier);params=&notifier;
        if(!parent||!o->ctx_obj||!o->notifier_obj||!o->notifier_zero||arg->parent!=parent||arg->size!=size)return 22;
        struct nvg_context_dma input;
        memcpy(&input,(const void*)(uintptr_t)arg->params,sizeof(input));
        notifier.flags=NVG_NOTIFIER_FLAGS;notifier.memory=o->notifier_obj;notifier.limit=o->notifier_size-1;
        if(memcmp(&input,&notifier,sizeof(input)))return 95;
    }else if(arg->cls==NVG_RM_GPFIFO){
        if(!dma_map||!o->graphics_known||!o->channel_known)return 95;
        if(o->channel_obj)return 16;
        parent=o->tsg_obj;target=&o->channel_obj;size=sizeof(channel);params=&channel;
        if(!parent||!o->ctx_obj||!o->sys_obj||!o->local_obj||!o->virt_obj||
           o->dma_memory!=o->sys_obj||arg->parent!=parent||arg->size!=size)return 22;
        struct nvg_channel_params input;
        memcpy(&input,(const void*)(uintptr_t)arg->params,sizeof(input));
        /* Fixed recipe, no privilege or arbitrary handle/VA. No scheduling,
         * USERD mapping, notifier, MMIO, or command submission in this gate. */
        if(input.fifo_entries<512||input.fifo_entries>32768||
           (input.fifo_entries&(input.fifo_entries-1))||
           (uint64_t)input.fifo_entries*8>o->sys_size||o->local_size<4096)return 95;
        channel.fifo_offset=o->virt_base;channel.fifo_entries=input.fifo_entries;
        channel.flags=NVG_CHANNEL_DELAY_SCHEDULE;
        channel.context=o->ctx_obj;channel.userd[0]=o->local_obj;channel.engine=NVG_ENGINE_GRAPHICS;
        if(o->notifier_obj&&!o->notifier_dma)return 22;
        channel.error=o->notifier_dma;
        /* Compare every input field, including all reserved bytes; the
         * actual backend receives a separately constructed canonical payload. */
        if(memcmp(&input,&channel,sizeof(channel)))return 95;
    }else if(arg->cls==NVG_RM_VIRTUAL_MEMORY){
        if(!dma_map)return 95;
        if(o->virt_obj&&(!o->transfer_obj||o->transfer_va||o->channel_obj))return 16;
        parent=o->device_obj;target=o->virt_obj?&o->transfer_va:&o->virt_obj;size=sizeof(mem);params=&mem;
        if(!parent||!o->va_obj||arg->parent!=parent||arg->size!=size)return 22;
        struct nvg_memory_params input;
        memcpy(&input,(const void*)(uintptr_t)arg->params,sizeof(input));
        if(input.owner!=o->root||input.type||input.flags!=NVG_MEM_VIRTUAL_FLAG||
           input.attr||input.attr2||input.width||input.height||input.pitch||input.format||input.compr||input.zCull||
           input.range_lo||input.range_hi||input.alignment||input.offset||input.limit||input.address||
           input.ctag||input.vaspace!=o->va_obj||input.internal_flags||input.tag||input.numa||
           !input.size||input.size>NVG_MEM_MAX||(input.size&4095))return 95;
        if(target==&o->transfer_va&&input.size!=NVG_VRAM_BYTES)return 95;
        mem.owner=o->root;mem.flags=input.flags;mem.size=input.size;mem.vaspace=o->va_obj;
        requested_size=input.size;
    }else if(arg->cls==NVG_RM_SYSTEM_MEMORY||arg->cls==NVG_RM_LOCAL_MEMORY){
        int local=arg->cls==NVG_RM_LOCAL_MEMORY;
        target=local?&o->local_obj:&o->sys_obj;
        if(local&&*target&&o->ctx_obj&&o->local_size==UINT64_C(0x80000)&&o->sys_size==NVG_ARENA_BYTES&&!o->channel_obj)target=&o->transfer_obj;
        if(!local&&*target&&o->ctx_obj&&zero_memory&&!o->channel_obj)target=&o->notifier_obj;
        if(*target)return 16;
        parent=o->device_obj;size=sizeof(mem);params=&mem;
        if(!parent||!o->subdevice_obj||arg->parent!=parent||arg->size!=size)return 22;
        struct nvg_memory_params input;
        memcpy(&input,(const void*)(uintptr_t)arg->params,sizeof(input));
        if(input.owner!=o->root||input.type||input.flags!=(local?NVG_MEM_PERSISTENT:0)||
           input.attr!=(local?NVG_MEM_LOCAL_ATTR:NVG_MEM_SYSTEM_ATTR)||input.attr2||
           input.width||input.height||input.pitch||input.format||input.compr||input.zCull||
           input.range_lo||input.range_hi||input.alignment||input.offset||input.limit||input.address||
           input.ctag||input.vaspace||input.internal_flags||input.tag||input.numa||
           !input.size||input.size>NVG_MEM_MAX||(input.size&4095))return 95;
        if(target==&o->notifier_obj&&input.size!=NVG_NOTIFIER_BYTES)return 95;
        if(target==&o->transfer_obj&&input.size!=NVG_VRAM_BYTES)return 95;
        mem.owner=o->root;mem.flags=input.flags;mem.attr=input.attr;mem.size=input.size;
        requested_size=input.size;
    }else return 95;
    struct nvg_rm_alloc q={.root=o->root,.parent=parent,.cls=arg->cls,.params=(uintptr_t)params,
        .size=(uint32_t)size,.status=UINT32_MAX};
    uint64_t pointer=q.params;
    int rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.root!=o->root||q.parent!=parent||q.cls!=arg->cls||q.params!=pointer||
             q.size!=size||q.status==UINT32_MAX||
             (!q.status&&(!q.object||q.object==o->root||q.object==o->device_obj||q.object==o->subdevice_obj||q.object==o->va_obj||q.object==o->sys_obj||q.object==o->local_obj||q.object==o->virt_obj||q.object==o->tsg_obj||q.object==o->ctx_obj||q.object==o->channel_obj||q.object==o->notifier_obj||q.object==o->notifier_dma||q.object==o->usermode_obj||q.object==o->engine_objs[0]||q.object==o->engine_objs[1]||q.object==o->engine_objs[2]||q.object==o->engine_objs[3]||q.object==o->transfer_obj||q.object==o->transfer_va))))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status){
        /* Track the returned handle before validating payload: it belongs to
         * this connection even if the backend returns an unexpected size. */
        *target=q.object;
        if(arg->cls==NVG_RM_VASPACE){
            if(va.base<NVG_VA_BASE||va.size<=va.base){NVG_UNCERTAIN(o);return 5;}
            o->va_base=va.base;o->va_end=va.size;
            va.pad=va.pad2=0;
            memcpy((void*)(uintptr_t)arg->params,&va,sizeof(va));
        }else if(arg->cls==NVG_RM_CTXSHARE){
            if(ctx.vaspace!=o->va_obj||ctx.flags||ctx.reserved){NVG_UNCERTAIN(o);return 5;}
            memcpy((void*)(uintptr_t)arg->params,&ctx,sizeof(ctx));
        }else if(arg->cls==NVG_RM_GPFIFO){
            o->channel_entries=channel.fifo_entries;
        }else if(requested_size){
            if(mem.size<requested_size||mem.size>NVG_MEM_MAX*2){NVG_UNCERTAIN(o);return 5;}
            if(arg->cls==NVG_RM_VIRTUAL_MEMORY){
                if(mem.offset<o->va_base||(mem.offset&4095)||mem.offset>=o->va_end||
                   mem.size>o->va_end-mem.offset){NVG_UNCERTAIN(o);return 5;}
                if(target==&o->transfer_va){
                    if(mem.size!=NVG_VRAM_BYTES||mem.offset>(UINT64_C(1)<<40)-mem.size||
                       (mem.offset<o->virt_base+o->virt_size&&o->virt_base<mem.offset+mem.size)){NVG_UNCERTAIN(o);return 5;}
                    o->transfer_base=mem.offset;o->transfer_va_size=mem.size;
                }else{o->virt_base=mem.offset;o->virt_size=mem.size;}
            }else if(target==&o->transfer_obj){
                if(mem.size!=NVG_VRAM_BYTES){NVG_UNCERTAIN(o);return 5;}o->transfer_size=mem.size;
            }else if(arg->cls==NVG_RM_LOCAL_MEMORY)o->local_size=mem.size;
            else if(target==&o->notifier_obj){if(mem.size!=NVG_NOTIFIER_BYTES){NVG_UNCERTAIN(o);return 5;}o->notifier_size=mem.size;}
            else o->sys_size=mem.size;
            mem.pad=mem.pad2=0;
            /* This allocation-only gate does not expose unverified mappings. */
            mem.address=0;
            memcpy((void*)(uintptr_t)arg->params,&mem,sizeof(mem));
        }
    }
    arg->object=q.object;arg->status=q.status;
    return 0;
}
/* A single generated root per control object, shared by aliases.
 * Only explicit NV01_ROOT_CLIENT, zero root/parent/object/params/size.
 * Preserve RM status separately from transport errno. Ambiguous
 * transport results poison the allocation state until final close. */
/* Discovery-only clients share one physical control connection. Keep
 * hierarchy probe's original single-root ownership rules unchanged. */
static int alloc_discovery_root(struct object *o,struct nvg_rm_alloc *arg){
    if(o->root_uncertain)return 16;
    unsigned k=0;while(k<o->roots_hw&&o->roots[k].handle)k++;
    if(k==DISCOVERY_ROOT_MAX)return 24;
    if(o->roots==empty_roots){struct discovery_root *own=calloc(DISCOVERY_ROOT_MAX,sizeof *own);if(!own)return 12;o->roots=own;}
    struct nvg_rm_alloc q={.cls=NVG_ROOT_CLIENT,.status=UINT32_MAX};
    int rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.cls!=NVG_ROOT_CLIENT||q.parent||q.params||q.size||q.status==UINT32_MAX||
        (!q.status&&(!q.object||(q.root&&q.root!=q.object)||find_discovery_root(o,q.object)))||
        (q.status&&(q.root||q.object))))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status){root_tables_free(&o->roots[k]);o->roots[k]=(struct discovery_root){.handle=q.object};if(k>=o->roots_hw)o->roots_hw=k+1;}
    *arg=q;return 0;
}
/* Stage 93: one owned NV01_DEVICE_0 per discovery root. Native allocation
 * returns its own handle; keep the guest's explicit handle separate.
 * Only the combined registered worker may enter this path. */
static int alloc_discovery_device(struct object *o,struct nvg_rm_alloc *arg){
    if(!register_query||!root_discovery)return 95;
    if(o->root_uncertain)return 16;
    if(!arg->object||arg->parent!=arg->root||arg->object==arg->root||
       arg->size!=sizeof(struct nvg_device_params))return 22;
    if(!arg->params)return 14;
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(!r||!r->numa_known||!o->card_known)return 22;
    if(r->device_native)return 16;
    unsigned parent=(unsigned)(o-objects)+1;
    int registered=0;
    for(unsigned k=0;k<objects_hw;k++)
        if(objects[k].refs&&objects[k].device&&objects[k].registration_confirmed&&
           objects[k].parent_plus_one==parent)registered=1;
    if(!registered)return 22;
    struct nvg_device_params d;
    memcpy(&d,(const void*)(uintptr_t)arg->params,sizeof(d));
    /* device_share.c: self-share with SIZE uses vaSize-1 as VA limit.
     * The observed 0x100c profile combines RETRY_PTE_ALLOC_IN_SYS,
     * VASPACE_SIZE and VASPACE_PTABLE_PMA_MANAGED. No physical 1 TiB
     * allocation is implied. Only that exact self-share profile is added. */
    int advanced=d.flags==NVG_DEVICE_ADVANCED_FLAGS&&d.va_size==NVG_DEVICE_ADVANCED_VA&&d.share==r->handle;
    /* libcuda's cuInit (observed on the RTX 5050, 2026-12-03): a self-shared device with
     * NV_DEVICE_ALLOCATION_VAMODE_MULTIPLE_VASPACES and nothing else. RM then makes no default VA space; every VA
     * space is a later explicit FERMI_VASPACE_A, which keeps its own reviewed profile. */
    int multi_va=d.va_mode==NVG_DEVICE_VAMODE_MULTIPLE;
    /* The flags, VA size, VA mode and internal VA limits are RM's to validate (deviceConstruct_IMPL). What stays
     * ours: the device instance of this root, and no handle of another client (target client/device). A share of
     * NV01_NULL_OBJECT names no client (NVIDIA's NVML allocates its device that way, ox34); RM gives it its default. */
    if(d.device!=r->device_instance||d.target_client||d.target_device||d.pad||d.pad2){
        fprintf(stderr,"NVG_DEVICE_PARAMS_REFUSED device=%u share=0x%x target=0x%x/0x%x flags=0x%x va_size=0x%llx va_mode=%u\n",
            d.device,d.share,d.target_client,d.target_device,d.flags,(unsigned long long)d.va_size,d.va_mode);
        return 95;
    }
    const uint32_t share=d.share;
    if(!share||share==r->handle){if(!root_registration_proof(r))return 22;}
    else{
        /* The next reference client is on a distinct control connection.
         * Resolve only a unique live root in this worker's own registry.
         * All connections belong to this task; no foreign raw handles. */
        struct discovery_root *s=NULL;
        struct object *source=NULL;
        unsigned matches=0;
        for(unsigned k=0;k<objects_hw;k++)if(objects[k].refs&&!objects[k].device){
            struct discovery_root *candidate=find_discovery_root(&objects[k],share);
            if(candidate){s=candidate;source=&objects[k];matches++;}
        }
        if(matches!=1||!s||!source||source->root_uncertain||!source->card_known||
           source->gpu_id!=o->gpu_id||!root_access(s)||!s->numa_known||!s->device_native||
           s->device_instance!=r->device_instance||s->subdevice_instance!=r->subdevice_instance)return 22;
        if(source!=o)fprintf(stderr,"NVG_SHARED_DEVICE_CROSS_CONTROL client=0x%x share=0x%x\n",r->handle,share);
    }
    struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=r->handle,.cls=NVG_RM_DEVICE,
        .params=(uintptr_t)&d,.size=sizeof(d),.status=UINT32_MAX};
    int rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->handle||q.cls!=NVG_RM_DEVICE||
             q.params!=(uintptr_t)&d||q.size!=sizeof(d)||q.status==UINT32_MAX||
             (!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
    if(rc){
        fprintf(stderr,"NVG_DEVICE_NATIVE_REJECT rc=%d status=0x%x client=0x%x native_object=0x%x share=0x%x\n",
            rc,q.status,r->handle,q.object,share);
        NVG_UNCERTAIN(o);return rc;
    }
    if(!q.status&&share!=r->handle)
        fprintf(stderr,"NVG_SHARED_DEVICE_NATIVE client=0x%x share=0x%x native_object=0x%x\n",r->handle,share,q.object);
    if(!q.status){r->device_guest=arg->object;r->device_native=q.object;r->share_client=!share||share==r->handle?0:share;r->multi_va=multi_va;
        if(!r->attached)fprintf(stderr,"NVG_OBSERVED_DEVICE_NATIVE client=0x%x native_object=0x%x\n",r->handle,q.object);
        if(multi_va)fprintf(stderr,"NVG_MULTI_VA_DEVICE_NATIVE client=0x%x native_object=0x%x\n",r->handle,q.object);
        if(advanced)fprintf(stderr,"NVG_ADVANCED_DEVICE_NATIVE client=0x%x native_object=0x%x va_size=0x%llx\n",
            r->handle,q.object,(unsigned long long)NVG_DEVICE_ADVANCED_VA);}
    arg->status=q.status;
    return 0;
}
/* Stage 94: subdevice below an owned, physically allocated device. */
static int alloc_discovery_subdevice(struct object *o,struct nvg_rm_alloc *arg){
    if(!register_query||!root_discovery)return 95;
    if(o->root_uncertain)return 16;
    if(!arg->object||arg->object==arg->root||arg->object==arg->parent||
       arg->size!=sizeof(struct nvg_subdevice_params))return 22;
    if(!arg->params)return 14;
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->device_native||
       arg->parent!=r->device_guest)return 22;
    if(r->subdevice_native)return 16;
    if(root_guest_used(r,arg->object))return 22;
    unsigned parent=(unsigned)(o-objects)+1;
    int registered=0;
    for(unsigned k=0;k<objects_hw;k++)
        if(objects[k].refs&&objects[k].device&&objects[k].registration_confirmed&&
           objects[k].parent_plus_one==parent)registered=1;
    if(!registered)return 22;
    struct nvg_subdevice_params s;
    memcpy(&s,(const void*)(uintptr_t)arg->params,sizeof(s));
    if(s.subdevice!=r->subdevice_instance)return 22;
    struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=r->device_native,.cls=NVG_RM_SUBDEVICE,
        .params=(uintptr_t)&s,.size=sizeof(s),.status=UINT32_MAX};
    int rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.cls!=NVG_RM_SUBDEVICE||
             q.params!=(uintptr_t)&s||q.size!=sizeof(s)||q.status==UINT32_MAX||
             (!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status){r->subdevice_guest=arg->object;r->subdevice_native=q.object;}
    arg->status=q.status;return 0;
}
/* Stage 95: use only the already reviewed private VASPACE profile.
 * No guest-selected ranges, ATS, external ownership, or page faulting. */
static int alloc_discovery_va(struct object *o,struct nvg_rm_alloc *arg){
    if(!register_query||!root_discovery)return 95;
    if(o->root_uncertain)return 16;
    if(!arg->params)return 14;
    if(!arg->object||arg->object==arg->root||arg->object==arg->parent||
       arg->size!=sizeof(struct nvg_va_params))return 22;
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->device_native||
       !r->subdevice_native||arg->parent!=r->device_guest||
       arg->object==r->subdevice_guest)return 22;
    if(r->va_native&&!r->va_uvm)return 16;   /* a second VA space only beside nvidia-uvm's */
    if(root_guest_used(r,arg->object))return 22;
    unsigned parent=(unsigned)(o-objects)+1;
    int registered=0;
    for(unsigned k=0;k<objects_hw;k++)
        if(objects[k].refs&&objects[k].device&&objects[k].registration_confirmed&&
           objects[k].parent_plus_one==parent)registered=1;
    if(!registered)return 22;
    struct nvg_va_params input,va={0};
    memcpy(&input,(const void*)(uintptr_t)arg->params,sizeof(input));
    /* libcuda's cuInit (RTX 5050, 2026-12-03): the VA space nvidia-uvm will own, IS_EXTERNALLY_OWNED |
     * ENABLE_PAGE_FAULTING with base 0x1000 and nothing else. Only while this process has a UVM VA space
     * (UVM_INITIALIZE succeeded on an open /dev/nvidia-uvm, NVGUVM ABI 2); work on it waits for
     * UVM_REGISTER_GPU_VASPACE (va_takes_channels). */
    const int uvm_owned=input.flags==NVG_VA_UVM_OWNED&&input.base==NVG_VA_UVM_BASE;
    /* libcuda's cuInit (RTX 5050, 2026-12-04): after the nvidia-uvm VA space, a second private VA space on the
     * same Device with flags 0 and base 0x5000000, nothing else. Only beside a UVM-owned primary VA space. */
    if(r->va_native){
        if(!r->va_uvm||input.flags!=NVG_VA_CUDA_FLAGS||input.base!=NVG_VA_CUDA_BASE||input.index||input.size||
           input.start_internal||input.limit_internal||input.big_page||input.pasid){
            fprintf(stderr,"NVG_VA_SECOND_REFUSED client=0x%x primary_uvm=%d flags=0x%x base=0x%llx\n",
                    r->handle,r->va_uvm,input.flags,(unsigned long long)input.base);return 16;
        }
        unsigned slot=LT_SLOT(r,xva,native,DISCOVERY_XVA_MAX);
        if(slot==DISCOVERY_XVA_MAX)return 16;
        va.flags=input.flags;va.base=input.base;
        struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=r->device_native,.cls=NVG_RM_VASPACE,
            .params=(uintptr_t)&va,.size=sizeof(va),.status=UINT32_MAX};
        int rc=root_alloc(context,o->cookie,&q);
        if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.cls!=NVG_RM_VASPACE||
                 q.params!=(uintptr_t)&va||q.size!=sizeof(va)||q.status==UINT32_MAX||
                 (!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
        if(rc){NVG_UNCERTAIN(o);return rc;}
        if(!q.status){
            r->xva[slot].guest=arg->object;r->xva[slot].native=q.object;
            if(!va.base||va.base<input.base||!va.size||va.size-1>UINT64_MAX-va.base||
               (va.base&4095u)||(va.size&4095u)){
                NVG_UNCERTAIN(o);return 5;
            }
            r->xva[slot].base=va.base;r->xva[slot].limit=va.base+(va.size-1);
            va.pad=va.pad2=0;
            memcpy((void*)(uintptr_t)arg->params,&va,sizeof(va));
            fprintf(stderr,"NVG_VA_SECOND client=0x%x vaspace=0x%x base=0x%llx size=0x%llx\n",r->handle,arg->object,
                    (unsigned long long)va.base,(unsigned long long)va.size);
        }
        arg->status=q.status;return 0;
    }
    if(uvm_owned&&!nvg_uvm_any_initialized()){
        fprintf(stderr,"NVG_UVM_VA_REFUSED client=0x%x reason=no_initialized_uvm\n",r->handle);return 95;
    }
    if(input.index||(input.flags!=NVG_VA_RETRY_SYS&&!uvm_owned)||input.size||input.start_internal||
       input.limit_internal||input.big_page||(!uvm_owned&&input.base!=0&&input.base!=NVG_VA_BASE)||input.pasid)return 95;
    va.flags=input.flags;va.base=input.base;
    struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=r->device_native,.cls=NVG_RM_VASPACE,
        .params=(uintptr_t)&va,.size=sizeof(va),.status=UINT32_MAX};
    int rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.cls!=NVG_RM_VASPACE||
             q.params!=(uintptr_t)&va||q.size!=sizeof(va)||q.status==UINT32_MAX||
             (!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status){
        r->va_guest=arg->object;r->va_native=q.object;r->va_uvm=uvm_owned;r->va_uvm_serial=0;
        /* NVIDIA NV_VASPACE_ALLOCATION_PARAMETERS: base=0 requests RM's
         * default, NOT a mapping at zero (ALLOW_ZERO_ADDRESS is not set). */
        if(!va.base||va.base<input.base||!va.size||va.size-1>UINT64_MAX-va.base||
           (va.base&4095u)||(va.size&4095u)){
            NVG_UNCERTAIN(o);return 5;
        }
        /* vaspace_api.c: vaSize = vasLimit - vaBase + 1.
         * Store the inclusive absolute end, NOT the returned length. */
        r->va_base=va.base;r->va_limit=va.base+(va.size-1);
        va.pad=va.pad2=0;
        memcpy((void*)(uintptr_t)arg->params,&va,sizeof(va));
    }
    arg->status=q.status;return 0;
}
/* NVOS55: Linux reference 101 has cross-client VASPACE aliases, including
 * another control connection. RM, not the guest registry, owns the shared
 * address-space reference count. Only duplicate a live, owned VASPACE;
 * never accept a raw foreign native handle or a guest-selected class. */
int nvg_vfd_va_dup(nvg_vfd fd,struct nvg_dup55 *arg){
    if(!arg)return 14;
    if(arg->flags)return 95;
    if(!arg->client||!arg->parent||!arg->object||!arg->source_client||
       !arg->source_object||arg->client==arg->source_client)return 22;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *dst=find_discovery_root(o,arg->client),*src=NULL;
        struct object *source=NULL;
        unsigned matches=0;
        for(unsigned k=0;k<objects_hw;k++)if(objects[k].refs&&!objects[k].device){
            struct discovery_root *candidate=find_discovery_root(&objects[k],arg->source_client);
            if(candidate){src=candidate;source=&objects[k];matches++;}
        }
        if(o->device)rc=25;
        else if(!va_dup||!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain||(source&&source->root_uncertain))rc=16;
        else if(!matches){
            /* The source client is not one of this process: memory another process shared (libcuda's
             * cuIpcOpenMemHandle: RM_DUP_OBJECT with the exporter's client and memory handles, into the importer's
             * own client under its device). Only the destination is translated and checked; RM decides whether the
             * source exists and its share policy allows this client (the exporter's NV_ESC_RM_SHARE), as on Linux.
             * The duplicate is the importer's own object: tracked as a heap allocation and freed like one. */
            unsigned k=0;
            if(!dst||!root_access(dst)||!o->card_known||!dst->numa_known||!dst->device_native||arg->parent!=dst->device_guest||
               arg->object==dst->handle||root_guest_used(dst,arg->object)||root_native_used(dst,arg->object))rc=22;
            else if(!dst->heaps&&!(dst->heaps=calloc(DISCOVERY_HEAP_EXTRA_MAX,sizeof *dst->heaps)))rc=12;
            else{
                for(;k<dst->heaps_hw;k++)if(!dst->heaps[k].handle)break;
                if(k>=DISCOVERY_HEAP_EXTRA_MAX)rc=28;
                else{
                    struct nvg_dup55 q={.client=dst->handle,.parent=dst->device_native,.object=arg->object,
                        .source_client=arg->source_client,.source_object=arg->source_object,.status=UINT32_MAX};
                    rc=va_dup(context,o->cookie,&q);
                    if(!rc&&(q.client!=dst->handle||q.parent!=dst->device_native||q.object!=arg->object||
                             q.source_client!=arg->source_client||q.source_object!=arg->source_object||q.flags||q.status==UINT32_MAX))rc=5;
                    fprintf(stderr,"NVG_DUP_FOREIGN_NATIVE rc=%d status=0x%x object=0x%x source_client=0x%x source_object=0x%x\n",rc,q.status,arg->object,arg->source_client,arg->source_object);
                    if(rc)NVG_UNCERTAIN(o);
                    else{
                        if(!q.status){dst->heaps[k]=(struct discovery_heap_extra){.handle=arg->object,.owner=dst->handle};if(k>=dst->heaps_hw)dst->heaps_hw=k+1;}
                        arg->status=q.status;
                    }
                }
            }
        }
        else if(matches!=1||!src||!dst||!source->card_known||!o->card_known||
            source->gpu_id!=o->gpu_id||!root_access(src)||!root_access(dst)||
            !src->numa_known||!dst->numa_known||!src->device_native||!dst->device_native||
            src->device_instance!=dst->device_instance||
            !src->va_native||arg->source_object!=src->va_guest||
            arg->parent!=dst->device_guest||
            arg->object==dst->handle)rc=22;
        else if(dst->va_native)rc=16;
        else if(root_guest_used(dst,arg->object)||root_native_used(dst,arg->object))rc=22;
        else{
            /* Preserve the requested handle in the destination client;
             * source and parent are translated through tracked ownership. */
            struct nvg_dup55 q={.client=dst->handle,.parent=dst->device_native,
                .object=arg->object,.source_client=src->handle,.source_object=src->va_native,
                .status=UINT32_MAX};
            rc=va_dup(context,o->cookie,&q);
            if(!rc&&(q.client!=dst->handle||q.parent!=dst->device_native||
                     q.object!=arg->object||q.source_client!=src->handle||
                     q.source_object!=src->va_native||q.flags||q.status==UINT32_MAX))rc=5;
            if(rc)NVG_UNCERTAIN(o);
            else{
                if(!q.status){dst->va_guest=arg->object;dst->va_native=q.object;dst->va_base=src->va_base;dst->va_limit=src->va_limit;}
                arg->status=q.status;
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
static struct discovery_heap_extra *find_extra_heap(struct discovery_root *r,uint32_t h);
/* NV_ESC_RM_SHARE on a memory object or an event of an owned root (libcuda's cuIpcGetMemHandle / cuIpcGetEventHandle).
 * Only the names are translated: the client must be a root of this connection and the object one this registry
 * tracks under it (a heap allocation keeps RM's own handle; an event has a native name). The policy goes to RM
 * unchanged, which validates it and applies it to that object alone, as on Linux; a root, a device or an object
 * that is not the caller's is not shared from here. */
int nvg_vfd_rm_share(nvg_vfd fd,struct nvg_share57 *arg){
    if(!arg)return 14;
    if(!arg->client||!arg->object||arg->object==arg->client)return 22;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        uint32_t native=0;
        if(r&&find_extra_heap(r,arg->object))native=arg->object;
        if(r&&!native)for(unsigned k=0;k<LT_N(r,events);k++)if(r->events[k].native&&r->events[k].guest==arg->object)native=r->events[k].native;
        if(o->device)rc=25;
        else if(!rm_share||!root_discovery)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!native)rc=22;
        else{
            struct nvg_share57 q={.client=r->handle,.object=native,.policy=arg->policy,.status=UINT32_MAX};
            rc=rm_share(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=native||q.status==UINT32_MAX))rc=5;
            if(!rc)arg->status=q.status;
            fprintf(stderr,"NVG_RM_SHARE_NATIVE rc=%d status=0x%x object=0x%x target=0x%x access_mask=0x%x type=%u action=0x%x\n",rc,q.status,arg->object,
                    arg->policy.target,arg->policy.access_mask,arg->policy.type,arg->policy.action);
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Distinct from class 0x50a0 (128-byte NV_MEMORY_ALLOCATION_PARAMS).
 * The 0x70 FINN class has its own 24-byte virtual range ABI. Use only
 * the explicit owned VA, or the documented default (zero) with an
 * owned VA already present. No OS descriptor, arbitrary pointer or DMA. */
static int alloc_discovery_legacy(struct object *o,struct nvg_rm_alloc *arg){
    if(!heap_query||!root_discovery)return 95;
    if(o->root_uncertain)return 16;
    if(!arg->params)return 14;
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(!r||!root_access(r)||!r->numa_known||!r->device_native||!r->va_native||
       arg->parent!=r->device_guest||arg->size!=sizeof(struct nvg_legacy_virtual)||
       !arg->object)return 22;
    if(r->legacy_native)return 16;
    if(root_guest_used(r,arg->object))return 22;
    struct nvg_legacy_virtual in;
    memcpy(&in,(const void*)(uintptr_t)arg->params,sizeof(in));
    if(in.pad||(in.vaspace&&in.vaspace!=r->va_guest)||
       (in.offset&&(in.offset<r->va_base||in.offset>r->va_limit))||
       (in.limit&&(in.limit<in.offset||in.limit>r->va_limit)))return 95;
    struct nvg_legacy_virtual p={.offset=in.offset,.limit=in.limit,
        .vaspace=in.vaspace?r->va_native:0};
    const uint32_t native_va=p.vaspace;
    struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=r->device_native,.cls=NVG_RM_LEGACY_VIRTUAL,
        .params=(uintptr_t)&p,.size=sizeof(p),.status=UINT32_MAX};
    int rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.cls!=NVG_RM_LEGACY_VIRTUAL||
       q.params!=(uintptr_t)&p||q.size!=sizeof(p)||q.status==UINT32_MAX||
       (!q.status&&!q.object)))rc=5;
    if(!rc&&!q.status){
        if(root_native_used(r,q.object))rc=5;
        else{
            r->legacy_guest=arg->object;r->legacy_native=q.object;
            /* virt_mem_range.c: maxVA = vasLimit + 1, returned limit = maxVA - 1.
             * For explicit VASPACE the inclusive limit can equal the absolute end. */
            if(p.vaspace!=native_va||p.offset!=in.offset||p.limit<p.offset||
               (in.limit&&p.limit!=in.limit)||
               (in.vaspace&&p.limit!=(in.limit?in.limit:r->va_limit))){
                fprintf(stderr,"NVG_LEGACY_VIRTUAL_RANGE_MISMATCH offset=0x%llx limit=0x%llx expected_end=0x%llx vaspace_match=%d\n",
                    (unsigned long long)p.offset,(unsigned long long)p.limit,
                    (unsigned long long)(in.limit?in.limit:r->va_limit),p.vaspace==native_va);
                /* The allocation envelope and returned handle are already proven.
                 * Roll back exactly that object, so a bad payload need not poison
                 * the entire control file if native RM confirms the free. */
                struct nvg_rm_free f={.root=r->handle,.parent=r->device_native,
                    .object=r->legacy_native,.status=UINT32_MAX};
                int fr=root_free(context,o->cookie,&f);
                if(!fr&&!f.status&&f.root==r->handle&&f.parent==r->device_native&&
                   f.object==r->legacy_native){
                    r->legacy_guest=r->legacy_native=0;
                    fprintf(stderr,"NVG_LEGACY_VIRTUAL_ROLLBACK status=0x0\n");
                    return 5;
                }
                rc=5;
            }
        }
    }
    if(rc){
        fprintf(stderr,"NVG_LEGACY_VIRTUAL_NATIVE_REJECT rc=%d status=0x%x native_object=0x%x base=0x%llx end=0x%llx returned_limit=0x%llx\n",
            rc,q.status,q.object,(unsigned long long)r->va_base,
            (unsigned long long)r->va_limit,(unsigned long long)p.limit);
        NVG_UNCERTAIN(o);return rc;
    }
    if(!q.status){p.vaspace=in.vaspace;p.pad=0;memcpy((void*)(uintptr_t)arg->params,&p,sizeof(p));}
    arg->status=q.status;return 0;
}
/* Undo a GL image mapping in the legacy virtual object (gl_legacy_map_locked) with the NVOS47 RM expects. */
static int gl_legacy_unmap(struct object *o,struct discovery_root *r,struct discovery_heap_extra *m,uint32_t *status){
    struct nvg_dma_unmap q={.root=r->handle,.device=r->device_native,.dma=r->legacy_native,.memory=m->handle,
        .dma_offset=m->gl_map_offset,.status=UINT32_MAX};
    int rc=dma_unmap(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.device!=r->device_native||q.dma!=r->legacy_native||q.memory!=m->handle||
        q.dma_offset!=m->gl_map_offset||q.size||q.flags||q.status==UINT32_MAX))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    *status=q.status;
    if(!q.status){m->gl_mapped=0;m->gl_map_offset=0;}
    fprintf(stderr,"NVG_GL_LEGACY_UNMAP_NATIVE rc=0 status=0x%x\n",q.status);
    return 0;
}
static int free_discovery_legacy(struct object *o,struct discovery_root *r,struct nvg_rm_free *arg){
    if(!r->legacy_native||arg->object!=r->legacy_guest||arg->parent!=r->device_guest)return 22;
    for(unsigned i=0;i<LT_N(r,channels);i++)for(unsigned k=0;k<DISCOVERY_ENGINE_MAX;k++)
        if(r->channels[i].native&&r->channels[i].engines[k].mapped)return 16;
    for(unsigned k=0;k<r->heaps_hw;k++)if(r->heaps[k].handle&&r->heaps[k].gl_mapped){
        uint32_t status=0;int rc=gl_legacy_unmap(o,r,&r->heaps[k],&status);if(rc)return rc;if(status){arg->status=status;return 0;}}
    struct nvg_rm_free q={.root=r->handle,.parent=r->device_native,.object=r->legacy_native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.object!=r->legacy_native||q.status==UINT32_MAX))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status)r->legacy_native=r->legacy_guest=0;
    arg->status=q.status;return 0;
}
/* Allocate only the observed graphics TSG, with no notifier or context
 * handles and the client's already owned VA. No channel scheduling here. */
/* Every refusal names its reason and, once read, the parameters (unbudgeted: libcuda's TSG, k1cuctx4, was refused
 * with no trace of which check). Observation only: the checks are the same. */
static int xva_slot(const struct discovery_root *r,uint32_t guest);
/* R4: the native VA space a guest hVASpace names, the primary or a second one (xva), 0 when it is neither */
static uint32_t va_native_for(const struct discovery_root *r,uint32_t guest){
    if(!guest)return 0;
    if(guest==r->va_guest)return r->va_native;
    int k=xva_slot(r,guest);return k>=0?r->xva[k].native:0;
}
static int tsg_refused(const struct discovery_root *r,const struct nvg_rm_alloc *arg,const char *why,const struct nvg_tsg_params *in,int rc){
    if(in)fprintf(stderr,"NVG_TSG_REFUSED client=0x%x parent=0x%x object=0x%x reason=%s rc=%d error=0x%x ecc=0x%x vaspace=0x%x engine=0x%x vgpu=%u reserved=0x%x reserved2=0x%x internal_flags=0x%x own_va=0x%x second_va=0x%x\n",
        arg->root,arg->parent,arg->object,why,rc,in->error,in->ecc,in->vaspace,in->engine,in->vgpu,in->reserved,in->reserved2,in->internal_flags,
        r?r->va_guest:0,r&&r->xva?r->xva[0].guest:0);
    else fprintf(stderr,"NVG_TSG_REFUSED client=0x%x parent=0x%x object=0x%x reason=%s rc=%d root=%d access=%d numa=%d subdevice=%d va=%d tsg_known=%d device=%d name_used=%d\n",
        arg->root,arg->parent,arg->object,why,rc,r!=NULL,r&&root_access(r),r&&r->numa_known,r&&r->subdevice_native!=0,r&&r->va_native!=0,
        r&&r->tsg_known,r&&arg->parent==r->device_guest,r&&root_guest_used(r,arg->object));
    return rc;
}
static int worker_engine_known(struct discovery_root *r,uint32_t id);
static int alloc_discovery_tsg(struct object *o,struct nvg_rm_alloc *arg){
    if(o->root_uncertain)return tsg_refused(NULL,arg,"root_uncertain",NULL,16);
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->subdevice_native||!r->va_native||
       !r->tsg_known||arg->parent!=r->device_guest||!arg->object||root_guest_used(r,arg->object))
        return tsg_refused(r,arg,o->card_known?"prerequisite":"card_unknown",NULL,22);
    if(!va_takes_channels(r))return tsg_refused(r,arg,"va_not_registered",NULL,95);
    if(arg->size!=sizeof(struct nvg_tsg_params))return tsg_refused(r,arg,"size",NULL,95);
    struct nvg_tsg_params in={0};
    int rc=caps_copyin(&in,arg->params,sizeof(in));if(rc)return tsg_refused(r,arg,"copyin",NULL,rc);
    /* hVASpace 0 on a device allocated with NV_DEVICE_ALLOCATION_VAMODE_MULTIPLE_VASPACES: RM gives the TSG no VA space
     * (kernel_channel_group_api.c skips vaspaceGetByHandleOrDeviceDefault for that mode and a null handle) and each
     * subcontext brings its own, checked in alloc_discovery_ctx against the client's own VA. libcuda's form
     * (k1cuctx5). On any other device a null handle would mean the device default VA, which stays refused. */
    const int no_va=!in.vaspace&&r->multi_va;
    /* libcuda's second TSG (cuc5) is for a copy engine (COPY4, 0xd on the 5050): a copy engine this GPU lists for the
     * client (NV2080_CTRL_CMD_GPU_GET_ENGINES_V2, engine_ids) is admitted and sent to RM as asked; RM checks it again. */
    const int engine_ok=in.engine==NVG_ENGINE_GRAPHICS||(NVG_ENGINE_IS_COPY(in.engine)&&worker_engine_known(r,in.engine));
    /* R4: hVASpace is any VA space of this client (primary or second): RM checks it belongs to the device */
    const uint32_t tsg_va=no_va?0:va_native_for(r,in.vaspace);
    if(in.error||in.ecc||(!tsg_va&&!no_va)||!engine_ok||
       in.vgpu||in.reserved||in.reserved2||in.internal_flags)return tsg_refused(r,arg,"params",&in,95);
    unsigned k=LT_SLOT(r,tsg,native,DISCOVERY_TSG_MAX);
    if(k==DISCOVERY_TSG_MAX)return 28;
    struct nvg_tsg_params p={.vaspace=tsg_va,.engine=in.engine};
    struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=r->device_native,.cls=NVG_RM_TSG,.params=(uintptr_t)&p,.size=sizeof(p),.status=UINT32_MAX};
    rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.cls!=NVG_RM_TSG||q.params!=(uintptr_t)&p||q.size!=sizeof(p)||
       q.status==UINT32_MAX||(!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{if(!q.status)r->tsg[k]=(struct discovery_tsg){.guest=arg->object,.native=q.object,.engine=in.engine,.own_va=!no_va,.va=tsg_va};arg->status=q.status;}
    fprintf(stderr,"NVG_TSG_NATIVE rc=%d status=0x%x va=%s engine=0x%x\n",rc,q.status,no_va?"per-subcontext":"own",in.engine);
    return rc;
}
/* Reference events 223+: context share under a live owned TSG.
 * Reuse the existing native context-share allocation ABI. */
/* ICD channel bridge: use the same RM callbacks as the native probe, but
 * names, VA spans and dependencies are resolved within the guest RM client.
 * The ICD owns command production; no synthetic pushbuffer is submitted here. */
static struct discovery_channel *worker_find_channel(struct discovery_root *r,uint32_t h){
    if(r&&h)for(unsigned i=0;i<LT_N(r,channels);i++)
        if(r->channels[i].guest==h&&r->channels[i].native)return &r->channels[i];
    return NULL;
}
/* nvidia-uvm external ranges and the RM memory mapped into them (UVM_CREATE_EXTERNAL_RANGE 0x49,
 * UVM_MAP_EXTERNAL_ALLOCATION 0x21, UVM_FREE 0x22), recorded only after nvidia-uvm returned NV_OK for them, per UVM
 * connection (its serial). libcuda puts its channel's GPFIFO there (k1cuctx14): the GPU VA is the CPU address of
 * its MAP_FIXED view. Observation of what UVM did, never a mapping of our own. */
#define UVM_RECORD_MAX 65536   /* zero pages past the high-water marks */
static struct {uint64_t serial,base,length;} uvm_ranges[UVM_RECORD_MAX];
static struct {uint64_t serial,base,length,offset;uint32_t client,memory;} uvm_maps[UVM_RECORD_MAX];
static unsigned uvm_ranges_hw,uvm_maps_hw;
void nvg_vfd_uvm_range_created(uint64_t serial,uint64_t base,uint64_t length){
    pthread_mutex_lock(&lock);unsigned k=0;
    while(k<uvm_ranges_hw&&uvm_ranges[k].serial)k++;
    if(k<UVM_RECORD_MAX&&serial&&length&&base<=UINT64_MAX-length){if(k>=uvm_ranges_hw)uvm_ranges_hw=k+1;uvm_ranges[k].serial=serial;uvm_ranges[k].base=base;uvm_ranges[k].length=length;}
    else fprintf(stderr,"NVG_UVM_RANGE_UNRECORDED base=0x%llx length=0x%llx\n",(unsigned long long)base,(unsigned long long)length);
    pthread_mutex_unlock(&lock);
}
void nvg_vfd_uvm_mapped(uint64_t serial,uint32_t client,uint32_t memory,uint64_t base,uint64_t length,uint64_t offset){
    pthread_mutex_lock(&lock);unsigned k=0,inside=0;
    for(unsigned j=0;j<uvm_ranges_hw;j++)if(uvm_ranges[j].serial==serial&&base>=uvm_ranges[j].base&&length&&
        base-uvm_ranges[j].base<=uvm_ranges[j].length&&length<=uvm_ranges[j].length-(base-uvm_ranges[j].base))inside=1;
    while(k<uvm_maps_hw&&uvm_maps[k].serial)k++;
    if(inside&&k<UVM_RECORD_MAX){if(k>=uvm_maps_hw)uvm_maps_hw=k+1;uvm_maps[k].serial=serial;uvm_maps[k].base=base;uvm_maps[k].length=length;uvm_maps[k].offset=offset;uvm_maps[k].client=client;uvm_maps[k].memory=memory;}
    fprintf(stderr,"NVG_UVM_MAP_RECORD client=0x%x memory=0x%x base=0x%llx length=0x%llx offset=0x%llx recorded=%u\n",client,memory,
        (unsigned long long)base,(unsigned long long)length,(unsigned long long)offset,inside&&k<UVM_RECORD_MAX);
    pthread_mutex_unlock(&lock);
}
void nvg_vfd_uvm_unmapped(uint64_t serial,uint64_t base,uint64_t length){
    pthread_mutex_lock(&lock);
    for(unsigned k=0;k<uvm_maps_hw;k++)if(uvm_maps[k].serial==serial&&uvm_maps[k].base<base+length&&base<uvm_maps[k].base+uvm_maps[k].length)uvm_maps[k].serial=0;
    pthread_mutex_unlock(&lock);
}
void nvg_vfd_uvm_freed(uint64_t serial,uint64_t base){
    pthread_mutex_lock(&lock);
    for(unsigned j=0;j<uvm_ranges_hw;j++)if(uvm_ranges[j].serial==serial&&uvm_ranges[j].base==base){
        for(unsigned k=0;k<uvm_maps_hw;k++)if(uvm_maps[k].serial==serial&&uvm_maps[k].base>=base&&uvm_maps[k].base-base<uvm_ranges[j].length)uvm_maps[k].serial=0;
        uvm_ranges[j].serial=0;
    }
    for(unsigned k=0;k<uvm_maps_hw;k++)if(uvm_maps[k].serial==serial&&uvm_maps[k].base==base)uvm_maps[k].serial=0;
    pthread_mutex_unlock(&lock);
}
/* the heap that UVM shows at [va, va+bytes) in this root's registered VA space, with the offset of va in it */
static struct discovery_heap_extra *worker_heap(struct discovery_root *r,uint32_t h);
static struct discovery_heap_extra *uvm_heap_at(struct discovery_root *r,uint64_t va,uint64_t bytes,uint64_t *off){
    if(!r->va_uvm||!r->va_uvm_serial||!nvg_uvm_serial_live(r->va_uvm_serial)||!bytes)return NULL;
    for(unsigned k=0;k<uvm_maps_hw;k++){
        if(uvm_maps[k].serial!=r->va_uvm_serial||uvm_maps[k].client!=r->handle||va<uvm_maps[k].base||
           va-uvm_maps[k].base>uvm_maps[k].length||bytes>uvm_maps[k].length-(va-uvm_maps[k].base))continue;
        struct discovery_heap_extra *h=worker_heap(r,uvm_maps[k].memory);
        uint64_t o=uvm_maps[k].offset+(va-uvm_maps[k].base);
        if(!h||h->virt||h->sparse||o<uvm_maps[k].offset||o>h->size||bytes>h->size-o)return NULL;
        *off=o;return h;
    }
    return NULL;
}
static struct discovery_heap_extra *worker_heap(struct discovery_root *r,uint32_t h){
    if(h)for(unsigned i=0;i<r->heaps_hw;i++)if(r->heaps[i].handle==h)return &r->heaps[i];
    return NULL;
}
static int worker_engine_known(struct discovery_root *r,uint32_t id){
    return id<NVG_ENGINE_MAX&&r->engine_ids[id];
}
/* 'released' names the memory being freed when a TSG channel whose error (or ECC error) memory it is goes with it
 * (worker_free_dependants): such a channel is no dependency of that free. */
static int worker_channel_dependency_but(struct discovery_root *r,uint32_t h,uint32_t released){
    if(!h)return 0;
    for(unsigned k=0;k<LT_N(r,channels);k++){
        struct discovery_channel *c=&r->channels[k];
        if(released&&c->native&&c->parent_guest!=r->device_guest&&(c->error==released||c->ecc==released))continue;
        if(c->native&&(h==c->ring||h==c->ring_phys||h==c->userd||h==c->ctx||h==c->parent_guest||h==c->error||h==c->ecc||h==c->zcull_virt))return 1;
    }
    /* A ZCULL context buffer bound by NV2080_CTRL_CMD_GR_CTXSW_ZCULL_BIND
     * stays mapped for the lifetime of its channel or TSG. */
    for(unsigned k=0;k<LT_N(r,tsg);k++)if(r->tsg[k].native&&r->tsg[k].zcull_virt&&r->tsg[k].zcull_virt==h)return 1;
    return 0;
}
static int worker_channel_dependency(struct discovery_root *r,uint32_t h){return worker_channel_dependency_but(r,h,0);}
/* NVOS03 Context DMA: only an owned physical memory object's range.
 * No arbitrary system addresses or caller-supplied native handles. */
static struct discovery_notifier *worker_find_notifier(struct discovery_root *r,uint32_t h){
    if(h)for(unsigned k=0;k<LT_N(r,notifiers);k++)if(r->notifiers[k].guest==h&&r->notifiers[k].native)return &r->notifiers[k];
    return NULL;
}
static int worker_alloc_notifier(struct object *o,struct nvg_rm_alloc *arg){
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(o->root_uncertain)return 16;
    if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->device_native||
       arg->parent!=r->device_guest||!arg->object||root_guest_used(r,arg->object))return 22;
    if(arg->size!=sizeof(struct nvg_context_dma))return 95;
    struct nvg_context_dma in={0};
    int rc=caps_copyin(&in,arg->params,sizeof(in));if(rc)return rc;
    /* NVOS03 access, preallocate, GPU mappable, PTE kind, mapping,
     * cache snoop and hash table. Reject reserved access/kind and fields. */
    if((in.flags&~0x30138007u)||(in.flags&3u)==3||((in.flags>>16)&3u)==3||in.pad||in.limit<in.offset||
       (in.subdevice&&in.subdevice!=r->subdevice_guest))return 95;
    struct discovery_heap_extra *m=worker_heap(r,in.memory);
    if(!m||m->virt||!m->mapping.claimed||!m->mapping.map.io_live||in.limit>=m->size)return 22;
    unsigned k=LT_SLOT(r,notifiers,native,DISCOVERY_NOTIFIER_MAX);
    if(k==DISCOVERY_NOTIFIER_MAX)return 28;
    struct nvg_context_dma p=in;p.subdevice=in.subdevice?r->subdevice_native:0;
    struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=r->device_native,.cls=NVG_RM_CONTEXT_DMA,
        .params=(uintptr_t)&p,.size=sizeof(p),.status=UINT32_MAX};
    rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.cls!=NVG_RM_CONTEXT_DMA||
       q.params!=(uintptr_t)&p||q.size!=sizeof(p)||q.status==UINT32_MAX||
       (!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{if(!q.status){r->notifiers[k]=(struct discovery_notifier){.guest=arg->object, .native=q.object,.memory=in.memory,.offset=in.offset,.limit=in.limit};
        for(unsigned x=0;x<LT_N(r,released_notifiers);x++)if(r->released_notifiers[x]==arg->object)r->released_notifiers[x]=0;}arg->status=q.status;}
    fprintf(stderr,"NVG_ICD_NOTIFIER_NATIVE rc=%d status=0x%x\n",rc,q.status);
    return rc;
}
/* NVOS39's hObjectParent is the client, not the device.
 * NVIDIA's deprecated entry point derives the parent from hMemory. */
int nvg_vfd_context_dma39(nvg_vfd fd,struct nvg_context_dma39 *arg){
    if(!arg)return 14;
    if(arg->cls!=NVG_RM_CONTEXT_DMA||arg->selector||!arg->root||!arg->object)return 95;
    pthread_mutex_lock(&lock);int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];struct discovery_root *r=find_discovery_root(o,arg->root);
        if(o->device)rc=25;
        else if(!root_discovery||!root_alloc)rc=95;
        else if(!r||!r->device_guest)rc=22;
        else{
            struct nvg_context_dma p={.subdevice=arg->subdevice,.flags=arg->flags,.memory=arg->memory,.offset=arg->offset,.limit=arg->limit};
            struct nvg_rm_alloc q={.root=arg->root,.parent=r->device_guest,.object=arg->object,.cls=arg->cls,.params=(uintptr_t)&p,.size=sizeof(p),.status=UINT32_MAX};
            rc=worker_alloc_notifier(o,&q);
            if(!rc)arg->status=q.status;
        }
    }
    pthread_mutex_unlock(&lock);
    fprintf(stderr,"NVG_CONTEXT_DMA39 root=0x%x object=0x%x memory=0x%x flags=0x%x offset=0x%llx limit=0x%llx rc=%d status=0x%x\n",arg->root,arg->object,arg->memory,arg->flags,(unsigned long long)arg->offset,(unsigned long long)arg->limit,rc,arg->status);
    return rc;
}
static int worker_free_notifier(struct object *o,struct discovery_root *r,struct discovery_notifier *n,uint32_t *status){
    if(worker_channel_dependency(r,n->guest))return 16;
    struct nvg_rm_free q={.root=r->handle,.parent=r->device_native,.object=n->native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.object!=n->native||q.status==UINT32_MAX))rc=5;
    if(rc)NVG_UNCERTAIN(o);else{*status=q.status;if(!q.status)*n=(struct discovery_notifier){0};}
    return rc;
}

/* unbudgeted: every refused channel says why, with the guest's class */
#define CHANNEL_REFUSE(code,why) do{fprintf(stderr,"NVG_CHANNEL_REFUSED class=0x%x parent=0x%x object=0x%x reason=%s rc=%d\n",arg->cls,arg->parent,arg->object,why,code);return code;}while(0)
static int worker_alloc_channel(struct object *o,struct nvg_rm_alloc *arg){
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(o->root_uncertain)CHANNEL_REFUSE(16,"root_uncertain");
    if(!r)CHANNEL_REFUSE(22,"root_unknown");
    if(!root_access(r)||!r->numa_known||!o->card_known)CHANNEL_REFUSE(22,"root_not_registered");
    if(!r->va_native)CHANNEL_REFUSE(22,"no_vaspace");
    if(!dma_map||!dma_unmap)CHANNEL_REFUSE(22,"no_dma_callbacks");
    if(!(r->channel_known&(arg->cls==NVG_RM_GPFIFO_A?2u:1u)))CHANNEL_REFUSE(22,"class_not_in_class_list");
    if(!arg->object||root_guest_used(r,arg->object))CHANNEL_REFUSE(22,"handle_taken");
    if(!va_takes_channels(r))CHANNEL_REFUSE(95,"vaspace_not_registered_with_uvm");
    if(arg->size!=sizeof(struct nvg_channel_params))CHANNEL_REFUSE(95,"params_size");
    struct nvg_channel_params in={0},p={0};
    int rc=caps_copyin(&in,arg->params,sizeof(in));if(rc)return rc;
    fprintf(stderr,"NVG_ICD_CHANNEL_INPUT class=0x%x parent=0x%x engine=%u flags=0x%x entries=%u fifo=0x%llx ctx=0x%x va=0x%x handle_va=0x%x userd=0x%x userd_offset=0x%llx error=0x%x ecc=0x%x buffer=0x%x\n",
        arg->cls,arg->parent,in.engine,in.flags,in.fifo_entries,(unsigned long long)in.fifo_offset,in.context,in.vaspace,in.handle_vaspace,in.userd[0],(unsigned long long)in.userd_offset[0],in.error,in.ecc,in.buffer);
    /* NVOS04 default (immediate eligibility) and delayed scheduling are
     * both valid. Native RM determines when a group actually runs.
     * No privileged channels or supplied physical descriptors. */
    const uint32_t allowed=0x794000d0u;
    if(in.flags&~allowed)CHANNEL_REFUSE(95,"flags");
    /* engine 0 (NULL) inside a TSG: RM gives the channel the TSG's engine (kernel_channel.c, per-runlist CHRAM): GRAPHICS,
     * or the copy engine of libcuda's copy TSG (cuc6); libcuda's form (k1cuctx14). On the Device it stays refused. */
    struct discovery_tsg *t=NULL;
    if(arg->parent!=r->device_guest)for(unsigned k=0;k<LT_N(r,tsg);k++)if(r->tsg[k].native&&r->tsg[k].guest==arg->parent)t=&r->tsg[k];
    const int inherit=!in.engine&&arg->parent!=r->device_guest;
    const uint32_t engine=inherit?(t?t->engine:NVG_ENGINE_GRAPHICS):in.engine;
    if(!worker_engine_known(r,engine))CHANNEL_REFUSE(95,"engine");
    /* hObjectBuffer: RM's GPFIFO channel never reads it (kernel_channel.c sends GSP 0 in its place); libcuda names its own
     * physical memory there (k1cuctx15). Only that: physical memory of this root, sent as its RM handle. */
    struct discovery_heap_extra *pushbuf=in.buffer?worker_heap(r,in.buffer):NULL;
    if(in.buffer&&(!pushbuf||pushbuf->virt||pushbuf->sparse))CHANNEL_REFUSE(95,"push_buffer_handle_not_root_memory");
    if(!in.fifo_entries||in.fifo_entries>32768||(in.fifo_entries&(in.fifo_entries-1))||(in.fifo_offset&7u))CHANNEL_REFUSE(95,"fifo_entries_or_offset");
    struct discovery_notifier *error=worker_find_notifier(r,in.error),*ecc=worker_find_notifier(r,in.ecc);
    /* or, for the error notifier, physical memory of this root at least one NvNotification long (libcuda's type 13
     * page): RM fills a Context DMA's chid at creation and only keeps any other handle (_kchannelNotifyOfChid) */
    struct discovery_heap_extra *error_mem=!error&&in.error?worker_heap(r,in.error):NULL;
    if(error_mem&&(error_mem->virt||error_mem->sparse||error_mem->size<16))error_mem=NULL;
    if((in.error&&!error&&!error_mem)||(in.ecc&&!ecc))CHANNEL_REFUSE(22,"error_or_ecc_not_a_context_dma_or_memory");
    uint32_t parent=r->device_native,ctx=0,chan_va=r->va_native;
    if(arg->parent!=r->device_guest){
        /* no subcontext (hContextShare 0): only in a copy TSG that has its own VA space and no subcontexts (cuc6); RM puts
         * the channel in the TSG's VA. A GRAPHICS TSG still needs one of its own subcontexts. */
        const int bare=t&&!in.context&&t->own_va&&NVG_ENGINE_IS_COPY(t->engine)&&!tsg_has_ctx(t);
        int ci=t&&!bare?tsg_ctx(t,in.context):-1;
        if(ci<0&&!bare)CHANNEL_REFUSE(22,t?"context_not_in_tsg":"parent_not_device_or_tsg");
        /* R4: the channel's VA is its subcontext's, else its TSG's; its spans are looked up in that VA */
        chan_va=!bare&&t->ctx_va[ci]?t->ctx_va[ci]:t->va?t->va:r->va_native;
        parent=t->native;ctx=bare?0:t->ctx_native[ci];
    }else if(in.context)CHANNEL_REFUSE(95,"context_without_tsg");
    if((in.vaspace&&va_native_for(r,in.vaspace)!=chan_va)||(in.handle_vaspace&&va_native_for(r,in.handle_vaspace)!=chan_va))CHANNEL_REFUSE(22,"vaspace");
    uint64_t bytes=(uint64_t)in.fifo_entries*8;
    struct discovery_heap_extra *ring=NULL;
    for(unsigned k=0;k<r->heaps_hw;k++){
        struct discovery_heap_extra *v=&r->heaps[k];
        if(v->virt&&(v->va?v->va:r->va_native)==chan_va&&v->bound_memory&&!v->bound_phys&&(!v->bound_offset||v->bound_offset==v->offset)&&in.fifo_offset>=v->offset&&   /* whole binds only (R10) */
           in.fifo_offset-v->offset<=v->bound_size&&bytes<=v->bound_size-(in.fifo_offset-v->offset)){ring=v;break;}
    }
    /* or a span that nvidia-uvm maps in this root's registered VA space (libcuda, k1cuctx14) */
    uint64_t uvm_off=0;struct discovery_heap_extra *uvm_ring=ring||chan_va!=r->va_native?NULL:uvm_heap_at(r,in.fifo_offset,bytes,&uvm_off);
    if(uvm_ring)ring=uvm_ring;
    if(!ring){fprintf(stderr,"NVG_ICD_CHANNEL_REFUSED reason=unowned_fifo_span bytes=0x%llx\n",(unsigned long long)bytes);CHANNEL_REFUSE(22,"unowned_fifo_span");}
    struct discovery_heap_extra *phys=uvm_ring?uvm_ring:worker_heap(r,ring->bound_memory);
    if(!phys||phys->virt||!phys->mapping.claimed||!phys->mapping.map.io_live)CHANNEL_REFUSE(22,"fifo_backing_not_cpu_mapped");
    if(in.userd[0]){
        struct discovery_heap_extra *u=worker_heap(r,in.userd[0]);
        if(!u||u->virt||(in.userd_offset[0]&511u)||in.userd_offset[0]>u->size||u->size-in.userd_offset[0]<512)CHANNEL_REFUSE(22,"userd");
    }else if(in.userd_offset[0])CHANNEL_REFUSE(95,"userd_offset_without_userd");
    /* Reconstruct, rather than pass arbitrary descriptors/reserved fields. */
    p.fifo_offset=in.fifo_offset;p.fifo_entries=in.fifo_entries;p.flags=in.flags;p.buffer=in.buffer;   /* heap handles are RM's own */
    p.engine=in.engine;p.context=in.context;p.vaspace=in.vaspace;p.handle_vaspace=in.handle_vaspace;
    p.userd[0]=in.userd[0];p.userd_offset[0]=in.userd_offset[0];p.error=in.error;p.ecc=in.ecc;
    if(memcmp(&p,&in,sizeof(p))){
        const unsigned char *a=(const unsigned char*)&p,*b=(const unsigned char*)&in;
        size_t k=0;while(k<sizeof(p)&&a[k]==b[k])k++;
        fprintf(stderr,"NVG_ICD_CHANNEL_REFUSED reason=unreviewed_parameter byte=%zu\n",k);CHANNEL_REFUSE(95,"unreviewed_parameter");
    }
    p.context=ctx;p.vaspace=in.vaspace?chan_va:0;p.handle_vaspace=in.handle_vaspace?chan_va:0;
    p.error=error?error->native:error_mem?error_mem->handle:0;p.ecc=ecc?ecc->native:0;   /* heap handles are RM's own */
    unsigned k=LT_SLOT(r,channels,native,DISCOVERY_CHANNEL_MAX);
    if(k==DISCOVERY_CHANNEL_MAX)CHANNEL_REFUSE(28,"channel_table_full");
    struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=parent,.cls=arg->cls,.params=(uintptr_t)&p,.size=sizeof(p),.status=UINT32_MAX};
    rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=parent||q.cls!=arg->cls||q.params!=(uintptr_t)&p||
       q.size!=sizeof(p)||q.status==UINT32_MAX||(!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{
        if(!q.status)r->channels[k]=(struct discovery_channel){.guest=arg->object,.native=q.object,.cls=arg->cls,.parent_guest=arg->parent,.parent_native=parent,
            .ctx=in.context,.ring=ring->handle,.ring_phys=phys->handle,.userd=in.userd[0],.engine=engine,.error=in.error,.ecc=in.ecc,
            .scheduled=!(in.flags&NVG_CHANNEL_DELAY_SCHEDULE)};
        arg->status=q.status;
        /* cid/subdevice_id are public output identifiers, not native handles
         * or descriptor addresses. Preserve the guest input namespace. */
        if(!q.status){in.cid=p.cid;in.subdevice_id=p.subdevice_id;rc=caps_copyout(arg->params,&in,sizeof(in));}
    }
    fprintf(stderr,"NVG_ICD_GPFIFO_NATIVE class=0x%x rc=%d status=0x%x engine=%u%s fifo=%s error=%s\n",arg->cls,rc,q.status,in.engine,
        inherit?" (TSG's)":"",uvm_ring?"uvm":"own_va",error_mem?"memory":error?"context_dma":"none");
    return rc;
}
#undef CHANNEL_REFUSE
static int worker_engine_slot(uint32_t cls){return cls==0x9072u?4:cls==0xcd40u?5:cls==NVG_RM_OFA?6:cls==NVG_RM_NVDEC?7:cls==NVG_RM_NVENC?8:engine_slot(cls);}
static int worker_alloc_engine(struct object *o,struct nvg_rm_alloc *arg){
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(o->root_uncertain)return 16;
    if(!r||!root_access(r)||!r->numa_known||!o->card_known||!arg->object||root_guest_used(r,arg->object))return 22;
    struct discovery_channel *c=worker_find_channel(r,arg->parent);
    int slot=worker_engine_slot(arg->cls);
    /* A channel on the Device is bound first (the ICD's order). One in a TSG is not required to be: RM creates its
     * engine objects unbound (channel_descendant.c, no bind check) and binds the TSG's channels to the TSG's runlist when
     * it schedules the group (kernel_channel_group_api.c); libcuda's order (k1cuctx17). */
    const int tsg_channel=c&&c->parent_guest!=r->device_guest;
    if(!c||slot<0||!(r->engine_known&(1u<<slot))||(!c->bound&&!tsg_channel)){
        fprintf(stderr,"NVG_ICD_ENGINE_REFUSED class=0x%x parent=0x%x channel=%u class_known=%u bound=%u tsg=%u\n",arg->cls,arg->parent,!!c,slot>=0&&!!(r->engine_known&(1u<<slot)),c?c->bound:0,tsg_channel);return 22;
    }
    uint32_t p[4]={0},size=arg->size;
    if(arg->params){
        if(size!=(arg->cls==NVG_RM_COPY?8:arg->cls==0x9072u||arg->cls==NVG_RM_OFA?12:NVG_RM_VIDEO_CLASS(arg->cls)?NVG_BSP_PARAMS_BYTES:16)){
            fprintf(stderr,"NVG_ICD_ENGINE_REFUSED class=0x%x parent=0x%x reason=params_size size=%u\n",arg->cls,arg->parent,size);return 95;
        }
        int rc=caps_copyin(p,arg->params,size);if(rc)return rc;
        /* unbudgeted: what the engine object asked, so a refused form names itself */
        fprintf(stderr,"NVG_ICD_ENGINE_INPUT class=0x%x parent=0x%x size=%u p=0x%x,0x%x,0x%x,0x%x\n",arg->cls,arg->parent,size,p[0],p[1],p[2],p[3]);
        /* the ICD's {version 1, engineType}; or libcuda's {0, 0} on a TSG channel (k1cuctx19): RM ignores the parameters
         * there and takes the GR channel's partner CE (channel_descendant.c, per-runlist CHRAM), so they go as they are */
        /* and libcuda's {0, n} in its copy TSG's channel (cuc7): version 0 names the copy instance (clb0b5sw.h), here the
         * TSG's own copy engine (COPY4 = 0x9+4); the class sits on that channel's engine, so they go as they are */
        if(arg->cls==NVG_RM_COPY){
            const uint32_t inst=p[1]<10?0x09u+p[1]:p[1]<20?0x34u+(p[1]-10):0;
            const int own_copy=tsg_channel&&!p[0]&&p[1]&&inst&&NVG_ENGINE_IS_COPY(c->engine)&&inst==c->engine;
            if(!(p[0]==1&&worker_engine_known(r,p[1]))&&!(tsg_channel&&!p[0]&&!p[1])&&!own_copy){
                fprintf(stderr,"NVG_ICD_ENGINE_REFUSED class=0x%x parent=0x%x reason=copy_params tsg=%u\n",arg->cls,arg->parent,tsg_channel);return 95;
            }
        }
        else if(arg->cls==NVG_RM_OFA){
            /* NV_OFA_ALLOCATION_PARAMETERS (nvos.h): {size, prohibitMultipleInstances, engineInstance}. RM validates
             * the engine instance. */
            if((p[0]&&p[0]!=12)||p[1]>1||p[2]>=2){
                fprintf(stderr,"NVG_ICD_ENGINE_REFUSED class=0x%x parent=0x%x reason=ofa_params\n",arg->cls,arg->parent);return 95;
            }
        }
        else if(arg->cls==0x9072u){
            fprintf(stderr,"NVG_ICD_DISPLAY_SW_INPUT head=%u mask=0x%x caps=0x%x\n",p[0],p[1],p[2]);
            /* NV9072 allocation: logicalHeadId, displayMask, caps.
             * Native RM validates the actual head and active display mask.
             * Allocation only; no display modesetting controls. */
            if(p[0]>=32||p[2])return 95;
        }else if(NVG_RM_VIDEO_CLASS(arg->cls)){
            /* NV_BSP_ALLOCATION_PARAMETERS (NVDEC) / NV_MSENC_ALLOCATION_PARAMETERS (NVENC): its own size, prohibitMultipleInstances 0/1, one of the engine's instances (8 at most).
             * RM picks the engine from the channel; the instance must agree with it, which RM checks itself. */
            if(p[0]!=NVG_BSP_PARAMS_BYTES||p[1]>1||p[2]>=8){
                fprintf(stderr,"NVG_ICD_ENGINE_REFUSED class=0x%x parent=0x%x reason=bsp_params\n",arg->cls,arg->parent);return 95;
            }
        }else if(!(p[0]==2&&!p[1]&&p[2]==16&&!p[3])&&!(arg->cls==NVG_RM_COMPUTE&&!p[0]&&!p[1])){
            fprintf(stderr,"NVG_ICD_ENGINE_REFUSED class=0x%x parent=0x%x reason=gr_params\n",arg->cls,arg->parent);return 95;
        }
    }else if(size||arg->cls==0x9072u)return 95;
    /* libcuda's compute object (k1cuctx18): NV_GR_ALLOCATION_PARAMETERS with version 0 and flags 0, and whatever its stack
     * held in size and caps. kgrobjConstruct does not read them; they reach the GSP in the alloc RPC as on Linux, where
     * RM copies the class's 16 bytes in and back out unchanged. So they go as they are and RM's 16 bytes come back. */
    const int gr_unversioned=size==16&&arg->cls==NVG_RM_COMPUTE&&!p[0]&&!p[1];
    unsigned k=0;while(k<DISCOVERY_ENGINE_MAX&&c->engines[k].native)k++;
    if(k==DISCOVERY_ENGINE_MAX)return 28;
    struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=c->native,.cls=arg->cls,.params=size?(uintptr_t)p:0,.size=size,.status=UINT32_MAX};
    int rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=c->native||q.cls!=arg->cls||q.params!=(size?(uintptr_t)p:0)||
       q.size!=size||q.status==UINT32_MAX||(!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{if(!q.status)c->engines[k]=(struct discovery_engine){.guest=arg->object,.native=q.object,.cls=arg->cls};arg->status=q.status;
        if(!q.status&&size==16){uint32_t result[4]={2,0,16,p[3]};rc=caps_copyout(arg->params,gr_unversioned?p:result,sizeof(result));}}
    fprintf(stderr,"NVG_ICD_ENGINE_NATIVE class=0x%x rc=%d status=0x%x%s\n",arg->cls,rc,q.status,gr_unversioned?" gr_params=unversioned":"");
    return rc;
}
static int worker_channel_command(nvg_vfd fd,struct nvg_rm_control *arg){
    uint32_t size=arg->cmd==NVG_CHANNEL_SCHEDULE?3:arg->cmd==NVG_CHANNEL_CLASS_ENGINE?16:4;
    union {struct nvg_channel_control_word w;struct nvg_channel_schedule sched;struct nvg_class_engine cls;} p={0};
    if(arg->flags||arg->size!=size)return 95;
    int rc=caps_copyin(&p,arg->params,size);if(rc)return rc;
    pthread_mutex_lock(&lock);int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];struct discovery_root *r=find_discovery_root(o,arg->client);
        struct discovery_channel *c=worker_find_channel(r,arg->object);
        uint32_t guest_object=0,cls=0;
        const int tsg_channel=r&&c&&c->parent_guest!=r->device_guest;
        if(o->device)rc=25;
        else if(o->root_uncertain)rc=16;
        else if(!root_discovery||!r||!c||!root_access(r))rc=22;
        else{
            rc=0;
            switch(arg->cmd){
            case NVG_CHANNEL_BIND:
                if(c->bound||p.w.value!=c->engine)rc=95;
                break;
            case NVG_CHANNEL_SCHEDULE:
                /* bound: RM would bind an unbound channel itself and this adapter would lose its state (R6); enable>1 RM
                 * reads as a boolean. The skip flags are RM-internal. */
                if(!c->bound||p.sched.skip_enable||p.sched.skip_submit)rc=95;
                break;
            case NVG_CHANNEL_TOKEN_INDEX:{
                /* NvNotification is 16 bytes; slot zero is the RC error slot.
                 * The error Context DMA, or the error memory of a TSG channel, determines the legal range
                 * (kchannelUpdateWorkSubmitTokenNotifIndex: Limit >= (index+1)*16-1, or Length >= (index+1)*16). */
                /* 17-dic: RM checks all of this itself and answers with a status; only logged here when it would refuse */
                struct discovery_notifier *n=worker_find_notifier(r,c->error);
                struct discovery_heap_extra *m=!n&&tsg_channel?worker_heap(r,c->error):NULL;
                if(m&&(m->virt||m->sparse))m=NULL;
                if((!c->bound&&!tsg_channel)||!p.w.value||(!n&&!m)||
                   (n&&(n->limit<n->offset||((uint64_t)p.w.value+1)*16>n->limit-n->offset+1))||
                   (m&&((uint64_t)p.w.value+1)*16>m->size))
                    fprintf(stderr,"NVG_ICD_TOKEN_INDEX_TO_RM index=%u notifier=0x%x error=%s tsg=%u bound=%u\n",
                              p.w.value,c->error,n?"context_dma":m?"memory":"none",tsg_channel,c->bound);
                break;
            }
            case NVG_CHANNEL_TOKEN:
                /* RM composes the token from the TSG's runlist and the ChID; it needs the channel group, not a bind
                 * (kchannelCtrlCmdGpfifoGetWorkSubmitToken -> kfifoGenerateWorkSubmitTokenHal_GB202). A Device
                 * channel still has to be bound first: it has no runlist before that. libcuda's order (k1cuctx20). */
                /* an unbound Device channel has no runlist: RM answers with its own status (17-dic: not refused here) */
                p.w.value=0;
                break;
            case NVG_GR_LG_SECTOR_PROMOTION:
                /* Input-only enum on the owned channel's graphics context. */
                break;   /* RM validates the enum */
            case NVG_CHANNEL_CLASS_ENGINE:
                guest_object=p.cls.object;
                if(guest_object==c->guest){p.cls.object=c->native;cls=c->cls;}
                else for(unsigned k=0;k<DISCOVERY_ENGINE_MAX;k++)if(c->engines[k].guest==guest_object&&c->engines[k].native){p.cls.object=c->engines[k].native;cls=c->engines[k].cls;break;}
                if(!cls)rc=22;
                p.cls.class_engine=p.cls.class_id=p.cls.engine_id=0;
                break;
            default:rc=95;
            }
            if(!rc){
                uint32_t native_object=p.cls.object;uint8_t requested_enable=p.sched.enable;
                struct nvg_rm_control q={.client=r->handle,.object=c->native,.cmd=arg->cmd,.params=(uintptr_t)&p,.size=size,.status=UINT32_MAX};
                rc=root_discovery(context,o->cookie,&q);
                if(!rc&&(q.client!=r->handle||q.object!=c->native||q.cmd!=arg->cmd||q.flags||q.params!=(uintptr_t)&p||q.size!=size||q.status==UINT32_MAX))rc=5;
                if(rc)NVG_UNCERTAIN(o);
                else{
                    if(!q.status){
                        if(arg->cmd==NVG_CHANNEL_BIND)c->bound=1;
                        else if(arg->cmd==NVG_CHANNEL_SCHEDULE){c->scheduled=requested_enable;if(p.sched.enable!=requested_enable||p.sched.skip_enable||p.sched.skip_submit){NVG_UNCERTAIN(o);rc=5;}}
                        else if(arg->cmd==NVG_CHANNEL_TOKEN)rc=caps_copyout(arg->params,&p.w,4);
                        else if(arg->cmd==NVG_CHANNEL_CLASS_ENGINE){
                            if(p.cls.object!=native_object||p.cls.class_id!=cls)rc=5;
                            else{p.cls.object=guest_object;rc=caps_copyout(arg->params,&p.cls,16);}
                        }
                    }
                    arg->status=q.status;
                }
                fprintf(stderr,"NVG_ICD_CHANNEL_CONTROL cmd=0x%x rc=%d status=0x%x\n",arg->cmd,rc,q.status);
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* NVA06C_CTRL_CMD_GPFIFO_SCHEDULE on an owned channel group (cuc4): enable 0 or 1, no SKIP_SUBMIT/SKIP_ENABLE, and only
 * for a TSG with at least one owned channel in it. RM decides whether the group is schedulable (kchannelIsSchedulable:
 * every channel on a UVM-owned VA space must have been registered with nvidia-uvm first); its status goes back as is. */
static int worker_tsg_schedule(nvg_vfd fd,struct nvg_rm_control *arg){
    struct nvg_channel_schedule p={0};
    if(arg->flags||arg->size!=sizeof(p))return 95;
    int rc=caps_copyin(&p,arg->params,sizeof(p));if(rc)return rc;
    if(p.enable>1||p.skip_submit||p.skip_enable)return 95;
    pthread_mutex_lock(&lock);int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];struct discovery_root *r=find_discovery_root(o,arg->client);
        struct discovery_tsg *t=NULL;unsigned members=0;
        if(r&&arg->object)for(unsigned k=0;k<LT_N(r,tsg);k++)if(r->tsg[k].native&&r->tsg[k].guest==arg->object)t=&r->tsg[k];
        if(t)for(unsigned k=0;k<LT_N(r,channels);k++)if(r->channels[k].native&&r->channels[k].parent_guest==t->guest)members++;
        if(o->device)rc=25;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!t)rc=22;
        else{
            if(!members)fprintf(stderr,"NVG_TSG_SCHEDULE_TO_RM empty group\n");   /* RM answers for an empty group (17-dic) */
            const uint8_t want=p.enable;
            struct nvg_rm_control q={.client=r->handle,.object=t->native,.cmd=NVG_TSG_SCHEDULE,.params=(uintptr_t)&p,.size=sizeof(p),.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=t->native||q.cmd!=NVG_TSG_SCHEDULE||q.flags||q.params!=(uintptr_t)&p||q.size!=sizeof(p)||
                     q.status==UINT32_MAX||(!q.status&&(p.enable!=want||p.skip_submit||p.skip_enable))))rc=5;
            if(rc)NVG_UNCERTAIN(o);
            else{if(!q.status)t->scheduled=want;arg->status=q.status;}
            fprintf(stderr,"NVG_TSG_SCHEDULE_NATIVE enable=%u channels=%u rc=%d status=0x%x\n",want,members,rc,q.status);
        }
        if(rc&&rc!=5)fprintf(stderr,"NVG_TSG_SCHEDULE_REFUSED object=0x%x enable=%u channels=%u errno=%d\n",arg->object,p.enable,members,rc);
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* A semaphore surface ties RM notifications to owned memory and channels.
 * This is distinct from Linux OS-event descriptors (0x79/0xce). */
static struct discovery_semaphore *worker_find_sem(struct discovery_root *r,uint32_t h){
    if(r&&h)for(unsigned k=0;k<LT_N(r,sems);k++)if(r->sems[k].guest==h&&r->sems[k].native)return &r->sems[k];
    return NULL;
}
static int worker_alloc_sem(struct object *o,struct nvg_rm_alloc *arg){
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(o->root_uncertain)return 16;
    if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->subdevice_native||
       arg->parent!=r->subdevice_guest||!arg->object||root_guest_used(r,arg->object))return 22;
    if(arg->size!=sizeof(struct nvg_worker_sem_params))return 95;
    struct nvg_worker_sem_params p={0};
    int rc=caps_copyin(&p,arg->params,sizeof(p));if(rc)return rc;
    if(p.flags||!p.memory)return 95;
    struct discovery_heap_extra *m=worker_heap(r,p.memory),*max=worker_heap(r,p.max_memory);
    if(!m||m->virt||!m->mapping.claimed||!m->mapping.map.io_live||
       (p.max_memory&&(!max||max->virt||!max->mapping.claimed||!max->mapping.map.io_live)))return 22;
    unsigned k=LT_SLOT(r,sems,native,DISCOVERY_SEM_MAX);
    if(k==DISCOVERY_SEM_MAX)return 28;
    struct nvg_worker_sem_params in=p;
    struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=r->subdevice_native,.cls=NVG_RM_SEMAPHORE,.params=(uintptr_t)&p,.size=sizeof(p),.status=UINT32_MAX};
    rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->subdevice_native||q.cls!=NVG_RM_SEMAPHORE||
       q.params!=(uintptr_t)&p||q.size!=sizeof(p)||q.status==UINT32_MAX||
       (!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{if(!q.status)r->sems[k]=(struct discovery_semaphore){.guest=arg->object,.native=q.object,.memory=in.memory,.max_memory=in.max_memory};arg->status=q.status;}
    fprintf(stderr,"NVG_ICD_SEMAPHORE_NATIVE rc=%d status=0x%x\n",rc,q.status);
    return rc;
}
static int worker_sem_binding(struct object *o,struct discovery_root *r,struct discovery_semaphore *sem,struct discovery_channel *c,struct nvg_worker_sem_bind *p,uint32_t cmd,uint32_t *status){
    struct nvg_worker_sem_bind local=*p;
    local.channel=c->native;
    struct nvg_rm_control q={.client=r->handle,.object=sem->native,.cmd=cmd,.params=(uintptr_t)&local,.size=sizeof(local),.status=UINT32_MAX};
    int rc=root_discovery(context,o->cookie,&q);
    if(!rc&&(q.client!=r->handle||q.object!=sem->native||q.cmd!=cmd||q.flags||
       q.params!=(uintptr_t)&local||q.size!=sizeof(local)||q.status==UINT32_MAX))rc=5;
    if(rc)NVG_UNCERTAIN(o);else *status=q.status;
    return rc;
}
static int worker_sem_control(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->flags||arg->size!=sizeof(struct nvg_worker_sem_bind))return 95;
    struct nvg_worker_sem_bind p={0};
    int rc=caps_copyin(&p,arg->params,sizeof(p));if(rc)return rc;
    if(p.count>8)return 95;
    /* 17-dic: any notification index (no list of our own); RM validates each against its table */
    memset(p.indices+p.count,0,(8-p.count)*sizeof(uint32_t));
    pthread_mutex_lock(&lock);int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];struct discovery_root *r=find_discovery_root(o,arg->client);
        struct discovery_semaphore *sem=worker_find_sem(r,arg->object);
        struct discovery_channel *c=worker_find_channel(r,p.channel);
        if(o->device)rc=25;
        else if(o->root_uncertain)rc=16;
        else if(!root_discovery||!r||!root_access(r)||!sem||!c||!c->bound)rc=22;
        else{
            unsigned k=DISCOVERY_CHANNEL_SEM_MAX,empty=DISCOVERY_CHANNEL_SEM_MAX;
            for(unsigned n=0;n<DISCOVERY_CHANNEL_SEM_MAX;n++){if(c->sem[n].surface==sem->guest){k=n;break;}if(!c->sem[n].surface&&empty==DISCOVERY_CHANNEL_SEM_MAX)empty=n;}
            if(k==DISCOVERY_CHANNEL_SEM_MAX)k=empty;
            if(k==DISCOVERY_CHANNEL_SEM_MAX)rc=28;
            else if(arg->cmd==NVG_SEM_BIND&&c->sem[k].surface)rc=16;
            else if(arg->cmd==NVG_SEM_UNBIND&&(!c->sem[k].surface||memcmp(&p,&c->sem[k].bind,sizeof(p))))rc=22;
            else{
                rc=worker_sem_binding(o,r,sem,c,&p,arg->cmd,&arg->status);
                if(!rc&&!arg->status){
                    if(arg->cmd==NVG_SEM_BIND){c->sem[k].surface=sem->guest;c->sem[k].bind=p;}
                    else memset(&c->sem[k],0,sizeof(c->sem[k]));
                }
                fprintf(stderr,"NVG_ICD_SEMAPHORE_CONTROL cmd=0x%x rc=%d status=0x%x\n",arg->cmd,rc,arg->status);
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* NV2080_CTRL_CMD_GR_CTXSW_ZCULL_BIND on the owned subdevice. hClient must
 * be the calling client; hChannel is an owned channel or TSG translated to
 * its native name. GLOBAL and NO_CTXSW carry no buffer. SEPARATE_BUFFER
 * must name the exact start of an owned, bound GPU VA mapping at least as
 * large and aligned as the native GRAPHICS_ZCULL context properties; that
 * mapping is pinned until the channel or TSG is freed. One bind per object. */
static int worker_zcull_bind(nvg_vfd fd,struct nvg_rm_control *arg){
    struct nvg_zcull_bind p={0};
    if(arg->flags||arg->size!=sizeof(p))return 95;
    int rc=caps_copyin(&p,arg->params,sizeof(p));if(rc)return rc;
    if(p.mode>2||p.pad||(p.mode!=2&&p.va))rc=95;
    pthread_mutex_lock(&lock);int i=find(fd);if(!rc)rc=9;
    if(rc==9&&ready&&i>=0){
        struct object *o=&objects[handles[i].object];struct discovery_root *r=find_discovery_root(o,arg->client);
        struct discovery_channel *c=worker_find_channel(r,p.channel);
        struct discovery_tsg *t=NULL;
        if(r&&!c)for(unsigned k=0;k<LT_N(r,tsg);k++)if(r->tsg[k].native&&r->tsg[k].guest==p.channel)t=&r->tsg[k];
        struct discovery_heap_extra *virt=NULL;
        if(r&&p.mode==2)for(unsigned k=0;k<r->heaps_hw;k++)
            if(r->heaps[k].handle&&r->heaps[k].virt&&r->heaps[k].bound_memory&&r->heaps[k].bound_offset==p.va)virt=&r->heaps[k];
        uint32_t *pin=c?&c->zcull_virt:t?&t->zcull_virt:NULL;
        unsigned *set=c?&c->zcull_set:t?&t->zcull_set:NULL;
        if(o->device)rc=25;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->subdevice_native||arg->object!=r->subdevice_guest||p.client!=arg->client||!pin)rc=22;
        else if(*set)rc=16;
        else if(p.mode==2&&(!virt||!r->zcull_size||virt->bound_size<r->zcull_size||(r->zcull_align&&(p.va%r->zcull_align))))rc=95;
        else{
            struct nvg_zcull_bind n={.client=r->handle,.channel=c?c->native:t->native,.va=p.va,.mode=p.mode};
            struct nvg_rm_control q={.client=r->handle,.object=r->subdevice_native,.cmd=NVG_GR_ZCULL_BIND,.params=(uintptr_t)&n,.size=sizeof(n),.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->subdevice_native||q.cmd!=NVG_GR_ZCULL_BIND||q.flags||q.params!=(uintptr_t)&n||q.size!=sizeof(n)||q.status==UINT32_MAX))rc=5;
            if(rc)NVG_UNCERTAIN(o);
            else{
                if(!q.status){*set=1;*pin=virt?virt->handle:0;}
                arg->status=q.status;
            }
            fprintf(stderr,"NVG_ICD_ZCULL_BIND_NATIVE target=%s mode=%u buffer=0x%llx rc=%d status=0x%x\n",c?"channel":"tsg",p.mode,(unsigned long long)p.va,rc,q.status);
        }
    }
    if(rc&&rc!=5)fprintf(stderr,"NVG_ICD_ZCULL_BIND_REFUSED channel=0x%x mode=%u buffer=0x%llx errno=%d\n",p.channel,p.mode,(unsigned long long)p.va,rc);
    pthread_mutex_unlock(&lock);return rc;
}
/* NV2080_CTRL_CMD_GR_SET_CTXSW_PREEMPTION_MODE on the owned subdevice for
 * an owned channel or TSG. Only the CILP/GFXP flag bits and the public mode
 * enums are admitted; GR routing must be the default (no SMC partition).
 * This control names no buffer: RM keeps buffer policy and returns status. */
static int worker_preemption_mode(nvg_vfd fd,struct nvg_rm_control *arg){
    struct nvg_gr_preemption_mode p={0};
    if(arg->flags||arg->size!=sizeof(p))return 95;
    int rc=caps_copyin(&p,arg->params,sizeof(p));if(rc)return rc;
    if((p.flags&~3u)||p.gfxp>2||p.cilp>2||p.route_flags||p.route_pad||p.route)rc=95;
    pthread_mutex_lock(&lock);int i=find(fd);if(!rc)rc=9;
    if(rc==9&&ready&&i>=0){
        struct object *o=&objects[handles[i].object];struct discovery_root *r=find_discovery_root(o,arg->client);
        struct discovery_channel *c=worker_find_channel(r,p.channel);
        struct discovery_tsg *t=NULL;
        if(r&&!c)for(unsigned k=0;k<LT_N(r,tsg);k++)if(r->tsg[k].native&&r->tsg[k].guest==p.channel)t=&r->tsg[k];
        if(o->device)rc=25;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->subdevice_native||arg->object!=r->subdevice_guest||(!c&&!t))rc=22;
        else{
            struct nvg_gr_preemption_mode n=p;n.channel=c?c->native:t->native;
            struct nvg_rm_control q={.client=r->handle,.object=r->subdevice_native,.cmd=NVG_GR_PREEMPTION_MODE,.params=(uintptr_t)&n,.size=sizeof(n),.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->subdevice_native||q.cmd!=NVG_GR_PREEMPTION_MODE||q.flags||q.params!=(uintptr_t)&n||q.size!=sizeof(n)||q.status==UINT32_MAX))rc=5;
            if(rc)NVG_UNCERTAIN(o);else arg->status=q.status;
            fprintf(stderr,"NVG_ICD_PREEMPTION_MODE_NATIVE target=%s flags=0x%x gfxp=%u cilp=%u rc=%d status=0x%x\n",c?"channel":"tsg",p.flags,p.gfxp,p.cilp,rc,q.status);
        }
    }
    if(rc&&rc!=5)fprintf(stderr,"NVG_ICD_PREEMPTION_MODE_REFUSED channel=0x%x flags=0x%x gfxp=%u cilp=%u route=0x%x/0x%llx errno=%d\n",p.channel,p.flags,p.gfxp,p.cilp,p.route_flags,(unsigned long long)p.route,rc);
    pthread_mutex_unlock(&lock);return rc;
}
/* NV2080_CTRL_CMD_GR_GET_CTX_BUFFER_SIZE on the owned subdevice for an owned channel: {hChannel in, pad, NvU64
 * totalBufferSize out}. A read-only query: RM routes GR by the channel's device, finds its graphics context and sums
 * its buffers with their alignment (subdeviceCtrlCmdKGrGetCtxBufferSize). Only the channel handle is translated;
 * the size is RM's. libcuda asks it for its TSG channel before scheduling (k1cuctx21). */
static int worker_ctx_buffer_size(nvg_vfd fd,struct nvg_rm_control *arg){
    struct {uint32_t channel,pad;uint64_t size;} p={0};
    _Static_assert(sizeof(p)==16,"NV2080_CTRL_GR_GET_CTX_BUFFER_SIZE_PARAMS");
    if(arg->flags||arg->size!=sizeof(p))return 95;
    int rc=caps_copyin(&p,arg->params,sizeof(p));if(rc)return rc;
    pthread_mutex_lock(&lock);int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];struct discovery_root *r=find_discovery_root(o,arg->client);
        struct discovery_channel *c=worker_find_channel(r,p.channel);
        if(o->device)rc=25;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->subdevice_native||arg->object!=r->subdevice_guest||!c)rc=22;
        else{
            struct {uint32_t channel,pad;uint64_t size;} n={.channel=c->native};
            struct nvg_rm_control q={.client=r->handle,.object=r->subdevice_native,.cmd=NVG_GR_CTX_BUFFER_SIZE,.params=(uintptr_t)&n,.size=sizeof(n),.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->subdevice_native||q.cmd!=NVG_GR_CTX_BUFFER_SIZE||q.flags||q.params!=(uintptr_t)&n||q.size!=sizeof(n)||
                q.status==UINT32_MAX||n.channel!=c->native))rc=5;
            if(rc)NVG_UNCERTAIN(o);
            else{
                if(!q.status){p.size=n.size;rc=caps_copyout(arg->params+8,&p.size,8);}
                if(!rc)arg->status=q.status;
            }
            fprintf(stderr,"NVG_GR_CTX_BUFFER_SIZE_NATIVE tsg=%u rc=%d status=0x%x size=0x%llx\n",c->parent_guest!=r->device_guest,rc,q.status,(unsigned long long)n.size);
        }
    }
    if(rc&&rc!=5)fprintf(stderr,"NVG_GR_CTX_BUFFER_SIZE_REFUSED channel=0x%x object=0x%x errno=%d\n",p.channel,arg->object,rc);
    pthread_mutex_unlock(&lock);return rc;
}
/* NV2080_CTRL_CMD_EVENT_SET_NOTIFICATION on the owned subdevice, only for a
 * notify index that an owned event object under that subdevice names.
 * Actions disable/single/repeat; info fields zero. */
static int worker_event_notification(nvg_vfd fd,struct nvg_rm_control *arg){
    struct nvg_event_set_notification p={0};
    if(arg->flags||arg->size!=sizeof(p))return 95;
    int rc=caps_copyin(&p,arg->params,sizeof(p));if(rc)return rc;
    if(p.action>2||p.notify_state>1||p.pad[0]||p.pad[1]||p.pad[2]||p.info32||p.info16||p.pad2||p.event>=NVG_RM_EVENT_INDEX_MAX)rc=95;
    pthread_mutex_lock(&lock);int i=find(fd);if(!rc)rc=9;
    if(rc==9&&ready&&i>=0){
        struct object *o=&objects[handles[i].object];struct discovery_root *r=find_discovery_root(o,arg->client);
        int named=0;
        if(r)for(unsigned k=0;k<LT_N(r,events);k++)if(r->events[k].native&&r->events[k].parent_native==r->subdevice_native&&r->events[k].index==p.event)named=1;
        if(o->device)rc=25;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->subdevice_native||arg->object!=r->subdevice_guest||!named)rc=22;
        else{
            struct nvg_event_set_notification n=p;
            struct nvg_rm_control q={.client=r->handle,.object=r->subdevice_native,.cmd=NVG_EVENT_SET_NOTIFICATION,.params=(uintptr_t)&n,.size=sizeof(n),.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->subdevice_native||q.cmd!=NVG_EVENT_SET_NOTIFICATION||q.flags||q.params!=(uintptr_t)&n||q.size!=sizeof(n)||q.status==UINT32_MAX))rc=5;
            if(rc)NVG_UNCERTAIN(o);else arg->status=q.status;
            fprintf(stderr,"NVG_EVENT_NOTIFICATION_NATIVE event=%u action=%u rc=%d status=0x%x\n",p.event,p.action,rc,q.status);
        }
    }
    if(rc&&rc!=5)fprintf(stderr,"NVG_EVENT_NOTIFICATION_REFUSED event=%u action=%u state=%u info32=0x%x info16=0x%x errno=%d\n",p.event,p.action,p.notify_state,p.info32,p.info16,rc);
    pthread_mutex_unlock(&lock);return rc;
}
/* Used by vkSignalSemaphore to wake host waiters. The event must be one of
 * this root's live NV01_EVENT objects under the owned subdevice; hEvent 0
 * (broadcast to every client's HOST non-stall events) is refused. */
static int worker_event_trigger_fifo(nvg_vfd fd,struct nvg_rm_control *arg){
    uint32_t h=0;
    if(arg->flags||arg->size!=sizeof(h))return 95;
    int rc=caps_copyin(&h,arg->params,sizeof(h));if(rc)return rc;
    pthread_mutex_lock(&lock);int i=find(fd);rc=9;uint32_t native=0;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];struct discovery_root *r=find_discovery_root(o,arg->client);
        if(r&&h)for(unsigned k=0;k<LT_N(r,events);k++)
            if(r->events[k].native&&r->events[k].guest==h&&r->events[k].parent_native==r->subdevice_native)native=r->events[k].native;
        if(o->device)rc=25;
        else if(o->root_uncertain)rc=16;
        else if(!h)rc=95;
        else if(!r||!root_access(r)||!r->subdevice_native||arg->object!=r->subdevice_guest||!native)rc=22;
        else{
            uint32_t n=native;
            struct nvg_rm_control q={.client=r->handle,.object=r->subdevice_native,.cmd=NVG_EVENT_SET_TRIGGER_FIFO,.params=(uintptr_t)&n,.size=sizeof(n),.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=r->subdevice_native||q.cmd!=NVG_EVENT_SET_TRIGGER_FIFO||q.flags||q.params!=(uintptr_t)&n||q.size!=sizeof(n)||q.status==UINT32_MAX))rc=5;
            if(rc)NVG_UNCERTAIN(o);else arg->status=q.status;
            fprintf(stderr,"NVG_EVENT_TRIGGER_FIFO_NATIVE rc=%d status=0x%x\n",rc,q.status);
        }
    }
    if(rc&&rc!=5)fprintf(stderr,"NVG_EVENT_TRIGGER_FIFO_REFUSED guest=0x%x owned=%d errno=%d\n",h,native!=0,rc);
    pthread_mutex_unlock(&lock);return rc;
}
/* NV_MEMORY_MAPPER under the owned subdevice: the semaphore surface is an
 * owned 0xda object and the notification is a 4-byte-aligned status word
 * inside an owned physical heap allocation. Both stay pinned while the
 * mapper exists. RM status is preserved. */
static int worker_alloc_mapper(struct object *o,struct nvg_rm_alloc *arg){
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(o->root_uncertain)return 16;
    if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->subdevice_native||
       arg->parent!=r->subdevice_guest||!arg->object||root_guest_used(r,arg->object))return 22;
    if(arg->size!=sizeof(struct nvg_memory_mapper_params))return 95;
    struct nvg_memory_mapper_params p={0};
    int rc=caps_copyin(&p,arg->params,sizeof(p));if(rc)return rc;
    fprintf(stderr,"NVG_MAPPER_INPUT semaphore=%s queue=%u notification=%s offset=0x%llx pad=0x%x\n",
            handle_kind(r,p.semaphore),p.max_queue,handle_kind(r,p.notification),(unsigned long long)p.notification_offset,p.pad);
    struct discovery_semaphore *sem=worker_find_sem(r,p.semaphore);
    struct discovery_heap_extra *n=worker_heap(r,p.notification);
    if(p.pad||!p.max_queue||p.max_queue>NVG_MAPPER_QUEUE_MAX||(p.notification_offset&3u))return 95;
    if(!sem||!n||n->virt||p.notification_offset>n->size||n->size-p.notification_offset<4)return 22;
    unsigned k=LT_SLOT(r,mappers,native,DISCOVERY_MAPPER_MAX);
    if(k==DISCOVERY_MAPPER_MAX)return 28;
    struct nvg_memory_mapper_params np=p;np.semaphore=sem->native;np.notification=n->handle;
    struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=r->subdevice_native,.cls=NVG_RM_MEMORY_MAPPER,.params=(uintptr_t)&np,.size=sizeof(np),.status=UINT32_MAX};
    rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->subdevice_native||q.cls!=NVG_RM_MEMORY_MAPPER||
       q.params!=(uintptr_t)&np||q.size!=sizeof(np)||q.status==UINT32_MAX||
       (!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{if(!q.status)r->mappers[k]=(struct discovery_mapper){.guest=arg->object,.native=q.object,.semaphore=p.semaphore,.notification=p.notification};arg->status=q.status;}
    fprintf(stderr,"NVG_MAPPER_NATIVE rc=%d status=0x%x queue=%u\n",rc,q.status,p.max_queue);
    return rc;
}
static int worker_free_mapper(struct object *o,struct discovery_root *r,struct discovery_mapper *m,uint32_t *status){
    struct nvg_rm_free q={.root=r->handle,.parent=r->subdevice_native,.object=m->native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->subdevice_native||q.object!=m->native||q.status==UINT32_MAX))rc=5;
    if(rc)NVG_UNCERTAIN(o);else{*status=q.status;if(!q.status)*m=(struct discovery_mapper){0};}
    return rc;
}
static int worker_free_mappers(struct object *o,struct discovery_root *r,uint32_t *status){
    *status=0;
    for(unsigned k=LT_N(r,mappers);k>0;k--)if(r->mappers[k-1].native){int rc=worker_free_mapper(o,r,&r->mappers[k-1],status);if(rc||*status)return rc;}
    return 0;
}
static struct discovery_heap_extra *find_extra_heap(struct discovery_root *r,uint32_t h);
/* NV00FE_CTRL_CMD_SUBMIT_OPERATIONS on an owned memory mapper (RM
 * mem_mapper.c: each MAP is NVOS46 with DMA_OFFSET_FIXED at the virtual
 * allocation's base plus virtualOffset, each UNMAP is NVOS47 there, and the
 * paging worker runs them in order once the queued semaphore waits pass).
 * Every operation is checked before anything reaches RM and the native
 * array is rebuilt from the named fields only, so union padding never
 * leaves the process:
 * - MAP: the virtual handle is an owned sparse reservation and the physical
 *   one an owned physical allocation of the same root; offsets and size are
 *   64 KiB-granular and inside both (a nonzero physical offset is legal
 *   here, as on the single-bind NVOS46 path); dmaFlags follow the NVOS46
 *   sparse rule of worker_sparse_map_locked; kindOverride must be 0.
 * - UNMAP: an owned sparse reservation, 64 KiB-granular range inside it,
 *   dmaFlags 0.
 * - SEMAPHORE_WAIT/SIGNAL: RM validates the index against the mapper's own
 *   semaphore surface, which vfd already owns and pins.
 * - NOP and unknown types are refused (RM refuses NOP too).
 * Ranges recorded by NVOS46 sparse binds are refused (16) so that registry
 * stays exact. Queued maps are not pinned here: RM auto-unmaps a freed
 * physical allocation's inter-mappings (resserv rs_client.c
 * _clientUnmapInterBackRefMappings) and a queued operation whose handle is
 * gone fails in RM, which latches the mapper's error in its notification
 * memory. RM status and operationsProcessedCount are returned unchanged. */
static int mapper_op_rebuild(struct discovery_root *r,const struct nvg_mapper_op *in,struct nvg_mapper_op *out,const char **why){
    *out=(struct nvg_mapper_op){.type=in->type};
    if(in->type==NVG_MAPPER_OP_MAP||in->type==NVG_MAPPER_OP_UNMAP){
        int map=in->type==NVG_MAPPER_OP_MAP;
        uint32_t vh=map?in->data.map.virt:in->data.unmap.virt;
        uint64_t off=map?in->data.map.virt_offset:in->data.unmap.virt_offset,size=map?in->data.map.size:in->data.unmap.size;
        uint32_t flags=map?in->data.map.dma_flags:in->data.unmap.dma_flags;
        struct discovery_heap_extra *sp=find_extra_heap(r,vh);
        if(!sp||!sp->sparse){*why="virtual";return 22;}
        if(!size||(size&65535u)||(off&65535u)){*why="granularity";return 95;}
        if(off>=sp->size||size>sp->size-off){*why="virtual_range";return 95;}
        if(map){
            const struct nvg_mapper_op_map *m=&in->data.map;
            struct discovery_heap_extra *ph=find_extra_heap(r,m->phys);
            unsigned page=(flags>>8)&15u;
            if(!ph||ph->virt||ph->sparse){*why="physical";return 22;}
            if((m->phys_offset&65535u)||m->phys_offset>=ph->size||size>ph->size-m->phys_offset){*why="physical_range";return 95;}
            if((flags&~0x40008f0bu)||(flags&3u)==3||page==1||page==3||page>6||((flags&0x40000000u)&&!(flags&8u))){*why="dma_flags";return 95;}
            if(m->kind){*why="kind";return 95;}
            out->data.map=(struct nvg_mapper_op_map){.virt=sp->handle,.virt_offset=off,.phys=ph->handle,.phys_offset=m->phys_offset,.size=size,.dma_flags=flags};
        }else{
            if(flags){*why="dma_flags";return 95;}
            out->data.unmap=(struct nvg_mapper_op_unmap){.virt=sp->handle,.virt_offset=off,.size=size};
        }
        uint64_t va=sp->offset+off;
        for(unsigned k=0;k<SPARSE_N(r);k++){
            const struct discovery_sparse_bind *b=&r->sparse_binds[k];
            if(b->sparse==sp->handle&&va<b->offset+b->size&&b->offset<va+size){*why="nvos46_bind";return 16;}
        }
        return 0;
    }
    if(in->type==NVG_MAPPER_OP_WAIT||in->type==NVG_MAPPER_OP_SIGNAL){
        out->data.sem=(struct nvg_mapper_op_sem){.index=in->data.sem.index,.value=in->data.sem.value};
        return 0;
    }
    *why="type";return 95;
}
static int worker_mapper_submit(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->flags||arg->size!=sizeof(struct nvg_mapper_submit))return 95;
    struct nvg_mapper_submit *in=malloc(sizeof(*in)),*q=calloc(1,sizeof(*q));
    if(!in||!q){free(in);free(q);return 12;}
    int rc=caps_copyin(in,arg->params,sizeof(*in));
    if(!rc&&in->count>NVG_MAPPER_OPS_MAX)rc=95;
    unsigned n[5]={0};uint32_t processed=0;
    int said=0,said_rc=0;uint32_t said_status=0;
    if(!rc){
        pthread_mutex_lock(&lock);int i=find(fd);rc=9;
        if(ready&&i>=0){
            struct object *o=&objects[handles[i].object];struct discovery_root *r=find_discovery_root(o,arg->client);
            struct discovery_mapper *m=NULL;
            if(r&&arg->object)for(unsigned k=0;k<LT_N(r,mappers);k++)if(r->mappers[k].native&&r->mappers[k].guest==arg->object)m=&r->mappers[k];
            if(o->device)rc=25;
            else if(o->root_uncertain)rc=16;
            else if(!r||!root_access(r)||!m)rc=22;
            else{
                rc=0;q->count=in->count;
                for(uint32_t k=0;k<in->count&&!rc;k++){
                    const char *why="";
                    rc=mapper_op_rebuild(r,&in->ops[k],&q->ops[k],&why);
                    if(rc){
                        const struct nvg_mapper_op *x=&in->ops[k];
                        fprintf(stderr,"NVG_MAPPER_OP_REFUSED index=%u type=%u reason=%s rc=%d virt=%s:0x%x voff=0x%llx phys=%s:0x%x poff=0x%llx size=0x%llx flags=0x%x kind=0x%x\n",
                            k,x->type,why,rc,handle_kind(r,x->data.map.virt),x->data.map.virt,(unsigned long long)x->data.map.virt_offset,
                            x->type==NVG_MAPPER_OP_MAP?handle_kind(r,x->data.map.phys):"-",x->data.map.phys,(unsigned long long)x->data.map.phys_offset,
                            (unsigned long long)x->data.map.size,x->data.map.dma_flags,x->data.map.kind);
                    }else n[in->ops[k].type]++;
                }
                if(!rc){
                    struct nvg_rm_control c={.client=r->handle,.object=m->native,.cmd=NVG_MAPPER_SUBMIT,.params=(uintptr_t)q,.size=sizeof(*q),.status=UINT32_MAX};
                    rc=root_discovery(context,o->cookie,&c);
                    if(!rc&&(c.client!=r->handle||c.object!=m->native||c.cmd!=NVG_MAPPER_SUBMIT||c.flags||
                       c.params!=(uintptr_t)q||c.size!=sizeof(*q)||c.status==UINT32_MAX||q->processed>q->count))rc=5;
                    if(rc)NVG_UNCERTAIN(o);
                    else{arg->status=c.status;processed=q->processed;}
                    said=1;said_rc=rc;said_status=c.status;
                }
            }
        }
        pthread_mutex_unlock(&lock);
        /* the line after the lock (PA2): sparse binds submit often, and no other descriptor waits for the stderr write */
        if(said)fprintf(stderr,"NVG_MAPPER_SUBMIT_NATIVE rc=%d status=0x%x count=%u processed=%u maps=%u unmaps=%u waits=%u signals=%u\n",
            said_rc,said_status,q->count,q->processed,n[NVG_MAPPER_OP_MAP],n[NVG_MAPPER_OP_UNMAP],n[NVG_MAPPER_OP_WAIT],n[NVG_MAPPER_OP_SIGNAL]);
    }
    if(!rc)rc=caps_copyout(arg->params+offsetof(struct nvg_mapper_submit,processed),&processed,sizeof(processed));
    free(in);free(q);return rc;
}
static int worker_free_sem(struct object *o,struct discovery_root *r,struct discovery_semaphore *sem,uint32_t *status){
    for(unsigned k=0;k<LT_N(r,mappers);k++)if(r->mappers[k].native&&r->mappers[k].semaphore==sem->guest)return 16;
    for(unsigned i=0;i<LT_N(r,channels);i++)for(unsigned k=0;k<DISCOVERY_CHANNEL_SEM_MAX;k++)
        if(r->channels[i].sem[k].surface==sem->guest)return 16;
    struct nvg_rm_free q={.root=r->handle,.parent=r->subdevice_native,.object=sem->native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->subdevice_native||q.object!=sem->native||q.status==UINT32_MAX))rc=5;
    if(rc)NVG_UNCERTAIN(o);else{*status=q.status;if(!q.status)*sem=(struct discovery_semaphore){0};}
    return rc;
}

static void event_unpin(struct discovery_event *e){
    unsigned file=e->file;*e=(struct discovery_event){0};
    if(file){objects[file-1].event_objects--;release_object(file-1);}
}
static int worker_free_event(struct object *o,struct discovery_root *r,struct discovery_event *e,uint32_t *status){
    struct nvg_rm_free q={.root=r->handle,.parent=e->parent_native,.object=e->native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=e->parent_native||q.object!=e->native||q.status==UINT32_MAX))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{*status=q.status;if(!q.status)event_unpin(e);}
    fprintf(stderr,"NVG_RM_EVENT_FREE_NATIVE rc=%d status=0x%x\n",rc,q.status);
    return rc;
}
/* Events go first: those under one parent (parent_native) or all (0). */
static int worker_free_events(struct object *o,struct discovery_root *r,uint32_t parent_native,uint32_t *status){
    *status=0;
    for(unsigned k=LT_N(r,events);k>0;k--){
        struct discovery_event *e=&r->events[k-1];
        if(!e->native||(parent_native&&e->parent_native!=parent_native))continue;
        int rc=worker_free_event(o,r,e,status);if(rc||*status)return rc;
    }
    return 0;
}
static int engine_unmap(struct object *o,struct discovery_root *r,struct discovery_engine *e,uint64_t size,uint32_t *status);
static int worker_free_engine(struct object *o,struct discovery_root *r,struct discovery_channel *c,struct discovery_engine *e,uint32_t *status){
    if(e->mapped){int rc=engine_unmap(o,r,e,0,status);if(rc||*status)return rc;}
    {int rc=worker_free_events(o,r,e->native,status);if(rc||*status)return rc;}
    struct nvg_rm_free q={.root=r->handle,.parent=c->native,.object=e->native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=c->native||q.object!=e->native||q.status==UINT32_MAX))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{*status=q.status;if(!q.status)*e=(struct discovery_engine){0};}
    return rc;
}
static int worker_free_channel(struct object *o,struct discovery_root *r,struct discovery_channel *c,uint32_t *status){
    *status=0;
    {int rc=worker_free_events(o,r,c->native,status);if(rc||*status){fprintf(stderr,"NVG_CHANNEL_FREE_STEP step=events rc=%d status=0x%x\n",rc,*status);return rc;}}
    /* A channel in a TSG is scheduled through its group, and libcuda frees it after UVM has unregistered it: a
     * per-channel unschedule then fails kchannelIsSchedulable (INVALID_STATE 0x40 and an RM assert, cuc21/cuc22).
     * RM takes the channel off the runlist itself when it frees it. Device channels keep the explicit unschedule. */
    if(c->scheduled&&c->parent_guest!=r->device_guest)c->scheduled=0;
    if(c->scheduled){
        struct nvg_channel_schedule p={0};
        struct nvg_rm_control q={.client=r->handle,.object=c->native,.cmd=NVG_CHANNEL_SCHEDULE,.params=(uintptr_t)&p,.size=3,.status=UINT32_MAX};
        int rc=root_discovery(context,o->cookie,&q);
        if(!rc&&(q.client!=r->handle||q.object!=c->native||q.cmd!=NVG_CHANNEL_SCHEDULE||q.flags||q.params!=(uintptr_t)&p||q.size!=3||q.status==UINT32_MAX))rc=5;
        if(rc||q.status)fprintf(stderr,"NVG_CHANNEL_FREE_STEP step=unschedule rc=%d status=0x%x\n",rc,q.status);
        if(rc){NVG_UNCERTAIN(o);return rc;}if(q.status){*status=q.status;return 0;}c->scheduled=0;
    }
    for(unsigned k=0;k<DISCOVERY_CHANNEL_SEM_MAX;k++)if(c->sem[k].surface){
        struct discovery_semaphore *sem=worker_find_sem(r,c->sem[k].surface);
        if(!sem)return 22;
        int rc=worker_sem_binding(o,r,sem,c,&c->sem[k].bind,NVG_SEM_UNBIND,status);
        if(rc||*status){fprintf(stderr,"NVG_CHANNEL_FREE_STEP step=sem_unbind rc=%d status=0x%x\n",rc,*status);return rc;}
        memset(&c->sem[k],0,sizeof(c->sem[k]));
    }
    for(unsigned k=DISCOVERY_ENGINE_MAX;k>0;k--)if(c->engines[k-1].native){
        const uint32_t cls=c->engines[k-1].cls;
        int rc=worker_free_engine(o,r,c,&c->engines[k-1],status);
        if(rc||*status){fprintf(stderr,"NVG_CHANNEL_FREE_STEP step=engine class=0x%x rc=%d status=0x%x\n",cls,rc,*status);return rc;}
    }
    struct nvg_rm_free q={.root=r->handle,.parent=c->parent_native,.object=c->native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(rc||q.status)fprintf(stderr,"NVG_CHANNEL_FREE_STEP step=channel rc=%d status=0x%x\n",rc,q.status);
    if(!rc&&(q.root!=r->handle||q.parent!=c->parent_native||q.object!=c->native||q.status==UINT32_MAX))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{*status=q.status;if(!q.status)*c=(struct discovery_channel){0};}
    return rc;
}
/* RM makes a channel a dependant of its error and ECC error contexts and of its context share
 * (kchannelConstruct: refAddDependant), and of the TSG it sits in; freeing one of those frees the channel first.
 * libcuda relies on it: it frees the error memory, USERD, context share and TSG and never the channel itself
 * (k1cuctx21). Only channels in a TSG are released this way, through the same ordered release as an explicit free
 * (events, unschedule, semaphore unbind, engine objects, then the channel). A Device channel (the ICD's) still pins. */
static int worker_free_dependants(struct object *o,struct discovery_root *r,uint32_t h,const char *what,uint32_t *status){
    *status=0;
    if(!h)return 0;
    for(unsigned k=LT_N(r,channels);k>0;k--){
        struct discovery_channel *c=&r->channels[k-1];
        if(!c->native||c->parent_guest==r->device_guest)continue;
        const int by_tsg=what[0]=='t',by_ctx=what[0]=='c';
        if(by_tsg?h!=c->parent_guest:by_ctx?h!=c->ctx:(h!=c->error&&h!=c->ecc))continue;
        const uint32_t guest=c->guest;
        /* RM frees a dependant without a control: no unschedule here. One sent to a channel that UVM has already
         * unregistered fails kchannelIsSchedulable (INVALID_STATE 0x40 and an RM assert, cuc21) and left the channel alive. */
        c->scheduled=0;
        int rc=worker_free_channel(o,r,c,status);
        fprintf(stderr,"NVG_CHANNEL_CASCADE_FREE channel=0x%x by=%s object=0x%x rc=%d status=0x%x\n",guest,what,h,rc,*status);
        if(rc||*status)return rc;
    }
    return 0;
}
static int worker_free_channels(struct object *o,struct discovery_root *r,uint32_t *status){
    *status=0;
    for(unsigned k=LT_N(r,channels);k>0;k--)if(r->channels[k-1].native){
        int rc=worker_free_channel(o,r,&r->channels[k-1],status);if(rc||*status)return rc;
    }
    return 0;
}

static int alloc_discovery_ctx(struct object *o,struct nvg_rm_alloc *arg){
    if(o->root_uncertain)return 16;
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->va_native||
       !r->ctx_known||!arg->object||root_guest_used(r,arg->object))return 22;
    if(!va_takes_channels(r))return 95;
    struct discovery_tsg *t=NULL;
    for(unsigned k=0;k<LT_N(r,tsg);k++)
        if(r->tsg[k].native&&r->tsg[k].guest==arg->parent)t=&r->tsg[k];
    if(!t)return 22;
    unsigned slot=0;while(slot<DISCOVERY_CTX_MAX&&t->ctx_native[slot])slot++;
    if(slot==DISCOVERY_CTX_MAX)return 28;
    if(arg->size!=sizeof(struct nvg_ctxshare_params))return 95;
    struct nvg_ctxshare_params p={0};
    int rc=caps_copyin(&p,arg->params,sizeof(p));if(rc)return rc;
    /* flags: SUBCONTEXT_SYNC (0) or ASYNC (1) with an RM-picked id, or
     * SPECIFIED (2) with an id below 64 that RM validates against the TSG. */
    const uint32_t ctx_va=va_native_for(r,p.vaspace);   /* R4: primary or second VA; RM checks it against the TSG */
    if(!ctx_va||p.flags>2||(p.flags<2&&p.subctx)||p.subctx>=64||p.reserved){
        fprintf(stderr,"NVG_CTXSHARE_REFUSED vaspace=0x%x flags=0x%x subctx=%u reserved=0x%x\n",p.vaspace,p.flags,p.subctx,p.reserved);return 95;
    }
    p.vaspace=ctx_va;
    struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=t->native,.cls=NVG_RM_CTXSHARE,
        .params=(uintptr_t)&p,.size=sizeof(p),.status=UINT32_MAX};
    rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=t->native||q.cls!=NVG_RM_CTXSHARE||
       q.params!=(uintptr_t)&p||q.size!=sizeof(p)||q.status==UINT32_MAX||
       (!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{if(!q.status){t->ctx_guest[slot]=arg->object;t->ctx_native[slot]=q.object;t->ctx_va[slot]=ctx_va;}arg->status=q.status;}
    fprintf(stderr,"NVG_CTXSHARE_NATIVE rc=%d status=0x%x\n",rc,q.status);
    return rc;
}
static int free_discovery_ctx(struct object *o,struct discovery_root *r,struct discovery_tsg *t,struct nvg_rm_free *arg){
    int c=tsg_ctx(t,arg->object);
    if(c<0||arg->parent!=t->guest)return 22;
    {uint32_t status=0;int rc=worker_free_dependants(o,r,t->ctx_guest[c],"ctxshare",&status);if(rc)return rc;if(status){arg->status=status;return 0;}}
    if(worker_channel_dependency(r,t->ctx_guest[c]))return 16;
    struct nvg_rm_free q={.root=r->handle,.parent=t->native,.object=t->ctx_native[c],.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=t->native||q.object!=t->ctx_native[c]||q.status==UINT32_MAX))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{if(!q.status)t->ctx_guest[c]=t->ctx_native[c]=t->ctx_va[c]=0;arg->status=q.status;}
    return rc;
}
static int free_discovery_tsg(struct object *o,struct discovery_root *r,struct nvg_rm_free *arg){
    if(arg->parent!=r->device_guest||!arg->object)return 22;
    unsigned k=0;for(;k<LT_N(r,tsg);k++)if(r->tsg[k].native&&r->tsg[k].guest==arg->object)break;
    if(k==DISCOVERY_TSG_MAX)return 22;
    if(tsg_has_ctx(&r->tsg[k]))return 16;   /* checked before the cascade: a refusal leaves everything as it was */
    {uint32_t status=0;int rc=worker_free_dependants(o,r,r->tsg[k].guest,"tsg",&status);if(rc)return rc;if(status){arg->status=status;return 0;}}
    if(worker_channel_dependency(r,r->tsg[k].guest))return 16;
    struct nvg_rm_free q={.root=r->handle,.parent=r->device_native,.object=r->tsg[k].native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.object!=r->tsg[k].native||q.status==UINT32_MAX))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{if(!q.status)r->tsg[k]=(struct discovery_tsg){0};arg->status=q.status;}
    return rc;
}
static int free_discovery_tsgs(struct object *o,struct discovery_root *r,uint32_t *status){
    {int rc=worker_free_events(o,r,0,status);if(rc||*status)return rc;}
    int channels_rc=worker_free_channels(o,r,status);if(channels_rc||*status)return channels_rc;
    for(unsigned k=LT_N(r,notifiers);k>0;k--)if(r->notifiers[k-1].native){int rc=worker_free_notifier(o,r,&r->notifiers[k-1],status);if(rc||*status)return rc;}
    {int rc=worker_free_mappers(o,r,status);if(rc||*status)return rc;}
    for(unsigned k=LT_N(r,sems);k>0;k--)if(r->sems[k-1].native){int rc=worker_free_sem(o,r,&r->sems[k-1],status);if(rc||*status)return rc;}
    for(unsigned k=LT_N(r,tsg);k>0;k--)if(r->tsg[k-1].native){
        struct discovery_tsg *t=&r->tsg[k-1];
        for(unsigned c=DISCOVERY_CTX_MAX;c>0;c--)if(t->ctx_native[c-1]){
            struct nvg_rm_free ctx={.root=r->handle,.parent=t->guest,.object=t->ctx_guest[c-1]};
            int rc=free_discovery_ctx(o,r,t,&ctx);if(rc||ctx.status){*status=ctx.status;return rc;}
        }
        struct nvg_rm_free f={.root=r->handle,.parent=r->device_guest,.object=r->tsg[k-1].guest};
        int rc=free_discovery_tsg(o,r,&f);if(rc||f.status){*status=f.status;return rc;}
    }
    return 0;
}
static int xva_slot(const struct discovery_root *r,uint32_t guest){
    if(guest)for(unsigned k=0;k<LT_N(r,xva);k++)if(r->xva[k].native&&r->xva[k].guest==guest)return (int)k;
    return -1;
}
static int xvres_slot(const struct discovery_root *r,uint32_t guest){
    if(guest)for(unsigned k=0;k<LT_N(r,xva);k++)if(r->xva[k].res_native&&r->xva[k].res_guest==guest)return (int)k;
    return -1;
}
/* libcuda's NV50_MEMORY_VIRTUAL reservation of [0x5000000, 4 GiB) in its second VA space, right after
 * UVM_REGISTER_GPU (RTX 5050, 2026-12-04): exactly that range, lazy, never mapped here, one per second VA space. */
static int alloc_discovery_xvres(struct object *o,struct nvg_rm_alloc *arg){
    if(!root_discovery)return 95;
    if(o->root_uncertain)return 16;
    if(!arg->params)return 14;
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(!r||!root_access(r)||!r->numa_known||!r->device_native||arg->parent!=r->device_guest||
       arg->size!=sizeof(struct nvg_mem_alloc_params)||!arg->object)return 22;
    if(root_guest_used(r,arg->object))return 22;
    struct nvg_mem_alloc_params in;
    memcpy(&in,(const void*)(uintptr_t)arg->params,sizeof(in));
    const int k=xva_slot(r,in.vaspace);
    if(k<0){fprintf(stderr,"NVG_CUDA_RESERVE_REFUSED client=0x%x reason=vaspace vaspace=0x%x\n",r->handle,in.vaspace);return 95;}
    if(r->xva[k].res_native)return 16;
    if(in.owner!=r->handle||in.type||in.flags!=NVG_CUDA_RESERVE_FLAGS||in.width||in.height||in.pitch||in.attr||in.attr2||
       in.format||in.compr||in.zcull||in.pad||in.range_lo||in.range_hi||in.alignment||in.limit||in.address||in.ctag||
       in.internal||in.tag||in.numa||in.pad2||in.offset!=r->xva[k].base||in.offset!=NVG_VA_CUDA_BASE||
       in.size!=NVG_CUDA_RESERVE_END-NVG_VA_CUDA_BASE||in.offset+in.size-1>r->xva[k].limit){
        fprintf(stderr,"NVG_CUDA_RESERVE_REFUSED client=0x%x reason=profile flags=0x%x offset=0x%llx size=0x%llx\n",
                r->handle,in.flags,(unsigned long long)in.offset,(unsigned long long)in.size);
        return 95;
    }
    struct nvg_mem_alloc_params p=in;p.vaspace=r->xva[k].native;
    struct nvg_rm_alloc q={.root=r->handle,.parent=r->device_native,.object=arg->object,.cls=NVG_RM_VIRTUAL_MEMORY,
        .params=(uintptr_t)&p,.size=sizeof(p),.status=UINT32_MAX};
    int rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.cls!=NVG_RM_VIRTUAL_MEMORY||
       q.params!=(uintptr_t)&p||q.size!=sizeof(p)||q.status==UINT32_MAX||
       (!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status){
        r->xva[k].res_guest=arg->object;r->xva[k].res_native=q.object;
        /* RM keeps the range: the same offset and size, the same VA space; virtual_mem.c returns limit = size - 1 */
        if(p.offset!=in.offset||p.size!=in.size||p.limit!=in.size-1||p.vaspace!=r->xva[k].native){
            fprintf(stderr,"NVG_CUDA_RESERVE_MISMATCH offset=0x%llx size=0x%llx limit=0x%llx\n",
                    (unsigned long long)p.offset,(unsigned long long)p.size,(unsigned long long)p.limit);
            NVG_UNCERTAIN(o);return 5;
        }
        p.vaspace=in.vaspace;p.pad=p.pad2=0;
        memcpy((void*)(uintptr_t)arg->params,&p,sizeof(p));
        fprintf(stderr,"NVG_CUDA_RESERVE client=0x%x object=0x%x vaspace=0x%x range=0x%llx-0x%llx\n",r->handle,arg->object,
                in.vaspace,(unsigned long long)p.offset,(unsigned long long)(p.offset+p.limit));
    }
    arg->status=q.status;return 0;
}
static int free_discovery_xvres(struct object *o,struct discovery_root *r,struct nvg_rm_free *arg){
    int k=xvres_slot(r,arg->object);
    if(k<0||arg->parent!=r->device_guest)return 22;
    struct nvg_rm_free q={.root=r->handle,.parent=r->device_native,.object=r->xva[k].res_native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.object!=r->xva[k].res_native||q.status==UINT32_MAX))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status)r->xva[k].res_guest=r->xva[k].res_native=0;
    arg->status=q.status;return 0;
}
/* Only its reservation lives on a second VA space (no TSG, channel, ctx or virtual heap names it). */
static int free_discovery_xva(struct object *o,struct discovery_root *r,struct nvg_rm_free *arg){
    int k=xva_slot(r,arg->object);
    if(k<0||arg->parent!=r->device_guest)return 22;
    if(r->xva[k].res_native)return 16;
    /* a TSG or subcontext still on it goes first (RM would take it with the VA, leaving them stale here) */
    for(unsigned t=0;t<LT_N(r,tsg);t++)if(r->tsg[t].native){
        if(r->tsg[t].va==r->xva[k].native)return 16;
        for(unsigned c=0;c<DISCOVERY_CTX_MAX;c++)if(r->tsg[t].ctx_native[c]&&r->tsg[t].ctx_va[c]==r->xva[k].native)return 16;
    }
    for(unsigned t=0;t<r->heaps_hw;t++)if(r->heaps[t].handle&&r->heaps[t].va==r->xva[k].native)return 16;   /* R4: its own allocations too */
    struct nvg_rm_free q={.root=r->handle,.parent=r->device_native,
        .object=r->xva[k].native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.object!=r->xva[k].native||
             q.status==UINT32_MAX))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status)memset(&r->xva[k],0,sizeof(r->xva[k]));
    arg->status=q.status;return 0;
}
static int free_xvas(struct object *o,struct discovery_root *r,uint32_t *status){
    for(unsigned k=0;k<LT_N(r,xva);k++)if(r->xva[k].res_native){
        struct nvg_rm_free f={.root=r->handle,.parent=r->device_guest,.object=r->xva[k].res_guest};
        int rc=free_discovery_xvres(o,r,&f);if(rc||f.status){*status=f.status;return rc;}
    }
    for(unsigned k=0;k<LT_N(r,xva);k++)if(r->xva[k].native){
        struct nvg_rm_free f={.root=r->handle,.parent=r->device_guest,.object=r->xva[k].guest};
        int rc=free_discovery_xva(o,r,&f);if(rc||f.status){*status=f.status;return rc;}
    }
    return 0;
}
static int free_discovery_va(struct object *o,struct discovery_root *r,struct nvg_rm_free *arg){
    if(!r->va_native||arg->object!=r->va_guest||arg->parent!=r->device_guest)return 22;
    if(r->legacy_native||r->heap_virtual)return 16;
    for(unsigned k=0;k<LT_N(r,channels);k++)if(r->channels[k].native)return 16;
    for(unsigned k=0;k<LT_N(r,tsg);k++)if(r->tsg[k].native)return 16;
    for(unsigned k=0;k<r->heaps_hw;k++)if(r->heaps[k].handle&&r->heaps[k].virt)return 16;
    struct nvg_rm_free q={.root=r->handle,.parent=r->device_native,
        .object=r->va_native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.object!=r->va_native||
             q.status==UINT32_MAX))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status){r->va_native=r->va_guest=0;r->va_base=r->va_limit=0;r->va_uvm=0;r->va_uvm_serial=0;}
    arg->status=q.status;return 0;
}
/* resource_list.h: these classes are nonprivileged Subdevice children.
 * Only nonprivileged usermode, documented RUSD polling bits and null
 * ZBC params. Allocation is separate from CPU mapping and submission. */
static int discovery_subres_class(uint32_t cls){
    return cls==NVG_RM_HOPPER_USERMODE||cls==NVG_RM_RUSD||cls==NVG_RM_ZBC||cls==NVG_RM_BINAPI;
}
static int alloc_discovery_subres(struct object *o,struct nvg_rm_alloc *arg){
    if(!root_discovery||!register_query)return 95;
    if(o->root_uncertain)return 16;
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->subdevice_native||
       arg->parent!=r->subdevice_guest||!arg->object||root_guest_used(r,arg->object))return 22;
    union {struct nvg_usermode_params um;struct nvg_rusd_params rusd;struct nvg_binapi_params bin;} p={0};
    size_t size=arg->size;
    if(arg->cls==NVG_RM_HOPPER_USERMODE){
        if(size!=0&&size!=sizeof(p.um))return 95;
        if(size){int rc=caps_copyin(&p.um,arg->params,size);if(rc)return rc;}
        else if(arg->params)return 95;
        if(p.um.bar1>1||p.um.priv)return 95;
    }else if(arg->cls==NVG_RM_RUSD){
        if(size!=sizeof(p.rusd))return 95;
        int rc=caps_copyin(&p.rusd,arg->params,size);if(rc)return rc;
        if(p.rusd.mask&~UINT64_C(0xff))return 95;
    }else if(arg->cls==NVG_RM_BINAPI){
        /* libcuda's cuInit passes NV2081_ALLOC_PARAMETERS (observed on the RTX 5050, 2026-12-03); the Vulkan path passes
         * none. Both are RM's own optional-params profile; only the zero reserved word is forwarded. */
        if(size!=0&&size!=sizeof(p.bin))return 95;
        if(size){int rc=caps_copyin(&p.bin,arg->params,size);if(rc)return rc;}
        else if(arg->params)return 95;
        if(p.bin.reserved)return 95;
    }else if(arg->cls==NVG_RM_ZBC){
        if(size||arg->params)return 95;
    }else return 95;
    unsigned k=arg->cls==NVG_RM_BINAPI?DISCOVERY_SUBRES_MAX-1:0;
    unsigned end=arg->cls==NVG_RM_BINAPI?DISCOVERY_SUBRES_MAX:DISCOVERY_SUBRES_MAX-1;
    for(;k<end;k++)if(!r->subres[k].native)break;
    if(k==end)return 28;
    uint64_t ptr=size?(uintptr_t)&p:0;
    struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=r->subdevice_native,
        .cls=arg->cls,.params=ptr,.size=(uint32_t)size,.status=UINT32_MAX};
    int rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->subdevice_native||q.cls!=arg->cls||
        q.params!=ptr||q.size!=size||q.status==UINT32_MAX||
        (!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    /* RUSD (0xde) is mapped by NVOS33 with either hDevice: libcuda names the Subdevice, NVIDIA's NVML the Device (ox36);
     * RM resolves the object below either */
    if(!q.status)r->subres[k]=(struct discovery_subres){.guest=arg->object,.native=q.object,.cls=arg->cls,.bar1=arg->cls==NVG_RM_HOPPER_USERMODE?p.um.bar1:0,
        .device_ok=arg->cls==NVG_RM_RUSD};
    arg->status=q.status;return 0;
}
static struct discovery_subres *mapping_at(struct discovery_root *r,unsigned k){
    return k<DISCOVERY_SUBRES_MAX?&r->subres[k]:&r->heaps[k-DISCOVERY_SUBRES_MAX].mapping;
}
static struct discovery_subres *find_subres(struct discovery_root *r,uint32_t guest){
    if(r&&guest)for(unsigned k=0;k<DISCOVERY_MAP_N(r);k++){
        struct discovery_subres *s=mapping_at(r,k);
        if(s->native&&s->guest==guest)return s;
    }
    return NULL;
}
/* map_target is a pinned index, not a guest integer or raw IOKit index.
 * All callbacks run under the registry lock, only for the exact owned
 * nonprivileged USERMODE aperture (BAR1 or BAR0 selected by RM). No CPU reads/writes are made by the adapter. */
/* Linux keeps a guest's mmap of an RM mapping (its VMA) after NV_ESC_RM_UNMAP_MEMORY, a free of the memory or a close,
 * until the guest's own munmap; NVIDIA's driver unmaps through RM first and munmaps after. Here the CPU mapping ends with
 * the RM one, so its range is held as an inaccessible reservation (allocated only where nothing else is mapped: never
 * clobbering) until that munmap, which then succeeds as on Linux and can never hit a later mapping at the same address. */
#define RETIRED_MAX 65536   /* zero pages past retired_hw */
static struct {uint64_t address,bytes;} retired[RETIRED_MAX];
static unsigned retired_hw;
/* the reservation itself, per host: an inaccessible fixed range allocated only where nothing is mapped (never
 * clobbering), and its release */
#ifdef __APPLE__
static int reserve_unmapped_fixed(uint64_t address,uint64_t bytes){
    mach_vm_address_t a=address;
    if(mach_vm_allocate(mach_task_self(),&a,bytes,VM_FLAGS_FIXED)!=KERN_SUCCESS)return -1;
    if(a!=address){(void)mach_vm_deallocate(mach_task_self(),a,bytes);return -1;}
    (void)mach_vm_protect(mach_task_self(),a,bytes,0,VM_PROT_NONE);
    return 0;
}
static int release_reserved(uint64_t address,uint64_t bytes){
    return mach_vm_deallocate(mach_task_self(),address,bytes)==KERN_SUCCESS?0:-1;
}
#else
static int reserve_unmapped_fixed(uint64_t address,uint64_t bytes){
#ifdef MAP_FIXED_NOREPLACE
    const int fixed=MAP_FIXED_NOREPLACE;
#else
    const int fixed=0;   /* a hint: a kernel without NOREPLACE places it elsewhere when the range is taken */
#endif
    void *p=mmap((void *)(uintptr_t)address,(size_t)bytes,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_NORESERVE|fixed,-1,0);
    if(p==MAP_FAILED)return -1;
    if((uint64_t)(uintptr_t)p!=address){(void)munmap(p,(size_t)bytes);return -1;}
    return 0;
}
static int release_reserved(uint64_t address,uint64_t bytes){
    return munmap((void *)(uintptr_t)address,(size_t)bytes)==0?0:-1;
}
#endif
static void retire_claimed(uint64_t address,uint64_t bytes){
    unsigned k=0;while(k<retired_hw&&retired[k].address)k++;
    if(k==RETIRED_MAX||reserve_unmapped_fixed(address,bytes)){
        fprintf(stderr,"NVG_MAP_RETIRE_UNHELD address=0x%llx bytes=0x%llx table_full=%d\n",(unsigned long long)address,(unsigned long long)bytes,k==RETIRED_MAX);return;
    }
    retired[k].address=address;retired[k].bytes=bytes;if(k>=retired_hw)retired_hw=k+1;
}
static int munmap_retired(uint64_t address,size_t bytes){
    uint64_t n=((uint64_t)bytes+4095u)&~UINT64_C(4095);
    for(unsigned k=0;k<retired_hw;k++)if(retired[k].address==address&&address){
        if(retired[k].bytes!=n)return 22;
        if(release_reserved(address,n))return 5;
        retired[k].address=retired[k].bytes=0;return 0;
    }
    return 2;
}
static int alias_reserve_raw(uint64_t,uint64_t);
/* A MAP_FIXED alias of a host mapping at a guest address, and its replacement by an inaccessible reservation. Both
 * overwrite only the exact guest range the caller already checked the guest holds. */
#ifdef __APPLE__
static int alias_fixed(uint64_t fixed,uint64_t source,uint64_t bytes){
    mach_vm_address_t a=fixed;vm_prot_t cur=0,max=0;
    kern_return_t kr=mach_vm_remap(mach_task_self(),&a,bytes,0,VM_FLAGS_FIXED|VM_FLAGS_OVERWRITE,mach_task_self(),source,FALSE,&cur,&max,VM_INHERIT_NONE);
    if(kr!=KERN_SUCCESS)return -1;
    if(a!=fixed||!(cur&VM_PROT_READ)||!(cur&VM_PROT_WRITE)){(void)alias_reserve_raw(a,bytes);return -1;}
    return 0;
}
static int alias_reserve_raw(uint64_t address,uint64_t bytes){
    mach_vm_address_t a=address;
    /* tagged as the guest's anonymous memory (vm_tag.h): the guest may MAP_FIXED over its reservation again */
    if(mach_vm_allocate(mach_task_self(),&a,bytes,VM_FLAGS_FIXED|VM_FLAGS_OVERWRITE|VM_MAKE_TAG(NVG_VM_TAG))!=KERN_SUCCESS||a!=address)return -1;
    return mach_vm_protect(mach_task_self(),a,bytes,0,VM_PROT_NONE)==KERN_SUCCESS?0:-1;
}
#else
static int alias_fixed(uint64_t fixed,uint64_t source,uint64_t bytes){(void)fixed;(void)source;(void)bytes;return -1;}
static int alias_reserve_raw(uint64_t address,uint64_t bytes){
    void *p=mmap((void *)(uintptr_t)address,(size_t)bytes,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS|MAP_NORESERVE|MAP_FIXED,-1,0);
    return p==(void *)(uintptr_t)address?0:-1;
}
#endif
static int alias_reserve(uint64_t address,uint64_t bytes){return alias_reserve_raw(address,bytes);}
/* B5 (device rebuild after a lost VkDevice): the app's CPU pointer into the old device's memory keeps working. Once that
 * memory is freed its range is a retired reservation of the facade (until the guest's munmap) or free; the rebuild places
 * there an alias of the new device's mapping of the same imported pages, never over anything else (16: the range holds
 * another mapping). The alias is the caller's: nvg_vfd_cpu_unbind ends it, before the new mapping ends. */
int nvg_vfd_cpu_rebind(uint64_t old,uint64_t now,uint64_t bytes){
    if(!old||!now||!bytes||(old&4095u)||(now&4095u))return 22;
    if(old==now)return 0;   /* the new mapping already landed at the old address (the old range was freed first) */
    const uint64_t n=(bytes+4095u)&~UINT64_C(4095);
    pthread_mutex_lock(&lock);
    int rc=2;unsigned k=0;
    for(;k<retired_hw;k++)if(retired[k].address==old)break;
    const int held=k<retired_hw;
    if(held&&retired[k].bytes!=n)rc=22;
    else if(held){rc=alias_fixed(old,now,n)?5:0;if(!rc)retired[k].address=retired[k].bytes=0;}
    else{
#ifdef __APPLE__
        mach_vm_address_t a=old;vm_prot_t cur=0,max=0;
        kern_return_t kr=mach_vm_remap(mach_task_self(),&a,n,0,VM_FLAGS_FIXED,mach_task_self(),now,FALSE,&cur,&max,VM_INHERIT_NONE);
        if(kr==KERN_NO_SPACE)rc=16;
        else if(kr!=KERN_SUCCESS)rc=5;
        else if(a!=old||!(cur&VM_PROT_READ)||!(cur&VM_PROT_WRITE)){(void)mach_vm_deallocate(mach_task_self(),a,n);rc=5;}
        else rc=0;
#else
        rc=95;
#endif
    }
    pthread_mutex_unlock(&lock);
    fprintf(stderr,"NVG_CPU_REBIND old=0x%llx new=0x%llx bytes=0x%llx retired=%d rc=%d\n",(unsigned long long)old,(unsigned long long)now,(unsigned long long)n,held,rc);
    return rc;
}
int nvg_vfd_cpu_unbind(uint64_t old,uint64_t bytes){
    if(!old||!bytes||(old&4095u))return 22;
    return release_reserved(old,(bytes+4095u)&~UINT64_C(4095))?5:0;
}
/* NVOS33's hDevice: the Subdevice, or the Device for memory that is not per-GPU (libcuda's sysmem, k1cuctx11) */
static uint32_t map_device_native(const struct discovery_root *r,const struct discovery_subres *s){return s->via_device?r->device_native:r->subdevice_native;}
static uint32_t map_device_guest(const struct discovery_root *r,const struct discovery_subres *s){return s->via_device?r->device_guest:r->subdevice_guest;}
static int release_subres_mapping(struct object *o,struct discovery_root *r,struct discovery_subres *s,int cpu_only,uint32_t *status){
    *status=0;
    if(!s->map_target)return 22;
    unsigned j=s->map_target-1;
    if(!pmap_end||j>=OBJECT_MAX||!objects[j].refs)return 5;
    /* the guest's MAP_FIXED alias goes first, while the mapping it shows is still alive: its range becomes an inaccessible
     * reservation again (RESERVE_ON_UNMAP, and the guest still holds that range), then the host mapping ends as always */
    if(s->fixed&&s->claimed){
        if(alias_reserve(s->fixed,(s->map.bytes+4095u)&~UINT64_C(4095))){NVG_UNCERTAIN(o);return 5;}
        fprintf(stderr,"NVG_MAP_FIXED_RELEASED address=0x%llx bytes=0x%llx\n",(unsigned long long)s->fixed,(unsigned long long)s->map.bytes);
        s->claimed=0;   /* the guest never saw the host address: nothing of it to retire below */
    }
    int rc=pmap_end(context,o->cookie,objects[j].cookie,r->handle,map_device_native(r,s),s->native,&s->map,cpu_only,status);
    if(rc)NVG_UNCERTAIN(o);
    if(!rc&&!*status&&!s->map.io_live&&!s->map.rm_live){
        uint64_t bytes=s->whole?s->whole:s->map.bytes;   /* R7: the heap's size, not the window's */
        /* a heap mappable only by the MAP_FIXED request stays so (RM was sent native flags 0 for it) */
        uint32_t request=nvg_map_cuda_fixed_flags(s->guest_flags)?NVG_MAP_FIXED_CUDA_FLAGS:s->map.request_flags;
        if(!cpu_only&&s->claimed)retire_claimed(s->map.address,(bytes+4095u)&~UINT64_C(4095));
        s->map_target=s->claimed=s->updated=s->guest_flags=s->via_device=0;s->fixed=s->whole=0;s->map=(struct nvg_persistent_map){0};
        if(s->cls==NVG_HEAP_MAP_KIND){s->map.bytes=bytes;s->map.request_flags=request;}
        objects[j].map_sink=0;release_object(j);
    }
    return rc;
}
int nvg_vfd_map_prepare(nvg_vfd control,nvg_vfd target,struct nvg_linux_map_mem *arg){
    if(!arg)return 14;
    const uint32_t guest_flags=arg->flags;
    const int cuda_usermode=guest_flags==NVG_MAP_USERMODE_CUDA_FLAGS&&arg->length==NVG_WORKER_MAP_BYTES;
    const int cuda_rusd=guest_flags==NVG_MAP_RUSD_CUDA_FLAGS&&arg->length==NVG_WORKER_RUSD_BYTES;
    const int cuda_fixed=nvg_map_cuda_fixed_flags(guest_flags)&&nvg_worker_map_profile(arg->length,0);
    const int cuda_direct=cuda_fixed&&guest_flags==NVG_MAP_FIXED_DIRECT_CUDA_FLAGS;
    const uint32_t native_flags=cuda_usermode?0:cuda_fixed?(cuda_direct?0x8000u:0):cuda_rusd?1:guest_flags;
    if((arg->offset&4095u)||arg->linear||(arg->offset&&(cuda_usermode||cuda_rusd||cuda_fixed))||(!cuda_usermode&&!cuda_rusd&&!cuda_fixed&&!nvg_worker_map_profile(arg->length,arg->flags)))return 95;
    pthread_mutex_lock(&lock);
    int i=find(control),j=find(target),rc=9;
    if(ready&&i>=0&&j>=0){
        struct object *o=&objects[handles[i].object],*d=&objects[handles[j].object];
        struct discovery_root *r=find_discovery_root(o,arg->root);
        struct discovery_subres *s=find_subres(r,arg->memory);
        if(o->device||o==d)rc=25;
        else if(!pmap_start||!root_discovery)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||
            !r->subdevice_native||!s||(arg->device!=r->subdevice_guest&&!(s->device_ok&&r->device_native&&arg->device==r->device_guest)))rc=22;
        else if(!((s->cls==NVG_RM_HOPPER_USERMODE&&s->bar1<=1&&d->device&&arg->length==NVG_WORKER_MAP_BYTES&&native_flags==0)||
                  (s->cls==NVG_RM_RUSD&&!d->device&&arg->length==NVG_WORKER_RUSD_BYTES&&native_flags==1)||
                  /* a heap that was made mappable by the MAP_FIXED request only (request_flags kept from its alloc) takes only it */
                  (s->cls==NVG_HEAP_MAP_KIND&&(arg->offset?arg->offset<s->map.bytes&&arg->length<=s->map.bytes-arg->offset&&s->map.request_flags!=NVG_MAP_FIXED_CUDA_FLAGS:arg->length==s->map.bytes)&&
                   (s->map.request_flags==NVG_MAP_FIXED_CUDA_FLAGS?cuda_fixed&&(!cuda_direct||s->device_ok):(arg->flags==0||arg->flags==0x8000u)))))rc=95;
        else if(s->map_target||d->map_sink||d->root||d->card_known||d->root_uncertain||d->parent_plus_one||d->registration_confirmed||d->attach_pinned||d->export_state)rc=16;
        else{
            unsigned target_id=handles[j].object+1;rc=0;
            for(unsigned b=0;b<d->roots_hw;b++)if(d->roots[b].handle)rc=16;
            for(unsigned a=0;a<objects_hw;a++)if(objects[a].refs&&!objects[a].device)
                for(unsigned b=0;b<objects[a].roots_hw;b++)
                    for(unsigned k=0;k<DISCOVERY_MAP_N(&objects[a].roots[b]);k++)
                        if(mapping_at(&objects[a].roots[b],k)->map_target==target_id)rc=16;
            if(!rc){
                uint32_t status=UINT32_MAX;struct nvg_persistent_map p={.bytes=arg->length,.request_flags=native_flags,.offset=arg->offset};const uint64_t whole=s->map.bytes;
                const unsigned via=arg->device!=r->subdevice_guest;
                rc=pmap_start(context,o->cookie,d->cookie,r->handle,via?r->device_native:r->subdevice_native,s->native,&p,&status);
                if(!rc&&(status==UINT32_MAX||(!status&&(!p.rm_live||!p.io_live||!p.address||
                    (p.address&4095u)||p.address>UINTPTR_MAX-((arg->length+4095u)&~UINT64_C(4095))||
                    p.bytes!=arg->length||p.request_flags!=native_flags||!nvg_map_reply_profile_valid(p.reply_flags,native_flags)))||
                    (status&&(p.rm_live||p.io_live))))rc=5;
                const int cuda_guest=cuda_usermode||cuda_rusd||cuda_fixed;
                if(p.rm_live||p.io_live){s->map=p;s->whole=whole;s->map_target=target_id;s->via_device=via;s->guest_flags=cuda_guest?guest_flags:0;s->fixed=0;d->map_sink=1;d->refs++;}
                if(rc){if(!p.safe_failure||p.rm_live||p.io_live)NVG_UNCERTAIN(o);}
                else{arg->status=status;if(!status){arg->linear=NVG_WORKER_MAP_OFFSET;arg->flags=p.reply_flags|(cuda_guest?guest_flags:0);}}
                fprintf(stderr,"NVG_PERSISTENT_MAP_PREPARE rc=%d status=0x%x rm=%u io=%u bytes=%llu bar1=%u guest_flags=0x%x hdevice=%s\n",rc,status,p.rm_live,p.io_live,(unsigned long long)arg->length,s->bar1,guest_flags,via?"device":"subdevice");
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_map_claim(nvg_vfd target,size_t bytes,int prot,int flags,int64_t off,uint64_t *out){
    if(!out)return 14;
    if(flags!=1||(off!=0&&off!=(int64_t)NVG_WORKER_MAP_OFFSET))return 95;
    if(!((bytes&&bytes<=NVG_WORKER_HEAP_MAX&&(!(bytes&4095u)||bytes==512)&&(prot==3||(prot==2&&bytes==NVG_WORKER_MAP_BYTES)))||
         ((bytes==NVG_WORKER_RUSD_BYTES||bytes==NVG_WORKER_RUSD_PAGE)&&prot==1)))return 95;
    pthread_mutex_lock(&lock);int j=find(target),rc=9;
    if(ready&&j>=0){
        unsigned id=handles[j].object+1;rc=95;
        for(unsigned a=0;a<objects_hw;a++)if(objects[a].refs&&!objects[a].device)
            for(unsigned b=0;b<objects[a].roots_hw;b++)
                for(unsigned k=0;k<DISCOVERY_MAP_N(&objects[a].roots[b]);k++){
                    struct discovery_subres *s=mapping_at(&objects[a].roots[b],k);
                    if(s->map_target==id){
                        if(objects[a].root_uncertain||!s->map.io_live||!s->map.rm_live||s->claimed)rc=16;
                        else if(nvg_map_cuda_fixed_flags(s->guest_flags))rc=95;   /* only at the guest's own fixed address */
                        /* PROT_WRITE alone only for a mapping the guest asked as WRITE_ONLY (x86 gives it read too, as Linux) */
                        else if((prot!=(s->map.request_flags==1?1:3)&&!(prot==2&&(s->guest_flags&3u)==2u))||
                            (bytes!=s->map.bytes&&bytes!=((s->map.bytes+4095u)&~UINT64_C(4095))))rc=95;
                        else{s->claimed=1;*out=s->map.address;rc=0;}
                    }
                }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* The guest's mmap(fixed, MAP_SHARED|MAP_FIXED) of a NVG_MAP_FIXED_CUDA_FLAGS mapping: the caller (guest_consumers.c)
 * has checked that the guest holds [fixed, fixed+bytes); here the mapping must be exactly that request, alive, unclaimed,
 * read-write and whole. The guest's range then shows the same pages as the host mapping. */
int nvg_vfd_map_claim_fixed(nvg_vfd target,size_t bytes,int prot,uint64_t fixed,int64_t off){
    if(prot!=3||(off!=0&&off!=(int64_t)NVG_WORKER_MAP_OFFSET)||!fixed||(fixed&4095u)||!bytes||bytes>NVG_WORKER_HEAP_MAX||
       fixed>UINT64_MAX-bytes)return 95;
    pthread_mutex_lock(&lock);int j=find(target),rc=9;
    if(ready&&j>=0){
        unsigned id=handles[j].object+1;rc=95;
        for(unsigned a=0;a<objects_hw;a++)if(objects[a].refs&&!objects[a].device)
            for(unsigned b=0;b<objects[a].roots_hw;b++)
                for(unsigned k=0;k<DISCOVERY_MAP_N(&objects[a].roots[b]);k++){
                    struct discovery_subres *s=mapping_at(&objects[a].roots[b],k);
                    if(s->map_target!=id)continue;
                    uint64_t whole=(s->map.bytes+4095u)&~UINT64_C(4095);
                    if(objects[a].root_uncertain||!s->map.io_live||!s->map.rm_live||s->claimed)rc=16;
                    else if(!nvg_map_cuda_fixed_flags(s->guest_flags)||(bytes!=s->map.bytes&&bytes!=whole))rc=95;
                    else if(alias_fixed(fixed,s->map.address,whole))rc=12;
                    else{s->claimed=1;s->fixed=fixed;rc=0;}
                    fprintf(stderr,"NVG_MAP_FIXED_CLAIM rc=%d address=0x%llx bytes=0x%zx\n",rc,(unsigned long long)fixed,bytes);
                }
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_map_update(nvg_vfd fd,struct nvg_linux_update_map *arg){
    if(!arg)return 14;
    pthread_mutex_lock(&lock);int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];struct discovery_root *r=find_discovery_root(o,arg->root);
        struct discovery_subres *s=find_subres(r,arg->memory);
        if(o->device)rc=25;
        else if(!pmap_update)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!s||!s->map_target||!s->claimed||!s->map.io_live||!s->map.rm_live||
            arg->device!=map_device_guest(r,s)||arg->old_address!=NVG_WORKER_MAP_OFFSET||
            arg->new_address!=(s->fixed?s->fixed:s->map.address))rc=22;   /* a MAP_FIXED view: the guest names its own address; RM keeps the host one */
        else if(s->updated)rc=16;
        else{
            uint32_t status=UINT32_MAX;rc=pmap_update(context,o->cookie,r->handle,map_device_native(r,s),s->native,&s->map,&status);
            if(!rc&&status==UINT32_MAX)rc=5;
            if(rc)NVG_UNCERTAIN(o);
            else{arg->status=status;if(!status)s->updated=1;}
            fprintf(stderr,"NVG_PERSISTENT_MAP_UPDATE rc=%d status=0x%x\n",rc,status);
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_map_unmap(nvg_vfd fd,struct nvg_linux_unmap_mem *arg){
    if(!arg)return 14;
    if(arg->flags&~3u)return 95;
    pthread_mutex_lock(&lock);int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];struct discovery_root *r=find_discovery_root(o,arg->root);
        struct discovery_subres *s=find_subres(r,arg->memory);
        if(o->device)rc=25;
        else if(!pmap_end)rc=95;
        else if(!s||!s->map_target||arg->device!=map_device_guest(r,s)||
            (arg->linear!=NVG_WORKER_MAP_OFFSET&&(s->fixed?arg->linear!=s->fixed:(!s->claimed||arg->linear!=s->map.address))))rc=22;
        /* libcuda repeats its map access bits on unmap (RM's unmap path does not read them): only those */
        else if(arg->flags&&arg->flags!=(s->guest_flags&3u))rc=95;
        else rc=release_subres_mapping(o,r,s,0,&arg->status);
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_map_munmap(uint64_t address,size_t bytes){
    pthread_mutex_lock(&lock);int rc=2;
    for(unsigned a=0;a<objects_hw;a++)if(objects[a].refs&&!objects[a].device)
        for(unsigned b=0;b<objects[a].roots_hw;b++)
            for(unsigned k=0;k<DISCOVERY_MAP_N(&objects[a].roots[b]);k++){
                struct discovery_root *r=&objects[a].roots[b];struct discovery_subres *s=mapping_at(r,k);
                if(s->map_target&&s->claimed&&s->fixed&&s->fixed==address){
                    /* the guest's munmap of its MAP_FIXED view: the range stays the guest's (an inaccessible reservation,
                     * never a hole the host could reuse), then the CPU side of the mapping ends */
                    if(bytes!=s->map.bytes&&bytes!=((s->map.bytes+4095u)&~UINT64_C(4095)))rc=22;
                    else{uint32_t status=0;rc=release_subres_mapping(&objects[a],r,s,1,&status);if(!rc&&status)rc=5;}
                    goto done;
                }
                if(s->map_target&&s->claimed&&s->map.address==address){
                    if((bytes!=s->map.bytes&&bytes!=((s->map.bytes+4095u)&~UINT64_C(4095)))||!s->map.io_live)rc=22;
                    else{uint32_t status=0;rc=release_subres_mapping(&objects[a],r,s,1,&status);if(!rc&&status)rc=5;}
                    goto done;
                }
            }
    /* the guest unmaps a larger range of its own (its whole reservation) with a MAP_FIXED view inside: that view's CPU side
     * ends first, so no alias outlives the range and nothing is later written into an address the guest gave back */
    for(unsigned a=0;a<objects_hw&&rc==2;a++)if(objects[a].refs&&!objects[a].device)
        for(unsigned b=0;b<objects[a].roots_hw&&rc==2;b++)
            for(unsigned k=0;k<DISCOVERY_MAP_N(&objects[a].roots[b])&&rc==2;k++){
                struct discovery_root *r=&objects[a].roots[b];struct discovery_subres *s=mapping_at(r,k);
                if(!s->map_target||!s->claimed||!s->fixed||s->fixed+s->map.bytes<=address||s->fixed>=address+bytes)continue;
                uint32_t status=0;int e=release_subres_mapping(&objects[a],r,s,1,&status);
                fprintf(stderr,"NVG_MAP_FIXED_ENCLOSING_MUNMAP fixed=0x%llx range=0x%llx+0x%zx rc=%d status=0x%x\n",
                    (unsigned long long)s->fixed,(unsigned long long)address,bytes,e,status);
                if(e||status)rc=5;
            }
done:
    if(rc==2)rc=munmap_retired(address,bytes);
    if(rc==2&&getenv("NVG_VM_TRACE")){
        for(unsigned a=0;a<objects_hw;a++)for(unsigned b=0;b<objects[a].roots_hw;b++)for(unsigned k=0;k<DISCOVERY_MAP_N(&objects[a].roots[b]);k++){
            struct discovery_subres *s=mapping_at(&objects[a].roots[b],k);
            if(s->map.address==address)fprintf(stderr,"NVG_VM_TRACE munmap miss 0x%llx: object %u refs=%u device=%u root=%u slot=%u map_target=%u claimed=%u io=%u rm=%u bytes=0x%llx\n",
                (unsigned long long)address,a,objects[a].refs,objects[a].device,b,k,s->map_target,s->claimed,s->map.io_live,s->map.rm_live,(unsigned long long)s->map.bytes);
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
static int free_discovery_subres(struct object *o,struct discovery_root *r,struct nvg_rm_free *arg){
    if(!r->subdevice_native||arg->parent!=r->subdevice_guest)return 22;
    unsigned k=0;
    for(;k<DISCOVERY_SUBRES_MAX;k++)if(r->subres[k].native&&r->subres[k].guest==arg->object)break;
    if(k==DISCOVERY_SUBRES_MAX)return 22;
    if(r->subres[k].map_target){uint32_t status=0;int rc=release_subres_mapping(o,r,&r->subres[k],0,&status);if(rc)return rc;if(status){arg->status=status;return 0;}}
    struct nvg_rm_free q={.root=r->handle,.parent=r->subdevice_native,
        .object=r->subres[k].native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->subdevice_native||
        q.object!=r->subres[k].native||q.status==UINT32_MAX))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status)r->subres[k]=(struct discovery_subres){0};
    arg->status=q.status;return 0;
}
static int free_discovery_subdevice(struct object *o,struct discovery_root *r,struct nvg_rm_free *arg){
    if(!r->subdevice_native||arg->object!=r->subdevice_guest||
       arg->parent!=r->device_guest)return 22;
    for(unsigned k=0;k<LT_N(r,channels);k++)if(r->channels[k].native)return 16;
    {uint32_t status=0;int rc=worker_free_events(o,r,r->subdevice_native,&status);if(rc)return rc;if(status){arg->status=status;return 0;}}
    for(unsigned k=0;k<LT_N(r,sems);k++)if(r->sems[k].native)return 16;
    for(unsigned k=0;k<LT_N(r,mappers);k++)if(r->mappers[k].native)return 16;
    for(unsigned k=0;k<r->heaps_hw;k++)if(r->heaps[k].mapping.map_target)return 16;
    for(unsigned k=0;k<LT_N(r,tsg);k++)if(r->tsg[k].native)return 16;
    for(unsigned k=DISCOVERY_SUBRES_MAX;k>0;k--)if(r->subres[k-1].native){
        struct nvg_rm_free child={.root=r->handle,.parent=r->subdevice_guest,.object=r->subres[k-1].guest};
        int rc=free_discovery_subres(o,r,&child);
        if(rc)return rc;
        if(child.status){arg->status=child.status;return 0;}
    }
    if(r->cuda_boost&&root_discovery){   /* nothing else is busy: a CUDA boost still held is CLEARed on the subdevice that holds it, then the subdevice goes */
        uint32_t p[2]={0x10u,0};
        struct nvg_rm_control q={.client=r->handle,.object=r->subdevice_native,.cmd=0x2080200au,.params=(uintptr_t)p,.size=sizeof(p),.status=UINT32_MAX};
        int crc=root_discovery(context,o->cookie,&q);
        if(!crc&&(q.client!=r->handle||q.object!=r->subdevice_native||q.cmd!=0x2080200au||q.status==UINT32_MAX))crc=5;
        fprintf(stderr,"NVG_PERF_BOOST_CLEAR rc=%d status=0x%x client=0x%x\n",crc,crc?0u:q.status,r->handle);
        if(!crc&&!q.status)r->cuda_boost=0;
    }
    struct nvg_rm_free q={.root=r->handle,.parent=r->device_native,
        .object=r->subdevice_native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.object!=r->subdevice_native||
             q.status==UINT32_MAX))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status)r->subdevice_native=r->subdevice_guest=0;
    arg->status=q.status;return 0;
}
/* NVIDIA 620.70.06 os.c cliresCtrlCmdOsUnixExportObjectToFd_IMPL
 * retains the resource using RmExportObject, initializes a separate
 * control nvfp and releases that reference in native file cleanup.
 * The reference driver's nv_get_file_private resolves unbound IOKit client indices
 * belonging to this process. Never send the Linux guest fd itself.
 * Only the observed owned heap object and single-object export are enabled.
 * The export's lifetime is the destination open-file description, not
 * the original handle or descriptor number. */
/* What may be exported: the root's primary heap (Stage 13x reference) and, Stage 145 (zero-copy), an owned physical
 * VkDeviceMemory heap. vkGetMemoryFdKHR(OPAQUE_FD) exports the physical NVOS32 allocation the ICD made with
 * VkExportMemoryAllocateInfo (native/inproc/test_import_fd). Never a VA reservation, a sparse range or pinned host
 * pages (ALLOC_OS_DESCRIPTOR): those have no evidence. */
static struct discovery_heap_extra *find_extra_heap(struct discovery_root *r,uint32_t h);
static int export_source(struct discovery_root *r,uint32_t object){
    if(object==r->heap_memory)return 1;
    struct discovery_heap_extra *x=find_extra_heap(r,object);
    return x&&!x->virt&&!x->sparse&&!x->osdesc&&x->size;
}
static const char *handle_kind(struct discovery_root *r,uint32_t h);
int nvg_vfd_export_fd(nvg_vfd src,nvg_vfd dst,struct nvg_rm_control *arg,const struct nvg_export_fd *input){
    if(!arg||!input)return 14;
    if(arg->cmd!=NVG_EXPORT_OBJECT_FD||arg->flags||arg->size!=sizeof(*input)||
       input->type!=1||input->flags)return 95;
    pthread_mutex_lock(&lock);
    int i=find(src),j=find(dst),rc=9;
    if(ready&&i>=0&&j>=0){
        struct object *s=&objects[handles[i].object],*d=&objects[handles[j].object];
        struct discovery_root *r=find_discovery_root(s,arg->client);
        if(s->device||d->device)rc=25;
        else if(s==d)rc=22;
        else if(!root_discovery||!heap_query||!index_query)rc=95;
        else if(s->root_uncertain||d->root_uncertain||d->export_state)rc=16;
        else if(!r||arg->object!=r->handle||!root_access(r)||!r->numa_known||
                !s->card_known||!d->card_known||s->gpu_id!=d->gpu_id||
                !d->attach_pinned||!r->device_native||!input->object||
                input->device!=r->device_guest||(input->parent&&input->parent!=r->device_guest)||
                !export_source(r,input->object)){
            rc=22;
            fprintf(stderr,"NVG_EXPORT_FD_REFUSED root=%d attach_pinned=%d card=%d/%d same_gpu=%d device=0x%x parent=0x%x object=0x%x source=%s\n",
                r!=NULL,d->attach_pinned,s->card_known,d->card_known,s->gpu_id==d->gpu_id,input->device,input->parent,input->object,
                r?handle_kind(r,input->object):"no_root");
        }
        else{
            rc=0;
            for(unsigned k=0;k<d->roots_hw;k++)if(d->roots[k].handle)rc=22;
            uint32_t idx=0;
            if(!rc)rc=index_query(context,d->cookie,&idx);
            if(!rc&&idx>INT32_MAX)rc=5;
            if(!rc){
                /* RM (os.c cliresCtrlCmdOsUnixExportObjectToFd_IMPL) reads only hObject and hDevice; hParent is
                 * passed through as the ICD gave it (0 for vkGetMemoryFdKHR, the device for the primary heap). */
                struct nvg_export_fd data={.type=1,.device=r->device_native,
                    .parent=input->parent?r->device_native:0,.object=input->object,.fd=(int32_t)idx};
                const struct nvg_export_fd before=data;
                struct nvg_rm_control q={.client=r->handle,.object=r->handle,
                    .cmd=NVG_EXPORT_OBJECT_FD,.params=(uintptr_t)&data,
                    .size=sizeof(data),.status=UINT32_MAX};
                rc=root_discovery(context,s->cookie,&q);
                if(!rc&&(q.client!=r->handle||q.object!=r->handle||
                   q.cmd!=NVG_EXPORT_OBJECT_FD||q.flags||q.params!=(uintptr_t)&data||
                   q.size!=sizeof(data)||q.status==UINT32_MAX||
                   memcmp(&data,&before,sizeof(data))))rc=5;
                /* A transport failure could have committed the export.
                 * Refuse retries on that destination until native close. */
                if(rc)d->export_state=2;
                else{
                    if(!q.status){d->export_state=1;d->export_gpu=s->gpu_id;
                        struct discovery_heap_extra *x=find_extra_heap(r,input->object);
                        d->export_size=x?x->size:0;
                        /* B5 (device rebuild): a host-visible heap the CPU maps plainly stays mappable once imported */
                        d->export_map_bytes=x&&x->mapping.cls==NVG_HEAP_MAP_KIND&&x->mapping.map.request_flags!=NVG_MAP_FIXED_CUDA_FLAGS&&!x->mapping.device_ok?x->mapping.map.bytes:0;
                        fprintf(stderr,"NVG_EXPORT_FD_NATIVE object=0x%x size=0x%llx map_bytes=0x%llx\n",input->object,(unsigned long long)d->export_size,(unsigned long long)d->export_map_bytes);}
                    arg->status=q.status;
                }
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Stage 145 (zero-copy presentation): an IOSurface's own video memory as Vulkan memory of the proprietary ICD.
 * The plugin asks the facade for a surface token (nvg_surface_vram_fd_v1): a control descriptor of its own that names
 * the surface, plane and bytes and holds no RM object. It hands the token to vkAllocateMemory as an OPAQUE_FD import;
 * the ICD's IMPORT_OBJECT_FROM_FD on it lands here. Instead of RM's import, NVRM's SURF_VRAM escape grants the
 * importing root the surface's video memory, and RM_DUP_OBJECT names it in that root under its device with the ICD's
 * handle, as NVK's nvkmd_nvrm_import_dma_buf does. The kernel checks that this task holds the surface. One import per
 * token. The dup is registered as a physical heap of the granted size, so VA and NVOS46 checks bound it. */
static int import_surface(struct object *s,struct object *e,struct nvg_rm_control *arg,const struct nvg_import_fd *input){
    struct discovery_root *r=find_discovery_root(s,arg->client);
    if(!surface_share||!va_dup)return 95;
    if(s->root_uncertain)return 16;
    if(e->surf_token!=1)return 16;
    if(!r||arg->object!=r->handle||!root_access(r)||!s->card_known||!r->device_native||!r->numa_known||
       input->device!=r->device_guest||input->parent!=r->device_guest||!input->object||
       root_guest_used(r,input->object)||root_native_used(r,input->object))return 22;
    unsigned k=0;
    if(!r->heaps&&!(r->heaps=calloc(DISCOVERY_HEAP_EXTRA_MAX,sizeof *r->heaps)))return 12;
    for(;k<r->heaps_hw;k++)if(!r->heaps[k].handle)break;
    if(k>=DISCOVERY_HEAP_EXTRA_MAX)return 28;
    e->surf_token=2;   /* spent, whatever follows */
    struct nvg_surf_share g={.version=NVG_SURF_SHARE_VERSION,.surface=e->surf_id,.plane=e->surf_plane,.client=r->handle,
        .size=e->surf_size,.status=UINT32_MAX};
    int rc=surface_share(context,s->cookie,NVG_ESC_SURF_VRAM,&g);
    if(!rc&&(g.version!=NVG_SURF_SHARE_VERSION||g.surface!=e->surf_id||g.client!=r->handle||g.status==UINT32_MAX))rc=5;
    fprintf(stderr,"NVG_SURFACE_GRANT rc=%d status=0x%x surface=%u plane=0x%x size=0x%llx granted=0x%llx block=0x%x\n",
        rc,g.status,e->surf_id,e->surf_plane,(unsigned long long)e->surf_size,(unsigned long long)g.size,g.block);
    if(rc)return rc;
    /* refused by the kernel, or not usable here: the ICD sees a failed import and the plugin keeps its copy path */
    /* a ranged plane grant (plane bit 0x20000000) carries offset << 32 | bytes in its size word */
    const uint64_t need=(e->surf_plane&0x20000000u)?(e->surf_size&0xffffffffu):e->surf_size;
    if(g.status||!g.source_client||!g.source_memory||!g.size||(g.size&65535u)||g.size<need||
       g.source_client==r->handle)return 22;
    struct nvg_dup55 q={.client=r->handle,.parent=r->device_native,.object=input->object,.source_client=g.source_client,
        .source_object=g.source_memory,.status=UINT32_MAX};
    rc=va_dup(context,s->cookie,&q);
    if(!rc&&(q.client!=r->handle||q.parent!=r->device_native||q.object!=input->object||q.source_client!=g.source_client||
       q.source_object!=g.source_memory||q.flags||q.status==UINT32_MAX))rc=5;
    fprintf(stderr,"NVG_SURFACE_DUP rc=%d status=0x%x\n",rc,q.status);
    if(rc){NVG_UNCERTAIN(s);return rc;}
    if(!q.status){
        r->heaps[k]=(struct discovery_heap_extra){.handle=input->object,.owner=r->handle,.imported=need,.size=g.size};
        if(k>=r->heaps_hw)r->heaps_hw=k+1;
    }
    arg->status=q.status;return 0;
}
int nvg_vfd_enable_surface_share(nvg_surf_share_fn fn){
    pthread_mutex_lock(&lock);
    int rc=(!ready||!root_discovery||!register_query||!va_dup||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&surface_share)rc=16;
    if(!rc)surface_share=fn;
    pthread_mutex_unlock(&lock);return rc;
}
/* Mark a freshly opened control descriptor as a surface token. It must hold nothing yet. */
int nvg_vfd_surface_token(nvg_vfd fd,uint32_t surface,uint32_t plane,uint64_t size){
    if(!surface||!size)return 22;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        rc=0;
        if(!surface_share)rc=95;
        else if(o->device)rc=25;
        else if(o->surf_token||o->export_state||o->root||o->attach_pinned||o->map_sink||o->refs!=1)rc=16;
        else for(unsigned k=0;k<o->roots_hw;k++)if(o->roots[k].handle)rc=16;
        if(!rc){o->surf_token=1;o->surf_id=surface;o->surf_plane=plane;o->surf_size=size;}
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* SURF_DIRTY on the connection of a root that can reach the GPU (the first attached one; the kernel checks the task
 * holds the surface). */
int nvg_vfd_surface_dirty(uint32_t surface,uint32_t plane,uint32_t block,uint32_t *status){
    if(!status)return 14;
    pthread_mutex_lock(&lock);
    int rc=95;
    if(ready&&surface_share){
        rc=19;
        for(unsigned j=0;rc==19&&j<objects_hw;j++){
            struct object *o=&objects[j];
            if(!o->refs||o->device||o->root_uncertain||!o->card_known)continue;
            for(unsigned k=0;k<o->roots_hw;k++){
                struct discovery_root *r=&o->roots[k];
                if(!r->handle||!root_access(r)||!r->device_native)continue;
                struct nvg_surf_share g={.version=NVG_SURF_SHARE_VERSION,.surface=surface,.plane=plane,.client=r->handle,
                    .block=block,.status=UINT32_MAX};
                rc=surface_share(context,o->cookie,NVG_ESC_SURF_DIRTY,&g);
                if(!rc&&(g.version!=NVG_SURF_SHARE_VERSION||g.status==UINT32_MAX))rc=5;
                if(!rc)*status=g.status;
                break;
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* SURF_VRAM again, without a token or a dup, on the root SURF_DIRTY uses (the one the import granted to: one root per
 * process). The kernel answers it as the grant it already holds (NVGA: no second share for the same client) after it
 * brought the plane's video memory up to date with what the CPU wrote since (NVGA-A4-superficies.md §9.3): a reader
 * calls it when IOSurfaceGetSeed moved. The answer's block names the video memory: another one means it moved. */
int nvg_vfd_surface_refresh(uint32_t surface,uint32_t plane,uint64_t size,uint32_t *status,uint32_t *block){
    if(!status||!block)return 14;
    if(!surface||!size)return 22;
    pthread_mutex_lock(&lock);
    int rc=95;
    if(ready&&surface_share){
        rc=19;
        for(unsigned j=0;rc==19&&j<objects_hw;j++){
            struct object *o=&objects[j];
            if(!o->refs||o->device||o->root_uncertain||!o->card_known)continue;
            for(unsigned k=0;k<o->roots_hw;k++){
                struct discovery_root *r=&o->roots[k];
                if(!r->handle||!root_access(r)||!r->device_native)continue;
                struct nvg_surf_share g={.version=NVG_SURF_SHARE_VERSION,.surface=surface,.plane=plane,.client=r->handle,
                    .size=size,.status=UINT32_MAX};
                rc=surface_share(context,o->cookie,NVG_ESC_SURF_VRAM,&g);
                if(!rc&&(g.version!=NVG_SURF_SHARE_VERSION||g.surface!=surface||g.client!=r->handle||g.status==UINT32_MAX))rc=5;
                if(!rc){*status=g.status;*block=g.status?0:g.block;}
                break;
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* NV0000_CTRL_CMD_OS_UNIX_IMPORT_OBJECT_FROM_FD (620.70.06 os.c cliresCtrlCmdOsUnixImportObjectFromFd_IMPL):
 * RM takes the object an earlier export left on the open file `fd` names and dups it into the calling client under
 * hParent with the new name hObject. Stage 145 (zero-copy): vkAllocateMemory with VkImportMemoryFdInfoKHR(OPAQUE_FD).
 * Only an export this process made (export_state 1, a physical heap of known size, same GPU) is imported, into the
 * calling root under its device, with a name the root does not use yet; the import is registered as a physical heap
 * of the exported size so that the VA and NVOS46 checks bound it like any other. The source file's native client
 * index is sent, never the Linux guest descriptor. */
int nvg_vfd_import_fd(nvg_vfd self,nvg_vfd from,struct nvg_rm_control *arg,const struct nvg_import_fd *input){
    if(!arg||!input)return 14;
    if(arg->cmd!=NVG_IMPORT_OBJECT_FD||arg->flags||arg->size!=sizeof(*input)||input->type!=1)return 95;
    pthread_mutex_lock(&lock);
    int i=find(self),j=find(from),rc=9;
    if(ready&&i>=0&&j>=0){
        struct object *s=&objects[handles[i].object],*e=&objects[handles[j].object];
        struct discovery_root *r=find_discovery_root(s,arg->client);
        unsigned k=0;
        if(s->device||e->device)rc=25;
        else if(s==e)rc=22;
        else if(e->surf_token)rc=import_surface(s,e,arg,input);
        else if(!root_discovery||!index_query)rc=95;
        else if(s->root_uncertain)rc=16;
        else if(e->export_state!=1||!e->export_size||!r||arg->object!=r->handle||!root_access(r)||!s->card_known||
                s->gpu_id!=e->export_gpu||!r->device_native||input->device!=r->device_guest||
                input->parent!=r->device_guest||!input->object||root_guest_used(r,input->object)||root_native_used(r,input->object)){
            rc=22;
            fprintf(stderr,"NVG_IMPORT_FD_REFUSED export_state=%d export_size=0x%llx root=%d same_gpu=%d device=0x%x parent=0x%x object=0x%x kind=%s\n",
                e->export_state,(unsigned long long)e->export_size,r!=NULL,s->gpu_id==e->export_gpu,input->device,input->parent,
                input->object,r?handle_kind(r,input->object):"no_root");
        }
        else{
            rc=0;
            if(!r->heaps&&!(r->heaps=calloc(DISCOVERY_HEAP_EXTRA_MAX,sizeof *r->heaps)))rc=12;
            else for(k=0;k<r->heaps_hw;k++)if(!r->heaps[k].handle)break;
            if(!rc&&k>=DISCOVERY_HEAP_EXTRA_MAX)rc=28;
            if(!rc){
                uint32_t idx=0;
                rc=index_query(context,e->cookie,&idx);
                if(!rc&&idx>INT32_MAX)rc=5;
                if(!rc){
                    struct nvg_import_fd data={.fd=(int32_t)idx,.type=1,.device=r->device_native,.parent=r->device_native,
                        .object=input->object};
                    const struct nvg_import_fd before=data;
                    struct nvg_rm_control q={.client=r->handle,.object=r->handle,.cmd=NVG_IMPORT_OBJECT_FD,
                        .params=(uintptr_t)&data,.size=sizeof(data),.status=UINT32_MAX};
                    rc=root_discovery(context,s->cookie,&q);
                    if(!rc&&(q.client!=r->handle||q.object!=r->handle||q.cmd!=NVG_IMPORT_OBJECT_FD||q.flags||
                       q.params!=(uintptr_t)&data||q.size!=sizeof(data)||q.status==UINT32_MAX||
                       memcmp(&data,&before,sizeof(data))))rc=5;
                    /* a transport failure may have committed the dup: the root's names are no longer known */
                    if(rc)NVG_UNCERTAIN(s);
                    else{
                        if(!q.status){
                            r->heaps[k]=(struct discovery_heap_extra){.handle=input->object,.owner=r->handle,.size=e->export_size};
                            /* B5: the import of a plainly mappable heap of this process maps as the heap did (the same
                             * pages: a device made again after a GPU fault reads the old device's host-visible memory) */
                            if(e->export_map_bytes)
                                r->heaps[k].mapping=(struct discovery_subres){.guest=input->object,.native=input->object,
                                    .cls=NVG_HEAP_MAP_KIND,.map={.bytes=e->export_map_bytes}};
                            if(k>=r->heaps_hw)r->heaps_hw=k+1;
                        }
                        arg->status=q.status;
                    }
                    fprintf(stderr,"NVG_IMPORT_FD_NATIVE rc=%d status=0x%x size=0x%llx\n",rc,q.status,(unsigned long long)e->export_size);
                }
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* NV0000_CTRL_CMD_OS_UNIX_GET_EXPORT_OBJECT_INFO: forwarded to RM for an export this process made, with the source
 * file's native client index in place of the guest descriptor (as the import sends it); RM's answer goes back with
 * the guest's own descriptor number restored. */
int nvg_vfd_export_info(nvg_vfd self,nvg_vfd from,struct nvg_rm_control *arg){
    if(!arg)return 14;
    if(arg->cmd!=NVG_EXPORT_OBJECT_INFO||arg->flags||arg->size<4||arg->size>NVG_EXPORT_OBJECT_INFO_MAX||!arg->params)return 95;
    unsigned char local[NVG_EXPORT_OBJECT_INFO_MAX];int32_t guest_fd=0;
    int rc=caps_copyin(local,arg->params,arg->size);
    if(rc)return rc;
    memcpy(&guest_fd,local,4);
    pthread_mutex_lock(&lock);
    int i=find(self),j=find(from);rc=9;uint32_t status=UINT32_MAX;
    if(ready&&i>=0&&j>=0){
        struct object *s=&objects[handles[i].object],*e=&objects[handles[j].object];
        struct discovery_root *r=find_discovery_root(s,arg->client);
        if(s->device||e->device)rc=25;
        else if(!root_discovery||!index_query)rc=95;
        else if(s->root_uncertain)rc=16;
        else if(e->export_state!=1||!r||arg->object!=r->handle||!root_access(r))rc=22;
        else{
            uint32_t idx=0;
            rc=index_query(context,e->cookie,&idx);
            if(!rc&&idx>INT32_MAX)rc=5;
            if(!rc){
                const int32_t nfd=(int32_t)idx;memcpy(local,&nfd,4);
                struct nvg_rm_control q={.client=r->handle,.object=r->handle,.cmd=NVG_EXPORT_OBJECT_INFO,.params=(uintptr_t)local,.size=arg->size,.status=UINT32_MAX};
                rc=root_discovery(context,s->cookie,&q);
                if(!rc&&(q.client!=r->handle||q.object!=r->handle||q.cmd!=NVG_EXPORT_OBJECT_INFO||q.flags||q.params!=(uintptr_t)local||q.size!=arg->size||q.status==UINT32_MAX))rc=5;
                status=q.status;
            }
        }
        fprintf(stderr,"NVG_EXPORT_INFO_NATIVE rc=%d status=0x%x export_state=%d\n",rc,status,e->export_state);
    }
    pthread_mutex_unlock(&lock);
    if(!rc){memcpy(local,&guest_fd,4);rc=caps_copyout(arg->params,local,arg->size);}
    if(!rc)arg->status=status;
    return rc;
}
/* NV0000_CTRL_CMD_OS_UNIX_IMPORT_OBJECTS_FROM_FD: as nvg_vfd_import_fd, for the multi-object form libcuda uses.
 * Only an export this process made on this GPU, into the calling root under one of its own objects (RM's name for
 * it is sent), with names the root does not use; each imported object is registered as a heap of the exported size.
 * RM's answer (the object types) goes back with the guest's descriptor and parent restored. */
static uint32_t handle_native(struct discovery_root *r,uint32_t h);
int nvg_vfd_import_objects(nvg_vfd self,nvg_vfd from,struct nvg_rm_control *arg){
    if(!arg)return 14;
    if(arg->cmd!=NVG_IMPORT_OBJECTS_FD||arg->flags||arg->size!=sizeof(struct nvg_import_objects_fd)||!arg->params)return 95;
    struct nvg_import_objects_fd in;
    int rc=caps_copyin(&in,arg->params,sizeof(in));
    if(rc)return rc;
    pthread_mutex_lock(&lock);
    int i=find(self),j=find(from);rc=9;uint32_t status=UINT32_MAX;struct nvg_import_objects_fd data=in;
    if(ready&&i>=0&&j>=0){
        struct object *s=&objects[handles[i].object],*e=&objects[handles[j].object];
        struct discovery_root *r=find_discovery_root(s,arg->client);
        uint32_t parent=0;unsigned free_slots=0;
        if(s->device||e->device)rc=25;
        else if(s==e)rc=22;
        else if(!root_discovery||!index_query)rc=95;
        else if(s->root_uncertain)rc=16;
        else if(e->export_state!=1||!e->export_size||!r||arg->object!=r->handle||!root_access(r)||!s->card_known||s->gpu_id!=e->export_gpu||
                !in.count||in.count>128||!(parent=handle_native(r,in.parent)))rc=22;
        else{
            rc=0;
            for(unsigned k=0;k<in.count&&!rc;k++){
                if(!in.objects[k]||root_guest_used(r,in.objects[k])||root_native_used(r,in.objects[k]))rc=22;
                for(unsigned m=0;m<k&&!rc;m++)if(in.objects[m]==in.objects[k])rc=22;
            }
            if(!rc&&!r->heaps&&!(r->heaps=calloc(DISCOVERY_HEAP_EXTRA_MAX,sizeof *r->heaps)))rc=12;
            if(!rc){for(unsigned k=0;k<DISCOVERY_HEAP_EXTRA_MAX;k++)if(k>=r->heaps_hw||!r->heaps[k].handle)free_slots++;if(free_slots<in.count)rc=28;}
            uint32_t idx=0;
            if(!rc)rc=index_query(context,e->cookie,&idx);
            if(!rc&&idx>INT32_MAX)rc=5;
            if(!rc){
                data.fd=(int32_t)idx;data.parent=parent;
                struct nvg_rm_control q={.client=r->handle,.object=r->handle,.cmd=NVG_IMPORT_OBJECTS_FD,.params=(uintptr_t)&data,.size=sizeof(data),.status=UINT32_MAX};
                rc=root_discovery(context,s->cookie,&q);
                if(!rc&&(q.client!=r->handle||q.object!=r->handle||q.cmd!=NVG_IMPORT_OBJECTS_FD||q.flags||q.params!=(uintptr_t)&data||q.size!=sizeof(data)||
                   q.status==UINT32_MAX||data.count!=in.count||memcmp(data.objects,in.objects,sizeof(in.objects))))rc=5;
                /* a transport failure may have committed the dups: the root's names are no longer known */
                if(rc)NVG_UNCERTAIN(s);
                else{
                    status=q.status;
                    if(!status)for(unsigned n=0,k=0;n<in.count&&k<DISCOVERY_HEAP_EXTRA_MAX;k++){
                        if(k<r->heaps_hw&&r->heaps[k].handle)continue;
                        r->heaps[k]=(struct discovery_heap_extra){.handle=in.objects[n],.owner=r->handle,.size=e->export_size};
                        if(e->export_map_bytes)
                            r->heaps[k].mapping=(struct discovery_subres){.guest=in.objects[n],.native=in.objects[n],.cls=NVG_HEAP_MAP_KIND,.map={.bytes=e->export_map_bytes}};
                        if(k>=r->heaps_hw)r->heaps_hw=k+1;
                        n++;
                    }
                }
            }
        }
        fprintf(stderr,"NVG_IMPORT_OBJECTS_NATIVE rc=%d status=0x%x count=%u parent=0x%x native_parent=0x%x export_state=%d size=0x%llx type0=%u\n",
            rc,status,in.count,in.parent,parent,e->export_state,(unsigned long long)e->export_size,data.types[0]);
    }
    pthread_mutex_unlock(&lock);
    if(!rc){data.fd=in.fd;data.parent=in.parent;rc=caps_copyout(arg->params,&data,sizeof(data));}
    if(!rc)arg->status=status;
    return rc;
}
static struct discovery_heap_extra *find_extra_heap(struct discovery_root *r,uint32_t h){
    if(r&&h)for(unsigned k=0;k<r->heaps_hw;k++)if(r->heaps[k].handle==h)return &r->heaps[k];
    return NULL;
}
/* No Man's Sky (final15/final20): under VIDMEM pressure the driver's pager unmaps and frees VAs this registry did not find
 * (errno 22) at offsets other than where they were made. Where is that handle known, in which fd, root and record? */
static void where_heap_known(const char *why,uint32_t root,uint32_t h,uint64_t at){
    static int said;
    if(__atomic_fetch_add(&said,1,__ATOMIC_RELAXED)>=48)return;
    unsigned hits=0;
    for(unsigned a=0;a<objects_hw;a++)if(objects[a].refs)for(unsigned b=0;b<objects[a].roots_hw;b++){
        struct discovery_root *r=&objects[a].roots[b];
        if(!r->handle)continue;
        const struct discovery_heap_extra *x=find_extra_heap(r,h);
        if(!x){if(r->handle==root)fprintf(stderr,"NVG_HEAP_WHERE %s h=0x%x at=0x%llx: root 0x%x (fd object %u) does not hold it (%s)\n",why,h,(unsigned long long)at,r->handle,a,handle_kind(r,h));continue;}
        hits++;
        fprintf(stderr,"NVG_HEAP_WHERE %s h=0x%x at=0x%llx: object %u root 0x%x%s virt=%d sparse=%d va=0x%x offset=0x%llx size=0x%llx bound=0x%x@0x%llx+0x%llx\n",
            why,h,(unsigned long long)at,a,r->handle,r->handle==root?" (asked)":"",x->virt,x->sparse,x->va,(unsigned long long)x->offset,(unsigned long long)x->size,
            x->bound_memory,(unsigned long long)x->bound_offset,(unsigned long long)x->bound_size);
        for(unsigned k=0;k<SPARSE_N(r);k++)if(r->sparse_binds[k].sparse==h)
            fprintf(stderr,"NVG_HEAP_WHERE   bind 0x%x@0x%llx+0x%llx\n",r->sparse_binds[k].memory,(unsigned long long)r->sparse_binds[k].offset,(unsigned long long)r->sparse_binds[k].size);
    }
    if(!hits)fprintf(stderr,"NVG_HEAP_WHERE %s h=0x%x at=0x%llx: in no root of any fd\n",why,h,(unsigned long long)at);
}
static int unbind_extra_heap(struct object *o,struct discovery_root *r,struct discovery_heap_extra *virt,uint64_t size,uint32_t *status){
    if(!dma_unmap||!virt||!virt->virt||!virt->bound_memory)return 22;
    if(worker_channel_dependency(r,virt->handle))return 16;
    struct nvg_dma_unmap q={.root=r->handle,.device=r->device_native,.dma=virt->handle,
        .memory=virt->bound_memory,.dma_offset=virt->bound_offset,.size=size,.status=UINT32_MAX};
    int rc=dma_unmap(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.device!=r->device_native||q.dma!=virt->handle||q.memory!=virt->bound_memory||
        q.dma_offset!=virt->bound_offset||q.size!=size||q.flags||q.status==UINT32_MAX))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    *status=q.status;
    fprintf(stderr,"NVG_WORKER_DMA_UNBIND_NATIVE dma=0x%x memory=0x%x at=0x%llx result=0x%x\n",virt->handle,q.memory,(unsigned long long)q.dma_offset,q.status);
    if(!q.status){virt->bound_memory=0;virt->bound_offset=virt->bound_size=virt->bound_phys=0;}
    return 0;
}
static int sparse_unbind(struct object *o,struct discovery_root *r,struct discovery_heap_extra *sp,struct discovery_sparse_bind *b,uint32_t *status){
    struct nvg_dma_unmap q={.root=r->handle,.device=r->device_native,.dma=sp->handle,.memory=b->memory,
        .dma_offset=b->offset,.size=b->size,.status=UINT32_MAX};
    int rc=dma_unmap(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.device!=r->device_native||q.dma!=sp->handle||q.memory!=b->memory||
        q.dma_offset!=b->offset||q.size!=b->size||q.flags||q.status==UINT32_MAX))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    *status=q.status;if(!q.status)*b=(struct discovery_sparse_bind){0};
    return 0;
}
static int free_discovery_heap(struct object *o,struct discovery_root *r,struct nvg_rm_free *arg){
    uint32_t *slot=arg->object&&arg->object==r->heap_virtual?&r->heap_virtual:&r->heap_memory;
    struct discovery_heap_extra *extra=NULL;
    if(arg->object)for(unsigned k=0;k<r->heaps_hw;k++)if(r->heaps[k].handle==arg->object){extra=&r->heaps[k];slot=&extra->handle;break;}
    if(!*slot||arg->object!=*slot||arg->parent!=r->device_guest){where_heap_known("free",r->handle,arg->object,0);return 22;}
    const uint32_t cascade=extra&&!extra->virt?arg->object:0;   /* physical memory: a TSG channel's error memory takes the channel with it */
    if(worker_channel_dependency_but(r,arg->object,cascade)){fprintf(stderr,"NVG_HEAP_FREE_PINNED object=0x%x reason=channel\n",arg->object);return 16;}
    for(unsigned k=0;k<LT_N(r,notifiers);k++)if(r->notifiers[k].native&&r->notifiers[k].memory==arg->object&&worker_channel_dependency(r,r->notifiers[k].guest)){
        fprintf(stderr,"NVG_HEAP_FREE_PINNED object=0x%x reason=live_notifier dependency=0x%x\n",arg->object,r->notifiers[k].guest);return 16;
    }
    for(unsigned k=0;k<LT_N(r,mappers);k++)if(r->mappers[k].native&&r->mappers[k].notification==arg->object){
        fprintf(stderr,"NVG_HEAP_FREE_PINNED object=0x%x reason=memory_mapper dependency=0x%x\n",arg->object,r->mappers[k].guest);return 16;
    }
    for(unsigned k=0;k<LT_N(r,sems);k++)if(r->sems[k].native&&(r->sems[k].memory==arg->object||r->sems[k].max_memory==arg->object)){
        fprintf(stderr,"NVG_HEAP_FREE_PINNED object=0x%x reason=semaphore dependency=0x%x\n",arg->object,r->sems[k].guest);return 16;
    }
    if(extra){
        if(extra->virt&&extra->bound_memory){uint32_t status=0;int rc=unbind_extra_heap(o,r,extra,0,&status);if(rc)return rc;if(status){arg->status=status;return 0;}}
        if(extra->imported)for(unsigned k=0;k<SPARSE_N(r);k++)if(r->sparse_binds[k].sparse&&r->sparse_binds[k].memory==extra->handle){
            struct discovery_heap_extra *sp=find_extra_heap(r,r->sparse_binds[k].sparse);
            if(!sp||!sp->gl_sparse)continue;
            uint32_t status=0;int rc=sparse_unbind(o,r,sp,&r->sparse_binds[k],&status);if(rc)return rc;if(status){arg->status=status;return 0;}
        }
        if(!extra->virt)for(unsigned k=0;k<SPARSE_N(r);k++)if(r->sparse_binds[k].sparse&&r->sparse_binds[k].memory==extra->handle){
            fprintf(stderr,"NVG_HEAP_FREE_PINNED object=0x%x reason=sparse dependency=0x%x\n",arg->object,r->sparse_binds[k].sparse);return 16;
        }
        if(extra->virt)for(unsigned k=0;k<SPARSE_N(r);k++)if(r->sparse_binds[k].sparse==extra->handle){   /* sparse binds and R10 further binds */
            uint32_t status=0;int rc=sparse_unbind(o,r,extra,&r->sparse_binds[k],&status);if(rc)return rc;if(status){arg->status=status;return 0;}
        }
        /* GL's import mapping goes with its memory, as in RM: unmapped here if GL frees the memory first */
        if(extra->imported)for(unsigned k=0;k<r->heaps_hw;k++)if(r->heaps[k].gl_va&&r->heaps[k].bound_memory==extra->handle){
            uint32_t status=0;int rc=unbind_extra_heap(o,r,&r->heaps[k],0,&status);if(rc)return rc;if(status){arg->status=status;return 0;}
        }
        if(!extra->virt)for(unsigned k=0;k<r->heaps_hw;k++)if(r->heaps[k].bound_memory==extra->handle){
            fprintf(stderr,"NVG_HEAP_FREE_PINNED object=0x%x reason=dma dependency=0x%x\n",arg->object,r->heaps[k].handle);return 16;
        }
    }
    /* Every other pin is checked: now the dependant channels go first, as in RM. */
    if(cascade){
        uint32_t status=0;int rc=worker_free_dependants(o,r,cascade,"error_memory",&status);if(rc)return rc;if(status){arg->status=status;return 0;}
        if(worker_channel_dependency(r,arg->object)){NVG_UNCERTAIN(o);return 5;}   /* cannot happen: the cascade took every such channel */
    }
    /* ICD frees backing allocations after destroying channels and only
     * then sends NVOS00 for the legacy Context DMA that used it (observed in
     * Stage 143). Release orphaned notifiers after proving all other
     * dependencies are gone, before retiring their backing CPU/RM mapping,
     * and remember each guest handle so that the later NVOS00 is answered
     * with the RM status of the free already performed. */
    for(unsigned k=0;k<LT_N(r,notifiers);k++)if(r->notifiers[k].native&&r->notifiers[k].memory==arg->object){
        uint32_t guest=r->notifiers[k].guest,status=0;int rc=worker_free_notifier(o,r,&r->notifiers[k],&status);
        if(rc)return rc;
        if(status){arg->status=status;return 0;}
        unsigned x=0;while(x<LT_N(r,released_notifiers)&&r->released_notifiers[x]!=guest)x++;
        if(x==LT_N(r,released_notifiers))x=lt_slot((void **)&r->released_notifiers,&r->released_notifiers_hw,sizeof *r->released_notifiers,DISCOVERY_NOTIFIER_MAX,0);
        if(x<DISCOVERY_NOTIFIER_MAX)r->released_notifiers[x]=guest;
        fprintf(stderr,"NVG_HEAP_ORPHAN_NOTIFIER_RELEASED memory=0x%x notifier=0x%x\n",arg->object,guest);
    }
    if(extra&&extra->gl_mapped){uint32_t status=0;int rc=gl_legacy_unmap(o,r,extra,&status);if(rc)return rc;if(status){arg->status=status;return 0;}}
    if(extra&&extra->mapping.map_target){
        if(getenv("NVG_VM_TRACE"))fprintf(stderr,"NVG_VM_TRACE heap free 0x%x with mapping address=0x%llx claimed=%u\n",arg->object,(unsigned long long)extra->mapping.map.address,extra->mapping.claimed);
        uint32_t status=0;int rc=release_subres_mapping(o,r,&extra->mapping,0,&status);if(rc)return rc;if(status){arg->status=status;return 0;}}
    struct nvg_rm_free q={.root=r->handle,.parent=r->device_native,.object=*slot,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.object!=*slot||q.status==UINT32_MAX))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status){
        /* a later heap may get the same handle: no UVM record keeps naming this one */
        if(extra)for(unsigned k=0;k<uvm_maps_hw;k++)if(uvm_maps[k].serial&&uvm_maps[k].client==r->handle&&uvm_maps[k].memory==extra->handle)uvm_maps[k].serial=0;
        if(extra)*extra=(struct discovery_heap_extra){0};else *slot=0;
    }
    fprintf(stderr,"NVG_HEAP_FREE_NATIVE object=0x%x result=0x%x\n",q.object,q.status);
    arg->status=q.status;return 0;
}
static int alloc_extra_heap(struct object *o,struct discovery_root *r,struct nvg_heap32 *arg,int kind){
    const struct nvg_heap_alloc *in=&arg->data.alloc;
    int virt=kind>=2,sparse=kind>=3;
    /* Typed image reservations may carry the surface extent: DEPTH (RM
     * sizes ZCULL from it) and, for sparse residency images, TEXTURE (the
     * ICD passes it for every sparse color image; refusing it failed every
     * such vkCreateImage with VK_ERROR_OUT_OF_DEVICE_MEMORY, sparse probe
     * 2026-12-04). Both or neither, bounded by the Vulkan 2D image limit. */
    /* and NVIDIA's GL names the surface's extent with its image allocations and its texture's sparse VA (64x64) */
    int dims=((kind==4&&(in->type==1||in->type==2))||(kind==1&&gl_phys_profile(in))||(kind==3&&gl_sparse_va_profile(in)))&&in->width&&in->height&&in->width<=32768&&in->height<=32768;
    /* Every refusal names its check (NVG_HEAP_EXTRA_REFUSED): sparse2-extra (2026-12-04) had a 512x512 RGBA8 sparse
     * image refused with 95 here while the sparse probe's passed, and the line did not say which check it was. */
#define NVG_EXTRA_REFUSE(rc_,why_) do{fprintf(stderr,"NVG_HEAP_EXTRA_REFUSED rc=%d kind=%d reason=%s vaspace=0x%x va_guest=0x%x va_native=%s legacy_native=%s va_base=0x%llx va_limit=0x%llx\n",\
        (rc_),kind,(why_),arg->vaspace,r->va_guest,r->va_native?"yes":"no",r->legacy_native?"yes":"no",(unsigned long long)r->va_base,(unsigned long long)r->va_limit);return (rc_);}while(0)
    const int notifier=kind==1&&cuda_notifier_profile(in);
    const int gl_typed=kind==1&&gl_phys_profile(in);
    /* G5b: a VA reservation (kind 2) of an image carries its type (DEPTH/TEXTURE) only for generic_va_profile */
    const int va_typed=kind==2&&in->type!=0&&generic_va_profile(in);
    if(kind==4?!typed_sparse_attr(in->type,in->attr):in->type!=0&&!notifier&&!gl_typed&&!va_typed)NVG_EXTRA_REFUSE(95,"type_attr");
    /* B5: a VA at the address the guest names (FIXED_ADDRESS_ALLOCATE: bufferDeviceAddressCaptureReplay) only for a
     * VA profile, aligned (64 KiB, or 4 KiB pages for a request without alignment), inside its own range and the owned VASPACE */
    const int fixed=kind==2&&(in->flags&NVG_NVOS32_FIXED_ADDRESS)&&heap_fixed_va_profile(in);
    if(fixed&&((in->offset&((in->alignment?in->alignment:4096u)-1))||!in->range_end||in->offset<in->range_begin||in->offset>in->range_end||
       in->range_end-in->offset<in->size-1))NVG_EXTRA_REFUSE(95,"fixed_range");
    if(in->numa||in->format||in->compr||in->zcull||in->address||in->ctag||(in->offset&&!fixed)||in->limit)NVG_EXTRA_REFUSE(95,"field");
    if((in->width||in->height)&&!dims)NVG_EXTRA_REFUSE(95,"extent");
    /* R4: a virtual allocation in the primary VA or in a second one (xva); spans are kept per VA (heap .va) */
    const uint32_t vn=virt?va_native_for(r,arg->vaspace):0;
    uint64_t vb=r->va_base,vl=r->va_limit;
    if(vn&&vn!=r->va_native){int x=xva_slot(r,arg->vaspace);if(x>=0){vb=r->xva[x].base;vl=r->xva[x].limit;}}
    if(sparse&&!in->range_end&&!gl_sparse_va_profile(in))NVG_EXTRA_REFUSE(22,"no_range_end");   /* GL asks for no range */
    if(sparse&&(root_guest_used(r,in->memory)||root_native_used(r,in->memory)))NVG_EXTRA_REFUSE(22,"name_in_use");
    if(virt){
        if(!sparse&&in->owner!=r->handle)NVG_EXTRA_REFUSE(95,"owner");
        if(!r->va_native)NVG_EXTRA_REFUSE(95,"no_vaspace");
        if(!r->legacy_native)NVG_EXTRA_REFUSE(95,"no_legacy_virtual");
        if(!vn)NVG_EXTRA_REFUSE(95,"other_vaspace");
        if((in->range_begin||in->range_end)&&(in->range_begin<vb||in->range_end>vl||in->range_end<in->range_begin||in->range_end-in->range_begin<in->size-1))NVG_EXTRA_REFUSE(95,"range");
    }else if(arg->vaspace||in->range_begin||(in->range_end&&!icd_heap_profile(in)&&!gl_phys_profile(in)&&!generic_phys_heap_profile(in))||root_guest_used(r,in->memory)||root_native_used(r,in->memory))return 22;
    if(!virt&&(cuda_vidmem_profile(in)||cuda_client_sysmem_profile(in))&&in->owner!=r->handle)NVG_EXTRA_REFUSE(95,"profile_owner");   /* those profiles only for the client's own memory */
    if(notifier&&(!r->device_native||in->owner!=r->device_guest))NVG_EXTRA_REFUSE(95,"notifier_device");   /* and the notifier only for its own Device */
#undef NVG_EXTRA_REFUSE
    if(!r->heaps&&!(r->heaps=calloc(DISCOVERY_HEAP_EXTRA_MAX,sizeof *r->heaps)))return 12;
    unsigned k=0;for(;k<r->heaps_hw;k++)if(!r->heaps[k].handle)break;
    if(k==DISCOVERY_HEAP_EXTRA_MAX)return 28;
    struct nvg_heap32 q={.root=r->handle,.parent=r->device_native,.function=2,.vaspace=virt?vn:0,.status=UINT32_MAX};
    q.data.alloc.owner=notifier?r->device_native:in->owner;q.data.alloc.memory=in->memory;q.data.alloc.type=in->type;q.data.alloc.flags=in->flags;q.data.alloc.attr=in->attr;
    q.data.alloc.attr2=in->attr2;q.data.alloc.size=in->size;q.data.alloc.alignment=in->alignment;
    q.data.alloc.range_begin=in->range_begin;q.data.alloc.range_end=in->range_end;
    if(fixed)q.data.alloc.offset=in->offset;
    if(dims){q.data.alloc.width=in->width;q.data.alloc.height=in->height;}
    int rc=heap_query(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.function!=2||q.vaspace!=(virt?vn:0)||q.ivc||
        q.status==UINT32_MAX||(!q.status&&(!q.data.alloc.memory||((!virt||sparse)&&q.data.alloc.memory!=in->memory)))||
        (q.status&&q.data.alloc.memory!=in->memory&&!(fixed&&!in->memory))))rc=5;   /* B5: a refused fixed VA may echo a name RM never made */
    if(!rc&&!q.status){
        uint32_t obj=q.data.alloc.memory;
        if(root_native_used(r,obj)||root_guest_used(r,obj))rc=5;
        else{
            r->heaps[k]=(struct discovery_heap_extra){.handle=obj,.owner=in->owner,.virt=virt,.va=vn,.sparse=sparse,.gl_sparse=kind==3&&gl_sparse_va_profile(in),.gl_image=kind==1&&gl_phys_profile(in),.gl_va=kind==2&&gl_va_profile(in)?in->size:0,.size=q.data.alloc.size,.offset=q.data.alloc.offset};
            if(k>=r->heaps_hw)r->heaps_hw=k+1;
            /* Linux reference event 179 maps the third (0x1400d) arena
             * and updates the address at event 180. Native RM/IOKit decide
             * whether an owned physical allocation is actually mappable.
             * No map-not-required families or guest-supplied addresses. */
            /* libcuda's 2 MiB VIDMEM and its 41 MiB WC sysmem (k1cuctx10): mappable only by its MAP_FIXED request
             * (nvg_vfd_map_prepare checks the flags) */
            /* RM's size is the mapping's: it rounds a request up to whole pages (bounded below, as every reply) */
            if(!virt&&(cuda_vidmem_profile(in)||cuda_client_sysmem_profile(in)||notifier)&&q.data.alloc.size>=in->size&&!(q.data.alloc.size&4095u))
                r->heaps[k].mapping=(struct discovery_subres){.guest=obj,.native=obj,.cls=NVG_HEAP_MAP_KIND,.device_ok=cuda_client_sysmem_profile(in)||notifier,
                    .map={.bytes=q.data.alloc.size,.request_flags=NVG_MAP_FIXED_CUDA_FLAGS}};
            /* R8: and any other owned physical allocation that does not say MAP_NOT_REQUIRED: RM/BAR1 decide at NVOS33 */
            if(!virt&&!r->heaps[k].mapping.native&&(in->flags==0x400du||in->flags==0x1400du||in->flags==0x410du||(generic_phys_heap_profile(in)&&!(in->flags&0x8000u)))&&   /* 0x410d: Zink's host-visible VIDMEM */
               q.data.alloc.size>=in->size&&q.data.alloc.size<=NVG_WORKER_HEAP_MAX&&
               (!(q.data.alloc.size&4095u)||q.data.alloc.size==512))
                r->heaps[k].mapping=(struct discovery_subres){.guest=obj,.native=obj,.cls=NVG_HEAP_MAP_KIND,.map={.bytes=q.data.alloc.size}};
            /* RM rounds a physical allocation up to its page size: up to 64 KiB for small and big pages, up to the
             * next 2 MiB for an allocation it backs with huge pages (Stage 145: 0x202000 -> 0x400000). A reply
             * larger than either is still not understood. */
            uint64_t huge=(in->size+0x1fffffu)&~(uint64_t)0x1fffffu,most=in->size+65536>huge?in->size+65536:huge;
            /* K1 24H241 (16:03): a VA reservation is rounded the same way. RM answered 0xa00000 for the 0x870000 reservation of
             * a system-memory image (attr 0xa2020004, 2 MiB VA alignment); bounding a VA by size + 64 KiB took that for a
             * protocol error and marked the root uncertain, after which every call of WindowServer's device failed. */
            if(q.data.alloc.address||q.data.alloc.size<in->size||q.data.alloc.size>most||(fixed&&q.data.alloc.offset!=in->offset)||
                (virt&&(q.data.alloc.offset<vb||q.data.alloc.offset>vl||vl-q.data.alloc.offset<q.data.alloc.size-1))||
                (virt&&(in->range_begin||in->range_end)&&
                 (q.data.alloc.offset<in->range_begin||q.data.alloc.offset>in->range_end||
                  in->range_end-q.data.alloc.offset<q.data.alloc.size-1)))rc=5;
        }
    }
    if(rc)NVG_UNCERTAIN(o);
    else{arg->status=q.status;if(!q.status){arg->total=q.total;arg->free=q.free;memset(&arg->data,0,sizeof(arg->data));arg->data.alloc=q.data.alloc;arg->data.alloc.pad=arg->data.alloc.pad2=0;}}
    fprintf(stderr,"NVG_HEAP_EXTRA_NATIVE kind=%d rc=%d status=0x%x size=0x%llx offset=0x%llx%s memory=0x%x address=0x%llx\n",kind,rc,q.status,
        (unsigned long long)q.data.alloc.size,(unsigned long long)q.data.alloc.offset,fixed?" fixed":"",q.data.alloc.memory,(unsigned long long)q.data.alloc.address);
    return rc;
}
static int free_extra_heaps(struct object *o,struct discovery_root *r,uint32_t *status){
    *status=0;
    for(unsigned k=SPARSE_N(r);k>0;k--)if(r->sparse_binds[k-1].sparse){
        struct discovery_heap_extra *sp=find_extra_heap(r,r->sparse_binds[k-1].sparse);
        if(!sp)return 22;
        int rc=sparse_unbind(o,r,sp,&r->sparse_binds[k-1],status);if(rc||*status)return rc;
    }
    for(unsigned k=r->heaps_hw;k>0;k--)if(r->heaps[k-1].bound_memory){
        int rc=unbind_extra_heap(o,r,&r->heaps[k-1],0,status);if(rc||*status)return rc;
    }
    for(unsigned k=r->heaps_hw;k>0;k--)if(r->heaps[k-1].handle){
        struct nvg_rm_free f={.root=r->handle,.parent=r->device_guest,.object=r->heaps[k-1].handle};
        int rc=free_discovery_heap(o,r,&f);if(rc||f.status){*status=f.status;return rc;}
    }
    return 0;
}
/* Stage 145: NVOS32_FUNCTION_ALLOC_OS_DESCRIPTOR. NVIDIA's driver makes VK_EXT_external_memory_host imports (and
 * some host-visible system memory of its own) an RM memory object over pages this process already has. The facade runs
 * in this process, so the guest's address is this task's own address: native RM pins exactly those pages for the task
 * that calls it (os_lock_user_pages in the kext, IOMemoryDescriptor::prepare on current_task) and unpins them when the
 * object is freed. Only a page-aligned VIRTUAL_ADDRESS descriptor of PCI (system) memory with a caller-chosen handle,
 * that this task really has mapped with the access asked for, and that is none of the GPU/RM mappings the facade made
 * itself (RM would be pinning its own aperture). No page arrays, IO memory, dma-bufs or kernel addresses. */
#define NVG_OSDESC_MAX (UINT64_C(1)<<30)
#ifdef __APPLE__
static int osdesc_range_ok(uint64_t va,uint64_t bytes,int writable){
#define NVG_OSDESC_WHY(w) do{fprintf(stderr,"NVG_OSDESC_RANGE %s at=0x%llx region=0x%llx size=0x%llx prot=0x%x max=0x%x tag=%u write_asked=%d\n",\
        (w),(unsigned long long)at,(unsigned long long)a,(unsigned long long)sz,info.protection,info.max_protection,info.user_tag,writable);}while(0)
    mach_vm_address_t at=va;const mach_vm_address_t end=va+bytes;
    while(at<end){
        mach_vm_address_t a=at;mach_vm_size_t sz=0;natural_t depth=64;
        vm_region_submap_info_data_64_t info;mach_msg_type_number_t n=VM_REGION_SUBMAP_INFO_COUNT_64;
        memset(&info,0,sizeof info);
        if(mach_vm_region_recurse(mach_task_self(),&a,&sz,&depth,(vm_region_recurse_info_t)&info,&n)!=KERN_SUCCESS){NVG_OSDESC_WHY("no region");return 0;}
        if(a>at){NVG_OSDESC_WHY("hole");return 0;}
        if(!(info.protection&VM_PROT_READ)||(writable&&!(info.protection&VM_PROT_WRITE))){NVG_OSDESC_WHY("protection");return 0;}
        if(a+sz<=at){NVG_OSDESC_WHY("short");return 0;}
        at=a+sz;
    }
    return 1;
#undef NVG_OSDESC_WHY
}
static uint64_t osdesc_page_size(void){return vm_page_size;}
#else
/* the same check from /proc/self/maps: every byte mapped, readable, and writable when asked */
static int osdesc_range_ok(uint64_t va,uint64_t bytes,int writable){
    FILE *f=fopen("/proc/self/maps","r");if(!f)return 0;
    uint64_t at=va;const uint64_t end=va+bytes;char line[512];
    while(at<end&&fgets(line,sizeof line,f)){
        unsigned long long lo,hi;char perm[8];
        if(sscanf(line,"%llx-%llx %7s",&lo,&hi,perm)!=3)continue;
        if(hi<=at)continue;
        if(lo>at)break;                                     /* a hole */
        if(perm[0]!='r'||(writable&&perm[1]!='w'))break;
        at=hi;
    }
    fclose(f);
    return at>=end;
}
static uint64_t osdesc_page_size(void){long p=sysconf(_SC_PAGESIZE);return p>0?(uint64_t)p:4096u;}
#endif
static int osdesc_overlaps_facade(uint64_t va,uint64_t bytes){
    for(unsigned a=0;a<objects_hw;a++)for(unsigned b=0;b<objects[a].roots_hw;b++){
        struct discovery_root *r=&objects[a].roots[b];
        if(!r->handle)continue;
        for(unsigned k=0;k<DISCOVERY_MAP_N(r);k++){
            const struct discovery_subres *m=mapping_at(r,k);
            if(m->map_target&&m->map.address&&m->map.bytes&&va<m->map.address+m->map.bytes&&m->map.address<va+bytes)return 1;
        }
    }
    return 0;
}
static int alloc_os_descriptor(struct object *o,struct discovery_root *r,struct nvg_heap32 *arg){
    const struct nvg_heap_osdesc in=arg->data.osdesc;
    const uint64_t bytes=in.limit+1,page=osdesc_page_size();
    const int writable=!((in.attr2>>22)&1u);
    static _Atomic unsigned seen;
    if(atomic_fetch_add(&seen,1)<64)
        fprintf(stderr,"NVG_OSDESC_INPUT memory=0x%x type=%u flags=0x%x attr=0x%x attr2=0x%x va=0x%llx bytes=0x%llx descriptor_type=%u vaspace=0x%x\n",
            in.memory,in.type,in.flags,in.attr,in.attr2,(unsigned long long)in.descriptor,(unsigned long long)bytes,in.descriptor_type,arg->vaspace);
    /* NVIDIA reuses its NVOS32 block: bytes past AllocOsDesc are left from earlier calls. RM reads only AllocOsDesc;
     * the request below is built from it alone, so nothing else reaches RM. */
    if(arg->vaspace||in.descriptor_type!=0||!in.descriptor||(in.descriptor&(page-1))||!bytes||bytes>NVG_OSDESC_MAX||
       in.descriptor+bytes<in.descriptor||in.type>=32||
       !(in.flags&0x4000u)||(in.flags&(0x80000u|0x20000u|0x4000000u|0x10u))){   /* R9: other flags and attr: RM validates (osdesc is sysmem only in RM) */fprintf(stderr,"NVG_OSDESC_REFUSED reason=profile\n");return 95;}
    if(!in.memory||root_guest_used(r,in.memory)||root_native_used(r,in.memory))return 22;
    const uint64_t span=(bytes+page-1)&~(page-1);
    if(!osdesc_range_ok(in.descriptor,span,writable)){fprintf(stderr,"NVG_OSDESC_REFUSED reason=not_mapped va=0x%llx bytes=0x%llx\n",(unsigned long long)in.descriptor,(unsigned long long)bytes);return 14;}
    if(osdesc_overlaps_facade(in.descriptor,span)){fprintf(stderr,"NVG_OSDESC_REFUSED reason=facade_mapping va=0x%llx\n",(unsigned long long)in.descriptor);return 22;}
    if(!r->heaps&&!(r->heaps=calloc(DISCOVERY_HEAP_EXTRA_MAX,sizeof *r->heaps)))return 12;
    unsigned k=0;for(;k<r->heaps_hw;k++)if(!r->heaps[k].handle)break;
    if(k==DISCOVERY_HEAP_EXTRA_MAX)return 28;
    struct nvg_heap32 q={.root=r->handle,.parent=r->device_native,.function=NVG_HEAP32_ALLOC_OS_DESCRIPTOR,.status=UINT32_MAX};
    q.data.osdesc=in;q.data.osdesc.pad=q.data.osdesc.pad2=0;
    int rc=heap_query(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.function!=NVG_HEAP32_ALLOC_OS_DESCRIPTOR||q.vaspace||q.ivc||
        q.status==UINT32_MAX||(!q.status&&q.data.osdesc.memory!=in.memory)))rc=5;
    if(!rc&&!q.status)
        r->heaps[k]=(struct discovery_heap_extra){.handle=in.memory,.owner=r->handle,.osdesc=1,.size=bytes,.osdesc_va=in.descriptor};
    if(!rc&&!q.status&&k>=r->heaps_hw)r->heaps_hw=k+1;
    if(rc)NVG_UNCERTAIN(o);
    else{arg->status=q.status;arg->data.osdesc.memory=q.status?in.memory:q.data.osdesc.memory;}
    fprintf(stderr,"NVG_OSDESC_NATIVE rc=%d status=0x%x memory=0x%x bytes=0x%llx %s\n",rc,q.status,in.memory,(unsigned long long)bytes,writable?"rw":"ro");
    return rc;
}
int nvg_vfd_heap(nvg_vfd fd,struct nvg_heap32 *arg){
    if(!arg)return 14;
    if(arg->function!=2&&arg->function!=3&&arg->function!=5&&arg->function!=18&&arg->function!=NVG_HEAP32_ALLOC_OS_DESCRIPTOR)return 95;
    if(arg->ivc)return 95;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->root);
        if(o->device)rc=25;
        else if(!heap_query||!root_discovery)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->device_native||
                !r->subdevice_native||arg->parent!=r->device_guest)rc=22;
        else if(arg->function==3){
            uint32_t owner=r->handle;
            for(unsigned k=0;k<r->heaps_hw;k++)if(r->heaps[k].handle==arg->data.release.memory)owner=r->heaps[k].owner;
            if((arg->data.release.owner!=r->handle&&arg->data.release.owner!=owner)||arg->data.release.flags!=1||
                (arg->vaspace&&arg->vaspace!=r->va_guest))rc=95;
            else{
                struct nvg_rm_free f={.root=r->handle,.parent=r->device_guest,.object=arg->data.release.memory};
                rc=free_discovery_heap(o,r,&f);
                if(!rc)arg->status=f.status;
            }
        }else if(arg->function==NVG_HEAP32_ALLOC_OS_DESCRIPTOR)rc=alloc_os_descriptor(o,r,arg);
        else if(arg->function==5||arg->function==18){
            /* R8: NVOS32 INFO / GET_MEM_ALIGNMENT are queries the RM
             * validates itself; only the client handles are translated. */
            struct nvg_heap32 q=*arg;
            q.root=r->handle;q.parent=r->device_native;q.status=UINT32_MAX;
            q.vaspace=arg->vaspace?va_native_for(r,arg->vaspace):0;
            if(arg->vaspace&&!q.vaspace)rc=22;
            else{
                rc=heap_query(context,o->cookie,&q);
                if(!rc&&(q.function!=arg->function||q.status==UINT32_MAX))rc=5;
                if(!rc){arg->status=q.status;arg->total=q.total;arg->free=q.free;arg->data=q.data;}
                fprintf(stderr,"NVG_HEAP32_QUERY_TO_RM function=%u rc=%d status=0x%x\n",arg->function,rc,q.status);
            }
        }
        else if(heap_extra_profile(&arg->data.alloc))rc=alloc_extra_heap(o,r,arg,heap_extra_profile(&arg->data.alloc));
        else if(heap_fixed_va_profile(&arg->data.alloc))rc=alloc_extra_heap(o,r,arg,2);
        else{
            const struct nvg_heap_alloc *in=&arg->data.alloc;
            int virt=in->flags==0x80110u;
            uint32_t *slot=virt?&r->heap_virtual:&r->heap_memory;
            /* Exact two observed profiles. Virtual fixed GPU VA is not a
             * CPU address: constrain it to the explicitly owned VASPACE. */
            if(*slot)rc=16;
            else if(!r->va_native||in->owner!=r->handle||in->memory||in->type||
                in->attr2||in->numa||in->format||in->compr||in->zcull||
                in->width||in->height||in->address||in->range_begin||in->range_end||in->ctag||
                (virt?(!r->legacy_native||arg->vaspace!=r->va_guest||in->attr||
                    in->size!=65536||in->alignment!=65536||(in->offset&65535u)||
                    in->offset<r->va_base||in->offset>r->va_limit||
                    r->va_limit-in->offset<65535u||
                    (in->limit&&in->limit!=65535u&&in->limit!=in->offset+65535u)):
                    (arg->vaspace||in->flags!=0x8000u||in->attr!=0x0a000000u||
                    in->size!=4096||in->alignment||in->offset||in->limit)))rc=95;
            else{
                struct nvg_heap32 q={.root=r->handle,.parent=r->device_native,.function=2,.status=UINT32_MAX};
                q.data.alloc.owner=r->handle;q.data.alloc.flags=in->flags;
                q.data.alloc.attr=in->attr;q.data.alloc.size=in->size;
                if(virt){q.vaspace=r->va_native;q.data.alloc.offset=in->offset;q.data.alloc.limit=in->limit;q.data.alloc.alignment=in->alignment;}
                rc=heap_query(context,o->cookie,&q);
                if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.function!=2||
                    q.vaspace!=(virt?r->va_native:0)||q.ivc||q.status==UINT32_MAX||(!q.status&&!q.data.alloc.memory)||
                    (q.status&&q.data.alloc.memory)))rc=5;
                if(!rc&&!q.status){
                    uint32_t obj=q.data.alloc.memory;
                    if(root_native_used(r,obj)||root_guest_used(r,obj))rc=5;
                    else{
                        *slot=obj;
                        if(q.data.alloc.address||(virt?(q.data.alloc.size!=65536||q.data.alloc.offset!=in->offset):
                            (q.data.alloc.size<4096||q.data.alloc.size>65536)))rc=5;
                    }
                }
                if(rc)NVG_UNCERTAIN(o);
                else{
                    arg->status=q.status;
                    if(!q.status){
                        arg->total=q.total;arg->free=q.free;
                        memset(&arg->data,0,sizeof(arg->data));
                        arg->data.alloc=q.data.alloc;
                        arg->data.alloc.pad=arg->data.alloc.pad2=0;
                    }
                }
                if(virt)fprintf(stderr,"NVG_HEAP_VIRTUAL_NATIVE rc=%d status=0x%x offset=0x%llx size=0x%llx\n",rc,q.status,(unsigned long long)q.data.alloc.offset,(unsigned long long)q.data.alloc.size);
            }
        }
    }
    if(rc&&arg->function==2){
        const struct nvg_heap_alloc *p=&arg->data.alloc;
        fprintf(stderr,"NVG_HEAP_REFUSED rc=%d root=0x%x parent=0x%x va=0x%x owner=0x%x memory=0x%x type=%u flags=0x%x attr=0x%x attr2=0x%x size=0x%llx alignment=0x%llx offset=0x%llx limit=0x%llx begin=0x%llx end=0x%llx address_present=%u numa=%u format=0x%x compr=0x%x zcull=0x%x stride=0x%x width=%u height=%u ctag=0x%x\n",
            rc,arg->root,arg->parent,arg->vaspace,p->owner,p->memory,p->type,p->flags,p->attr,p->attr2,
            (unsigned long long)p->size,(unsigned long long)p->alignment,(unsigned long long)p->offset,(unsigned long long)p->limit,
            (unsigned long long)p->range_begin,(unsigned long long)p->range_end,!!p->address,p->numa,p->format,p->compr,p->zcull,p->stride,p->width,p->height,p->ctag);
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* NV04_DISPLAY_COMMON (0x73): resource_list.h declares RS_NONE,
 * one instance per device, non-privileged allocation. No display modeset
 * or control forwarding is exposed here. */
static int alloc_discovery_display(struct object *o,struct nvg_rm_alloc *arg){
    if(!root_discovery||!register_query)return 95;
    if(o->root_uncertain)return 16;
    if(arg->params||arg->size)return 95;
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->device_native||
       arg->parent!=r->device_guest||!arg->object)return 22;
    if(r->display_native)return 16;
    if(root_guest_used(r,arg->object))return 22;
    struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=r->device_native,
        .cls=NVG_RM_DISPLAY_COMMON,.status=UINT32_MAX};
    int rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||
        q.cls!=NVG_RM_DISPLAY_COMMON||q.params||q.size||q.status==UINT32_MAX||
        (!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status){r->display_guest=arg->object;r->display_native=q.object;}
    arg->status=q.status;return 0;
}
static int free_discovery_display(struct object *o,struct discovery_root *r,struct nvg_rm_free *arg){
    if(!r->display_native||arg->object!=r->display_guest||arg->parent!=r->device_guest)return 22;
    struct nvg_rm_free q={.root=r->handle,.parent=r->device_native,
        .object=r->display_native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||
        q.object!=r->display_native||q.status==UINT32_MAX))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status)r->display_guest=r->display_native=0;
    arg->status=q.status;return 0;
}
/* NVIDIA rmapi_deprecated_allocmemory.c translates the exact NVOS02
 * register-memory profile into null-param RmAlloc and a legacy
 * limit of 0xffffffff. No CPU/BAR mapping occurs here. Native RM
 * enforces the caller's normal privileges; use only the owning
 * registered device's control connection. */
int nvg_vfd_alloc_register_memory(nvg_vfd fd,struct nvg_linux_alloc_mem *arg){
    if(!arg)return 14;
    int fb=arg->cls==NVG_RM_LEGACY_LOCAL_USER;
    if((!fb&&arg->cls!=NVG_RM_REGISTER_MEMORY)||arg->flags!=0x10000u||
       arg->memory||arg->limit!=(fb?UINT64_C(0xffffffff):0)||arg->fd!=-1)return 95;
    if(!arg->root||!arg->parent||!arg->object)return 22;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *d=&objects[handles[i].object];
        if(!d->device)rc=25;
        else if(!root_discovery||!register_query||!root_alloc)rc=95;
        else if(!d->registration_confirmed||!d->parent_plus_one)rc=22;
        else{
            struct object *o=&objects[d->parent_plus_one-1];
            struct discovery_root *r=find_discovery_root(o,arg->root);
            if(o->root_uncertain)rc=16;
            else if(!r||!root_access(r)||!r->numa_known||!o->card_known||
                !r->device_native||arg->parent!=r->device_guest)rc=22;
            else if(fb?r->fbmem_native:r->regmem_native)rc=16;
            else if(root_guest_used(r,arg->object))rc=22;
            else if(fb){
                /* _rmAllocMemoryLocalUser in NVIDIA's deprecated NVOS02
                 * path handles its own normal privilege check, heap-size
                 * query and non-root dynamic-memory fallback. Retain that
                 * exact implementation rather than requesting raw physical
                 * memory or fabricating a dummy handle or VRAM size. */
                if(!legacy_local_query)rc=95;
                else if(root_native_used(r,arg->object))rc=22;
                else{
                    struct nvg_linux_alloc_mem q={.root=r->handle,.parent=r->device_native,
                        .object=arg->object,.cls=NVG_RM_LEGACY_LOCAL_USER,.flags=0x10000u,
                        .limit=UINT64_C(0xffffffff),.fd=-1,.status=UINT32_MAX};
                    rc=legacy_local_query(context,d->cookie,&q);
                    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||
                        q.object!=arg->object||q.cls!=NVG_RM_LEGACY_LOCAL_USER||
                        q.flags!=0x10000u||q.fd!=-1||q.memory||q.status==UINT32_MAX||
                        (!q.status&&(!q.limit||q.limit>=NVG_DEVICE_ADVANCED_VA))))rc=5;
                    if(rc)NVG_UNCERTAIN(o);
                    else{
                        if(!q.status){r->fbmem_guest=arg->object;r->fbmem_native=q.object;arg->limit=q.limit;}
                        arg->status=q.status;
                    }
                    fprintf(stderr,"NVG_LEGACY_FB_NATIVE rc=%d status=0x%x limit=0x%llx\n",
                        rc,q.status,(unsigned long long)q.limit);
                }
            }else{
                struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=r->device_native,
                    .cls=NVG_RM_REGISTER_MEMORY,.status=UINT32_MAX};
                rc=root_alloc(context,o->cookie,&q);
                if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.cls!=NVG_RM_REGISTER_MEMORY||
                    q.params||q.size||q.status==UINT32_MAX||
                    (!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
                if(rc)NVG_UNCERTAIN(o);
                else{
                    if(!q.status){r->regmem_guest=arg->object;r->regmem_native=q.object;}
                    arg->limit=UINT64_C(0xffffffff);arg->status=q.status;
                }
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* NVOS02 of NV01_MEMORY_SYSTEM_OS_DESCRIPTOR (0x71): memory of this process described to RM by its address (libcuda,
 * cuc15: 2 MiB, flags 0x40001010, the allocation whose refusal ended cuDevicePrimaryCtxRetain with OPERATING_SYSTEM).
 * On Linux escape.c hands it to RM's shim (_rmAllocMemorySystemOsDescriptor), which requires LOCATION_PCI and
 * MAPPING_NO_MAP and RmAllocs 0x71 with the address as a VIRTUAL_ADDRESS descriptor; RM pins the pages in the calling
 * process (os_lock_user_pages). The address is this process's own, so native RM gets the exact NVOS02 with only the
 * Device translated: RM validates flags, range and access. Any connection of the process (control or device), as on
 * Linux. The handle is RM's (the caller's), tracked as an extra heap so it is freed and named to UVM like one. */
int nvg_vfd_alloc_os_descriptor(nvg_vfd fd,struct nvg_linux_alloc_mem *arg){
    if(!arg)return 14;
    if(arg->cls!=NVG_RM_OS_DESCRIPTOR)return 95;
    if(!arg->root||!arg->parent||!arg->object)return 22;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *d=&objects[handles[i].object];
        struct object *o=d->device?(d->registration_confirmed&&d->parent_plus_one?&objects[d->parent_plus_one-1]:NULL):d;
        if(!root_discovery||!os_descriptor_query)rc=95;
        else if(!o)rc=22;
        else{
            struct discovery_root *r=find_discovery_root(o,arg->root);
            unsigned k=0;
            if(o->root_uncertain)rc=16;
            else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->device_native||arg->parent!=r->device_guest)rc=22;
            else if(root_guest_used(r,arg->object)||root_native_used(r,arg->object))rc=22;
            else if(!r->heaps&&!(r->heaps=calloc(DISCOVERY_HEAP_EXTRA_MAX,sizeof *r->heaps)))rc=12;
            else{
                for(;k<r->heaps_hw;k++)if(!r->heaps[k].handle)break;
                if(k==DISCOVERY_HEAP_EXTRA_MAX)rc=28;
                else{
                    struct nvg_linux_alloc_mem q={.root=r->handle,.parent=r->device_native,.object=arg->object,
                        .cls=NVG_RM_OS_DESCRIPTOR,.flags=arg->flags,.memory=arg->memory,.limit=arg->limit,.fd=-1,.status=UINT32_MAX};
                    rc=os_descriptor_query(context,d->cookie,&q);
                    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.object!=arg->object||q.cls!=NVG_RM_OS_DESCRIPTOR||q.status==UINT32_MAX))rc=5;
                    if(rc)NVG_UNCERTAIN(o);
                    else{
                        if(!q.status){
                            uint64_t bytes=(q.limit+1+4095u)&~UINT64_C(4095);
                            r->heaps[k]=(struct discovery_heap_extra){.handle=arg->object,.size=bytes};
                            r->heaps[k].mapping=(struct discovery_subres){.guest=arg->object,.native=arg->object,.cls=NVG_HEAP_MAP_KIND,
                                .device_ok=1,.map={.bytes=bytes}};
                            if(k>=r->heaps_hw)r->heaps_hw=k+1;
                            arg->limit=q.limit;
                        }
                        arg->status=q.status;
                    }
                    fprintf(stderr,"NVG_OSDESC_NATIVE rc=%d status=0x%x flags=0x%x limit=0x%llx\n",rc,q.status,q.flags,(unsigned long long)q.limit);
                }
            }
        }
    }
    pthread_mutex_unlock(&lock);
    return rc;
}
/* X4 (K1 15-dic): every Metal process sends NVOS02 for NV01_MEMORY_SYSTEM (0x3e), 4 KiB, flags 0x2010/0x1010
 * (NONCONTIGUOUS, PCI, WRITE_COMBINE/CACHED, MAPPING_DEFAULT) with a map_fd. On Linux escape.c hands it to
 * Nv01AllocMemoryWithSecInfo, and NVIDIA's own deprecated shim (rmapi_deprecated_allocmemory.c _rmAllocMemorySystem)
 * converts the flags and RmAllocs 0x3e, then, only for MAPPING_DEFAULT, RmMapMemory(hParent, 0, limit+1, flags 0)
 * into the map_fd's mmap context. MAPPING is read nowhere else (RmDeprecatedConvertOs02ToOs32Flags ignores it).
 * So native RM gets the exact NVOS02 here with MAPPING=NO_MAP and no fd (the flag conversion stays NVIDIA's), and
 * guest_entry.c then makes the shim's RmMapMemory through the persistent-map route with the guest's map_fd, as an
 * NVOS33 of the same object. Same device-connection, owned-root and handle checks as register_memory; heap handles
 * are RM's own (the caller's), so the object is tracked as an extra heap and freed like one. */
int nvg_vfd_alloc_system_memory(nvg_vfd fd,nvg_vfd map_target,struct nvg_linux_alloc_mem *arg){
    if(!arg)return 14;
    nvg_vfd control=0;uint32_t device_guest=0;uint64_t bytes=0;
    const uint32_t mapping=(arg->flags>>30)&3u,location=(arg->flags>>8)&15u,alloc=(arg->flags>>16)&3u;
    if(arg->cls!=NVG_RM_SYSTEM_MEMORY||location||   /* pMemory is output only: the shim sets it NULL first */
       alloc==1u||mapping==3u||
       !arg->limit||arg->limit>=NVG_WORKER_HEAP_MAX||((arg->limit+1)&4095u))return 95;
    if(!arg->root||!arg->parent||!arg->object)return 22;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *d=&objects[handles[i].object];
        if(!d->device)rc=25;
        else if(!root_discovery||!system_memory_query)rc=95;
        else if(!d->registration_confirmed||!d->parent_plus_one)rc=22;
        else{
            struct object *o=&objects[d->parent_plus_one-1];
            struct discovery_root *r=find_discovery_root(o,arg->root);
            unsigned k=0;
            if(o->root_uncertain)rc=16;
            else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->device_native||arg->parent!=r->device_guest)rc=22;
            else if(root_guest_used(r,arg->object)||root_native_used(r,arg->object))rc=22;
            else if(!r->heaps&&!(r->heaps=calloc(DISCOVERY_HEAP_EXTRA_MAX,sizeof *r->heaps)))rc=12;
            else{
                for(;k<r->heaps_hw;k++)if(!r->heaps[k].handle)break;
                if(k==DISCOVERY_HEAP_EXTRA_MAX)rc=28;
                else{
                    struct nvg_linux_alloc_mem q={.root=r->handle,.parent=r->device_native,.object=arg->object,
                        .cls=NVG_RM_SYSTEM_MEMORY,.flags=mapping?arg->flags:(arg->flags|(1u<<30)),.limit=arg->limit,.fd=-1,.status=UINT32_MAX};
                    rc=system_memory_query(context,d->cookie,&q);
                    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.object!=arg->object||q.cls!=NVG_RM_SYSTEM_MEMORY||
                        q.fd!=-1||q.memory||q.status==UINT32_MAX||(!q.status&&(q.limit<arg->limit||q.limit>=NVG_WORKER_HEAP_MAX))))rc=5;
                    if(rc)NVG_UNCERTAIN(o);
                    else{
                        if(!q.status){
                            uint64_t bytes=(q.limit+1+4095u)&~UINT64_C(4095);
                            r->heaps[k]=(struct discovery_heap_extra){.handle=arg->object,.size=bytes};
                            r->heaps[k].mapping=(struct discovery_subres){.guest=arg->object,.native=arg->object,.cls=NVG_HEAP_MAP_KIND,
                                .device_ok=1,.map={.bytes=bytes}};
                            if(k>=r->heaps_hw)r->heaps_hw=k+1;
                            arg->limit=q.limit;
                            if(!mapping)for(int x=0;x<handles_hw;x++)if(handles[x].token&&handles[x].object==d->parent_plus_one-1){control=handles[x].token;break;}
                            device_guest=r->device_guest;
                        }
                        arg->status=q.status;
                    }
                    fprintf(stderr,"NVG_SYSMEM_NATIVE rc=%d status=0x%x flags=0x%x limit=0x%llx\n",rc,q.status,q.flags,(unsigned long long)q.limit);
                    bytes=r->heaps[k].mapping.map.bytes;
                }
            }
        }
    }
    pthread_mutex_unlock(&lock);
    if(!rc)arg->memory=0;
    if(rc||arg->status||mapping)return rc;
    /* MAPPING_DEFAULT: the shim's RmMapMemory(hParent, 0, limit+1, NONE) into the guest's map_fd; pMemory is that
     * mapping's mmap offset, which the guest then mmaps on map_fd as for any NVOS33. No map_fd (or no control) means
     * no mmap context to put it in: the allocation is undone and the guest gets RM's answer for a failed map. */
    struct nvg_linux_map_mem m={.root=arg->root,.device=device_guest,.memory=arg->object,.length=bytes,.status=UINT32_MAX};
    int mrc=control&&map_target?nvg_vfd_map_prepare(control,map_target,&m):22;
    if(!mrc&&!m.status&&m.linear){arg->memory=m.linear;return 0;}
    pthread_mutex_lock(&lock);
    {
        int i=find(fd);uint32_t fstatus=UINT32_MAX;int frc=9;
        if(i>=0&&objects[handles[i].object].parent_plus_one){
            struct object *o=&objects[objects[handles[i].object].parent_plus_one-1];
            struct discovery_root *r=find_discovery_root(o,arg->root);
            struct nvg_rm_free f={.root=arg->root,.parent=device_guest,.object=arg->object};
            frc=r?free_discovery_heap(o,r,&f):22;fstatus=f.status;
        }
        fprintf(stderr,"NVG_SYSMEM_MAP_FAILED rc=%d status=0x%x free_rc=%d free_status=0x%x\n",mrc,m.status,frc,fstatus);
    }
    pthread_mutex_unlock(&lock);
    arg->status=mrc?0x1fu:m.status;   /* NV_ERR_INVALID_ARGUMENT when the mapping never reached RM */
    return 0;
}
static int free_discovery_regmem(struct object *o,struct discovery_root *r,struct nvg_rm_free *arg){
    if(!r->regmem_native||arg->object!=r->regmem_guest||arg->parent!=r->device_guest)return 22;
    struct nvg_rm_free q={.root=r->handle,.parent=r->device_native,.object=r->regmem_native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||
        q.object!=r->regmem_native||q.status==UINT32_MAX))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status)r->regmem_guest=r->regmem_native=0;
    arg->status=q.status;return 0;
}
static int free_discovery_fbmem(struct object *o,struct discovery_root *r,struct nvg_rm_free *arg){
    if(!r->fbmem_native||arg->object!=r->fbmem_guest||arg->parent!=r->device_guest)return 22;
    struct nvg_rm_free q={.root=r->handle,.parent=r->device_native,.object=r->fbmem_native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.object!=r->fbmem_native||q.status==UINT32_MAX))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status)r->fbmem_guest=r->fbmem_native=0;
    arg->status=q.status;return 0;
}
static int free_discovery_device(struct object *o,struct discovery_root *r,struct nvg_rm_free *arg){
    if(!r->device_native||arg->object!=r->device_guest||arg->parent!=r->handle)return 22;
    {uint32_t status=0;int rc=free_discovery_tsgs(o,r,&status);if(rc)return rc;if(status){arg->status=status;return 0;}}
    if(r->fbmem_native){
        struct nvg_rm_free child={.root=r->handle,.parent=r->device_guest,.object=r->fbmem_guest};
        int rc=free_discovery_fbmem(o,r,&child);
        if(rc)return rc;
        if(child.status){arg->status=child.status;return 0;}
    }
    if(r->regmem_native){
        struct nvg_rm_free child={.root=r->handle,.parent=r->device_guest,.object=r->regmem_guest};
        int rc=free_discovery_regmem(o,r,&child);
        if(rc)return rc;
        if(child.status){arg->status=child.status;return 0;}
    }
    if(r->display_native){
        struct nvg_rm_free child={.root=r->handle,.parent=r->device_guest,.object=r->display_guest};
        int rc=free_discovery_display(o,r,&child);
        if(rc)return rc;
        if(child.status){arg->status=child.status;return 0;}
    }
    {uint32_t status=0;int rc=free_extra_heaps(o,r,&status);if(rc)return rc;if(status){arg->status=status;return 0;}}
    if(r->heap_virtual){
        struct nvg_rm_free child={.root=r->handle,.parent=r->device_guest,.object=r->heap_virtual};
        int rc=free_discovery_heap(o,r,&child);
        if(rc)return rc;
        if(child.status){arg->status=child.status;return 0;}
    }
    if(r->heap_memory){
        struct nvg_rm_free child={.root=r->handle,.parent=r->device_guest,.object=r->heap_memory};
        int rc=free_discovery_heap(o,r,&child);
        if(rc)return rc;
        if(child.status){arg->status=child.status;return 0;}
    }
    if(r->legacy_native){
        struct nvg_rm_free child={.root=r->handle,.parent=r->device_guest,.object=r->legacy_guest};
        int rc=free_discovery_legacy(o,r,&child);
        if(rc)return rc;
        if(child.status){arg->status=child.status;return 0;}
    }
    /* Stage 98: the ICD frees its device without freeing the subdevice
     * separately. Explicitly release only tracked children first. */
    {uint32_t status=0;int rc=free_xvas(o,r,&status);if(rc)return rc;if(status){arg->status=status;return 0;}}
    if(r->va_native){
        struct nvg_rm_free child={.root=r->handle,.parent=r->device_guest,.object=r->va_guest};
        int rc=free_discovery_va(o,r,&child);
        if(rc)return rc;
        if(child.status){arg->status=child.status;return 0;}
    }
    if(r->subdevice_native){
        struct nvg_rm_free child={.root=r->handle,.parent=r->device_guest,.object=r->subdevice_guest};
        int rc=free_discovery_subdevice(o,r,&child);
        if(rc)return rc;
        if(child.status){arg->status=child.status;return 0;}
    }
    struct nvg_rm_free q={.root=r->handle,.parent=r->handle,
        .object=r->device_native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->handle||q.object!=r->device_native||
             q.status==UINT32_MAX))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status){r->device_native=r->device_guest=r->share_client=0;r->multi_va=0;}
    arg->status=q.status;return 0;
}
/* One NV_CONFIDENTIAL_COMPUTE query object directly under an owned discovery root. Its only
 * parameter names the client, which must be that root; paramsSize 0 means the class size, as in RM.
 * The guest picks its handle; RM generates the native one. */
static int alloc_discovery_cc(struct object *o,struct nvg_rm_alloc *arg){
    if(!root_discovery)return 95;
    if(o->root_uncertain)return 16;
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(!r||arg->parent!=r->handle||!arg->object||root_guest_used(r,arg->object))return 22;
    if(r->cc_native)return 16;
    if(arg->size!=0&&arg->size!=4)return 95;
    if(!arg->params)return 14;
    uint32_t client=0;int rc=caps_copyin(&client,arg->params,sizeof(client));if(rc)return rc;
    if(client!=r->handle)return 95;
    struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=r->handle,.cls=NVG_RM_CONF_COMPUTE,
        .params=(uintptr_t)&client,.size=sizeof(client),.status=UINT32_MAX};
    rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->handle||q.cls!=NVG_RM_CONF_COMPUTE||q.params!=(uintptr_t)&client||
        q.size!=sizeof(client)||q.status==UINT32_MAX||(!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status){r->cc_guest=arg->object;r->cc_native=q.object;}
    arg->status=q.status;return 0;
}
static int free_discovery_cc(struct object *o,struct discovery_root *r,struct nvg_rm_free *arg){
    if(arg->parent!=r->handle)return 22;
    struct nvg_rm_free q={.root=r->handle,.parent=r->handle,.object=r->cc_native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->handle||q.object!=r->cc_native||q.status==UINT32_MAX))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status)r->cc_guest=r->cc_native=0;
    arg->status=q.status;return 0;
}
static void prune_generic(struct discovery_root *r);
static int free_discovery_generic(struct object *o,struct discovery_root *r,struct discovery_generic *g,struct nvg_rm_free *arg);
static int free_discovery_root_inner(struct object *o,struct nvg_rm_free *arg);
static int free_discovery_root(struct object *o,struct nvg_rm_free *arg){
    if(o->root_uncertain)return 16;
    struct discovery_root *root=find_discovery_root(o,arg->root);
    if(!root)return 22;
    for(unsigned k=0;k<LT_N(root,generic);k++)if(root->generic[k].native&&root->generic[k].guest==arg->object)
        return free_discovery_generic(o,root,&root->generic[k],arg);
    int rc=free_discovery_root_inner(o,arg);
    /* RM took the freed object's generic children with it (the root itself may be gone: then so is its table) */
    if(!rc&&!arg->status&&(root=find_discovery_root(o,arg->root)))prune_generic(root);
    return rc;
}
static int free_discovery_root_inner(struct object *o,struct nvg_rm_free *arg){
    struct discovery_root *root=find_discovery_root(o,arg->root);
    if(!root)return 22;
    struct discovery_notifier *notifier=worker_find_notifier(root,arg->object);
    if(notifier){if(arg->parent!=root->device_guest)return 22;return worker_free_notifier(o,root,notifier,&arg->status);}
    struct discovery_semaphore *sem=worker_find_sem(root,arg->object);
    if(sem){if(arg->parent!=root->subdevice_guest)return 22;return worker_free_sem(o,root,sem,&arg->status);}
    for(unsigned k=0;k<LT_N(root,mappers);k++)if(root->mappers[k].native&&root->mappers[k].guest==arg->object){
        if(arg->parent!=root->subdevice_guest)return 22;
        return worker_free_mapper(o,root,&root->mappers[k],&arg->status);
    }
    for(unsigned k=0;k<LT_N(root,events);k++)if(root->events[k].native&&root->events[k].guest==arg->object){
        if(arg->parent!=root->events[k].parent_guest)return 22;
        return worker_free_event(o,root,&root->events[k],&arg->status);
    }
    for(unsigned i=0;i<LT_N(root,channels);i++){
        struct discovery_channel *c=&root->channels[i];if(!c->native)continue;
        if(c->guest==arg->object){
            /* Linux ICD frees a TSG child using its owning Device. Resolve
             * only the same client's registered channel; native free uses
             * the exact parent saved at allocation. */
            if(arg->parent!=c->parent_guest&&arg->parent!=root->device_guest)return 22;
            return worker_free_channel(o,root,c,&arg->status);
        }
        for(unsigned k=0;k<DISCOVERY_ENGINE_MAX;k++)if(c->engines[k].native&&c->engines[k].guest==arg->object){if(arg->parent!=c->guest)return 22;return worker_free_engine(o,root,c,&c->engines[k],&arg->status);}
    }
    for(unsigned k=0;k<LT_N(root,tsg);k++)if(root->tsg[k].native&&tsg_ctx(&root->tsg[k],arg->object)>=0)return free_discovery_ctx(o,root,&root->tsg[k],arg);
    for(unsigned k=0;k<LT_N(root,tsg);k++)if(root->tsg[k].native&&root->tsg[k].guest==arg->object)return free_discovery_tsg(o,root,arg);
    for(unsigned k=0;k<DISCOVERY_SUBRES_MAX;k++)if(root->subres[k].native&&root->subres[k].guest==arg->object)return free_discovery_subres(o,root,arg);
    if(root->fbmem_native&&arg->object==root->fbmem_guest)return free_discovery_fbmem(o,root,arg);
    if(root->regmem_native&&arg->object==root->regmem_guest)return free_discovery_regmem(o,root,arg);
    if(root->display_native&&arg->object==root->display_guest)return free_discovery_display(o,root,arg);
    if(root->cc_native&&arg->object==root->cc_guest)return free_discovery_cc(o,root,arg);
    if(root->legacy_native&&arg->object==root->legacy_guest)return free_discovery_legacy(o,root,arg);
    for(unsigned k=0;k<root->heaps_hw;k++)if(root->heaps[k].handle&&root->heaps[k].handle==arg->object)return free_discovery_heap(o,root,arg);
    if((root->heap_virtual&&arg->object==root->heap_virtual)||(root->heap_memory&&arg->object==root->heap_memory))return free_discovery_heap(o,root,arg);
    if(xvres_slot(root,arg->object)>=0)return free_discovery_xvres(o,root,arg);
    if(xva_slot(root,arg->object)>=0)return free_discovery_xva(o,root,arg);
    if(root->va_native&&arg->object==root->va_guest)return free_discovery_va(o,root,arg);
    if(root->subdevice_native&&arg->object==root->subdevice_guest)return free_discovery_subdevice(o,root,arg);
    /* Deferred NVOS00 of a Context DMA already released with its backing
     * heap: report the RM status of that free (zero) once, then forget it. */
    if(arg->object&&arg->parent==root->device_guest)for(unsigned k=0;k<LT_N(root,released_notifiers);k++)if(root->released_notifiers[k]==arg->object){
        root->released_notifiers[k]=0;arg->status=0;
        fprintf(stderr,"NVG_ORPHAN_NOTIFIER_FREE_ACK object=0x%x\n",arg->object);
        return 0;
    }
    if(arg->object!=arg->root){
        int rc=free_discovery_device(o,root,arg);
        if(rc==22&&arg->object!=root->device_guest)where_heap_known("free",root->handle,arg->object,0);
        return rc;
    }
    if(root->device_native)return 16;
    if(arg->parent&&arg->parent!=arg->root)return 22;
    uint32_t guest_parent=arg->parent;
    struct nvg_rm_free q={.root=root->handle,.object=root->handle,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=root->handle||q.object!=root->handle||q.parent||q.status==UINT32_MAX))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status){root_tables_free(root);*root=(struct discovery_root){0};}
    q.parent=guest_parent;*arg=q;return 0;
}
static int known_root_class(uint32_t cls){
    return cls==NVG_ROOT_CLIENT||cls==NVG_RM_DEVICE||cls==NVG_RM_SUBDEVICE||cls==NVG_RM_VASPACE||cls==NVG_RM_SYSTEM_MEMORY||cls==NVG_RM_LOCAL_MEMORY||cls==NVG_RM_VIRTUAL_MEMORY||cls==NVG_RM_LEGACY_VIRTUAL||cls==NVG_RM_DISPLAY_COMMON||cls==NVG_RM_TSG||cls==NVG_RM_CTXSHARE||cls==NVG_RM_GPFIFO||cls==NVG_RM_GPFIFO_A||cls==NVG_RM_CONTEXT_DMA||cls==NVG_RM_USERMODE||cls==NVG_RM_SEMAPHORE||cls==NVG_RM_MEMORY_MAPPER||discovery_subres_class(cls)||cls==NVG_RM_CONF_COMPUTE||worker_engine_slot(cls)>=0;
}
static uint32_t handle_native(struct discovery_root *r,uint32_t h);
static void prune_generic(struct discovery_root *r);
/* R3: a class this registry has no adapter for is allocated by RM as asked (escape.c NV_ESC_RM_ALLOC), under RM's
 * name for the parent, from a bounded copy of its parameters; RM names the object, which is kept for the free and as
 * a parent or control target. Out: roots, events and memory classes (0x3e-0x45, 0x70-0x7f, 0xf0-0xff), whose
 * parameters carry pages, descriptors or tokens of this process and need their own adapter. A handle inside the
 * parameters stays the guest's name (see generic_control). */
static int generic_class_ok(uint32_t cls){
    return cls>1&&cls!=0x41u&&cls!=5u&&cls!=0x79u&&!(cls>=0x3eu&&cls<=0x45u)&&!(cls>=0x70u&&cls<=0x7fu)&&!(cls>=0xf0u&&cls<=0xffu)&&!known_root_class(cls);
}
#define NVG_GENERIC_ALLOC_PARAMS_MAX 4096u
int nvg_vfd_generic_alloc(nvg_vfd fd,struct nvg_rm_alloc *arg){
    if(!arg)return 14;
    if(!generic_class_ok(arg->cls)||!arg->root||!arg->parent||!arg->object||arg->size>NVG_GENERIC_ALLOC_PARAMS_MAX||(!arg->size&&arg->params)||(arg->size&&!arg->params))return 95;
    unsigned char local[NVG_GENERIC_ALLOC_PARAMS_MAX];
    int rc=arg->size?caps_copyin(local,arg->params,arg->size):0;if(rc)return rc;
    pthread_mutex_lock(&lock);
    int i=find(fd);rc=9;uint32_t parent=0,status=UINT32_MAX,native=0;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];struct discovery_root *r=find_discovery_root(o,arg->root);
        unsigned k=0;
        if(o->device)rc=25;
        else if(o->map_sink)rc=16;
        else if(!root_alloc||!root_discovery)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!(parent=handle_native(r,arg->parent))||root_guest_used(r,arg->object))rc=22;
        else{
            k=LT_SLOT(r,generic,native,DISCOVERY_GENERIC_MAX);
            /* GT200_DEBUGGER (libcuda's SM exception/debug object, cuc16): NV83DE_ALLOC_PARAMETERS names the debuggee by
             * handles, {obsolete, hAppClient, hClass3dObject}. The client is this root (the same name in both
             * namespaces); the 3D/compute object goes under RM's name and the guest gets its own back. RM validates. */
            uint32_t dbg[3]={0};int dbg_ok=1;
            if(arg->cls==NVG_RM_DEBUGGER){
                uint32_t native3d=0;
                if(arg->size!=sizeof dbg)dbg_ok=0;
                else{
                    memcpy(dbg,local,sizeof dbg);
                    if(dbg[1]!=arg->root||(dbg[2]&&!(native3d=handle_native(r,dbg[2]))))dbg_ok=0;
                    else{uint32_t n[3]={dbg[0],r->handle,native3d};memcpy(local,n,sizeof n);}
                }
                fprintf(stderr,"NVG_DEBUGGER_ALLOC size=%u app=0x%x root=0x%x object3d=0x%x native3d=0x%x ok=%d\n",arg->size,dbg[1],arg->root,dbg[2],native3d,dbg_ok);
            }
            if(!dbg_ok)rc=22;
            else if(k==DISCOVERY_GENERIC_MAX)rc=28;
            else{
                struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=parent,.cls=arg->cls,.params=arg->size?(uintptr_t)local:0,.size=arg->size,.status=UINT32_MAX};
                rc=root_alloc(context,o->cookie,&q);
                if(arg->cls==NVG_RM_DEBUGGER)memcpy(local,dbg,sizeof dbg);   /* the guest's own names back */
                if(!rc&&(q.root!=r->handle||q.parent!=parent||q.cls!=arg->cls||q.size!=arg->size||q.status==UINT32_MAX||
                    (!q.status&&(!q.object||root_native_used(r,q.object)||root_guest_used(r,q.object)))))rc=5;
                if(rc)NVG_UNCERTAIN(o);
                else{
                    status=q.status;native=q.object;
                    if(!q.status)r->generic[k]=(struct discovery_generic){.guest=arg->object,.native=q.object,.parent_guest=arg->parent,.cls=arg->cls};
                }
            }
        }
    }
    pthread_mutex_unlock(&lock);
    if(!rc&&!status&&arg->size){
        rc=caps_copyout(arg->params,local,arg->size);
        if(rc){struct nvg_rm_free f={.root=arg->root,.parent=arg->parent,.object=arg->object};(void)nvg_vfd_root_free(fd,&f);}
    }
    if(!rc)arg->status=status;
    fprintf(stderr,"NVG_ALLOC_GENERIC class=0x%x parent=0x%x native_parent=0x%x object=0x%x native=0x%x size=%u rc=%d status=0x%x\n",
        arg->cls,arg->parent,parent,arg->object,native,arg->size,rc,status);
    return rc;
}
static int free_discovery_generic(struct object *o,struct discovery_root *r,struct discovery_generic *g,struct nvg_rm_free *arg){
    /* RM's free takes the client and the object only (NVOS00 hObjectParent is not read): libcuda frees its debugger
     * session naming the client as parent (cuc20). */
    uint32_t parent=handle_native(r,g->parent_guest);
    if(!parent)return 22;
    struct nvg_rm_free q={.root=r->handle,.parent=parent,.object=g->native,.status=UINT32_MAX};
    int rc=root_free(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.object!=g->native||q.status==UINT32_MAX))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status){*g=(struct discovery_generic){0};prune_generic(r);}
    arg->status=q.status;return 0;
}
int nvg_vfd_root_alloc(nvg_vfd fd,struct nvg_rm_alloc *arg){
    if(!arg)return 14;
    if(arg->cls!=NVG_ROOT_CLIENT&&arg->cls!=NVG_RM_DEVICE&&arg->cls!=NVG_RM_SUBDEVICE&&arg->cls!=NVG_RM_VASPACE&&arg->cls!=NVG_RM_SYSTEM_MEMORY&&arg->cls!=NVG_RM_LOCAL_MEMORY&&arg->cls!=NVG_RM_VIRTUAL_MEMORY&&arg->cls!=NVG_RM_LEGACY_VIRTUAL&&arg->cls!=NVG_RM_DISPLAY_COMMON&&arg->cls!=NVG_RM_TSG&&arg->cls!=NVG_RM_CTXSHARE&&arg->cls!=NVG_RM_GPFIFO&&arg->cls!=NVG_RM_GPFIFO_A&&arg->cls!=NVG_RM_CONTEXT_DMA&&arg->cls!=NVG_RM_USERMODE&&arg->cls!=NVG_RM_SEMAPHORE&&arg->cls!=NVG_RM_MEMORY_MAPPER&&!discovery_subres_class(arg->cls)&&arg->cls!=NVG_RM_CONF_COMPUTE&&worker_engine_slot(arg->cls)<0)return 95;
    if(arg->cls==NVG_ROOT_CLIENT&&(arg->root||arg->parent||arg->object||arg->params||arg->size))return 95;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        if(o->device)rc=25;
        else if(o->map_sink)rc=16;
        else if(!root_alloc)rc=95;
        else if(root_discovery&&arg->cls==NVG_RM_DEVICE&&arg->object)rc=alloc_discovery_device(o,arg);
        else if(root_discovery&&arg->cls==NVG_RM_SUBDEVICE&&arg->object)rc=alloc_discovery_subdevice(o,arg);
        else if(root_discovery&&arg->cls==NVG_RM_VASPACE&&arg->object)rc=alloc_discovery_va(o,arg);
        else if(root_discovery&&arg->cls==NVG_RM_LEGACY_VIRTUAL&&arg->object)rc=alloc_discovery_legacy(o,arg);
        else if(root_discovery&&arg->cls==NVG_RM_VIRTUAL_MEMORY&&arg->size==sizeof(struct nvg_mem_alloc_params)&&arg->object)rc=alloc_discovery_xvres(o,arg);
        else if(root_discovery&&arg->cls==NVG_RM_TSG&&arg->object)rc=alloc_discovery_tsg(o,arg);
        else if(root_discovery&&arg->cls==NVG_RM_CTXSHARE&&arg->object)rc=alloc_discovery_ctx(o,arg);
        else if(root_discovery&&arg->cls==NVG_RM_CONTEXT_DMA&&arg->object)rc=worker_alloc_notifier(o,arg);
        else if(root_discovery&&(arg->cls==NVG_RM_GPFIFO||arg->cls==NVG_RM_GPFIFO_A)&&arg->object)rc=worker_alloc_channel(o,arg);
        else if(root_discovery&&arg->cls==NVG_RM_SEMAPHORE&&arg->object)rc=worker_alloc_sem(o,arg);
        else if(root_discovery&&arg->cls==NVG_RM_MEMORY_MAPPER&&arg->object)rc=worker_alloc_mapper(o,arg);
        else if(root_discovery&&worker_engine_slot(arg->cls)>=0&&arg->object)rc=worker_alloc_engine(o,arg);
        else if(root_discovery&&arg->cls==NVG_RM_DISPLAY_COMMON&&arg->object)rc=alloc_discovery_display(o,arg);
        else if(root_discovery&&discovery_subres_class(arg->cls)&&arg->object)rc=alloc_discovery_subres(o,arg);
        else if(root_discovery&&arg->cls==NVG_RM_CONF_COMPUTE&&arg->object)rc=alloc_discovery_cc(o,arg);
        else if(arg->cls!=NVG_ROOT_CLIENT)rc=alloc_child(o,arg);
        else if(root_discovery)rc=alloc_discovery_root(o,arg);
        else if(o->root||o->root_uncertain)rc=16;
        else{
            struct nvg_rm_alloc response={.cls=NVG_ROOT_CLIENT,.status=UINT32_MAX};
            rc=root_alloc(context,o->cookie,&response);
            if(!rc&&(response.cls!=NVG_ROOT_CLIENT||response.parent||response.params||response.size||
                      response.status==UINT32_MAX||
                      (!response.status&&(!response.object||(response.root&&response.root!=response.object)))))rc=5;
            if(rc)NVG_UNCERTAIN(o);
            else{
                if(!response.status)o->root=response.object;
                else if(response.object||response.root){NVG_UNCERTAIN(o);rc=5;}
                if(!rc)*arg=response;
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_root_free(nvg_vfd fd,struct nvg_rm_free *arg){
    if(!arg)return 14;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        unsigned j=handles[i].object;struct object *o=&objects[j];
        if(o->device)rc=25;
        else if(!root_free)rc=95;
        else if(root_discovery)rc=free_discovery_root(o,arg);
        else if(o->root_uncertain)rc=16;
        else if(!o->root||arg->root!=o->root||!arg->object)rc=22;
        else{
            rc=0;uint32_t *target=NULL,parent=0;
            if(arg->object==o->root){
                target=&o->root;
                if(o->device_obj||o->subdevice_obj)rc=16;
            }else if(o->device_obj&&arg->object==o->device_obj){
                target=&o->device_obj;parent=o->root;
                if(o->subdevice_obj||o->va_obj||o->sys_obj||o->local_obj||o->notifier_obj||o->notifier_dma||o->usermode_obj||o->transfer_obj||o->transfer_va)rc=16;
            }else if(o->subdevice_obj&&arg->object==o->subdevice_obj){
                target=&o->subdevice_obj;parent=o->device_obj;
                if(o->va_obj||o->sys_obj||o->local_obj||o->notifier_obj||o->notifier_dma||o->usermode_obj||o->transfer_obj||o->transfer_va)rc=16;
            }else if(o->va_obj&&arg->object==o->va_obj){
                target=&o->va_obj;parent=o->device_obj;
                if(o->virt_obj||o->transfer_va||o->tsg_obj||o->ctx_obj)rc=16;
            }else if(o->tsg_obj&&arg->object==o->tsg_obj){
                target=&o->tsg_obj;parent=o->device_obj;
                if(o->ctx_obj||o->channel_obj)rc=16;
            }else if(o->ctx_obj&&arg->object==o->ctx_obj){
                target=&o->ctx_obj;parent=o->tsg_obj;
                if(o->channel_obj)rc=16;
            }else if(o->channel_obj&&arg->object==o->channel_obj){
                target=&o->channel_obj;parent=o->tsg_obj;
                if(o->channel_scheduled||has_engine_objects(o))rc=16;
            }else if((o->engine_objs[0]&&arg->object==o->engine_objs[0])||
                     (o->engine_objs[1]&&arg->object==o->engine_objs[1])||
                     (o->engine_objs[2]&&arg->object==o->engine_objs[2])||
                     (o->engine_objs[3]&&arg->object==o->engine_objs[3])){
                for(unsigned k=0;k<4;k++)if(o->engine_objs[k]==arg->object)target=&o->engine_objs[k];
                parent=o->channel_obj;
                if(o->channel_scheduled)rc=16;
            }else if(o->usermode_obj&&arg->object==o->usermode_obj){
                target=&o->usermode_obj;parent=o->subdevice_obj;
                if(o->channel_scheduled)rc=16;
            }else if(o->notifier_dma&&arg->object==o->notifier_dma){
                target=&o->notifier_dma;parent=o->device_obj;
                if(o->channel_obj)rc=16;
            }else if(o->notifier_obj&&arg->object==o->notifier_obj){
                target=&o->notifier_obj;parent=o->device_obj;
                if(o->notifier_dma||o->channel_obj)rc=16;
            }else if(o->transfer_va&&arg->object==o->transfer_va){
                target=&o->transfer_va;parent=o->device_obj;
                if(o->transfer_bound||o->channel_obj)rc=16;
            }else if(o->transfer_obj&&arg->object==o->transfer_obj){
                target=&o->transfer_obj;parent=o->device_obj;
                if(o->transfer_bound||o->channel_obj)rc=16;
            }else if(o->virt_obj&&arg->object==o->virt_obj){
                target=&o->virt_obj;parent=o->device_obj;
                if(o->dma_memory)rc=16;
            }else if(o->sys_obj&&arg->object==o->sys_obj){
                target=&o->sys_obj;parent=o->device_obj;
                if(o->dma_memory==o->sys_obj)rc=16;
            }else if(o->local_obj&&arg->object==o->local_obj){
                target=&o->local_obj;parent=o->device_obj;
                if(o->dma_memory==o->local_obj||o->channel_obj)rc=16;
            }else rc=22;
            if(!rc&&arg->parent!=parent)rc=22;
            for(unsigned k=0;!rc&&k<objects_hw;k++)if(objects[k].refs&&objects[k].parent_plus_one==j+1)rc=16;
            if(!rc){
                struct nvg_rm_free response={.root=o->root,.parent=parent,.object=*target,.status=UINT32_MAX};
                rc=root_free(context,o->cookie,&response);
                if(!rc&&(response.root!=o->root||response.object!=*target||response.parent!=parent||
                         response.status==UINT32_MAX))rc=5;
                if(rc)NVG_UNCERTAIN(o);
                else{
                    if(!response.status){
                        if(target==&o->channel_obj){o->channel_bound=o->channel_token_index=o->channel_token_seen=o->channel_scheduled=0;o->sys_zero=o->local_zero=0;o->token_word=0;o->channel_entries=0;o->submit_attempted=o->packet_verified=0;}
                        if(target==&o->virt_obj)o->virt_base=o->virt_size=0;
                        if(target==&o->transfer_va)o->transfer_base=o->transfer_va_size=0;
                        if(target==&o->transfer_obj){o->transfer_size=0;o->transfer_zero=0;}
                        if(target==&o->va_obj)o->va_base=o->va_end=0;
                        if(target==&o->sys_obj){o->sys_size=0;o->sys_zero=o->packet_verified=0;}
                        if(target==&o->usermode_obj)o->usermode_verified=0;
                        if(target==&o->local_obj){o->local_size=0;o->local_zero=0;}
                        if(target==&o->notifier_obj){o->notifier_size=0;o->notifier_zero=0;}
                        *target=0;
                        if(target==&o->device_obj){o->tsg_known=o->ctx_known=o->channel_known=o->usermode_known=0;o->engine_known=0;}
                        if(target==&o->subdevice_obj)o->graphics_known=0;
                        if(target==&o->root)o->info_known=0;
                    }
                    *arg=response;
                }
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Host-only experiment. No address escapes this callback, and only
 * the exact live allocation owned by this control connection is eligible. */
/* Register only before opening any descriptors. Host probe only. */
int nvg_vfd_enable_zero_probe(nvg_roundtrip_fn fn){
    pthread_mutex_lock(&lock);
    int rc=(!ready||!roundtrip||!dma_map||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&zero_memory)rc=16;
    if(!rc)zero_memory=fn;
    pthread_mutex_unlock(&lock);return rc;
}
/* Host-only readback of fixed slot 1, never an arbitrary mapped pointer. */
int nvg_vfd_enable_notifier_probe(nvg_notifier_fn fn){
    pthread_mutex_lock(&lock);
    int rc=(!ready||!zero_memory||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&notifier_read)rc=16;
    if(!rc)notifier_read=fn;
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_notifier_read(nvg_vfd fd,struct nvg_notifier_result *out){
    if(!out)return 14;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        if(o->device)rc=25;
        else if(!notifier_read)rc=95;
        else if(o->root_uncertain||o->channel_scheduled)rc=16;
        else if(!o->channel_obj||!o->notifier_obj||!o->notifier_dma||
                !o->channel_token_index||!o->channel_token_seen||!o->token_word||
                o->notifier_size!=NVG_NOTIFIER_BYTES)rc=22;
        else{
            struct nvg_notification sample={0};
            rc=notifier_read(context,o->cookie,o->root,o->subdevice_obj,o->notifier_obj,o->notifier_size,&sample);
            if(rc)NVG_UNCERTAIN(o);
            else *out=(struct nvg_notifier_result){
                sample.info32==o->token_word,!!(sample.timestamp[0]||sample.timestamp[1]),
                sample.info16,sample.status};
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Host-only fixed GPPut read, never maps arbitrary guest addresses. */
int nvg_vfd_enable_userd_probe(nvg_userd_fn fn){
    pthread_mutex_lock(&lock);
    int rc=(!ready||!zero_memory||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&userd_read)rc=16;
    if(!rc)userd_read=fn;
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_userd_read(nvg_vfd fd,uint32_t *out){
    if(!out)return 14;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        if(o->device)rc=25;
        else if(!userd_read)rc=95;
        else if(o->root_uncertain||o->channel_scheduled)rc=16;
        else if(!o->channel_obj||!o->channel_bound||!o->local_obj||!o->local_zero||
                o->local_size<NVG_USERD_GPPUT_OFFSET+4)rc=22;
        else{
            uint32_t value=0;
            rc=userd_read(context,o->cookie,o->root,o->subdevice_obj,o->local_obj,o->local_size,&value);
            if(rc)NVG_UNCERTAIN(o);
            else *out=value;
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Map and immediately unmap the owned USERMODE object, no MMIO access. */
int nvg_vfd_enable_usermode_probe(nvg_usermode_fn fn){
    pthread_mutex_lock(&lock);
    int rc=(!ready||!zero_memory||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&usermode_map)rc=16;
    if(!rc)usermode_map=fn;
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_usermode_probe(nvg_vfd fd,struct nvg_map_result *out){
    if(!out)return 14;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        if(o->device)rc=25;
        else if(!usermode_map)rc=95;
        else if(o->root_uncertain||o->channel_scheduled)rc=16;
        else if(!o->usermode_obj||!o->subdevice_obj)rc=22;
        else{
            struct nvg_map_result result={0};
            rc=usermode_map(context,o->cookie,o->root,o->subdevice_obj,o->usermode_obj,&result);
            if(!rc&&(result.phase!=8||result.status||result.bytes!=NVG_USERMODE_BYTES||result.verified))rc=5;
            o->usermode_verified=!rc;
            if(rc)NVG_UNCERTAIN(o);
            *out=result;
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* No channel exists during the write/remap/clear proof. */
int nvg_vfd_enable_packet_probe(nvg_packet_fn fn){
    pthread_mutex_lock(&lock);
    int rc=(!ready||!zero_memory||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&packet_stage)rc=16;
    if(!rc)packet_stage=fn;
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_packet_probe(nvg_vfd fd,struct nvg_map_result *out){
    if(!out)return 14;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        if(o->device)rc=25;
        else if(!packet_stage)rc=95;
        else if(o->root_uncertain||o->channel_obj)rc=16;
        else if(!o->subdevice_obj||!o->sys_obj||!o->virt_obj||!o->sys_zero||
                o->dma_memory!=o->sys_obj||o->sys_size!=NVG_ARENA_BYTES||o->virt_size<o->sys_size)rc=22;
        else{
            struct nvg_release_packet packet;
            rc=nvg_build_release(o->virt_base,o->sys_size,&packet);
            if(!rc){
                struct nvg_map_result result={0};
                rc=packet_stage(context,o->cookie,o->root,o->subdevice_obj,o->sys_obj,o->sys_size,o->virt_base,&result);
                if(!rc&&(result.phase!=8||result.status||result.bytes!=o->sys_size||result.verified!=o->sys_size*4))rc=5;
                o->sys_zero=!rc;o->packet_verified=!rc;
                if(rc)NVG_UNCERTAIN(o);
                *out=result;
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Host-only one-shot experiment, only after successful empty scheduling.
 * A timeout is an observation, not transport ambiguity: caller disables
 * and destroys the channel without retrying. */
int nvg_vfd_enable_submit_probe(nvg_submit_fn fn){
    pthread_mutex_lock(&lock);
    int rc=(!ready||!packet_stage||!usermode_map||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&submit_one)rc=16;
    if(!rc)submit_one=fn;
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_submit_probe(nvg_vfd fd,unsigned count,struct nvg_submit_result *out){
    if(!nvg_submit_waves(count))return 22;
    if(!out)return 14;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    /* K1 boot 11: the first submission came back EBADF (9) before reaching the GPU; say which gate refused it. */
    if(!ready||i<0)fprintf(stderr,"NVG_SUBMIT_GATE ready=%d handle_found=%d count=%u\n",ready?1:0,i>=0,count);
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        if(o->device)rc=25;
        else if(!submit_one)rc=95;
        else if(o->root_uncertain||o->submit_attempted||(!nvg_is_copy(count)&&has_engine_objects(o)))rc=16;
        else if((count==NVG_VRAM_COUNT&&(!o->transfer_bound||o->transfer_bound!=o->transfer_obj||!o->transfer_zero||o->transfer_size!=NVG_VRAM_BYTES||o->transfer_va_size!=NVG_VRAM_BYTES))||
                (count!=NVG_VRAM_COUNT&&o->transfer_bound)||
                (nvg_is_copy(count)&&(!o->engine_objs[0]||o->engine_objs[1]||o->engine_objs[2]||o->engine_objs[3]))||!o->channel_obj||o->channel_entries!=nvg_submit_ring(count)||!o->channel_scheduled||!o->channel_bound||
                !o->channel_token_index||!o->channel_token_seen||!o->token_word||
                !o->packet_verified||!o->usermode_verified||!o->sys_zero||!o->local_zero||
                !o->notifier_dma||!o->notifier_obj||!o->usermode_obj||
                o->dma_memory!=o->sys_obj||o->sys_size!=NVG_ARENA_BYTES||
                o->local_size!=UINT64_C(0x80000)||o->notifier_size!=NVG_NOTIFIER_BYTES)rc=22;
        else{
            struct nvg_submit_result result={0};
            rc=0;  /* every gate passed: rc still held find()'s EBADF default, so submit_one never ran (K1 boot 11) */
            o->submit_attempted=1;
            uint32_t class_engine=0;
            if(nvg_is_copy(count)){
                struct nvg_class_engine ce={.object=o->engine_objs[0]};
                struct nvg_rm_control q={.client=o->root,.object=o->channel_obj,.cmd=NVG_CHANNEL_CLASS_ENGINE,
                    .params=(uintptr_t)&ce,.size=sizeof(ce),.status=UINT32_MAX};
                rc=gpu_info(context,o->cookie,&q);
                if(!rc&&(q.client!=o->root||q.object!=o->channel_obj||q.cmd!=NVG_CHANNEL_CLASS_ENGINE||
                    q.params!=(uintptr_t)&ce||q.size!=sizeof(ce)||q.flags||q.status==UINT32_MAX||
                    ce.object!=o->engine_objs[0]))rc=5;
                if(!rc&&q.status){result.expected=count;result.phase=8;result.failure=11;result.reserved=q.status;}
                else if(!rc&&(!ce.class_engine||ce.class_id!=NVG_RM_COPY)){result.expected=count;result.phase=8;result.failure=12;result.reserved=ce.class_id;}
                else if(!rc)class_engine=ce.class_engine;
            }
            if(!rc&&!result.failure)rc=submit_one(context,o->cookie,o->root,o->subdevice_obj,o->sys_obj,o->local_obj,
                o->notifier_obj,o->usermode_obj,o->sys_size,o->local_size,o->virt_base,o->token_word,count,class_engine,count==NVG_VRAM_COUNT?o->transfer_obj:0,
                count==NVG_VRAM_COUNT?o->transfer_base:0,&result);
            fprintf(stderr,"NVG_SUBMIT_ONE rc=%d phase=%u failure=%u published=%u doorbell=%u completed=%u\n",
                rc,result.phase,result.failure,result.published,result.doorbell,result.completed);
            if(!rc&&(result.phase!=8||result.expected!=count||result.published>count||
                result.completed>result.published||result.doorbell>nvg_submit_waves(count)||
                (!result.failure&&!result.timed_out&&(result.completed!=count||result.put!=nvg_submit_put(count,count)||
                 result.published!=count||!result.token_match||result.value!=nvg_release_value(count-1)||
                 result.waves!=nvg_submit_waves(count)||result.doorbell!=result.waves||
                 (nvg_is_copy(count)&&result.reserved!=NVG_COPY_BYTES*(count/2))))))rc=5;
            if(rc)NVG_UNCERTAIN(o);
            *out=result;
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
static int memory_probe(nvg_vfd fd,uint32_t memory,struct nvg_map_result *out,int zero){
    if(!out)return 14;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        if(o->device)rc=25;
        else if(!(zero?zero_memory:roundtrip))rc=95;
        else if(o->root_uncertain||o->channel_obj)rc=16;
        else if(!o->subdevice_obj||!memory||(memory!=o->sys_obj&&memory!=o->local_obj&&memory!=o->notifier_obj&&memory!=o->transfer_obj))rc=22;
        else if(memory==o->notifier_obj&&(!zero||o->notifier_dma))rc=16;
        else{
            int local=memory==o->local_obj||memory==o->transfer_obj;
            uint64_t size=memory==o->transfer_obj?o->transfer_size:memory==o->notifier_obj?o->notifier_size:local?o->local_size:o->sys_size;
            if(!size||size>NVG_MEM_MAX||(size&4095))rc=22;
            else{
                struct nvg_map_result result={0};
                rc=(zero?zero_memory:roundtrip)(context,o->cookie,o->root,o->subdevice_obj,memory,local,size,&result);
                if(!rc&&(result.phase!=8||result.status||result.bytes!=size||result.verified!=size*2))rc=5;
                *out=result;
                if(memory==o->notifier_obj)o->notifier_zero=!rc&&zero;
                else if(memory==o->transfer_obj)o->transfer_zero=!rc&&zero;
                else if(local)o->local_zero=!rc&&zero;else {o->sys_zero=!rc&&zero;o->packet_verified=0;}
                if(rc)NVG_UNCERTAIN(o);
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_roundtrip(nvg_vfd fd,uint32_t memory,struct nvg_map_result *out){return memory_probe(fd,memory,out,0);}
int nvg_vfd_zero_memory(nvg_vfd fd,uint32_t memory,struct nvg_map_result *out){return memory_probe(fd,memory,out,1);}
/* One full owned linear allocation bound at offset zero. No caller-selected
 * address, page-kind override, sparse ranges, foreign memory, or submission. */
/* Worker DMA: only whole, independently owned physical/virtual heap
 * pairs. The already proven native RM backend performs the actual bind.
 * No arbitrary GPU address, kernel mapping, fixed-offset override,
 * encryption, peer memory, or undocumented flag forwarding. */
/* NVOS46 into an owned sparse reservation: a 64 KiB-granular range of one
 * owned physical allocation, ordinary access, page kind and page size only;
 * no kernel mapping, P2P, cache or encryption overrides.
 * 14th K1 (2026-12-05, nvgmetal_render depth-*@128/@256, nvgmetal_caps
 * msaa-4/8): an image NVGMetal places inside a shared VkDeviceMemory block
 * is bound into its typed reservation with NVOS46 offset = its place in the
 * block (0x10000, 0x20000 and 0x40000 observed, flags 8 = PAGE_KIND_VIRTUAL).
 * Refusing a nonzero offset left the image's VA unbacked: the GPU read
 * depth 0 and dropped every write. RM (dmaAllocMapping) maps offset..
 * offset+length of hMemory; the range is checked here inside the owned
 * allocation, on the 64 KiB grid, and RM's reply must echo it.
 * A fixed offset must lie in the reservation; RM's chosen offset is checked
 * against the reservation and the binding is recorded so the physical
 * memory cannot be freed while mapped. */
/* Sparse binds into a reservation (NVOS46 with an NV01_MEMORY_VIRTUAL
 * sparse handle). The reservation itself is admitted only 64 KiB-aligned and
 * 64 KiB-granular, so every bind is checked at that granularity on input and
 * on RM's reply. NVOS46_FLAGS_PAGE_SIZE (bits 11:8, nvos.h 620.70.06) picks
 * the GPU page size: DEFAULT(0) lets RM use the reservation's big-page size,
 * 4KB(1) and BOTH(3) would allow 4 KiB-granular PTEs that the 64 KiB bounds
 * here cannot describe, so they are refused; BIG(2), HUGE(4), 512M(5) and
 * 256G(6) imply alignment of at least 64 KiB, for which the 64 KiB check is a
 * lower bound and RM enforces the rest with its own status. The ICD uses
 * DEFAULT (flags 0x8 and 0x8008, Stage 143). On a malformed RM reply with
 * success status the returned range is unmapped natively; the root becomes
 * uncertain only when that rollback does not succeed. */
static int worker_sparse_map_locked(struct object *o,struct discovery_root *r,struct discovery_heap_extra *sp,struct discovery_heap_extra *phys,struct nvg_dma_map *arg){
    int fixed=(arg->flags&0x8000u)!=0;
    unsigned page=(arg->flags>>8)&15u;
    /* GL-E2, glBufferStorageMemEXT / glTexStorageMem2DEXT: GL binds the imported surface at the start of the object's own sparse VA
     * (gl_sparse_va_profile) with exactly the surface's bytes (0x4000, not whole 64 KiB) and PAGE_KIND_VIRTUAL. */
    const int gl=sp->gl_sparse&&phys->imported&&arg->length==phys->imported&&arg->flags==8u&&!arg->offset&&!arg->dma_offset;
    if((arg->offset&65535u)||arg->offset>=phys->size||arg->flags2||arg->kind||!arg->length||(!gl&&(arg->length&65535u))||
       arg->length>phys->size-arg->offset||
       (arg->flags&~0x40008f0bu)||(arg->flags&3u)==3||page==1||page==3||page>6||
       /* nvos.h: ENABLE_FORCE_COMPRESSED_MAP (bit 30) only affects
        * PAGE_KIND_VIRTUAL mappings of compressed physical memory; RM
        * decides. Stage 144 optimal-tiling color images use it. */
       ((arg->flags&0x40000000u)&&!(arg->flags&8u)))return 95;
    /* Without DMA_OFFSET_FIXED, NVOS46's dmaOffset is relative to the target virtual allocation (RM dma.c:
     * vaddr = base + dmaOffset) and RM answers the absolute address; with it, the address is absolute. Stage 145:
     * NVIDIA's shader heap maps 64 KiB pages at relative offsets into its sparse reservation. */
    int relative=!fixed&&arg->dma_offset!=0;
    uint64_t want=fixed?arg->dma_offset:sp->offset+arg->dma_offset;
    if(fixed?((arg->dma_offset&65535u)||arg->dma_offset<sp->offset||arg->dma_offset-sp->offset>=sp->size||
              arg->length>sp->size-(arg->dma_offset-sp->offset)):
       relative&&((arg->dma_offset&65535u)||arg->dma_offset>=sp->size||arg->length>sp->size-arg->dma_offset))return 95;
    for(unsigned k=0;k<SPARSE_N(r);k++){
        const struct discovery_sparse_bind *b=&r->sparse_binds[k];
        if((fixed||relative)&&b->sparse==sp->handle&&want<b->offset+b->size&&b->offset<want+arg->length)return 16;
    }
    if(!r->sparse_binds&&!(r->sparse_binds=calloc(DISCOVERY_SPARSE_BIND_MAX,sizeof *r->sparse_binds)))return 12;
    unsigned slot=r->sparse_hw;
    for(unsigned k=0;k<r->sparse_hw;k++)if(!r->sparse_binds[k].sparse){slot=k;break;}
    if(slot==DISCOVERY_SPARSE_BIND_MAX)return 28;
    struct nvg_dma_map q={.root=r->handle,.device=r->device_native,.dma=sp->handle,.memory=phys->handle,
        .offset=arg->offset,.length=arg->length,.flags=arg->flags,.dma_offset=arg->dma_offset,.status=UINT32_MAX};
    int rc=dma_map(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.device!=r->device_native||q.dma!=sp->handle||q.memory!=phys->handle||
        q.offset!=arg->offset||q.length!=arg->length||q.status==UINT32_MAX))rc=5;
    if(!rc&&!q.status){
        uint64_t rel=q.dma_offset-sp->offset;
        if(q.dma_offset<sp->offset||rel>=sp->size||q.length>sp->size-rel||(q.dma_offset&65535u)||((fixed||relative)&&q.dma_offset!=want))rc=5;
        for(unsigned k=0;k<SPARSE_N(r)&&!rc;k++){
            const struct discovery_sparse_bind *b=&r->sparse_binds[k];
            if(b->sparse==sp->handle&&q.dma_offset<b->offset+b->size&&b->offset<q.dma_offset+q.length)rc=5;
        }
        if(!rc){r->sparse_binds[slot]=(struct discovery_sparse_bind){.sparse=sp->handle,.memory=phys->handle,.offset=q.dma_offset,.size=q.length};if(slot>=r->sparse_hw)r->sparse_hw=slot+1;}
        else if(q.root==r->handle&&q.device==r->device_native&&q.dma==sp->handle&&q.memory==phys->handle&&q.length==arg->length){
            struct nvg_dma_unmap u={.root=r->handle,.device=r->device_native,.dma=sp->handle,.memory=phys->handle,
                .dma_offset=q.dma_offset,.size=q.length,.status=UINT32_MAX};
            int urc=dma_unmap(context,o->cookie,&u);
            int undone=!urc&&!u.status&&u.root==r->handle&&u.device==r->device_native&&u.dma==sp->handle&&
                u.memory==phys->handle&&u.dma_offset==q.dma_offset;
            fprintf(stderr,"NVG_WORKER_SPARSE_MAP_ROLLBACK rc=%d status=0x%x offset=0x%llx bytes=0x%llx undone=%d\n",
                urc,u.status,(unsigned long long)q.dma_offset,(unsigned long long)q.length,undone);
            if(undone){
                fprintf(stderr,"NVG_WORKER_SPARSE_MAP_NATIVE rc=%d status=0x%x bytes=0x%llx flags=0x%x offset=0x%llx\n",rc,q.status,(unsigned long long)arg->length,arg->flags,(unsigned long long)q.dma_offset);
                return rc;
            }
        }
    }
    if(rc)NVG_UNCERTAIN(o);
    else{arg->status=q.status;arg->dma_offset=q.dma_offset;}
    fprintf(stderr,"NVG_WORKER_SPARSE_MAP_NATIVE rc=%d status=0x%x bytes=0x%llx flags=0x%x offset=0x%llx phys_offset=0x%llx\n",rc,q.status,(unsigned long long)arg->length,arg->flags,(unsigned long long)q.dma_offset,(unsigned long long)arg->offset);
    return rc;
}
/* Blackwell compute (0xcec0) objects are NVOS46-mapped into the client's
 * legacy virtual object: one 4 KiB window per object, RM-chosen offset,
 * default flags. RM resolves what the object exposes; status preserved. */
#define NVG_ENGINE_MAP_CLASS 0xcec0u
#define NVG_ENGINE_MAP_BYTES 0x1000u
static struct discovery_engine *engine_by_guest(struct discovery_root *r,uint32_t h,struct discovery_channel **owner){
    if(h)for(unsigned i=0;i<LT_N(r,channels);i++){
        if(!r->channels[i].native)continue;
        for(unsigned k=0;k<DISCOVERY_ENGINE_MAX;k++)if(r->channels[i].engines[k].native&&r->channels[i].engines[k].guest==h){
            if(owner)*owner=&r->channels[i];
            return &r->channels[i].engines[k];
        }
    }
    return NULL;
}
static int engine_map_locked(struct object *o,struct discovery_root *r,struct nvg_dma_map *arg){
    struct discovery_engine *e=engine_by_guest(r,arg->memory,NULL);
    if(!e||e->cls!=NVG_ENGINE_MAP_CLASS)return 22;
    if(arg->offset||arg->length!=NVG_ENGINE_MAP_BYTES||arg->flags||arg->flags2||arg->kind||arg->dma_offset)return 95;
    if(e->mapped)return 16;
    struct nvg_dma_map q={.root=r->handle,.device=r->device_native,.dma=r->legacy_native,.memory=e->native,
        .length=NVG_ENGINE_MAP_BYTES,.status=UINT32_MAX};
    int rc=dma_map(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.device!=r->device_native||q.dma!=r->legacy_native||q.memory!=e->native||
        q.offset||q.length!=NVG_ENGINE_MAP_BYTES||q.status==UINT32_MAX))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{
        if(!q.status){e->mapped=1;e->map_offset=q.dma_offset;}
        arg->status=q.status;arg->dma_offset=q.dma_offset;
    }
    fprintf(stderr,"NVG_ENGINE_MAP_NATIVE class=0x%x rc=%d status=0x%x\n",e->cls,rc,q.status);
    return rc;
}
static int engine_unmap(struct object *o,struct discovery_root *r,struct discovery_engine *e,uint64_t size,uint32_t *status){
    struct nvg_dma_unmap q={.root=r->handle,.device=r->device_native,.dma=r->legacy_native,.memory=e->native,
        .dma_offset=e->map_offset,.size=size,.status=UINT32_MAX};
    int rc=dma_unmap(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.device!=r->device_native||q.dma!=r->legacy_native||q.memory!=e->native||
        q.dma_offset!=e->map_offset||q.size!=size||q.flags||q.status==UINT32_MAX))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{*status=q.status;if(!q.status){e->mapped=0;e->map_offset=0;}}
    fprintf(stderr,"NVG_ENGINE_UNMAP_NATIVE class=0x%x rc=%d status=0x%x\n",e->cls,rc,q.status);
    return rc;
}
/* NVIDIA's GL (probe GL-E1, make_current) maps the image it just allocated (gl_phys_profile) with NVOS46 into the
 * legacy virtual object that spans the whole VA space, not into a virtual heap allocation of its own. Admitted only as
 * observed: that exact heap profile, the whole allocation (0x10000 bytes), no offset, flags, flags2, page kind or
 * fixed address. RM chooses the GPU VA. */
static int gl_legacy_map_locked(struct object *o,struct discovery_root *r,struct discovery_heap_extra *m,struct nvg_dma_map *arg){
    if(arg->offset||!arg->length||arg->length!=m->size||arg->flags||arg->flags2||arg->kind||arg->dma_offset)return 95;
    if(m->gl_mapped)return 16;
    struct nvg_dma_map q={.root=r->handle,.device=r->device_native,.dma=r->legacy_native,.memory=m->handle,
        .length=arg->length,.status=UINT32_MAX};
    int rc=dma_map(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.device!=r->device_native||q.dma!=r->legacy_native||q.memory!=m->handle||
        q.offset||q.length!=arg->length||q.status==UINT32_MAX))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{
        if(!q.status){m->gl_mapped=1;m->gl_map_offset=q.dma_offset;}
        arg->status=q.status;arg->dma_offset=q.dma_offset;
    }
    fprintf(stderr,"NVG_GL_LEGACY_MAP_NATIVE rc=%d status=0x%x bytes=0x%llx\n",rc,q.status,(unsigned long long)arg->length);
    return rc;
}
/* Diagnostic: what an owned guest handle names. */
static const char *handle_kind(struct discovery_root *r,uint32_t h){
    if(!h)return "none";
    struct discovery_heap_extra *x=find_extra_heap(r,h);
    if(x)return x->sparse?"heap_sparse":x->virt?"heap_virtual":"heap_physical";
    if(h==r->legacy_guest)return "legacy_virtual";
    if(h==r->va_guest)return "vaspace";
    if(xva_slot(r,h)>=0)return "vaspace_second";
    if(xvres_slot(r,h)>=0)return "cuda_reservation";
    if(h==r->device_guest||h==r->subdevice_guest)return "device";
    if(h==r->heap_memory||h==r->heap_virtual)return "heap_primary";
    if(h==r->fbmem_guest||h==r->regmem_guest)return "fb_or_regmem";
    for(unsigned k=0;k<LT_N(r,notifiers);k++)if(r->notifiers[k].native&&r->notifiers[k].guest==h)return "notifier";
    for(unsigned k=0;k<LT_N(r,sems);k++)if(r->sems[k].native&&r->sems[k].guest==h)return "semaphore";
    for(unsigned k=0;k<DISCOVERY_SUBRES_MAX;k++)if(r->subres[k].native&&r->subres[k].guest==h)return "subresource";
    for(unsigned k=0;k<LT_N(r,events);k++)if(r->events[k].native&&r->events[k].guest==h)return "event";
    for(unsigned k=0;k<LT_N(r,mappers);k++)if(r->mappers[k].native&&r->mappers[k].guest==h)return "memory_mapper";
    for(unsigned k=0;k<LT_N(r,tsg);k++){if(r->tsg[k].native&&r->tsg[k].guest==h)return "tsg";if(r->tsg[k].native&&tsg_ctx(&r->tsg[k],h)>=0)return "ctxshare";}
    for(unsigned i=0;i<LT_N(r,channels);i++){
        if(!r->channels[i].native)continue;
        if(r->channels[i].guest==h)return "channel";
        for(unsigned k=0;k<DISCOVERY_ENGINE_MAX;k++)if(r->channels[i].engines[k].native&&r->channels[i].engines[k].guest==h){
            static char b[32];snprintf(b,sizeof(b),"engine_0x%x",r->channels[i].engines[k].cls);return b;
        }
    }
    return "unknown";
}
/* R2/R3: RM's name for a guest handle of this root, by the same tables as handle_kind; 0 when it names nothing this
 * root owns. Heap memory and the client are the same name in both namespaces. */
static uint32_t handle_native(struct discovery_root *r,uint32_t h){
    if(!h)return 0;
    if(h==r->handle)return r->handle;
    struct discovery_heap_extra *x=find_extra_heap(r,h);
    if(x)return x->handle;
    if(r->legacy_native&&h==r->legacy_guest)return r->legacy_native;
    if(r->va_native&&h==r->va_guest)return r->va_native;
    {int k=xva_slot(r,h);if(k>=0)return r->xva[k].native;}
    {int k=xvres_slot(r,h);if(k>=0)return r->xva[k].res_native;}
    if(r->device_native&&h==r->device_guest)return r->device_native;
    if(r->subdevice_native&&h==r->subdevice_guest)return r->subdevice_native;
    if(h==r->heap_memory||h==r->heap_virtual)return h;
    if(r->fbmem_native&&h==r->fbmem_guest)return r->fbmem_native;
    if(r->regmem_native&&h==r->regmem_guest)return r->regmem_native;
    if(r->display_native&&h==r->display_guest)return r->display_native;
    if(r->cc_native&&h==r->cc_guest)return r->cc_native;
    for(unsigned k=0;k<LT_N(r,notifiers);k++)if(r->notifiers[k].native&&r->notifiers[k].guest==h)return r->notifiers[k].native;
    for(unsigned k=0;k<LT_N(r,sems);k++)if(r->sems[k].native&&r->sems[k].guest==h)return r->sems[k].native;
    for(unsigned k=0;k<DISCOVERY_SUBRES_MAX;k++)if(r->subres[k].native&&r->subres[k].guest==h)return r->subres[k].native;
    for(unsigned k=0;k<LT_N(r,events);k++)if(r->events[k].native&&r->events[k].guest==h)return r->events[k].native;
    for(unsigned k=0;k<LT_N(r,mappers);k++)if(r->mappers[k].native&&r->mappers[k].guest==h)return r->mappers[k].native;
    for(unsigned k=0;k<LT_N(r,tsg);k++)if(r->tsg[k].native){
        if(r->tsg[k].guest==h)return r->tsg[k].native;
        int c=tsg_ctx(&r->tsg[k],h);if(c>=0)return r->tsg[k].ctx_native[c];
    }
    for(unsigned i=0;i<LT_N(r,channels);i++){
        if(!r->channels[i].native)continue;
        if(r->channels[i].guest==h)return r->channels[i].native;
        for(unsigned k=0;k<DISCOVERY_ENGINE_MAX;k++)if(r->channels[i].engines[k].native&&r->channels[i].engines[k].guest==h)return r->channels[i].engines[k].native;
    }
    for(unsigned k=0;k<LT_N(r,generic);k++)if(r->generic[k].native&&r->generic[k].guest==h)return r->generic[k].native;
    return 0;
}
/* R3: RM frees an object's children with it; a generic object whose parent no longer resolves went that way */
static void prune_generic(struct discovery_root *r){
    for(int again=1;again;){
        again=0;
        for(unsigned k=0;k<LT_N(r,generic);k++)if(r->generic[k].native&&!handle_native(r,r->generic[k].parent_guest)){
            r->generic[k]=(struct discovery_generic){0};again=1;
        }
    }
}
/* R2: a control this registry has no adapter for goes to RM on RM's name for the object, with a bounded local copy
 * of its parameters, as escape.c does on Linux (the reference forwards RM_CONTROL with only the client checked). RM
 * checks privilege, size and contents. A handle inside the parameters stays the guest's name, which never names a
 * native object of this client (guest and native names are kept apart at every allocation), so at worst RM answers
 * "invalid object". Nested pointers are never followed by the kext (RMT R3). Out: the OS_UNIX interface (0x3d),
 * whose parameters carry descriptors: a guest fd number could name another connection. */
#define NVG_GENERIC_PARAMS_MAX (2u*1024u*1024u)   /* RM's own bound (param_copy.h RMAPI_PARAM_COPY_MAX_PARAMS_SIZE); NVML's power controls pass 64 KiB */
static int generic_control(nvg_vfd fd,struct nvg_rm_control *arg){
    /* kept refused on purpose: RC watchdog hard disable (0x2080220a) blocks the other clients' enables */
    if(arg->cmd==0x2080220au)return 95;
    /* Two OS_UNIX controls carry no descriptor and go to RM (libnvoptix, ox2): MEMACCT_GET_IMPL (0x3d0f), and
     * MEMACCT_GET_LIMITS (0x3d0e) when its cgroupFd is -1, RM's "current process"; with a real fd it stays refused. */
    const int memacct=arg->cmd==0x3d0fu||arg->cmd==0x3d0eu;
    if((((arg->cmd>>8)&0xffu)==0x3du&&!memacct)||arg->size>NVG_GENERIC_PARAMS_MAX||(arg->size&&!arg->params)||(!arg->size&&arg->params))return 95;
    void *local=arg->size?calloc(1,arg->size):NULL;
    if(arg->size&&!local)return 12;
    int rc=arg->size?caps_copyin(local,arg->params,arg->size):0;
    if(!rc&&arg->cmd==0x3d0eu&&(arg->size<4||*(const int32_t *)local!=-1))rc=95;
    if(rc){free(local);return rc;}
    /* NVG_CONTROL_DUMP (diagnostics): the parameters of small generic controls before and after RM */
    const int dump=arg->size&&arg->size<=64&&getenv("NVG_CONTROL_DUMP");
    if(dump){fprintf(stderr,"NVG_CONTROL_DUMP in  cmd=0x%x",arg->cmd);for(uint32_t k=0;k<arg->size;k+=4)fprintf(stderr," %08x",*(const uint32_t*)((const char*)local+k));fputc('\n',stderr);}
    pthread_mutex_lock(&lock);
    int i=find(fd);rc=9;uint32_t native=0,status=UINT32_MAX;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        /* a control on the client itself needs no card and no attachment: a management client (NVML) asks RM about the
         * GPUs before it attaches to any (NV0000 GPU_QUERY_DRAIN_STATE 0x279), and RM answers that for any client */
        else if(!r||(arg->object!=r->handle&&(!root_access(r)||!r->numa_known||!o->card_known))||!(native=handle_native(r,arg->object)))rc=22;
        else{
            struct nvg_rm_control q={.client=r->handle,.object=native,.cmd=arg->cmd,.flags=arg->flags,.params=(uintptr_t)local,.size=arg->size,.status=UINT32_MAX};
            rc=root_discovery(context,o->cookie,&q);
            if(!rc&&(q.client!=r->handle||q.object!=native||q.cmd!=arg->cmd||q.params!=(uintptr_t)local||q.size!=arg->size||q.status==UINT32_MAX))rc=5;
            status=q.status;
        }
    }
    pthread_mutex_unlock(&lock);
    if(!rc&&arg->size)rc=caps_copyout(arg->params,local,arg->size);   /* RM's outputs, whatever its status (as Linux copies out) */
    if(!rc)arg->status=status;
    if(dump){fprintf(stderr,"NVG_CONTROL_DUMP out cmd=0x%x rc=%d status=0x%x",arg->cmd,rc,status);for(uint32_t k=0;k<arg->size;k+=4)fprintf(stderr," %08x",*(const uint32_t*)((const char*)local+k));fputc('\n',stderr);}
    free(local);
    static int said;
    if(__atomic_fetch_add(&said,1,__ATOMIC_RELAXED)<64)
        fprintf(stderr,"NVG_CONTROL_GENERIC cmd=0x%x object=0x%x native=0x%x size=%u rc=%d status=0x%x\n",arg->cmd,arg->object,native,arg->size,rc,status);
    return rc;
}
static int worker_dma_map_locked(struct object *o,struct nvg_dma_map *arg){
    if(o->device)return 25;
    if(!dma_map||!dma_unmap)return 95;
    if(o->root_uncertain)return 16;
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->va_native||arg->device!=r->device_guest)return 22;
    if(r->legacy_native&&arg->dma==r->legacy_guest){
        struct discovery_heap_extra *image=find_extra_heap(r,arg->memory);
        return image&&image->gl_image?gl_legacy_map_locked(o,r,image,arg):engine_map_locked(o,r,arg);
    }
    struct discovery_heap_extra *virt=find_extra_heap(r,arg->dma),*phys=find_extra_heap(r,arg->memory);
    if(!virt||!phys||!virt->virt||phys->virt){
        fprintf(stderr,"NVG_DMA_MAP_HANDLES dma=%s memory=%s\n",handle_kind(r,arg->dma),handle_kind(r,arg->memory));
        return 22;
    }
    if(virt->sparse)return worker_sparse_map_locked(o,r,virt,phys,arg);
    /* NVOS46 ordinary owned mapping: access, cache, page size and
     * shader access. Kernel CPU mapping is delegated to native RM only
     * for already mapped, owned memory with default or explicit 4 KiB page policy.
     * No P2P, fixed address or encryption overrides. */
    /* GL-E2: NVIDIA's GL maps the surface it imported (SURF_VRAM + dup) into the VA it reserved for it
     * (gl_va_profile) with the length it asked for (0x4000, the surface's bytes), which RM had rounded up to
     * the 64 KiB page. Only that: imported memory, that reservation, exactly its length, no flags. */
    const int gl_import=virt->gl_va&&phys->imported&&arg->length==virt->gl_va&&!arg->flags&&!arg->flags2;
    /* R10: several binds per VA (the first in bound_*, the rest in sparse_binds under this VA's handle), each
     * of which may be a part of it: a 4 KiB-aligned window of the memory (offset) at a place RM picks
     * or at DMA_OFFSET_FIXED (bit 15) inside this reservation. RM checks the rest (virtmemMapTo). */
    const int fixed=!!(arg->flags&0x8000u);const uint64_t vend=virt->offset+virt->size;(void)gl_import;
    if((arg->offset&4095u)||arg->offset>phys->size||arg->length>phys->size-arg->offset||
       (fixed?((arg->dma_offset&4095u)||arg->dma_offset<virt->offset||arg->dma_offset>=vend||arg->length>vend-arg->dma_offset):arg->dma_offset!=0)||
       arg->flags2>2||arg->kind||!arg->length||arg->length>virt->size||(arg->length&4095u)||
       (arg->flags&~0x40068ffbu)||(arg->flags&3u)==3||((arg->flags>>8)&15u)>6||((arg->flags>>17)&3u)==3){
        /* ENABLE_FORCE_COMPRESSED_MAP (bit 30) is accepted with either PAGE_KIND. RM 620.70.06 virtual_mem.c
         * (dmaAllocMapping) only marks the source memdesc when its kind is already compressible, and the mark only
         * changes the PTE kind of a PAGE_KIND_VIRTUAL mapping to the compressed form of that same kind; with
         * PAGE_KIND_PHYSICAL the physical kind is used unchanged. Stage 145: exportable device-local memory maps
         * with flags 0x40000200 (PHYSICAL, 64 KiB pages; native/inproc/test_import_fd). */
        fprintf(stderr,"NVG_WORKER_DMA_PROFILE_REFUSED flags=0x%x flags2=0x%x kind=0x%x length=0x%llx virt=0x%llx phys=0x%llx\n",
            arg->flags,arg->flags2,arg->kind,(unsigned long long)arg->length,(unsigned long long)virt->size,(unsigned long long)phys->size);
        return 95;
    }
    if((arg->flags&0x20u)&&(((arg->flags>>8)&15u)>1||!phys->mapping.claimed||!phys->mapping.map.io_live||!phys->mapping.map.rm_live))return 95;
    const int more=!!virt->bound_memory;unsigned slot=0;
    if(more){
        /* RM refuses an overlap itself; ours to keep is that no two binds we track share an address. */
        if(fixed&&((arg->dma_offset<virt->bound_offset+virt->bound_size&&virt->bound_offset<arg->dma_offset+arg->length)))return 16;
        for(unsigned k=0;k<SPARSE_N(r);k++){
            const struct discovery_sparse_bind *b=&r->sparse_binds[k];
            if(fixed&&b->sparse==virt->handle&&arg->dma_offset<b->offset+b->size&&b->offset<arg->dma_offset+arg->length)return 16;
        }
        if(!r->sparse_binds&&!(r->sparse_binds=calloc(DISCOVERY_SPARSE_BIND_MAX,sizeof *r->sparse_binds)))return 12;
        slot=r->sparse_hw;
        for(unsigned k=0;k<r->sparse_hw;k++)if(!r->sparse_binds[k].sparse){slot=k;break;}
        if(slot==DISCOVERY_SPARSE_BIND_MAX)return 28;
    }
    struct nvg_dma_map q={.root=r->handle,.device=r->device_native,.dma=virt->handle,.memory=phys->handle,.offset=arg->offset,
        .dma_offset=fixed?arg->dma_offset:0,.length=arg->length,.flags=arg->flags,.flags2=arg->flags2,.status=UINT32_MAX};
    int rc=dma_map(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.device!=r->device_native||q.dma!=virt->handle||q.memory!=phys->handle||
        q.offset!=arg->offset||q.length!=arg->length||q.status==UINT32_MAX))rc=5;
    if(!rc&&!q.status&&more){
        if(q.dma_offset<virt->offset||q.dma_offset>vend-q.length||(fixed&&q.dma_offset!=arg->dma_offset)||
           (q.dma_offset<virt->bound_offset+virt->bound_size&&virt->bound_offset<q.dma_offset+q.length))rc=5;
        for(unsigned k=0;k<SPARSE_N(r)&&!rc;k++){
            const struct discovery_sparse_bind *b=&r->sparse_binds[k];
            if(b->sparse==virt->handle&&q.dma_offset<b->offset+b->size&&b->offset<q.dma_offset+q.length)rc=5;
        }
        if(!rc){r->sparse_binds[slot]=(struct discovery_sparse_bind){.sparse=virt->handle,.memory=phys->handle,.offset=q.dma_offset,.size=q.length};if(slot>=r->sparse_hw)r->sparse_hw=slot+1;}
    }else if(!rc&&!q.status){
        virt->bound_memory=phys->handle;virt->bound_offset=q.dma_offset;virt->bound_size=q.length;virt->bound_phys=q.offset;
        if(q.dma_offset!=0&&(q.dma_offset<virt->offset||q.dma_offset>vend-q.length||(fixed&&q.dma_offset!=arg->dma_offset)))rc=5;
    }
    if(rc)NVG_UNCERTAIN(o);
    else{arg->status=q.status;arg->dma_offset=q.dma_offset;}
    fprintf(stderr,"NVG_WORKER_DMA_NATIVE rc=%d status=0x%x bytes=0x%llx flags=0x%x dma=0x%x memory=0x%x at=0x%llx%s\n",rc,q.status,(unsigned long long)arg->length,arg->flags,
        virt->handle,phys->handle,(unsigned long long)q.dma_offset,more?" (further bind)":"");
    return rc;
}
static int worker_dma_unmap_locked(struct object *o,struct nvg_dma_unmap *arg){
    if(o->device)return 25;
    if(!dma_map||!dma_unmap)return 95;
    if(o->root_uncertain)return 16;
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(!r||arg->device!=r->device_guest)return 22;
    if(r->legacy_native&&arg->dma==r->legacy_guest){
        for(unsigned k=0;k<r->heaps_hw;k++){
            struct discovery_heap_extra *m=&r->heaps[k];
            if(!m->handle||!m->gl_mapped||m->gl_map_offset!=arg->dma_offset||(arg->memory&&arg->memory!=m->handle))continue;
            if(arg->flags||(arg->size&&arg->size!=m->size))return 95;
            return gl_legacy_unmap(o,r,m,&arg->status);
        }
        struct discovery_engine *e=NULL;
        for(unsigned i=0;i<LT_N(r,channels)&&!e;i++)for(unsigned k=0;k<DISCOVERY_ENGINE_MAX;k++){
            struct discovery_engine *x=&r->channels[i].engines[k];
            if(r->channels[i].native&&x->native&&x->mapped&&x->map_offset==arg->dma_offset){e=x;break;}
        }
        if(!e||(arg->memory&&arg->memory!=e->guest))return 22;
        if(arg->flags||(arg->size&&arg->size!=NVG_ENGINE_MAP_BYTES))return 95;
        return engine_unmap(o,r,e,arg->size,&arg->status);
    }
    struct discovery_heap_extra *virt=find_extra_heap(r,arg->dma);
    if(virt&&virt->sparse){
        for(unsigned k=0;k<SPARSE_N(r);k++){
            struct discovery_sparse_bind *b=&r->sparse_binds[k];
            if(b->sparse!=virt->handle||b->offset!=arg->dma_offset)continue;
            if(!arg->memory&&!arg->flags&&arg->size>b->size)break;   /* a range from this bind on: below */
            if(arg->flags||(arg->memory&&arg->memory!=b->memory)||(arg->size&&arg->size!=b->size))return 95;
            int rc=sparse_unbind(o,r,virt,b,&arg->status);
            fprintf(stderr,"NVG_WORKER_SPARSE_UNBIND_NATIVE rc=%d status=0x%x offset=0x%llx\n",rc,arg->status,(unsigned long long)arg->dma_offset);
            return rc;
        }
        /* NVOS47 on a sparse reservation with no memory. In RM (620.70.06: _rmapiRmUnmapMemoryDma ->
         * serverInterUnmapInternal, virtmemUnmapFrom) a nonzero size is a range over this hDma's own mappings only:
         * hMemory is not passed down, there is no alignment or extent requirement, and a range that holds none of
         * them is NV_OK with nothing done. The ICD sends that right after reserving a DEPTH image (texture probe,
         * 13th K1, 2026-12-05: 64 KiB kind-4 reservation, then dma_offset 0x...0800 size 0x10000, for
         * Depth32Float and Depth32Float_Stencil8); the 64 KiB grid and tail checks this had refused it (95) and
         * the depth uploads that followed read back 0. What stays ours to check: no memory, no flags, a nonzero
         * size without overflow, a start inside this reservation, and (below) no bind of ours cut in two. */
        uint64_t rel=arg->dma_offset-virt->offset,end=arg->dma_offset+arg->size;
        if(arg->memory||arg->flags||!arg->size||end<arg->dma_offset||arg->dma_offset<virt->offset||rel>=virt->size){
            fprintf(stderr,"NVG_WORKER_SPARSE_UNMAP_REFUSED dma=0x%x memory=0x%x flags=0x%x offset=0x%llx size=0x%llx reservation=0x%llx+0x%llx\n",
                arg->dma,arg->memory,arg->flags,(unsigned long long)arg->dma_offset,(unsigned long long)arg->size,
                (unsigned long long)virt->offset,(unsigned long long)virt->size);
            return 95;
        }
        /* A bind only partly inside the range stays refused (EBUSY). Binds wholly inside it (the ICD's teardown
         * unmaps everything it bound in one call: eight binds, 8 MiB, observed 2026-12-04) are first unbound one by
         * one with their own memory, exactly as their single unmaps; the range then holds nothing of ours and is
         * invalidated as an unbound range. A nonzero RM status stops there and is returned. */
        for(unsigned k=0;k<SPARSE_N(r);k++){
            const struct discovery_sparse_bind *b=&r->sparse_binds[k];
            if(b->sparse==virt->handle&&arg->dma_offset<b->offset+b->size&&b->offset<arg->dma_offset+arg->size&&
               (b->offset<arg->dma_offset||b->offset+b->size>arg->dma_offset+arg->size))return 16;
        }
        unsigned unbound=0;
        for(unsigned k=0;k<SPARSE_N(r);k++){
            struct discovery_sparse_bind *b=&r->sparse_binds[k];
            if(b->sparse!=virt->handle||b->offset<arg->dma_offset||b->offset+b->size>arg->dma_offset+arg->size)continue;
            uint64_t at=b->offset;
            int rc=sparse_unbind(o,r,virt,b,&arg->status);
            fprintf(stderr,"NVG_WORKER_SPARSE_UNBIND_NATIVE rc=%d status=0x%x offset=0x%llx (range)\n",rc,arg->status,(unsigned long long)at);
            if(rc||arg->status)return rc;
            unbound++;
        }
        if(unbound)fprintf(stderr,"NVG_WORKER_SPARSE_RANGE_UNBOUND binds=%u offset=0x%llx size=0x%llx\n",unbound,(unsigned long long)arg->dma_offset,(unsigned long long)arg->size);
        struct nvg_dma_unmap q={.root=r->handle,.device=r->device_native,.dma=virt->handle,
            .dma_offset=arg->dma_offset,.size=arg->size,.status=UINT32_MAX};
        int rc=dma_unmap(context,o->cookie,&q);
        if(!rc&&(q.root!=r->handle||q.device!=r->device_native||q.dma!=virt->handle||q.memory||
            q.dma_offset!=arg->dma_offset||q.size!=arg->size||q.flags||q.status==UINT32_MAX))rc=5;
        if(rc)NVG_UNCERTAIN(o);else arg->status=q.status;
        fprintf(stderr,"NVG_WORKER_SPARSE_UNMAP_NATIVE rc=%d status=0x%x offset=0x%llx size=0x%llx\n",rc,q.status,(unsigned long long)arg->dma_offset,(unsigned long long)arg->size);
        return rc;
    }
    if(virt&&virt->virt&&!(virt->bound_memory&&arg->dma_offset==virt->bound_offset))for(unsigned k=0;k<SPARSE_N(r);k++){
        struct discovery_sparse_bind *b=&r->sparse_binds[k];   /* R10: a further bind of this VA */
        if(b->sparse!=virt->handle||b->offset!=arg->dma_offset)continue;
        if(arg->flags||(arg->memory&&arg->memory!=b->memory)||(arg->size&&arg->size!=b->size))return 95;
        return sparse_unbind(o,r,virt,b,&arg->status);
    }
    if(!virt||!virt->virt||!virt->bound_memory||(arg->memory&&virt->bound_memory!=arg->memory)||arg->dma_offset!=virt->bound_offset){
        where_heap_known("unmap",arg->root,arg->dma,arg->dma_offset);
        return 22;
    }
    if(arg->flags||(arg->size&&arg->size!=virt->bound_size))return 95;
    return unbind_extra_heap(o,r,virt,arg->size,&arg->status);
}
int nvg_vfd_dma_map(nvg_vfd fd,struct nvg_dma_map *arg){
    if(!arg)return 14;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        int extra=o->transfer_va&&arg->dma==o->transfer_va;
        uint32_t va=extra?o->transfer_va:o->virt_obj;
        uint64_t base=extra?o->transfer_base:o->virt_base,span=extra?o->transfer_va_size:o->virt_size;
        if(root_discovery)rc=worker_dma_map_locked(o,arg);
        else if(o->device)rc=25;
        else if(!dma_map)rc=95;
        else if(o->root_uncertain||(extra?o->transfer_bound:o->dma_memory))rc=16;
        else if(!va||arg->root!=o->root||arg->device!=o->device_obj||arg->dma!=va||
                !arg->memory||(extra?arg->memory!=o->transfer_obj:(arg->memory!=o->sys_obj&&arg->memory!=o->local_obj)))rc=22;
        else if(extra&&(o->channel_obj||!o->transfer_zero||o->dma_memory!=o->sys_obj))rc=22;
        else{
            int local=extra||arg->memory==o->local_obj;
            uint64_t size=extra?o->transfer_size:local?o->local_size:o->sys_size;
            uint32_t flags=local?8u:24u;
            if(!size||size>NVG_MEM_MAX||size>span||arg->offset||arg->length!=size||
               arg->flags!=flags||arg->flags2||arg->kind||arg->dma_offset)rc=95;
            else{
                struct nvg_dma_map q={.root=o->root,.device=o->device_obj,.dma=va,.memory=arg->memory,
                    .length=size,.flags=flags,.status=UINT32_MAX};
                rc=dma_map(context,o->cookie,&q);
                if(!rc&&(q.root!=o->root||q.device!=o->device_obj||q.dma!=va||q.memory!=arg->memory||
                         q.offset||q.length!=size||q.status==UINT32_MAX||
                         (!q.status&&q.dma_offset!=0&&q.dma_offset!=base)))rc=5;
                if(rc)NVG_UNCERTAIN(o);
                else{
                    if(!q.status){if(extra)o->transfer_bound=q.memory;else o->dma_memory=q.memory;}
                    arg->status=q.status;arg->dma_offset=q.dma_offset;
                }
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_dma_unmap(nvg_vfd fd,struct nvg_dma_unmap *arg){
    if(!arg)return 14;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        int extra=o->transfer_va&&arg->dma==o->transfer_va;
        uint32_t va=extra?o->transfer_va:o->virt_obj,memory=extra?o->transfer_bound:o->dma_memory;
        uint64_t base=extra?o->transfer_base:o->virt_base;
        if(root_discovery)rc=worker_dma_unmap_locked(o,arg);
        else if(o->device)rc=25;
        else if(!dma_unmap)rc=95;
        else if(o->root_uncertain||o->channel_obj||(!extra&&o->transfer_bound))rc=16;
        else if(!memory||arg->root!=o->root||arg->device!=o->device_obj||
                arg->dma!=va||arg->memory!=memory||arg->dma_offset!=base)rc=22;
        else if(arg->flags||arg->size)rc=95;
        else{
            struct nvg_dma_unmap q={.root=o->root,.device=o->device_obj,.dma=va,
                .memory=memory,.dma_offset=base,.status=UINT32_MAX};
            rc=dma_unmap(context,o->cookie,&q);
            if(!rc&&(q.root!=o->root||q.device!=o->device_obj||q.dma!=va||q.memory!=memory||
                     q.dma_offset!=base||q.status==UINT32_MAX))rc=5;
            if(rc)NVG_UNCERTAIN(o);
            else{if(!q.status){if(extra){o->transfer_bound=0;o->transfer_zero=0;}else{o->dma_memory=0;o->packet_verified=0;}}arg->status=q.status;}
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Host-only terminal worker cleanup. No arbitrary guest handle is
 * accepted: use the root recorded by this registry. No child profile. */
int nvg_vfd_worker_free_root(nvg_vfd fd){
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;struct nvg_rm_free f={0};
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        if(o->device)rc=0;
        else if(root_discovery){
            rc=o->root_uncertain?16:0;
            for(unsigned k=o->roots_hw;!rc&&k>0;k--)if(o->roots[k-1].handle){
                struct discovery_root *r=&o->roots[k-1];
                {uint32_t status=0;rc=free_discovery_tsgs(o,r,&status);if(!rc&&status)rc=5;}
                if(!rc&&r->display_native){
                    struct nvg_rm_free display={.root=r->handle,.parent=r->device_guest,.object=r->display_guest};
                    rc=free_discovery_display(o,r,&display);if(!rc&&display.status)rc=5;
                }
                if(!rc){uint32_t status=0;rc=free_extra_heaps(o,r,&status);if(!rc&&status)rc=5;}
                if(!rc&&r->heap_virtual){
                    struct nvg_rm_free heap={.root=r->handle,.parent=r->device_guest,.object=r->heap_virtual};
                    rc=free_discovery_heap(o,r,&heap);if(!rc&&heap.status)rc=5;
                }
                if(!rc&&r->heap_memory){
                    struct nvg_rm_free heap={.root=r->handle,.parent=r->device_guest,.object=r->heap_memory};
                    rc=free_discovery_heap(o,r,&heap);if(!rc&&heap.status)rc=5;
                }
                if(!rc&&r->legacy_native){
                    struct nvg_rm_free legacy={.root=r->handle,.parent=r->device_guest,.object=r->legacy_guest};
                    rc=free_discovery_legacy(o,r,&legacy);if(!rc&&legacy.status)rc=5;
                }
                if(!rc){uint32_t status=0;rc=free_xvas(o,r,&status);if(!rc&&status)rc=5;}
                if(!rc&&r->va_native){
                    struct nvg_rm_free va={.root=r->handle,.parent=r->device_guest,.object=r->va_guest};
                    rc=free_discovery_va(o,r,&va);if(!rc&&va.status)rc=5;
                }
                if(!rc&&r->subdevice_native){
                    struct nvg_rm_free sub={.root=r->handle,.parent=r->device_guest,.object=r->subdevice_guest};
                    rc=free_discovery_subdevice(o,r,&sub);if(!rc&&sub.status)rc=5;
                }
                if(!rc&&r->device_native){
                    struct nvg_rm_free child={.root=r->handle,.parent=r->handle,.object=r->device_guest};
                    rc=free_discovery_device(o,r,&child);if(!rc&&child.status)rc=5;
                }
                if(!rc){
                    struct nvg_rm_free q={.root=r->handle,.object=r->handle};
                    rc=free_discovery_root(o,&q);if(!rc&&q.status)rc=5;
                }
            }
        }
        else if(!o->root)rc=0;
        else if(gpu_info||o->root_uncertain)rc=16;
        else if(!root_free)rc=95;
        else{f.root=f.object=o->root;rc=0;}
    }
    pthread_mutex_unlock(&lock);
    if(!rc&&f.root){
        rc=nvg_vfd_root_free(fd,&f);
        if(!rc&&f.status)rc=5;
    }
    return rc;
}
static void release_object(unsigned j){
    struct object *o=&objects[j];
    if(!--o->refs){
        unsigned parent=o->parent_plus_one;
        /* Last-close fallback for an abandoned guest mapping. Explicit
         * worker teardown normally frees these before closing the root. */
        if(!o->device)for(unsigned b=0;b<o->roots_hw;b++)for(unsigned k=0;k<DISCOVERY_MAP_N(&o->roots[b]);k++){
            struct discovery_root *r=&o->roots[b];struct discovery_subres *s=mapping_at(r,k);
            if(s->map_target){uint32_t status=0;int rc=release_subres_mapping(o,r,s,0,&status);
                if(rc||status){fprintf(stderr,"NVG_MAP_TERMINAL_ERROR rc=%d status=0x%x\n",rc,status);if(s->map_target){unsigned j=s->map_target-1;s->map_target=0;release_object(j);}}
            }
        }
        /* RM frees a closed client's events; drop their event-file pins. */
        if(!o->device)for(unsigned b=0;b<o->roots_hw;b++)for(unsigned k=0;k<LT_N(&o->roots[b],events);k++)
            if(o->roots[b].events[k].native)event_unpin(&o->roots[b].events[k]);
        if(o->attach_pinned)ops.close(context,o->attach_cookie);
        ops.close(context,o->cookie);
        for(unsigned b=0;b<o->roots_hw;b++)root_tables_free(&o->roots[b]);
        if(o->roots!=empty_roots)free(o->roots);
        memset(o,0,sizeof(*o));o->roots=empty_roots;
        if(parent)release_object(parent-1);
    }
}
int nvg_vfd_close(nvg_vfd fd){
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        unsigned object=handles[i].object;
        handles[i]=(struct handle){0,0};
        release_object(object);
        rc=0;
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_shutdown(void){
    pthread_mutex_lock(&lock);
    int rc=0;
    for(int i=0;i<handles_hw;i++)if(handles[i].token){rc=16;break;}
    if(!rc){ready=0;context=NULL;version_query=NULL;card_query=NULL;device_open=NULL;index_query=NULL;register_query=NULL;root_alloc=NULL;root_free=NULL;gpu_info=NULL;root_discovery=NULL;heap_query=NULL;legacy_local_query=NULL;system_memory_query=NULL;os_descriptor_query=NULL;pmap_start=NULL;pmap_update=NULL;pmap_end=NULL;va_dup=NULL;surface_share=NULL;roundtrip=NULL;zero_memory=NULL;notifier_read=NULL;userd_read=NULL;usermode_map=NULL;packet_stage=NULL;submit_one=NULL;dma_map=NULL;dma_unmap=NULL;os_event=NULL;event_wait=NULL;memset(&ops,0,sizeof(ops));}
    pthread_mutex_unlock(&lock);return rc;
}

/* Linux OS events. ALLOC/FREE_OS_EVENT arrive on the event file itself
 * (a /dev/nvidia0 description, unregistered or registered to the control
 * that owns the client) and name an owned RM client
 * and its device. The escape is sent on that file's own reference-driver connection,
 * so RM records that connection as the event's file and nv_post_event bumps
 * its count; the fd field becomes the connection identity RM looks up. */
int nvg_vfd_enable_os_events(nvg_os_event_fn fn,nvg_event_wait_fn wait){
    pthread_mutex_lock(&lock);
    int rc=(!ready||!root_discovery||!register_query||!index_query||!fn||!wait)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&(os_event||event_wait))rc=16;
    if(!rc){os_event=fn;event_wait=wait;}
    pthread_mutex_unlock(&lock);return rc;
}
static struct discovery_root *event_root(uint32_t client,struct object **owner){
    for(unsigned j=0;j<objects_hw;j++){
        struct object *o=&objects[j];
        if(!o->refs||o->device)continue;
        struct discovery_root *r=find_discovery_root(o,client);
        if(r){*owner=o;return r;}
    }
    return NULL;
}
int nvg_vfd_os_event(nvg_vfd fd,int guest_fd,int release,struct nvg_os_event *arg){
    if(!arg)return 14;
    /* The event file registers itself: Linux ICDs pass the fd of the file the
     * ioctl is issued on. Any other descriptor is refused. */
    if(guest_fd<0||(uint32_t)guest_fd!=arg->fd)return 22;
    pthread_mutex_lock(&lock);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        unsigned j=handles[i].object;
        struct object *d=&objects[j],*o=NULL;
        struct discovery_root *r=event_root(arg->client,&o);
        if(!d->device)rc=25;
        else if(!os_event||!event_wait||!index_query)rc=95;
        else if(release?!d->event_registered:d->event_registered)rc=release?22:16;
        else if(release&&(arg->client!=d->event_client||arg->device!=d->event_device))rc=22;
        else if(release&&d->event_objects)rc=16;   /* NV01_EVENT_OS_EVENT objects still name this file */
        /* Linux RM reads only hClient here (osapi.c NV_ESC_ALLOC_OS_EVENT -> allocate_os_event(hClient, nvfp, fd));
         * hDevice is ignored. libcuda names its subdevice, the Vulkan ICD its device: either must be this client's
         * own, and the native call always names the owned native device. */
        else if(!r||o->root_uncertain||!root_access(r)||!r->device_native||
                (arg->device!=r->device_guest&&(!r->subdevice_native||arg->device!=r->subdevice_guest))){
            fprintf(stderr,"NVG_OS_EVENT_ROOT_REFUSED client=0x%x device=0x%x root=%d uncertain=%d access=%d device_native=0x%x device_guest=0x%x\n",
                    arg->client,arg->device,!!r,r?o->root_uncertain:-1,r?root_access(r):-1,r?r->device_native:0,r?r->device_guest:0);
            rc=22;
        }
        /* Linux ICDs register the event file to their control file before
         * ALLOC_OS_EVENT. It must then be registered to the control that
         * owns the client; an unregistered file is its own event file. */
        else if((d->parent_plus_one||d->registration_confirmed)&&
                (!d->registration_confirmed||d->parent_plus_one!=(unsigned)(o-objects)+1)){
            fprintf(stderr,"NVG_OS_EVENT_FILE_REFUSED registered=%d parent=%u owner=%u\n",
                    d->registration_confirmed,d->parent_plus_one,(unsigned)(o-objects)+1);
            rc=22;
        }
        else{
            uint32_t index=0;
            rc=index_query(context,d->cookie,&index);
            if(!rc&&index>INT32_MAX)rc=5;
            uint64_t now=0;
            if(!rc&&!release)rc=event_wait(context,d->cookie,0,0,&now);
            if(!rc){
                uint32_t cmd=release?NVG_ESC_FREE_OS_EVENT:NVG_ESC_ALLOC_OS_EVENT;
                struct nvg_os_event q={.client=r->handle,.device=r->device_native,.fd=index,.status=UINT32_MAX};
                rc=os_event(context,d->cookie,cmd,&q);
                if(!rc&&(q.client!=r->handle||q.device!=r->device_native||q.fd!=index||q.status==UINT32_MAX))rc=5;
                if(rc)NVG_UNCERTAIN(o);
                else{
                    arg->status=q.status;
                    if(!q.status){
                        if(release){d->event_registered=0;d->event_client=d->event_device=d->event_index=d->event_seen=0;}
                        else{d->event_registered=1;d->event_client=arg->client;d->event_device=arg->device;d->event_index=index;d->event_seen=(uint32_t)now;}
                    }
                }
                fprintf(stderr,"NVG_OS_EVENT_NATIVE op=%s rc=%d status=0x%x index=%u\n",release?"free":"alloc",rc,q.status,index);
            }
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}
/* Linux dataless OS-event readiness: a device file is readable once its
 * connection's RM event count moved past what this file last reported;
 * reporting consumes it (nvfp->dataless_event_pending). Every polled file
 * must be a registered event file. Sleeps happen in the reference driver's selector 6
 * without the registry lock, with the object pinned. Nothing is synthesized:
 * readiness comes only from the kernel count. */
#define NVG_EVENT_BACKOFF_US 2000u
static int64_t event_now_us(void){
    struct timespec t;if(clock_gettime(CLOCK_MONOTONIC,&t))return -1;
    return (int64_t)t.tv_sec*1000000+t.tv_nsec/1000;
}
/* poll's per-call scratch, one per thread, grown to the largest n it has seen (no fixed count; a large stack array
 * would not fit a guest thread's stack) */
static int poll_scratch(unsigned n,unsigned **obj,uint32_t **snap,unsigned char **consume){
    static _Thread_local unsigned *o_;static _Thread_local uint32_t *s_;static _Thread_local unsigned char *c_;static _Thread_local unsigned cap_;
    if(n>cap_){
        unsigned *o=realloc(o_,n*sizeof *o);if(!o)return 12;o_=o;
        uint32_t *s=realloc(s_,n*sizeof *s);if(!s)return 12;s_=s;
        unsigned char *c=realloc(c_,n);if(!c)return 12;c_=c;cap_=n;
    }
    *obj=o_;*snap=s_;*consume=c_;return 0;
}
int nvg_vfd_event_poll(const nvg_vfd *fds,const int16_t *events,int16_t *revents,unsigned n,int timeout_ms,int *count){
    if(!n||n>HANDLE_MAX||!fds||!events||!revents||!count)return 22;
    *count=0;
    int64_t start=event_now_us(),deadline=-1;
    if(start<0)return 5;
    if(timeout_ms>0)deadline=start+(int64_t)timeout_ms*1000;
    for(;;){
        pthread_mutex_lock(&lock);
        int rc=0,ready_count=0;unsigned pin=OBJECT_MAX;uintptr_t cookie=0;uint32_t seen=0;
        /* the objects this call sampled, at most n (<= HANDLE_MAX): per-call scratch, not per-object arrays (32 KiB + 16 KiB
         * zeroed under the lock on every pass of every poll: the bzero K1 12-dic's sample of the completion path showed) */
        unsigned *obj,nobj=0;uint32_t *snapshot;unsigned char *consume;
        if(poll_scratch(n,&obj,&snapshot,&consume)){pthread_mutex_unlock(&lock);return 12;}
        for(unsigned k=0;k<n;k++){revents[k]=0;}
        for(unsigned k=0;k<n&&!rc;k++){
            revents[k]=0;
            int i=find(fds[k]);
            if(!ready||i<0){revents[k]=32;ready_count++;continue;}
            unsigned j=handles[i].object;
            struct object *d=&objects[j];
            if(!d->device||!d->event_registered||!event_wait){rc=95;break;}
            unsigned m=0;while(m<nobj&&obj[m]!=j)m++;
            if(m==nobj){
                uint64_t now=0;rc=event_wait(context,d->cookie,d->event_seen,0,&now);
                if(rc)break;
                obj[m]=j;snapshot[m]=(uint32_t)now;consume[m]=0;nobj++;
            }
            if(snapshot[m]!=d->event_seen&&(events[k]&(NVG_POLLIN|NVG_POLLPRI))){
                revents[k]=events[k]&(NVG_POLLIN|NVG_POLLPRI);consume[m]=1;ready_count++;
            }
            if(pin==OBJECT_MAX&&(events[k]&(NVG_POLLIN|NVG_POLLPRI))){pin=j;cookie=d->cookie;seen=d->event_seen;}
        }
        /* Commit observations only after the entire set has been validated.
         * Duplicate descriptors and aliases see the same count transition. */
        if(!rc)for(unsigned m=0;m<nobj;m++)if(consume[m])objects[obj[m]].event_seen=snapshot[m];
        if(rc||ready_count||!timeout_ms){pthread_mutex_unlock(&lock);if(!rc)*count=ready_count;return rc;}
        int64_t now_us=event_now_us();
        if(now_us<0){pthread_mutex_unlock(&lock);return 5;}
        if(deadline>=0&&now_us>=deadline){pthread_mutex_unlock(&lock);return 0;}
        uint64_t slice=n==1?NVG_EVENT_WAIT_MAX_US:2000u;
        if(deadline>=0&&(uint64_t)(deadline-now_us)<slice)slice=(uint64_t)(deadline-now_us);
        if(pin==OBJECT_MAX){
            pthread_mutex_unlock(&lock);
            struct timespec delay={.tv_sec=(time_t)(slice/1000000),.tv_nsec=(long)((slice%1000000)*1000)};
            if(nanosleep(&delay,NULL))return 4;
            continue;
        }
        objects[pin].refs++;
        pthread_mutex_unlock(&lock);
        uint64_t out=0;
        rc=event_wait(context,cookie,seen,(uint32_t)slice,&out);
        pthread_mutex_lock(&lock);release_object(pin);pthread_mutex_unlock(&lock);
        if(rc)return rc;
        /* reference-driver selector 6: CAPPED (5) cannot sleep; ABORTED (6) is
         * interruption; SPURIOUS (7) is not readiness. Back off on the
         * former/latter instead of looping at full CPU speed: a real pause of
         * NVG_EVENT_BACKOFF_US (milliseconds scale), never longer than the
         * slice nor past the caller's deadline. All values are in us. */
        unsigned reason=(unsigned)((out>>32)&0xffu);
        if(reason==6&&(uint32_t)out==seen)return 4;
        if((reason==5||reason==7)&&(uint32_t)out==seen){
            uint64_t pause=slice<NVG_EVENT_BACKOFF_US?slice:NVG_EVENT_BACKOFF_US;
            if(deadline>=0){
                int64_t t=event_now_us();
                if(t<0)return 5;
                if(t>=deadline)continue;
                if((uint64_t)(deadline-t)<pause)pause=(uint64_t)(deadline-t);
            }
            struct timespec delay={.tv_sec=(time_t)(pause/1000000),.tv_nsec=(long)((pause%1000000)*1000)};
            if(nanosleep(&delay,NULL))return 4;
        }
    }
}

/* NV01_EVENT_OS_EVENT (class 0x79, or NV01_EVENT 0x5 with hClass 0x79) on
 * an owned control. The parent is the
 * client's subdevice, an owned channel or any other object of the client (RM decides which take events);
 * hSrcResource is zero or the parent. data
 * names a guest event file that holds an OS event for the same client and is
 * replaced by that file's reference-driver identity. The file is pinned until the RM
 * object is freed. RM status is preserved. */
int nvg_vfd_alloc_event(nvg_vfd ctl,nvg_vfd file,struct nvg_rm_alloc *arg,uint64_t data){
    if(!arg)return 14;
    if((arg->cls!=NVG_RM_OS_EVENT&&arg->cls!=NVG_RM_EVENT)||arg->size!=sizeof(struct nvg_rm_event_params)||!arg->params)return 95;
    struct nvg_rm_event_params p;memcpy(&p,(const void*)(uintptr_t)arg->params,sizeof(p));
    if(p.client!=arg->root||(p.resource&&p.resource!=arg->parent)||p.cls!=NVG_RM_OS_EVENT||p.data!=data||
       (p.index&~(NVG_RM_EVENT_FLAGS|(NVG_RM_EVENT_INDEX_MAX-1))))return 95;
    pthread_mutex_lock(&lock);
    int i=find(ctl),f=find(file),rc=9;
    if(ready&&i>=0&&f>=0){
        struct object *o=&objects[handles[i].object],*d=&objects[handles[f].object];
        /* Linux ICDs issue it on a device file registered to the control
         * that owns the client (often the event file itself). */
        int via_device=o->device&&o->registration_confirmed&&o->parent_plus_one;
        if(via_device)o=&objects[o->parent_plus_one-1];
        struct discovery_root *r=find_discovery_root(o,arg->root);
        uint32_t parent_native=0;
        if(r&&r->subdevice_native&&arg->parent==r->subdevice_guest)parent_native=r->subdevice_native;
        else if(r){
            struct discovery_channel *c=worker_find_channel(r,arg->parent);
            if(c)parent_native=c->native;
            /* GF100_DISP_SW (0x9072) per-head objects: vblank notification. */
            else for(unsigned x=0;x<LT_N(r,channels)&&!parent_native;x++)for(unsigned y=0;y<DISCOVERY_ENGINE_MAX;y++){
                struct discovery_engine *g=&r->channels[x].engines[y];
                if(r->channels[x].native&&g->native&&g->guest==arg->parent&&g->cls==0x9072u){parent_native=g->native;break;}
            }
            /* any other object of this root RM can hang an event on (libcuda, cuc18: its compute object, index
             * 0x30000001): RM decides whether that object takes that notifier */
            if(!parent_native)parent_native=handle_native(r,arg->parent);
        }
        unsigned k=r?LT_SLOT(r,events,native,DISCOVERY_EVENT_MAX):DISCOVERY_EVENT_MAX;
        if(o->device||!d->device)rc=25;
        else if(o->root_uncertain)rc=16;
        else if(!root_discovery||!r||!root_access(r)||!parent_native||!arg->object||root_guest_used(r,arg->object))rc=22;
        else if(!d->event_registered||d->event_client!=arg->root){
            fprintf(stderr,"NVG_RM_EVENT_FILE_REFUSED registered=%d client_match=%d\n",d->event_registered,d->event_client==arg->root);
            rc=22;
        }
        else if(k==DISCOVERY_EVENT_MAX)rc=28;
        else{
            struct nvg_rm_event_params n={.client=r->handle,.resource=p.resource?parent_native:0,.cls=NVG_RM_OS_EVENT,.index=p.index,.data=d->event_index};
            struct nvg_rm_alloc q={.object=arg->object,.root=r->handle,.parent=parent_native,.cls=arg->cls,.params=(uintptr_t)&n,.size=sizeof(n),.status=UINT32_MAX};
            rc=root_alloc(context,o->cookie,&q);
            if(!rc&&(q.root!=r->handle||q.parent!=parent_native||q.cls!=arg->cls||q.params!=(uintptr_t)&n||
               q.size!=sizeof(n)||q.status==UINT32_MAX||(!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
            if(rc)NVG_UNCERTAIN(o);
            else{
                arg->status=q.status;
                if(!q.status){
                    unsigned j=handles[f].object;
                    r->events[k]=(struct discovery_event){.guest=arg->object,.native=q.object,.parent_guest=arg->parent,.parent_native=parent_native,.index=p.index&(NVG_RM_EVENT_INDEX_MAX-1),.file=j+1};
                    objects[j].refs++;objects[j].event_objects++;
                }
            }
            fprintf(stderr,"NVG_RM_EVENT_NATIVE class=0x%x rc=%d status=0x%x index=0x%x parent=%s via=%s file_index=%u\n",
                    arg->cls,rc,q.status,p.index,parent_native==r->subdevice_native?"subdevice":worker_find_channel(r,arg->parent)?"channel":"object",via_device?"device":"control",d->event_index);
        }
    }
    pthread_mutex_unlock(&lock);return rc;
}

/* Stage 144: read-only census of every live tracked object, for the
 * repeated VkDevice create/destroy gate. It only counts registry entries;
 * it never frees, forwards or invents RM state. */
int nvg_vfd_census(struct nvg_vfd_census *out){
    if(!out)return 22;
    memset(out,0,sizeof(*out));
    pthread_mutex_lock(&lock);
    for(int i=0;i<handles_hw;i++)if(handles[i].token)out->handles++;
    for(unsigned j=0;j<objects_hw;j++){
        const struct object *o=&objects[j];
        if(!o->refs)continue;
        out->objects++;
        if(o->root_uncertain)out->uncertain++;
        for(unsigned b=0;b<o->roots_hw;b++){
            const struct discovery_root *r=&o->roots[b];
            if(!r->handle)continue;
            out->roots++;
            if(r->device_native)out->devices++;
            if(r->subdevice_native)out->subdevices++;
            if(r->va_native)out->vaspaces++;
            for(unsigned k=0;k<LT_N(r,xva);k++)if(r->xva[k].native)out->vaspaces++;
            if(r->legacy_native||r->display_native||r->regmem_native||r->fbmem_native||r->heap_memory||r->heap_virtual)out->fixed++;
            for(unsigned k=0;k<DISCOVERY_SUBRES_MAX;k++)if(r->subres[k].native)out->subres++;
            for(unsigned k=0;k<r->heaps_hw;k++)if(r->heaps[k].handle)out->heaps++;
            for(unsigned k=0;k<SPARSE_N(r);k++)if(r->sparse_binds[k].sparse)out->sparse_binds++;
            for(unsigned k=0;k<LT_N(r,tsg);k++)if(r->tsg[k].native){out->tsgs++;for(unsigned c=0;c<DISCOVERY_CTX_MAX;c++)if(r->tsg[k].ctx_native[c])out->contexts++;}
            for(unsigned k=0;k<LT_N(r,channels);k++)if(r->channels[k].native){out->channels++;for(unsigned e=0;e<DISCOVERY_ENGINE_MAX;e++)if(r->channels[k].engines[e].native)out->engines++;}
            for(unsigned k=0;k<LT_N(r,sems);k++)if(r->sems[k].native)out->semaphores++;
            for(unsigned k=0;k<LT_N(r,notifiers);k++)if(r->notifiers[k].native)out->notifiers++;
            for(unsigned k=0;k<LT_N(r,released_notifiers);k++)if(r->released_notifiers[k])out->released_notifiers++;
            for(unsigned k=0;k<LT_N(r,events);k++)if(r->events[k].native)out->events++;
            for(unsigned k=0;k<LT_N(r,mappers);k++)if(r->mappers[k].native)out->mappers++;
        }
    }
    pthread_mutex_unlock(&lock);
    return 0;
}

/* --- nvidia-uvm's RM handles (guest_entry.c) ---------------------------------------------------------------------
 * A UVM ioctl names RM objects by the guest's handles; nvidia-uvm passes them to RM in this same process's client. The
 * client handle is shared by guest and RM; object handles are translated here through tracked ownership only, never
 * guessed: a handle that is not a live object of that kind in that client, owned by this process, is refused. */
static struct discovery_root *uvm_root(uint32_t client){
    struct discovery_root *found=NULL;unsigned matches=0;
    for(unsigned k=0;k<objects_hw;k++)if(objects[k].refs&&!objects[k].device&&!objects[k].root_uncertain){
        struct discovery_root *r=find_discovery_root(&objects[k],client);
        if(r&&root_access(r)&&r->device_native&&r->subdevice_native){found=r;matches++;}
    }
    return matches==1?found:NULL;
}
int nvg_vfd_uvm_client(uint32_t client){
    pthread_mutex_lock(&lock);
    int rc=client&&uvm_root(client)?0:22;
    pthread_mutex_unlock(&lock);return rc;
}
/* The one client of this process that holds nvidia-uvm's VA space with its Device and Subdevice. */
int nvg_vfd_uvm_sole_client(uint32_t *client){
    pthread_mutex_lock(&lock);
    uint32_t found=0;unsigned matches=0;
    for(unsigned k=0;k<objects_hw;k++)if(objects[k].refs&&!objects[k].device&&!objects[k].root_uncertain)
        for(unsigned j=0;j<objects[k].roots_hw;j++){
            const struct discovery_root *r=&objects[k].roots[j];
            if(r->handle&&root_access(r)&&r->device_native&&r->subdevice_native&&r->va_native&&r->va_uvm){found=r->handle;matches++;}
        }
    int rc=matches==1&&uvm_root(found)?0:22;
    if(!rc)*client=found;
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_uvm_object(uint32_t client,int kind,uint32_t guest,uint32_t *native){
    pthread_mutex_lock(&lock);
    struct discovery_root *r=guest?uvm_root(client):NULL;
    int rc=22;
    if(r)switch(kind){
        case NVG_UVM_OBJ_VASPACE:
            if(r->va_native&&r->va_uvm&&guest==r->va_guest){*native=r->va_native;rc=0;}
            break;
        case NVG_UVM_OBJ_CHANNEL:
            for(unsigned i=0;i<LT_N(r,channels);i++)
                if(r->channels[i].native&&r->channels[i].guest==guest){*native=r->channels[i].native;rc=0;break;}
            break;
        case NVG_UVM_OBJ_MEMORY:
            /* physical memory the root owns (heap handles are the same for guest and RM); never a virtual or sparse
             * reservation */
            for(unsigned k=0;k<r->heaps_hw;k++)
                if(r->heaps[k].handle==guest&&!r->heaps[k].virt&&!r->heaps[k].sparse){*native=guest;rc=0;break;}
            break;
        default:break;
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_vfd_uvm_heap_at(uint32_t client,uint64_t va,uint64_t bytes,uint32_t *memory,uint64_t *offset){
    pthread_mutex_lock(&lock);
    struct discovery_root *r=uvm_root(client);struct discovery_heap_extra *h=r?uvm_heap_at(r,va,bytes,offset):NULL;
    if(h)*memory=h->handle;
    pthread_mutex_unlock(&lock);return h?0:22;
}
void nvg_vfd_uvm_va_registered(uint32_t client,uint32_t guest,uint64_t serial){
    pthread_mutex_lock(&lock);
    struct discovery_root *r=uvm_root(client);
    if(r&&r->va_uvm&&r->va_guest==guest)r->va_uvm_serial=serial;
    pthread_mutex_unlock(&lock);
}
void nvg_vfd_uvm_va_unregistered(uint64_t serial){
    pthread_mutex_lock(&lock);
    for(unsigned k=0;k<objects_hw;k++)if(objects[k].refs)
        for(unsigned j=0;j<objects[k].roots_hw;j++)
            if(objects[k].roots[j].va_uvm_serial==serial)objects[k].roots[j].va_uvm_serial=0;
    pthread_mutex_unlock(&lock);
}
