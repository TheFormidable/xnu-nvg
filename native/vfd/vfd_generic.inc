/* Part of native/vfd.c (audit PC11: vfd.c split by phase). Included once, from vfd.c only:
 * it shares vfd.c's static state and is not a translation unit of its own. */
int nvg_vfd_usermode_probe(nvg_vfd fd,struct nvg_map_result *out){
    if(!out)return 14;
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* No channel exists during the write/remap/clear proof. */
int nvg_vfd_enable_packet_probe(nvg_packet_fn fn){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=(!ready||!zero_memory||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&packet_stage)rc=16;
    if(!rc)packet_stage=fn;
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_packet_probe(nvg_vfd fd,struct nvg_map_result *out){
    if(!out)return 14;
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Host-only one-shot experiment, only after successful empty scheduling.
 * A timeout is an observation, not transport ambiguity: caller disables
 * and destroys the channel without retrying. */
int nvg_vfd_enable_submit_probe(nvg_submit_fn fn){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=(!ready||!packet_stage||!usermode_map||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&submit_one)rc=16;
    if(!rc)submit_one=fn;
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_submit_probe(nvg_vfd fd,unsigned count,struct nvg_submit_result *out){
    if(!nvg_submit_waves(count))return 22;
    if(!out)return 14;
    nvg_lock_timed(&lock,&lock_wait);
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
                else if(!rc&&(!ce.class_engine||!NVG_IS_COPY(ce.class_id))){result.expected=count;result.phase=8;result.failure=12;result.reserved=ce.class_id;}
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
static int memory_probe(nvg_vfd fd,uint32_t memory,struct nvg_map_result *out,int zero){
    if(!out)return 14;
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
/* NVOS46, and again with 64 KiB pages when RM refused a default-page-size bind whose length is no multiple of 2 MiB: at a
 * virtual address on 2 MiB RM takes 2 MiB pages for 2 MiB-backed memory (NVGA's surfaces), runs past the block and answers
 * 0x1f (gpu_vaspace.c vaHi <= end); the range stays unbacked and reads black (22-dic, WindowServer, 1080p planes,
 * 0x7f0000). Only a bind that had already failed is asked again. */
static int dma_map_fit(uintptr_t cookie,struct nvg_dma_map *q){
    const struct nvg_dma_map in=*q;
    int rc=dma_map(context,cookie,q);
    if(!rc&&q->status==0x1fu&&!((in.flags>>8)&15u)&&(in.length&0x1fffffu)){
        *q=in;q->flags|=0x200u;
        rc=dma_map(context,cookie,q);
        fprintf(stderr,"NVG_WORKER_MAP_BIG_PAGE rc=%d status=0x%x bytes=0x%llx\n",rc,q->status,(unsigned long long)in.length);
    }
    return rc;
}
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
    /* PAGE_KIND_OVERRIDE (bit 19) and kindOverride go to RM, which checks the kind (virtual_mem.c FB_IS_KIND_SUPPORTED) */
    int fixed=(arg->flags&0x8000u)!=0;
    unsigned page=(arg->flags>>8)&15u;
    /* GL-E2, glBufferStorageMemEXT / glTexStorageMem2DEXT: GL binds the imported surface at the start of the object's own sparse VA
     * (gl_sparse_va_profile) with exactly the surface's bytes (0x4000, not whole 64 KiB) and PAGE_KIND_VIRTUAL. */
    const int gl=sp->gl_sparse&&phys->imported&&arg->length==phys->imported&&arg->flags==8u&&!arg->offset&&!arg->dma_offset;
    if((arg->offset&65535u)||arg->offset>=phys->size||arg->flags2>2||!arg->length||(!gl&&(arg->length&65535u))||
       arg->length>phys->size-arg->offset||
       (arg->flags&~0x40088f0bu)||(arg->flags&3u)==3||page==1||page==3||page>6||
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
        .offset=arg->offset,.length=arg->length,.flags=dma_flags_for(phys,arg->flags),.flags2=arg->flags2,.kind=arg->kind,.dma_offset=arg->dma_offset,.status=UINT32_MAX};
    int rc=dma_map_fit(o->cookie,&q);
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
/* Compute objects are NVOS46-mapped into the client's
 * legacy virtual object: one 4 KiB window per object, RM-chosen offset,
 * default flags. RM resolves what the object exposes; status preserved. */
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
    if(!e||!NVG_IS_COMPUTE(e->cls))return 22;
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
    /* The video libraries' clients (no VA space of their own) also map parts of a buffer, several at once. */
    const int parts=!own_va(r)&&!m->gl_image;
    if((arg->offset&&!parts)||!arg->length||arg->flags2||arg->kind||arg->dma_offset)return 95;
    /* NVENC's client, with no VA space of its own, as observed: its buffer from the start, plain (0,
     * CUDA's video memory), with 4 KiB pages (0x100) or cache snoop too (0x110, system memory). RM chooses the GPU VA. */
    if(m->gl_image){if(arg->length!=m->size||arg->flags)return 95;}
    else if(arg->offset>=m->size||arg->length>m->size-arg->offset||(arg->flags&~0x110u))return 95;   /* any length, as asked (0xb0): RM maps whole pages */
    if(m->gl_mapped&&(!parts||m->n_more==NVG_LEGACY_MAPS_MORE))return 16;
    struct nvg_dma_map q={.root=r->handle,.device=r->device_native,.dma=r->legacy_native,.memory=m->handle,
        .offset=arg->offset,.length=arg->length,.flags=arg->flags,.status=UINT32_MAX};
    int rc=dma_map(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.device!=r->device_native||q.dma!=r->legacy_native||q.memory!=m->handle||
        q.offset!=arg->offset||q.length!=arg->length||q.status==UINT32_MAX))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{
        if(!q.status){
            if(!m->gl_mapped){m->gl_mapped=1;m->gl_map_offset=q.dma_offset;m->bound_size=arg->length;}
            else{m->more[m->n_more].at=q.dma_offset;m->more[m->n_more++].size=arg->length;}
        }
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
/* a handle this root has no object for (never made here, or freed): RM answers an NVOS00 free or NVOS47 unmap naming
 * it with NV_ERR_OBJECT_NOT_FOUND in the status (resserv clientGetResourceRef), not with an ioctl failure. The ICD,
 * evicting under VRAM pressure, unmaps and frees a context DMA it has just freed (No Man's Sky, reinicio19: errno 22
 * there, then a NULL read in the driver). */
static int handle_unknown(struct discovery_root *r,uint32_t h){
    if(!h||h==r->handle||strcmp(handle_kind(r,h),"unknown"))return 0;
    for(unsigned k=0;k<LT_N(r,generic);k++)if(r->generic[k].native&&r->generic[k].guest==h)return 0;
    return 1;
}
/* R2/R3: RM's name for a guest handle of this root, by the same tables as handle_kind; 0 when it names nothing this
 * root owns. Heap memory and the client are the same name in both namespaces. */
static uint32_t handle_native(struct discovery_root *r,uint32_t h){
    if(!h)return 0;
    if(h==r->handle)return r->handle;
    struct discovery_heap_extra *x=find_extra_heap(r,h);
    if(x)return x->handle;
    if(r->legacy_native&&h==r->legacy_guest)return r->legacy_native;
    if(h&&r->va_native&&h==r->va_guest)return r->va_native;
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
 * checks privilege, size and contents. A handle inside the parameters stays the guest's name, which since PA6 is
 * also RM's name for that object (vfd asks RM for the guest's hObjectNew), as on Linux; RM checks it. Nested pointers are never followed by the kext (RMT R3). Out: the OS_UNIX interface (0x3d),
 * whose parameters carry descriptors: a guest fd number could name another connection. */
#define NVG_GENERIC_PARAMS_MAX (2u*1024u*1024u)   /* RM's own bound (param_copy.h RMAPI_PARAM_COPY_MAX_PARAMS_SIZE); NVML's power controls pass 64 KiB */
static int generic_control(nvg_vfd fd,struct nvg_rm_control *arg){
    /* kept refused on purpose: RC watchdog hard disable (0x2080220a) blocks the other clients' enables */
    if(arg->cmd==0x2080220au)return 95;
    /* Two OS_UNIX controls carry no descriptor and go to RM (libnvoptix, ox2): MEMACCT_GET_IMPL (0x3d0f), and
     * MEMACCT_GET_LIMITS (0x3d0e) when its cgroupFd is -1, RM's "current process"; with a real fd it stays refused. */
    const int memacct=arg->cmd==0x3d0fu||arg->cmd==0x3d0eu;
    if(((arg->cmd&0xffffff00u)==0x3d00u&&!memacct)   /* NV0000 OS_UNIX only (0x3dxx), not a 0x3d category of another class */||arg->size>NVG_GENERIC_PARAMS_MAX||(arg->size&&!arg->params)||(!arg->size&&arg->params))return 95;
    void *local=arg->size?calloc(1,arg->size):NULL;
    if(arg->size&&!local)return 12;
    int rc=arg->size?caps_copyin(local,arg->params,arg->size):0;
    if(!rc&&arg->cmd==0x3d0eu&&(arg->size<4||*(const int32_t *)local!=-1))rc=95;
    if(rc){free(local);return rc;}
    /* NVG_CONTROL_DUMP (diagnostics): the parameters of small generic controls before and after RM */
    const int dump=arg->size&&arg->size<=64&&getenv("NVG_CONTROL_DUMP");
    if(dump){fprintf(stderr,"NVG_CONTROL_DUMP in  cmd=0x%x",arg->cmd);for(uint32_t k=0;k<arg->size;k+=4)fprintf(stderr," %08x",*(const uint32_t*)((const char*)local+k));fputc('\n',stderr);}
    nvg_lock_timed(&lock,&lock_wait);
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
            /* PA5: RM is not called under vfd's lock (sondas: waits of 15-29 ms behind another thread's RM call). The
             * object is pinned so its connection stays open; RM itself checks the handles, as on Linux. */
            const uint32_t client=r->handle;const uintptr_t cookie=o->cookie;const unsigned j=(unsigned)(o-objects);
            o->refs++;
            nvg_lock_release(&lock,&lock_wait);
            struct nvg_rm_control q={.client=client,.object=native,.cmd=arg->cmd,.flags=arg->flags,.params=(uintptr_t)local,.size=arg->size,.status=UINT32_MAX};
            rc=root_discovery(context,cookie,&q);
            if(!rc&&(q.client!=client||q.object!=native||q.cmd!=arg->cmd||q.params!=(uintptr_t)local||q.size!=arg->size||q.status==UINT32_MAX))rc=5;
            status=q.status;
            nvg_lock_timed(&lock,&lock_wait);
            release_object(j);
        }
    }
    nvg_lock_release(&lock,&lock_wait);
    if(!rc&&arg->size)rc=caps_copyout(arg->params,local,arg->size);   /* RM's outputs, whatever its status (as Linux copies out) */
    if(!rc)arg->status=status;
    if(dump){fprintf(stderr,"NVG_CONTROL_DUMP out cmd=0x%x rc=%d status=0x%x",arg->cmd,rc,status);for(uint32_t k=0;k<arg->size;k+=4)fprintf(stderr," %08x",*(const uint32_t*)((const char*)local+k));fputc('\n',stderr);}
    free(local);
    static int said;
    if(__atomic_fetch_add(&said,1,__ATOMIC_RELAXED)<64)
        fprintf(stderr,"NVG_CONTROL_GENERIC cmd=0x%x object=0x%x native=0x%x size=%u rc=%d status=0x%x\n",arg->cmd,arg->object,native,arg->size,rc,status);
    return rc;
}
/* NVOS46/47 name the Device, or (NVENC's default-VA client) its Subdevice: one GPU, so the same mapping. */
static int dma_device_ok(const struct discovery_root *r,uint32_t h){
    return h==r->device_guest||(r->va_default&&r->subdevice_native&&h==r->subdevice_guest);
}
static int worker_dma_map_locked(struct object *o,struct nvg_dma_map *arg){
    if(o->device)return 25;
    if(!dma_map||!dma_unmap)return 95;
    if(o->root_uncertain)return 16;
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(!r||!root_access(r)||!r->numa_known||!o->card_known||!dma_device_ok(r,arg->device)||
       (!r->va_native&&!(r->legacy_native&&arg->dma==r->legacy_guest)))return 22;
    if(r->legacy_native&&arg->dma==r->legacy_guest){
        struct discovery_heap_extra *image=find_extra_heap(r,arg->memory);
        return image&&(image->gl_image||(!own_va(r)&&!image->virt&&arg->dma==r->legacy_guest))?gl_legacy_map_locked(o,r,image,arg):engine_map_locked(o,r,arg);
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
       arg->flags2>2||!arg->length||arg->length>virt->size||(arg->length&4095u)||
       (arg->flags&~0x400e8ffbu)||(arg->flags&3u)==3||((arg->flags>>8)&15u)>6||((arg->flags>>17)&3u)==3){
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
        .dma_offset=fixed?arg->dma_offset:0,.length=arg->length,.flags=dma_flags_for(phys,arg->flags),.flags2=arg->flags2,.kind=arg->kind,.status=UINT32_MAX};
    int rc=dma_map_fit(o->cookie,&q);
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
/* NVOS47 with no memory and size 0 is "the whole mapping that starts at this offset" (nvos.h). RM 620.85.02
 * (rs_server.c serverInterUnmapInternal) finds it by the offset alone, whatever memory it maps, and answers
 * NV_ERR_OBJECT_NOT_FOUND when none starts there. The ICD sends it for a mapping that is already gone (its memory
 * or its channel freed first) when it tears down a lost device (WindowServer on reinicio30: refused here with
 * EINVAL). Nothing of ours starts at that offset, so RM is asked as the guest asked and its answer goes back. */
static int unmap_untracked(struct object *o,struct discovery_root *r,uint32_t dma_native,struct nvg_dma_unmap *arg){
    struct nvg_dma_unmap q={.root=r->handle,.device=r->device_native,.dma=dma_native,.dma_offset=arg->dma_offset,.status=UINT32_MAX};
    int rc=dma_unmap(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.device!=r->device_native||q.dma!=dma_native||q.memory||
        q.dma_offset!=arg->dma_offset||q.size||q.flags||q.status==UINT32_MAX))rc=5;
    if(rc)NVG_UNCERTAIN(o);else arg->status=q.status;
    fprintf(stderr,"NVG_DMA_UNMAP_UNTRACKED dma=0x%x at=0x%llx rc=%d status=0x%x\n",arg->dma,(unsigned long long)arg->dma_offset,rc,q.status);
    return rc;
}
static int worker_dma_unmap_locked(struct object *o,struct nvg_dma_unmap *arg){
    if(o->device)return 25;
    if(!dma_map||!dma_unmap)return 95;
    if(o->root_uncertain)return 16;
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(!r||!dma_device_ok(r,arg->device))return 22;
    if(r->legacy_native&&arg->dma==r->legacy_guest){
        for(unsigned k=0;k<r->heaps_hw;k++){
            struct discovery_heap_extra *m=&r->heaps[k];
            if(!m->handle||!m->gl_mapped||(arg->memory&&arg->memory!=m->handle))continue;
            for(unsigned i=0;i<m->n_more;i++)if(m->more[i].at==arg->dma_offset){   /* bring the named part first */
                uint64_t at=m->gl_map_offset,size=m->bound_size;m->gl_map_offset=m->more[i].at;m->bound_size=m->more[i].size;
                m->more[i].at=at;m->more[i].size=size;break;
            }
            if(m->gl_map_offset!=arg->dma_offset)continue;
            if((arg->flags&~(m->gl_image?0u:1u))||(arg->size&&arg->size!=m->bound_size))return 95;   /* NVENC: 1 = deferred TLB invalidate */
            return gl_legacy_unmap(o,r,m,&arg->status);
        }
        struct discovery_engine *e=NULL;
        for(unsigned i=0;i<LT_N(r,channels)&&!e;i++)for(unsigned k=0;k<DISCOVERY_ENGINE_MAX;k++){
            struct discovery_engine *x=&r->channels[i].engines[k];
            if(r->channels[i].native&&x->native&&x->mapped&&x->map_offset==arg->dma_offset){e=x;break;}
        }
        if(!e&&!arg->memory&&!arg->flags&&!arg->size)return unmap_untracked(o,r,r->legacy_native,arg);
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
        if(!arg->memory&&!arg->flags&&!arg->size)return unmap_untracked(o,r,virt->handle,arg);   /* no bind of ours starts there */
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
    if(!virt&&handle_unknown(r,arg->dma)){
        fprintf(stderr,"NVG_DMA_UNMAP_UNKNOWN dma=0x%x memory=0x%x at=0x%llx: NV_ERR_OBJECT_NOT_FOUND, as RM\n",arg->dma,arg->memory,(unsigned long long)arg->dma_offset);
        arg->status=NVG_ERR_OBJECT_NOT_FOUND;return 0;
    }
    if(virt&&virt->virt&&!(virt->bound_memory&&arg->dma_offset==virt->bound_offset)&&!arg->memory&&!arg->flags&&!arg->size)
        return unmap_untracked(o,r,virt->handle,arg);   /* neither its first bind nor a further one starts there */
    if(!virt||!virt->virt||!virt->bound_memory||(arg->memory&&virt->bound_memory!=arg->memory)||arg->dma_offset!=virt->bound_offset){
        where_heap_known("unmap",arg->root,arg->dma,arg->dma_offset);
        return 22;
    }
    if(arg->flags||(arg->size&&arg->size!=virt->bound_size))return 95;
    return unbind_extra_heap(o,r,virt,arg->size,&arg->status);
}
int nvg_vfd_dma_map(nvg_vfd fd,struct nvg_dma_map *arg){
    if(!arg)return 14;
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_dma_unmap(nvg_vfd fd,struct nvg_dma_unmap *arg){
    if(!arg)return 14;
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Host-only terminal worker cleanup. No arbitrary guest handle is
 * accepted: use the root recorded by this registry. No child profile. */
/* Everything a client still holds, children first: what RM does when the client itself is freed (rs_server.c
 * serverFreeClient deletes the whole tree). Used at worker teardown and by the app's own free of its client. */
static int release_root_children(struct object *o,struct discovery_root *r){
    int rc=0;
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
    return rc;
}
int nvg_vfd_worker_free_root(nvg_vfd fd){
    nvg_lock_timed(&lock,&lock_wait);
    int i=find(fd),rc=9;struct nvg_rm_free f={0};
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        if(o->device)rc=0;
        else if(root_discovery){
            rc=o->root_uncertain?16:0;
            for(unsigned k=o->roots_hw;!rc&&k>0;k--)if(o->roots[k-1].handle){
                struct discovery_root *r=&o->roots[k-1];
                rc=release_root_children(o,r);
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
    nvg_lock_release(&lock,&lock_wait);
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
    nvg_lock_timed(&lock,&lock_wait);
    int i=find(fd),rc=9;
    if(ready&&i>=0){
        unsigned object=handles[i].object;
        handles[i]=(struct handle){0,0};
        release_object(object);
        rc=0;
    }
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_shutdown(void){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=0;
    for(int i=0;i<handles_hw;i++)if(handles[i].token){rc=16;break;}
    if(!rc){ready=0;context=NULL;version_query=NULL;card_query=NULL;device_open=NULL;index_query=NULL;register_query=NULL;root_alloc=NULL;root_free=NULL;gpu_info=NULL;root_discovery=NULL;heap_query=NULL;legacy_local_query=NULL;system_memory_query=NULL;os_descriptor_query=NULL;pmap_start=NULL;pmap_update=NULL;pmap_end=NULL;va_dup=NULL;surface_share=NULL;roundtrip=NULL;zero_memory=NULL;notifier_read=NULL;userd_read=NULL;usermode_map=NULL;packet_stage=NULL;submit_one=NULL;dma_map=NULL;dma_unmap=NULL;os_event=NULL;event_wait=NULL;memset(&ops,0,sizeof(ops));}
    nvg_lock_release(&lock,&lock_wait);return rc;
}

/* Linux OS events. ALLOC/FREE_OS_EVENT arrive on the event file itself
 * (a /dev/nvidia0 description, unregistered or registered to the control
 * that owns the client) and name an owned RM client
 * and its device. The escape is sent on that file's own reference-driver connection,
 * so RM records that connection as the event's file and nv_post_event bumps
 * its count; the fd field becomes the connection identity RM looks up. */
int nvg_vfd_enable_os_events(nvg_os_event_fn fn,nvg_event_wait_fn wait){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=(!ready||!root_discovery||!register_query||!index_query||!fn||!wait)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&(os_event||event_wait))rc=16;
    if(!rc){os_event=fn;event_wait=wait;}
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);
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
                if(rc||q.status)fprintf(stderr,"NVG_OS_EVENT_NATIVE op=%s rc=%d status=0x%x index=%u\n",release?"free":"alloc",rc,q.status,index);
                else if(release)nvg_note_trail("NVG_OS_EVENT_NATIVE op=free index=%llu",index);
                else nvg_note_trail("NVG_OS_EVENT_NATIVE op=alloc index=%llu",index);
            }
        }
    }
    nvg_lock_release(&lock,&lock_wait);return rc;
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
        nvg_lock_timed(&lock,&lock_wait);
        int rc=0,ready_count=0;unsigned pin=OBJECT_MAX;uintptr_t cookie=0;uint32_t seen=0;
        /* the objects this call sampled, at most n (<= HANDLE_MAX): per-call scratch, not per-object arrays (32 KiB + 16 KiB
         * zeroed under the lock on every pass of every poll: the bzero K1 12-dic's sample of the completion path showed) */
        unsigned *obj,nobj=0;uint32_t *snapshot;unsigned char *consume;
        if(poll_scratch(n,&obj,&snapshot,&consume)){nvg_lock_release(&lock,&lock_wait);return 12;}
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
        if(rc||ready_count||!timeout_ms){nvg_lock_release(&lock,&lock_wait);if(!rc)*count=ready_count;return rc;}
        int64_t now_us=event_now_us();
        if(now_us<0){nvg_lock_release(&lock,&lock_wait);return 5;}
        if(deadline>=0&&now_us>=deadline){nvg_lock_release(&lock,&lock_wait);return 0;}
        uint64_t slice=n==1?NVG_EVENT_WAIT_MAX_US:2000u;
        if(deadline>=0&&(uint64_t)(deadline-now_us)<slice)slice=(uint64_t)(deadline-now_us);
        if(pin==OBJECT_MAX){
            nvg_lock_release(&lock,&lock_wait);
            struct timespec delay={.tv_sec=(time_t)(slice/1000000),.tv_nsec=(long)((slice%1000000)*1000)};
            if(nanosleep(&delay,NULL))return 4;
            continue;
        }
        objects[pin].refs++;
        nvg_lock_release(&lock,&lock_wait);
        uint64_t out=0;
        rc=event_wait(context,cookie,seen,(uint32_t)slice,&out);
        nvg_lock_timed(&lock,&lock_wait);release_object(pin);nvg_lock_release(&lock,&lock_wait);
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}

/* Stage 144: read-only census of every live tracked object, for the
 * repeated VkDevice create/destroy gate. It only counts registry entries;
 * it never frees, forwards or invents RM state. */
int nvg_vfd_census(struct nvg_vfd_census *out){
    if(!out)return 22;
    memset(out,0,sizeof(*out));
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);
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
    nvg_lock_timed(&lock,&lock_wait);
    int rc=client&&uvm_root(client)?0:22;
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* The one client of this process that holds nvidia-uvm's VA space with its Device and Subdevice. */
int nvg_vfd_uvm_sole_client(uint32_t *client){
    nvg_lock_timed(&lock,&lock_wait);
    uint32_t found=0;unsigned matches=0;
    for(unsigned k=0;k<objects_hw;k++)if(objects[k].refs&&!objects[k].device&&!objects[k].root_uncertain)
        for(unsigned j=0;j<objects[k].roots_hw;j++){
            const struct discovery_root *r=&objects[k].roots[j];
            if(r->handle&&root_access(r)&&r->device_native&&r->subdevice_native&&r->va_native&&r->va_uvm){found=r->handle;matches++;}
        }
    int rc=matches==1&&uvm_root(found)?0:22;
    if(!rc)*client=found;
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_uvm_object(uint32_t client,int kind,uint32_t guest,uint32_t *native){
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_uvm_heap_at(uint32_t client,uint64_t va,uint64_t bytes,uint32_t *memory,uint64_t *offset){
    nvg_lock_timed(&lock,&lock_wait);
    struct discovery_root *r=uvm_root(client);struct discovery_heap_extra *h=r?uvm_heap_at(r,va,bytes,offset):NULL;
    if(h)*memory=h->handle;
    nvg_lock_release(&lock,&lock_wait);return h?0:22;
}
void nvg_vfd_uvm_va_registered(uint32_t client,uint32_t guest,uint64_t serial){
    nvg_lock_timed(&lock,&lock_wait);
    struct discovery_root *r=uvm_root(client);
    if(r&&r->va_uvm&&r->va_guest==guest)r->va_uvm_serial=serial;
    nvg_lock_release(&lock,&lock_wait);
}
void nvg_vfd_uvm_va_unregistered(uint64_t serial){
    nvg_lock_timed(&lock,&lock_wait);
    for(unsigned k=0;k<objects_hw;k++)if(objects[k].refs)
        for(unsigned j=0;j<objects[k].roots_hw;j++)
            if(objects[k].roots[j].va_uvm_serial==serial)objects[k].roots[j].va_uvm_serial=0;
    nvg_lock_release(&lock,&lock_wait);
}
