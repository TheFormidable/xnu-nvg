/* Part of native/vfd.c (audit PC11: vfd.c split by phase). Included once, from vfd.c only:
 * it shares vfd.c's static state and is not a translation unit of its own. */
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
/* PA5 (k1-results/pa5-paso5: VA spaces held vfd's lock 127 ms): RM allocates a VA space without vfd's lock. The
 * root is marked va_pending (a second VA alloc meanwhile is busy, 16) and the object pinned; *rp is the root found
 * again afterwards, NULL if it went away (then the result is not recorded and 16 or RM's error is returned). */
static int va_rm_alloc_unlocked(struct object *o,struct discovery_root **rp,struct nvg_rm_alloc *q){
    struct discovery_root *r=*rp;const uint32_t client=r->handle;const uintptr_t cookie=o->cookie;const unsigned j=(unsigned)(o-objects);
    r->va_pending=1;o->refs++;
    nvg_lock_release(&lock,&lock_wait);
    int rc=root_alloc(context,cookie,q);
    nvg_lock_timed(&lock,&lock_wait);
    r=find_discovery_root(&objects[j],client);
    if(r)r->va_pending=0;
    else fprintf(stderr,"NVG_VA_ROOT_GONE client=0x%x rc=%d status=0x%x\n",client,rc,q->status);
    release_object(j);   /* the caller's o stays valid: the caller holds its own reference through the fd */
    *rp=r;return r?rc:rc?rc:16;
}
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
    if(r->va_pending)return 16;   /* another thread's VA space is being allocated */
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
        int rc=va_rm_alloc_unlocked(o,&r,&q);if(!r)return rc;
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
    int rc=va_rm_alloc_unlocked(o,&r,&q);if(!r)return rc;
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
static struct discovery_heap_extra *find_extra_heap(struct discovery_root *r,uint32_t h);
int nvg_vfd_va_dup(nvg_vfd fd,struct nvg_dup55 *arg){
    if(!arg)return 14;
    if(arg->flags)return 95;
    if(!arg->client||!arg->parent||!arg->object||!arg->source_client||
       !arg->source_object||arg->client==arg->source_client)return 22;
    nvg_lock_timed(&lock,&lock_wait);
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
        /* Memory between two clients of this process (NVENC takes CUDA's buffers into its own): the source is a
         * physical allocation this registry tracks under the source client. RM decides, as for a foreign one. */
        struct discovery_heap_extra *shared=matches==1?find_extra_heap(src,arg->source_object):NULL;
        if(shared&&(shared->virt||shared->sparse))shared=NULL;
        if(o->device)rc=25;
        else if(!va_dup||!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain||(source&&source->root_uncertain))rc=16;
        else if(!matches||shared){
            /* The source client is not one of this process: memory another process shared (libcuda's
             * cuIpcOpenMemHandle: RM_DUP_OBJECT with the exporter's client and memory handles, into the importer's
             * own client under its device). Only the destination is translated and checked; RM decides whether the
             * source exists and its share policy allows this client (the exporter's NV_ESC_RM_SHARE), as on Linux.
             * The duplicate is the importer's own object: tracked as a heap allocation and freed like one. */
            unsigned k=0;
            if(!dst||!root_access(dst)||!o->card_known||!dst->numa_known||!dst->device_native||arg->parent!=dst->device_guest||
               arg->object==dst->handle||root_guest_used(dst,arg->object)||root_native_used(dst,arg->object)||
               (shared&&(!root_access(src)||!source->card_known||source->gpu_id!=o->gpu_id)))rc=22;
            else if(!dst->heaps&&!(dst->heaps=calloc(DISCOVERY_HEAP_EXTRA_MAX,sizeof *dst->heaps)))rc=12;
            else{
                for(;k<dst->heaps_hw;k++)if(!dst->heaps[k].handle)break;
                if(k>=DISCOVERY_HEAP_EXTRA_MAX)rc=28;
                else{
                    struct nvg_dup55 q={.client=dst->handle,.parent=dst->device_native,.object=arg->object,
                        .source_client=shared?src->handle:arg->source_client,.source_object=arg->source_object,.status=UINT32_MAX};
                    const uint32_t native_source=q.source_client;
                    rc=va_dup(context,o->cookie,&q);
                    if(!rc&&(q.client!=dst->handle||q.parent!=dst->device_native||q.object!=arg->object||
                             q.source_client!=native_source||q.source_object!=arg->source_object||q.flags||q.status==UINT32_MAX))rc=5;
                    fprintf(stderr,"NVG_DUP_FOREIGN_NATIVE rc=%d status=0x%x object=0x%x source_client=0x%x source_object=0x%x\n",rc,q.status,arg->object,arg->source_client,arg->source_object);
                    if(rc)NVG_UNCERTAIN(o);
                    else{
                        if(!q.status){dst->heaps[k]=(struct discovery_heap_extra){.handle=arg->object,.owner=dst->handle,
                            .size=shared?shared->size:0,.sysmem=shared?shared->sysmem:0};if(k>=dst->heaps_hw)dst->heaps_hw=k+1;}
                        arg->status=q.status;
                    }
                }
            }
        }
        else if(matches==1&&src&&dst&&root_access(src)&&root_access(dst)&&arg->parent==dst->device_guest&&
                handle_unknown(src,arg->source_object)){
            /* A source that no longer exists (its allocation was refused, the card full): RM answers this in the status.
             * Our errno 22 made NVIDIA's GL run into a NULL (glff, reinicio36, as 2cf30943 did for free and unmap). */
            fprintf(stderr,"NVG_DUP_UNKNOWN_SOURCE object=0x%x source_object=0x%x: NV_ERR_OBJECT_NOT_FOUND, as RM\n",arg->object,arg->source_object);
            arg->status=0x57u;rc=0;
        }
        else if(matches!=1||!src||!dst||!source->card_known||!o->card_known||
            source->gpu_id!=o->gpu_id||!root_access(src)||!root_access(dst)||
            !src->numa_known||!dst->numa_known||!src->device_native||!dst->device_native||
            src->device_instance!=dst->device_instance||
            !own_va(src)||arg->source_object!=src->va_guest||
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Distinct from class 0x50a0 (128-byte NV_MEMORY_ALLOCATION_PARAMS).
 * The 0x70 FINN class has its own 24-byte virtual range ABI. Use only
 * the explicit owned VA, or the documented default (zero). No OS descriptor, arbitrary pointer or DMA. */
static int alloc_discovery_legacy(struct object *o,struct nvg_rm_alloc *arg){
    if(!heap_query||!root_discovery)return 95;
    if(o->root_uncertain)return 16;
    if(!arg->params)return 14;
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(!r||!root_access(r)||!r->numa_known||!r->device_native||
       arg->parent!=r->device_guest||arg->size!=sizeof(struct nvg_legacy_virtual)||
       !arg->object)return 22;
    if(r->legacy_native)return 16;
    if(root_guest_used(r,arg->object))return 22;
    struct nvg_legacy_virtual in;
    memcpy(&in,(const void*)(uintptr_t)arg->params,sizeof(in));
    /* NVENC's own client has no VA space of its own: only the documented default (all zero), which RM
     * places in the device's default VA space. */
    if(!own_va(r)&&(in.vaspace||in.offset||in.limit))return 22;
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
    if(!q.status){
        if(m->n_more){m->n_more--;m->gl_map_offset=m->more[m->n_more].at;m->bound_size=m->more[m->n_more].size;}
        else{m->gl_mapped=0;m->gl_map_offset=0;}
    }
    fprintf(stderr,"NVG_GL_LEGACY_UNMAP_NATIVE rc=0 status=0x%x\n",q.status);
    return 0;
}
static int free_discovery_legacy(struct object *o,struct discovery_root *r,struct nvg_rm_free *arg){
    if(!r->legacy_native||arg->object!=r->legacy_guest||arg->parent!=r->device_guest)return 22;
    for(unsigned i=0;i<LT_N(r,channels);i++)for(unsigned k=0;k<DISCOVERY_ENGINE_MAX;k++)
        if(r->channels[i].native&&r->channels[i].engines[k].mapped)return 16;
    for(unsigned k=0;k<r->heaps_hw;k++)while(r->heaps[k].handle&&r->heaps[k].gl_mapped){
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
    /* PA5 (k1-results/pa5-paso4: TSG allocations held vfd's lock 131 ms): as channels, slot reserved, object pinned,
     * RM allocates without vfd's lock, recorded only if the reservation is still there. */
    const uint32_t client=r->handle,dev=r->device_native;const uintptr_t cookie=o->cookie;const unsigned j=(unsigned)(o-objects);
    r->tsg[k].native=NVG_HEAP_PENDING;o->refs++;
    nvg_lock_release(&lock,&lock_wait);
    struct nvg_rm_alloc q={.object=arg->object,.root=client,.parent=dev,.cls=NVG_RM_TSG,.params=(uintptr_t)&p,.size=sizeof(p),.status=UINT32_MAX};
    rc=root_alloc(context,cookie,&q);
    nvg_lock_timed(&lock,&lock_wait);
    r=find_discovery_root(&objects[j],client);
    if(!r||k>=LT_N(r,tsg)||r->tsg[k].native!=NVG_HEAP_PENDING){
        fprintf(stderr,"NVG_TSG_ROOT_GONE client=0x%x rc=%d status=0x%x\n",client,rc,q.status);
        release_object(j);return rc?rc:16;
    }
    r->tsg[k].native=0;
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.cls!=NVG_RM_TSG||q.params!=(uintptr_t)&p||q.size!=sizeof(p)||
       q.status==UINT32_MAX||(!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{if(!q.status)r->tsg[k]=(struct discovery_tsg){.guest=arg->object,.native=q.object,.engine=in.engine,.own_va=!no_va,.va=tsg_va};arg->status=q.status;}
    fprintf(stderr,"NVG_TSG_NATIVE rc=%d status=0x%x va=%s engine=0x%x\n",rc,q.status,no_va?"per-subcontext":"own",in.engine);
    release_object(j);   /* the pin, last: o and r are not used after it */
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
    nvg_lock_timed(&lock,&lock_wait);unsigned k=0;
    while(k<uvm_ranges_hw&&uvm_ranges[k].serial)k++;
    if(k<UVM_RECORD_MAX&&serial&&length&&base<=UINT64_MAX-length){if(k>=uvm_ranges_hw)uvm_ranges_hw=k+1;uvm_ranges[k].serial=serial;uvm_ranges[k].base=base;uvm_ranges[k].length=length;}
    else fprintf(stderr,"NVG_UVM_RANGE_UNRECORDED base=0x%llx length=0x%llx\n",(unsigned long long)base,(unsigned long long)length);
    nvg_lock_release(&lock,&lock_wait);
}
void nvg_vfd_uvm_mapped(uint64_t serial,uint32_t client,uint32_t memory,uint64_t base,uint64_t length,uint64_t offset){
    nvg_lock_timed(&lock,&lock_wait);unsigned k=0,inside=0;
    for(unsigned j=0;j<uvm_ranges_hw;j++)if(uvm_ranges[j].serial==serial&&base>=uvm_ranges[j].base&&length&&
        base-uvm_ranges[j].base<=uvm_ranges[j].length&&length<=uvm_ranges[j].length-(base-uvm_ranges[j].base))inside=1;
    while(k<uvm_maps_hw&&uvm_maps[k].serial)k++;
    if(inside&&k<UVM_RECORD_MAX){if(k>=uvm_maps_hw)uvm_maps_hw=k+1;uvm_maps[k].serial=serial;uvm_maps[k].base=base;uvm_maps[k].length=length;uvm_maps[k].offset=offset;uvm_maps[k].client=client;uvm_maps[k].memory=memory;}
    fprintf(stderr,"NVG_UVM_MAP_RECORD client=0x%x memory=0x%x base=0x%llx length=0x%llx offset=0x%llx recorded=%u\n",client,memory,
        (unsigned long long)base,(unsigned long long)length,(unsigned long long)offset,inside&&k<UVM_RECORD_MAX);
    nvg_lock_release(&lock,&lock_wait);
}
void nvg_vfd_uvm_unmapped(uint64_t serial,uint64_t base,uint64_t length){
    nvg_lock_timed(&lock,&lock_wait);
    for(unsigned k=0;k<uvm_maps_hw;k++)if(uvm_maps[k].serial==serial&&uvm_maps[k].base<base+length&&base<uvm_maps[k].base+uvm_maps[k].length)uvm_maps[k].serial=0;
    nvg_lock_release(&lock,&lock_wait);
}
void nvg_vfd_uvm_freed(uint64_t serial,uint64_t base){
    nvg_lock_timed(&lock,&lock_wait);
    for(unsigned j=0;j<uvm_ranges_hw;j++)if(uvm_ranges[j].serial==serial&&uvm_ranges[j].base==base){
        for(unsigned k=0;k<uvm_maps_hw;k++)if(uvm_maps[k].serial==serial&&uvm_maps[k].base>=base&&uvm_maps[k].base-base<uvm_ranges[j].length)uvm_maps[k].serial=0;
        uvm_ranges[j].serial=0;
    }
    for(unsigned k=0;k<uvm_maps_hw;k++)if(uvm_maps[k].serial==serial&&uvm_maps[k].base==base)uvm_maps[k].serial=0;
    nvg_lock_release(&lock,&lock_wait);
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
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd),rc=9;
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
    nvg_lock_release(&lock,&lock_wait);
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
    worker_learn_classes(o,r);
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
     * physical memory there (k1cuctx15). Only that: physical memory of this root, sent as its RM handle. NVENC names
     * its NV01_MEMORY_VIRTUAL over the default VA instead: RM gets 0, which is what it forwards anyway. */
    struct discovery_heap_extra *pushbuf=in.buffer?worker_heap(r,in.buffer):NULL;
    const int virt_buffer=in.buffer&&r->va_default&&in.buffer==r->legacy_guest;
    if(in.buffer&&!virt_buffer&&(!pushbuf||pushbuf->virt||pushbuf->sparse))CHANNEL_REFUSE(95,"push_buffer_handle_not_root_memory");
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
    if(virt_buffer)p.buffer=0;
    p.context=ctx;p.vaspace=in.vaspace?chan_va:0;p.handle_vaspace=in.handle_vaspace?chan_va:0;
    p.error=error?error->native:error_mem?error_mem->handle:0;p.ecc=ecc?ecc->native:0;   /* heap handles are RM's own */
    unsigned k=LT_SLOT(r,channels,native,DISCOVERY_CHANNEL_MAX);
    if(k==DISCOVERY_CHANNEL_MAX)CHANNEL_REFUSE(28,"channel_table_full");
    /* PA5 (k1-results/pa5-paso3: channel allocations held vfd's lock 375 ms): the slot is reserved, the object pinned,
     * and RM allocates the channel without vfd's lock; it is recorded only if the reservation is still there. */
    const uint32_t client=r->handle,ring_h=ring->handle,phys_h=phys->handle;const uintptr_t cookie=o->cookie;const unsigned j=(unsigned)(o-objects);
    r->channels[k].native=NVG_HEAP_PENDING;
    o->refs++;
    nvg_lock_release(&lock,&lock_wait);
    struct nvg_rm_alloc q={.object=arg->object,.root=client,.parent=parent,.cls=arg->cls,.params=(uintptr_t)&p,.size=sizeof(p),.status=UINT32_MAX};
    rc=root_alloc(context,cookie,&q);
    nvg_lock_timed(&lock,&lock_wait);
    r=find_discovery_root(&objects[j],client);
    if(!r||k>=LT_N(r,channels)||r->channels[k].native!=NVG_HEAP_PENDING){
        fprintf(stderr,"NVG_CHANNEL_ROOT_GONE client=0x%x rc=%d status=0x%x\n",client,rc,q.status);
        release_object(j);return rc?rc:16;
    }
    r->channels[k].native=0;
    if(!rc&&(q.root!=r->handle||q.parent!=parent||q.cls!=arg->cls||q.params!=(uintptr_t)&p||
       q.size!=sizeof(p)||q.status==UINT32_MAX||(!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{
        if(!q.status)r->channels[k]=(struct discovery_channel){.guest=arg->object,.native=q.object,.cls=arg->cls,.parent_guest=arg->parent,.parent_native=parent,
            .ctx=in.context,.ring=ring_h,.ring_phys=phys_h,.userd=in.userd[0],.engine=engine,.error=in.error,.ecc=in.ecc,
            .scheduled=!(in.flags&NVG_CHANNEL_DELAY_SCHEDULE)};
        arg->status=q.status;
        /* cid/subdevice_id are public output identifiers, not native handles
         * or descriptor addresses. Preserve the guest input namespace. */
        if(!q.status){in.cid=p.cid;in.subdevice_id=p.subdevice_id;rc=caps_copyout(arg->params,&in,sizeof(in));}
    }
    fprintf(stderr,"NVG_ICD_GPFIFO_NATIVE class=0x%x rc=%d status=0x%x engine=%u%s fifo=%s error=%s\n",arg->cls,rc,q.status,in.engine,
        inherit?" (TSG's)":"",uvm_ring?"uvm":"own_va",error_mem?"memory":error?"context_dma":"none");
    release_object(j);   /* the pin, last: o and r are not used after it */
    return rc;
}
#undef CHANNEL_REFUSE
static int worker_engine_slot(uint32_t cls){return cls==0x9072u?4:NVG_IS_I2M(cls)?5:NVG_IS_OFA(cls)?6:NVG_IS_NVDEC(cls)?7:NVG_IS_NVENC(cls)?8:engine_slot(cls);}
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
        if(size!=(NVG_IS_COPY(arg->cls)?8:arg->cls==0x9072u||NVG_IS_OFA(arg->cls)?12:NVG_RM_VIDEO_CLASS(arg->cls)?NVG_BSP_PARAMS_BYTES:16)){
            fprintf(stderr,"NVG_ICD_ENGINE_REFUSED class=0x%x parent=0x%x reason=params_size size=%u\n",arg->cls,arg->parent,size);return 95;
        }
        int rc=caps_copyin(p,arg->params,size);if(rc)return rc;
        /* unbudgeted: what the engine object asked, so a refused form names itself */
        fprintf(stderr,"NVG_ICD_ENGINE_INPUT class=0x%x parent=0x%x size=%u p=0x%x,0x%x,0x%x,0x%x\n",arg->cls,arg->parent,size,p[0],p[1],p[2],p[3]);
        /* the ICD's {version 1, engineType}; or libcuda's {0, 0} on a TSG channel (k1cuctx19): RM ignores the parameters
         * there and takes the GR channel's partner CE (channel_descendant.c, per-runlist CHRAM), so they go as they are */
        /* and libcuda's {0, n} in its copy TSG's channel (cuc7): version 0 names the copy instance (clb0b5sw.h), here the
         * TSG's own copy engine (COPY4 = 0x9+4); the class sits on that channel's engine, so they go as they are.
         * NVENC does the same in a channel on its Device, outside a TSG */
        if(NVG_IS_COPY(arg->cls)){
            const uint32_t inst=p[1]<10?0x09u+p[1]:p[1]<20?0x34u+(p[1]-10):0;
            const int own_copy=(tsg_channel||r->va_default)&&!p[0]&&p[1]&&inst&&NVG_ENGINE_IS_COPY(c->engine)&&inst==c->engine;
            if(!(p[0]==1&&worker_engine_known(r,p[1]))&&!(tsg_channel&&!p[0]&&!p[1])&&!own_copy){
                fprintf(stderr,"NVG_ICD_ENGINE_REFUSED class=0x%x parent=0x%x reason=copy_params tsg=%u\n",arg->cls,arg->parent,tsg_channel);return 95;
            }
        }
        else if(NVG_IS_OFA(arg->cls)){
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
        }else if(!(p[0]==2&&!p[1]&&p[2]==16&&!p[3])&&!(NVG_IS_COMPUTE(arg->cls)&&!p[0]&&!p[1])){
            fprintf(stderr,"NVG_ICD_ENGINE_REFUSED class=0x%x parent=0x%x reason=gr_params\n",arg->cls,arg->parent);return 95;
        }
    }else if(size||arg->cls==0x9072u)return 95;
    /* libcuda's compute object (k1cuctx18): NV_GR_ALLOCATION_PARAMETERS with version 0 and flags 0, and whatever its stack
     * held in size and caps. kgrobjConstruct does not read them; they reach the GSP in the alloc RPC as on Linux, where
     * RM copies the class's 16 bytes in and back out unchanged. So they go as they are and RM's 16 bytes come back. */
    const int gr_unversioned=size==16&&NVG_IS_COMPUTE(arg->cls)&&!p[0]&&!p[1];
    unsigned k=0;while(k<DISCOVERY_ENGINE_MAX&&c->engines[k].native)k++;
    if(k==DISCOVERY_ENGINE_MAX)return 28;
    /* PA5 (k1-results/pa5-paso4: engine objects held vfd's lock 126 ms): slot reserved, object pinned, RM allocates
     * without vfd's lock; recorded only if the channel and the reservation are still there. */
    const uint32_t client=r->handle,chan=c->native,chan_guest=arg->parent;const uintptr_t cookie=o->cookie;const unsigned j=(unsigned)(o-objects);
    c->engines[k].native=NVG_HEAP_PENDING;o->refs++;
    nvg_lock_release(&lock,&lock_wait);
    struct nvg_rm_alloc q={.object=arg->object,.root=client,.parent=chan,.cls=arg->cls,.params=size?(uintptr_t)p:0,.size=size,.status=UINT32_MAX};
    int rc=root_alloc(context,cookie,&q);
    nvg_lock_timed(&lock,&lock_wait);
    r=find_discovery_root(&objects[j],client);c=worker_find_channel(r,chan_guest);
    if(!c||c->native!=chan||c->engines[k].native!=NVG_HEAP_PENDING){
        fprintf(stderr,"NVG_ENGINE_ROOT_GONE client=0x%x rc=%d status=0x%x\n",client,rc,q.status);
        release_object(j);return rc?rc:16;
    }
    c->engines[k].native=0;
    if(!rc&&(q.root!=r->handle||q.parent!=c->native||q.cls!=arg->cls||q.params!=(size?(uintptr_t)p:0)||
       q.size!=size||q.status==UINT32_MAX||(!q.status&&(!q.object||root_native_used(r,q.object)))))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{if(!q.status)c->engines[k]=(struct discovery_engine){.guest=arg->object,.native=q.object,.cls=arg->cls};arg->status=q.status;
        if(!q.status&&size==16){uint32_t result[4]={2,0,16,p[3]};rc=caps_copyout(arg->params,gr_unversioned?p:result,sizeof(result));}}
    fprintf(stderr,"NVG_ICD_ENGINE_NATIVE class=0x%x rc=%d status=0x%x%s\n",arg->cls,rc,q.status,gr_unversioned?" gr_params=unversioned":"");
    release_object(j);   /* the pin, last: o, r and c are not used after it */
    return rc;
}
static int worker_channel_command(nvg_vfd fd,struct nvg_rm_control *arg){
    uint32_t size=arg->cmd==NVG_CHANNEL_SCHEDULE?3:arg->cmd==NVG_CHANNEL_CLASS_ENGINE?16:4;
    union {struct nvg_channel_control_word w;struct nvg_channel_schedule sched;struct nvg_class_engine cls;} p={0};
    if(arg->flags||arg->size!=size)return 95;
    int rc=caps_copyin(&p,arg->params,size);if(rc)return rc;
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* NVA06C_CTRL_CMD_GPFIFO_SCHEDULE on an owned channel group (cuc4): enable 0 or 1, no SKIP_SUBMIT/SKIP_ENABLE, and only
 * for a TSG with at least one owned channel in it. RM decides whether the group is schedulable (kchannelIsSchedulable:
 * every channel on a UVM-owned VA space must have been registered with nvidia-uvm first); its status goes back as is. */
static int worker_tsg_schedule(nvg_vfd fd,struct nvg_rm_control *arg){
    struct nvg_channel_schedule p={0};
    if(arg->flags||arg->size!=sizeof(p))return 95;
    int rc=caps_copyin(&p,arg->params,sizeof(p));if(rc)return rc;
    if(p.enable>1||p.skip_submit||p.skip_enable)return 95;
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);if(!rc)rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);if(!rc)rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* NV2080_CTRL_CMD_EVENT_SET_NOTIFICATION on the owned subdevice, only for a
 * notify index that an owned event object under that subdevice names.
 * Actions disable/single/repeat; info fields zero. */
static int worker_event_notification(nvg_vfd fd,struct nvg_rm_control *arg){
    struct nvg_event_set_notification p={0};
    if(arg->flags||arg->size!=sizeof(p))return 95;
    int rc=caps_copyin(&p,arg->params,sizeof(p));if(rc)return rc;
    if(p.action>2||p.notify_state>1||p.pad[0]||p.pad[1]||p.pad[2]||p.info32||p.info16||p.pad2||p.event>=NVG_RM_EVENT_INDEX_MAX)rc=95;
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);if(!rc)rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Used by vkSignalSemaphore to wake host waiters. The event must be one of
 * this root's live NV01_EVENT objects under the owned subdevice; hEvent 0
 * (broadcast to every client's HOST non-stall events) is refused. */
static int worker_event_trigger_fifo(nvg_vfd fd,struct nvg_rm_control *arg){
    uint32_t h=0;
    if(arg->flags||arg->size!=sizeof(h))return 95;
    int rc=caps_copyin(&h,arg->params,sizeof(h));if(rc)return rc;
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);rc=9;uint32_t native=0;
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
            if(rc||q.status)fprintf(stderr,"NVG_EVENT_TRIGGER_FIFO_NATIVE rc=%d status=0x%x\n",rc,q.status);
            else nvg_note_trail("NVG_EVENT_TRIGGER_FIFO_NATIVE rc=0 status=0x0");
        }
    }
    if(rc&&rc!=5)fprintf(stderr,"NVG_EVENT_TRIGGER_FIFO_REFUSED guest=0x%x owned=%d errno=%d\n",h,native!=0,rc);
    nvg_lock_release(&lock,&lock_wait);return rc;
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
            out->data.map=(struct nvg_mapper_op_map){.virt=sp->handle,.virt_offset=off,.phys=ph->handle,.phys_offset=m->phys_offset,.size=size,.dma_flags=dma_flags_for(ph,flags)};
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
        nvg_lock_timed(&lock,&lock_wait);int i=find(fd);rc=9;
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
        nvg_lock_release(&lock,&lock_wait);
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
static int worker_free_event_unlocked(struct object *o,struct discovery_root *r,struct discovery_event *e,uint32_t *status){
    /* PA5 (k1-results/pa5-free: event frees held vfd's lock 73 ms): an explicit free of one event, RM's free without
     * vfd's lock. Entry hidden (guest 0, native pending), object pinned; then cleared, or given back if RM refused.
     * The caller returns at once and uses neither o, r nor e afterwards. */
    const uint32_t client=r->handle,guest=e->guest,native=e->native,parent=e->parent_native;const uintptr_t cookie=o->cookie;
    const unsigned j=(unsigned)(o-objects),k=(unsigned)(e-r->events);
    struct nvg_rm_free q={.root=client,.parent=parent,.object=native,.status=UINT32_MAX};
    e->guest=0;e->native=NVG_HEAP_PENDING;o->refs++;
    nvg_lock_release(&lock,&lock_wait);
    int rc=root_free(context,cookie,&q);
    nvg_lock_timed(&lock,&lock_wait);
    r=find_discovery_root(&objects[j],client);
    if(!r||k>=LT_N(r,events)||r->events[k].native!=NVG_HEAP_PENDING){
        fprintf(stderr,"NVG_EVENT_FREE_ROOT_GONE client=0x%x rc=%d status=0x%x\n",client,rc,q.status);
        release_object(j);return rc?rc:16;
    }
    e=&r->events[k];e->guest=guest;e->native=native;
    if(!rc&&(q.root!=client||q.parent!=parent||q.object!=native||q.status==UINT32_MAX))rc=5;
    if(rc)NVG_UNCERTAIN(&objects[j]);
    else{*status=q.status;if(!q.status)event_unpin(e);}
    fprintf(stderr,"NVG_RM_EVENT_FREE_NATIVE rc=%d status=0x%x\n",rc,q.status);
    release_object(j);return rc;
}
/* Events go first: those under one parent (parent_native) or all (0). */
static int worker_free_events(struct object *o,struct discovery_root *r,uint32_t parent_native,uint32_t *status){
    *status=0;
    for(unsigned k=LT_N(r,events);k>0;k--){
        struct discovery_event *e=&r->events[k-1];
        if(!e->native||e->native==NVG_HEAP_PENDING||(parent_native&&e->parent_native!=parent_native))continue;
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
static int worker_free_channel_at(struct object *o,struct discovery_root *r,struct discovery_channel *c,uint32_t *status,int unlocked_final){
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
    int rc;
    if(unlocked_final){
        /* PA5 (k1-results/pa5-free: channel frees held vfd's lock 116 ms): the last step, RM's free of the channel
         * itself, runs without vfd's lock. The entry is hidden (guest 0) and its slot kept (native pending), the object
         * pinned; afterwards the entry is cleared, or given back as it was if RM refused. o, r and c are not used by the
         * caller after this: it returns at once. */
        const uint32_t client=r->handle,guest=c->guest,native=c->native,parent=c->parent_native;const uintptr_t cookie=o->cookie;
        const unsigned j=(unsigned)(o-objects),k=(unsigned)(c-r->channels);
        c->guest=0;c->native=NVG_HEAP_PENDING;o->refs++;
        nvg_lock_release(&lock,&lock_wait);
        rc=root_free(context,cookie,&q);
        nvg_lock_timed(&lock,&lock_wait);
        r=find_discovery_root(&objects[j],client);
        if(!r||k>=LT_N(r,channels)||r->channels[k].native!=NVG_HEAP_PENDING){
            fprintf(stderr,"NVG_CHANNEL_FREE_ROOT_GONE client=0x%x rc=%d status=0x%x\n",client,rc,q.status);
            release_object(j);return rc?rc:16;
        }
        c=&r->channels[k];c->guest=guest;c->native=native;
        if(rc||q.status)fprintf(stderr,"NVG_CHANNEL_FREE_STEP step=channel rc=%d status=0x%x\n",rc,q.status);
        if(!rc&&(q.root!=client||q.parent!=parent||q.object!=native||q.status==UINT32_MAX))rc=5;
        if(rc)NVG_UNCERTAIN(&objects[j]);
        else{*status=q.status;if(!q.status)*c=(struct discovery_channel){0};}
        release_object(j);return rc;
    }
    rc=root_free(context,o->cookie,&q);
    if(rc||q.status)fprintf(stderr,"NVG_CHANNEL_FREE_STEP step=channel rc=%d status=0x%x\n",rc,q.status);
    if(!rc&&(q.root!=r->handle||q.parent!=c->parent_native||q.object!=c->native||q.status==UINT32_MAX))rc=5;
    if(rc)NVG_UNCERTAIN(o);
    else{*status=q.status;if(!q.status)*c=(struct discovery_channel){0};}
    return rc;
}
static int worker_free_channel(struct object *o,struct discovery_root *r,struct discovery_channel *c,uint32_t *status){
    return worker_free_channel_at(o,r,c,status,0);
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
        if(!c->native||c->native==NVG_HEAP_PENDING||c->parent_guest==r->device_guest)continue;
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
    for(unsigned k=LT_N(r,channels);k>0;k--)if(r->channels[k-1].native&&r->channels[k-1].native!=NVG_HEAP_PENDING){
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
/* A client with no VA space of its own (NVENC's) works in its device's default one. FERMI_VASPACE_A with
 * NV_VASPACE_ALLOCATION_INDEX_GPU_DEVICE is RM's way to name that space with a handle (vaspace_api.c takes a
 * reference, no new space), so maps, channels and teardown use the same code as an own VA. The guest never sees it. */
static int default_va_acquire(struct object *o,struct discovery_root **rp){
    struct discovery_root *r=*rp;
    if(r->va_native)return 0;
    if(r->va_pending)return 16;
    if(r->multi_va)return 95;   /* VAMODE_MULTIPLE_VASPACES: RM makes no default VA */
    struct nvg_va_params va={.index=NVG_VA_INDEX_DEVICE};
    struct nvg_rm_alloc q={.root=r->handle,.parent=r->device_native,.cls=NVG_RM_VASPACE,
        .params=(uintptr_t)&va,.size=sizeof(va),.status=UINT32_MAX};
    int rc=va_rm_alloc_unlocked(o,rp,&q);r=*rp;if(!r)return rc;
    if(!rc&&(q.status==UINT32_MAX||(!q.status&&(!q.object||root_native_used(r,q.object)||
       !va.size||va.size-1>UINT64_MAX-va.base))))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    fprintf(stderr,"NVG_VA_DEFAULT client=0x%x status=0x%x base=0x%llx size=0x%llx\n",r->handle,q.status,
            (unsigned long long)va.base,(unsigned long long)va.size);
    if(q.status)return 95;
    r->va_guest=0;r->va_native=q.object;r->va_default=1;r->va_base=va.base;r->va_limit=va.base+(va.size-1);
    return 0;
}
/* NVENC's NV50_MEMORY_VIRTUAL reservation in the default VA (RTX 5050, 2026-12-28): TYPE_DMA, VIRTUAL |
 * MAP_NOT_REQUIRED | ALIGNMENT_FORCE, RM picks the address. Recorded as a virtual heap: maps and free are theirs. */
static int alloc_default_va_virtual(struct object *o,struct discovery_root *r,struct nvg_rm_alloc *arg,
                                    const struct nvg_mem_alloc_params *in){
    if(in->type!=NVG_DEFAULT_RESERVE_TYPE||in->flags!=NVG_DEFAULT_RESERVE_FLAGS||in->range_lo||in->range_hi||
       in->limit||in->offset||in->address||in->ctag||!in->size){
        fprintf(stderr,"NVG_DEFAULT_RESERVE_REFUSED client=0x%x type=%u flags=0x%x attr=0x%x size=0x%llx offset=0x%llx\n",
                r->handle,in->type,in->flags,in->attr,(unsigned long long)in->size,(unsigned long long)in->offset);
        return 95;
    }
    if(root_native_used(r,arg->object))return 22;
    int rc=default_va_acquire(o,&r);if(rc)return rc;
    if(root_guest_used(r,arg->object))return 22;   /* the lock was dropped for the VA handle */
    if(!r->heaps&&!(r->heaps=calloc(DISCOVERY_HEAP_EXTRA_MAX,sizeof *r->heaps)))return 12;
    unsigned k=0;for(;k<r->heaps_hw;k++)if(!r->heaps[k].handle)break;
    if(k==DISCOVERY_HEAP_EXTRA_MAX)return 28;
    struct nvg_mem_alloc_params p=*in;
    struct nvg_rm_alloc q={.root=r->handle,.parent=r->device_native,.object=arg->object,.cls=NVG_RM_VIRTUAL_MEMORY,
        .params=(uintptr_t)&p,.size=sizeof(p),.status=UINT32_MAX};
    rc=root_alloc(context,o->cookie,&q);
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.cls!=NVG_RM_VIRTUAL_MEMORY||
       q.params!=(uintptr_t)&p||q.size!=sizeof(p)||q.status==UINT32_MAX||
       (!q.status&&(q.object!=arg->object||p.size<in->size||p.limit!=p.size-1))))rc=5;
    if(rc){NVG_UNCERTAIN(o);return rc;}
    fprintf(stderr,"NVG_DEFAULT_RESERVE client=0x%x object=0x%x status=0x%x address=0x%llx size=0x%llx\n",r->handle,arg->object,
            q.status,(unsigned long long)p.offset,(unsigned long long)p.size);
    if(!q.status){
        r->heaps[k]=(struct discovery_heap_extra){.handle=q.object,.owner=in->owner,.virt=1,.va=r->va_native,.size=p.size,.offset=p.offset};
        if(k>=r->heaps_hw)r->heaps_hw=k+1;
        p.pad=p.pad2=0;
        memcpy((void*)(uintptr_t)arg->params,&p,sizeof(p));
    }
    arg->status=q.status;return 0;
}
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
    if(!in.vaspace&&!own_va(r))return alloc_default_va_virtual(o,r,arg,&in);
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
    if(!q.status){r->va_native=r->va_guest=0;r->va_default=0;r->va_base=r->va_limit=0;r->va_uvm=0;r->va_uvm_serial=0;}
    arg->status=q.status;return 0;
}
/* resource_list.h: these classes are nonprivileged Subdevice children.
 * Only nonprivileged usermode, documented RUSD polling bits and null
 * ZBC params. Allocation is separate from CPU mapping and submission. */
static int discovery_subres_class(uint32_t cls){
    return NVG_IS_USERMODE(cls)||cls==NVG_RM_RUSD||cls==NVG_RM_ZBC||cls==NVG_RM_BINAPI;
}
static int alloc_discovery_subres(struct object *o,struct nvg_rm_alloc *arg){
    if(!root_discovery||!register_query)return 95;
    if(o->root_uncertain)return 16;
    struct discovery_root *r=find_discovery_root(o,arg->root);
    if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->subdevice_native||
       arg->parent!=r->subdevice_guest||!arg->object||root_guest_used(r,arg->object))return 22;
    union {struct nvg_usermode_params um;struct nvg_rusd_params rusd;struct nvg_binapi_params bin;} p={0};
    size_t size=arg->size;
    if(NVG_IS_USERMODE(arg->cls)){
        if(size&&!NVG_USERMODE_HAS_PARAMS(arg->cls))return 95;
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
    if(!q.status)r->subres[k]=(struct discovery_subres){.guest=arg->object,.native=q.object,.cls=arg->cls,.bar1=NVG_IS_USERMODE(arg->cls)?p.um.bar1:0,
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
