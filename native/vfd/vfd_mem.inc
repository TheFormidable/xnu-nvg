/* Part of native/vfd.c (audit PC11: vfd.c split by phase). Included once, from vfd.c only:
 * it shares vfd.c's static state and is not a translation unit of its own. */
/* An import of host pages must not name a mapping of the facade (device or RM memory, not the process's own pages).
 * Only a mapping whose CPU side lives holds its range: after the guest's munmap (nvg_vfd_map_munmap, cpu_only) the record
 * keeps map.address until RM's unmap, but that range is free and whoever maps there next owns it, the app included. */
static int osdesc_overlaps_facade(uint64_t va,uint64_t bytes){
    for(unsigned a=0;a<objects_hw;a++)for(unsigned b=0;b<objects[a].roots_hw;b++){
        struct discovery_root *r=&objects[a].roots[b];
        if(!r->handle)continue;
        for(unsigned k=0;k<DISCOVERY_MAP_N(r);k++){
            const struct discovery_subres *m=mapping_at(r,k);
            if(m->map_target&&m->map.io_live&&m->map.address&&m->map.bytes&&va<m->map.address+m->map.bytes&&m->map.address<va+bytes)return 1;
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
        r->heaps[k]=(struct discovery_heap_extra){.handle=in.memory,.owner=r->handle,.osdesc=1,.sysmem=1,.size=bytes,.osdesc_va=in.descriptor};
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);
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
       !arg->limit||arg->limit>=NVG_WORKER_HEAP_MAX)return 95;   /* any size, as on Linux (NVENC: 176 bytes): RM rounds it to pages */
    if(!arg->root||!arg->parent||!arg->object)return 22;
    nvg_lock_timed(&lock,&lock_wait);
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
                    rc=system_memory_query(context,d->cookie,&q,r->va_default);
                    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.object!=arg->object||q.cls!=NVG_RM_SYSTEM_MEMORY||
                        q.fd!=-1||q.memory||q.status==UINT32_MAX||(!q.status&&(q.limit<arg->limit||q.limit>=NVG_WORKER_HEAP_MAX))))rc=5;
                    if(rc&&rc!=95)NVG_UNCERTAIN(o);   /* 95: a profile the backend does not send to RM */
                    else{
                        if(!q.status){
                            uint64_t sz=(q.limit+1+4095u)&~UINT64_C(4095);
                            r->heaps[k]=(struct discovery_heap_extra){.handle=arg->object,.size=sz};
                            r->heaps[k].mapping=(struct discovery_subres){.guest=arg->object,.native=arg->object,.cls=NVG_HEAP_MAP_KIND,
                                .device_ok=1,.map={.bytes=sz}};
                            if(k>=r->heaps_hw)r->heaps_hw=k+1;
                            arg->limit=q.limit;
                            if(!mapping)for(int x=0;x<handles_hw;x++)if(handles[x].token&&handles[x].object==d->parent_plus_one-1){control=handles[x].token;break;}
                            device_guest=r->device_guest;
                            bytes=sz;
                        }
                        arg->status=q.status;
                    }
                    fprintf(stderr,"NVG_SYSMEM_NATIVE rc=%d status=0x%x flags=0x%x limit=0x%llx\n",rc,q.status,q.flags,(unsigned long long)q.limit);
                }
            }
        }
    }
    nvg_lock_release(&lock,&lock_wait);
    if(!rc)arg->memory=0;
    if(rc||arg->status||mapping)return rc;
    /* MAPPING_DEFAULT: the shim's RmMapMemory(hParent, 0, limit+1, NONE) into the guest's map_fd; pMemory is that
     * mapping's mmap offset, which the guest then mmaps on map_fd as for any NVOS33. No map_fd (or no control) means
     * no mmap context to put it in: the allocation is undone and the guest gets RM's answer for a failed map. */
    struct nvg_linux_map_mem m={.root=arg->root,.device=device_guest,.memory=arg->object,.length=bytes,.status=UINT32_MAX};
    int mrc=control&&map_target?nvg_vfd_map_prepare(control,map_target,&m):22;
    if(!mrc&&!m.status&&m.linear){arg->memory=m.linear;return 0;}
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);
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
static int release_root_children(struct object *o,struct discovery_root *r);   /* vfd_generic.inc */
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
    if(notifier){if(arg->parent!=root->device_guest)return 22;return lock_wait.holder="nvg_vfd_root_free:worker_free_notifier",worker_free_notifier(o,root,notifier,&arg->status);}
    struct discovery_semaphore *sem=worker_find_sem(root,arg->object);
    if(sem){if(arg->parent!=root->subdevice_guest)return 22;return lock_wait.holder="nvg_vfd_root_free:worker_free_sem",worker_free_sem(o,root,sem,&arg->status);}
    for(unsigned k=0;k<LT_N(root,mappers);k++)if(root->mappers[k].native&&root->mappers[k].guest==arg->object){
        if(arg->parent!=root->subdevice_guest)return 22;
        return lock_wait.holder="nvg_vfd_root_free:worker_free_mapper",worker_free_mapper(o,root,&root->mappers[k],&arg->status);
    }
    for(unsigned k=0;k<LT_N(root,events);k++)if(root->events[k].native&&root->events[k].guest==arg->object){
        if(arg->parent!=root->events[k].parent_guest)return 22;
        return lock_wait.holder="nvg_vfd_root_free:worker_free_event",worker_free_event_unlocked(o,root,&root->events[k],&arg->status);
    }
    for(unsigned i=0;i<LT_N(root,channels);i++){
        struct discovery_channel *c=&root->channels[i];if(!c->native)continue;
        if(c->guest==arg->object){
            /* Linux ICD frees a TSG child using its owning Device. Resolve
             * only the same client's registered channel; native free uses
             * the exact parent saved at allocation. */
            if(arg->parent!=c->parent_guest&&arg->parent!=root->device_guest)return 22;
            return lock_wait.holder="nvg_vfd_root_free:worker_free_channel",worker_free_channel_at(o,root,c,&arg->status,1);
        }
        for(unsigned k=0;k<DISCOVERY_ENGINE_MAX;k++)if(c->engines[k].native&&c->engines[k].guest==arg->object){if(arg->parent!=c->guest)return 22;return lock_wait.holder="nvg_vfd_root_free:worker_free_engine",worker_free_engine(o,root,c,&c->engines[k],&arg->status);}
    }
    for(unsigned k=0;k<LT_N(root,tsg);k++)if(root->tsg[k].native&&tsg_ctx(&root->tsg[k],arg->object)>=0)return lock_wait.holder="nvg_vfd_root_free:free_discovery_ctx",free_discovery_ctx(o,root,&root->tsg[k],arg);
    for(unsigned k=0;k<LT_N(root,tsg);k++)if(root->tsg[k].native&&root->tsg[k].guest==arg->object)return lock_wait.holder="nvg_vfd_root_free:free_discovery_tsg",free_discovery_tsg(o,root,arg);
    for(unsigned k=0;k<DISCOVERY_SUBRES_MAX;k++)if(root->subres[k].native&&root->subres[k].guest==arg->object)return lock_wait.holder="nvg_vfd_root_free:free_discovery_subres",free_discovery_subres(o,root,arg);
    if(root->fbmem_native&&arg->object==root->fbmem_guest)return lock_wait.holder="nvg_vfd_root_free:free_discovery_fbmem",free_discovery_fbmem(o,root,arg);
    if(root->regmem_native&&arg->object==root->regmem_guest)return lock_wait.holder="nvg_vfd_root_free:free_discovery_regmem",free_discovery_regmem(o,root,arg);
    if(root->display_native&&arg->object==root->display_guest)return lock_wait.holder="nvg_vfd_root_free:free_discovery_display",free_discovery_display(o,root,arg);
    if(root->cc_native&&arg->object==root->cc_guest)return lock_wait.holder="nvg_vfd_root_free:free_discovery_cc",free_discovery_cc(o,root,arg);
    if(root->legacy_native&&arg->object==root->legacy_guest)return lock_wait.holder="nvg_vfd_root_free:free_discovery_legacy",free_discovery_legacy(o,root,arg);
    for(unsigned k=0;k<root->heaps_hw;k++)if(root->heaps[k].handle&&root->heaps[k].handle==arg->object)return lock_wait.holder="nvg_vfd_root_free:free_discovery_heap",free_discovery_heap_at(o,root,arg,1);
    if((root->heap_virtual&&arg->object==root->heap_virtual)||(root->heap_memory&&arg->object==root->heap_memory))return lock_wait.holder="nvg_vfd_root_free:free_discovery_heap",free_discovery_heap(o,root,arg);
    if(xvres_slot(root,arg->object)>=0)return lock_wait.holder="nvg_vfd_root_free:free_discovery_xvres",free_discovery_xvres(o,root,arg);
    if(xva_slot(root,arg->object)>=0)return lock_wait.holder="nvg_vfd_root_free:free_discovery_xva",free_discovery_xva(o,root,arg);
    if(root->va_native&&arg->object==root->va_guest)return lock_wait.holder="nvg_vfd_root_free:free_discovery_va",free_discovery_va(o,root,arg);
    if(root->subdevice_native&&arg->object==root->subdevice_guest)return lock_wait.holder="nvg_vfd_root_free:free_discovery_subdevice",free_discovery_subdevice(o,root,arg);
    /* Deferred NVOS00 of a Context DMA already released with its backing
     * heap: report the RM status of that free (zero) once, then forget it. */
    if(arg->object&&arg->parent==root->device_guest)for(unsigned k=0;k<LT_N(root,released_notifiers);k++)if(root->released_notifiers[k]==arg->object){
        root->released_notifiers[k]=0;arg->status=0;
        fprintf(stderr,"NVG_ORPHAN_NOTIFIER_FREE_ACK object=0x%x\n",arg->object);
        return 0;
    }
    if(arg->object!=arg->root&&arg->object!=root->device_guest&&handle_unknown(root,arg->object)){
        fprintf(stderr,"NVG_FREE_UNKNOWN parent=0x%x object=0x%x: NV_ERR_OBJECT_NOT_FOUND, as RM\n",arg->parent,arg->object);
        arg->status=NVG_ERR_OBJECT_NOT_FOUND;return 0;
    }
    if(arg->object!=arg->root){
        int rc=free_discovery_device(o,root,arg);
        if(rc==22&&arg->object!=root->device_guest)where_heap_known("free",root->handle,arg->object,0);
        return rc;
    }
    if(arg->parent&&arg->parent!=arg->root)return 22;
    if(root->device_native){   /* RM frees a client with its device (libcuda does it on every context) */
        int rc=release_root_children(o,root);
        if(rc)return rc;
    }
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);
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
    nvg_lock_timed(&lock,&lock_wait);
    {   /* PA5 measure: holds of this lock are counted per class ("nvg_vfd_root_alloc:0xCLS") */
        static char names[32][32];static unsigned n_names;unsigned k=0;char want[32];
        snprintf(want,sizeof want,"nvg_vfd_root_alloc:0x%x",arg->cls);
        while(k<n_names&&strcmp(names[k],want))k++;
        if(k==n_names&&n_names<32){memcpy(names[k],want,sizeof want);n_names++;}
        if(k<n_names)lock_wait.holder=names[k];
    }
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_root_free(nvg_vfd fd,struct nvg_rm_free *arg){
    if(!arg)return 14;
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Host-only experiment. No address escapes this callback, and only
 * the exact live allocation owned by this control connection is eligible. */
/* Register only before opening any descriptors. Host probe only. */
int nvg_vfd_enable_zero_probe(nvg_roundtrip_fn fn){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=(!ready||!roundtrip||!dma_map||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&zero_memory)rc=16;
    if(!rc)zero_memory=fn;
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Host-only readback of fixed slot 1, never an arbitrary mapped pointer. */
int nvg_vfd_enable_notifier_probe(nvg_notifier_fn fn){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=(!ready||!zero_memory||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&notifier_read)rc=16;
    if(!rc)notifier_read=fn;
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_notifier_read(nvg_vfd fd,struct nvg_notifier_result *out){
    if(!out)return 14;
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Host-only fixed GPPut read, never maps arbitrary guest addresses. */
int nvg_vfd_enable_userd_probe(nvg_userd_fn fn){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=(!ready||!zero_memory||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&userd_read)rc=16;
    if(!rc)userd_read=fn;
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_userd_read(nvg_vfd fd,uint32_t *out){
    if(!out)return 14;
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Map and immediately unmap the owned USERMODE object, no MMIO access. */
int nvg_vfd_enable_usermode_probe(nvg_usermode_fn fn){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=(!ready||!zero_memory||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&usermode_map)rc=16;
    if(!rc)usermode_map=fn;
    nvg_lock_release(&lock,&lock_wait);return rc;
}
