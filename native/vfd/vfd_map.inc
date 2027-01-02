/* Part of native/vfd.c (audit PC11: vfd.c split by phase). Included once, from vfd.c only:
 * it shares vfd.c's static state and is not a translation unit of its own. */
/* map_target is a pinned index, not a guest integer or raw IOKit index.
 * All callbacks run under the registry lock, only for the exact owned
 * nonprivileged USERMODE aperture (BAR1 or BAR0 selected by RM). No CPU reads/writes are made by the adapter. */
/* Linux keeps a guest's mmap of an RM mapping (its VMA) after NV_ESC_RM_UNMAP_MEMORY, a free of the memory or a close,
 * until the guest's own munmap; NVIDIA's driver unmaps through RM first and munmaps after. Here the CPU mapping ends with
 * the RM one, so its range is held as an inaccessible reservation (allocated only where nothing else is mapped: never
 * clobbering) until that munmap, which then succeeds as on Linux and can never hit a later mapping at the same address. */
#define RETIRED_MAX 65536   /* zero pages past retired_hw */
static struct {uint64_t address,bytes;unsigned held;} retired[RETIRED_MAX];   /* held: B5's, only nvg_vfd_cpu_rebind or nvg_vfd_cpu_unbind ends it */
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
    retired[k].address=address;retired[k].bytes=bytes;retired[k].held=0;if(k>=retired_hw)retired_hw=k+1;
}
static int munmap_retired(uint64_t address,size_t bytes){
    uint64_t n=((uint64_t)bytes+4095u)&~UINT64_C(4095);
    for(unsigned k=0;k<retired_hw;k++)if(retired[k].address==address&&address){
        if(retired[k].bytes!=n)return 22;
        if(retired[k].held)return 0;   /* B5: the guest's munmap succeeds as on Linux, the range waits for the rebuild */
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
    nvg_lock_timed(&lock,&lock_wait);
    int rc=2;unsigned k=0;
    for(;k<retired_hw;k++)if(retired[k].address==old)break;
    const int held=k<retired_hw;
    if(held&&retired[k].bytes!=n)rc=22;
    else if(held){rc=alias_fixed(old,now,n)?5:0;if(!rc){retired[k].address=retired[k].bytes=0;retired[k].held=0;}}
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
    nvg_lock_release(&lock,&lock_wait);
    fprintf(stderr,"NVG_CPU_REBIND old=0x%llx new=0x%llx bytes=0x%llx retired=%d rc=%d\n",(unsigned long long)old,(unsigned long long)now,(unsigned long long)n,held,rc);
    return rc;
}
/* B5: between the old device's end and nvg_vfd_cpu_rebind the app's old CPU range must stay the app's. Freed, it is a
 * hole any mapping can take (the new device's own, another thread's, or the new mapping of another of the app's
 * memories: then the rebind answers 16 and the app's pointer is left on someone else's pages). So right after the memory
 * is freed the range becomes an inaccessible reservation that only the rebind replaces. alias: the range is not free, it
 * is the alias an earlier rebind left there (its mapping just ended): replaced in place. 0, 16 when a free range was
 * taken first, 22, 24 when the table is full. */
int nvg_vfd_cpu_hold(uint64_t old,uint64_t bytes,int alias){
    if(!old||!bytes||(old&4095u))return 22;
    const uint64_t n=(bytes+4095u)&~UINT64_C(4095);
    nvg_lock_timed(&lock,&lock_wait);
    int rc=0;unsigned k=0,spare=RETIRED_MAX;
    for(;k<retired_hw;k++){if(retired[k].address==old)break;if(!retired[k].address&&spare==RETIRED_MAX)spare=k;}
    if(k<retired_hw){   /* the RM unmap retired it and the guest's munmap has not come yet: it stays past that munmap */
        if(retired[k].bytes!=n)rc=22;else retired[k].held=1;
    }else{
        if(spare==RETIRED_MAX&&retired_hw<RETIRED_MAX)spare=retired_hw;
        if(spare==RETIRED_MAX)rc=24;
        else if(alias?alias_reserve_raw(old,n):reserve_unmapped_fixed(old,n))rc=alias?5:16;
        else{retired[spare].address=old;retired[spare].bytes=n;retired[spare].held=1;if(spare>=retired_hw)retired_hw=spare+1;}
    }
    nvg_lock_release(&lock,&lock_wait);
    if(rc)fprintf(stderr,"NVG_CPU_HOLD old=0x%llx bytes=0x%llx alias=%d rc=%d\n",(unsigned long long)old,(unsigned long long)n,alias,rc);
    return rc;
}
/* the alias ends (the memory it showed was freed), or a held range that no rebind took (the rebuild failed) */
int nvg_vfd_cpu_unbind(uint64_t old,uint64_t bytes){
    if(!old||!bytes||(old&4095u))return 22;
    const uint64_t n=(bytes+4095u)&~UINT64_C(4095);
    nvg_lock_timed(&lock,&lock_wait);
    for(unsigned k=0;k<retired_hw;k++)if(retired[k].address==old&&retired[k].bytes==n){retired[k].address=retired[k].bytes=0;retired[k].held=0;}
    nvg_lock_release(&lock,&lock_wait);
    return release_reserved(old,n)?5:0;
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
    nvg_lock_timed(&lock,&lock_wait);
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
        else if(!((NVG_IS_USERMODE(s->cls)&&s->bar1<=1&&d->device&&arg->length==NVG_WORKER_MAP_BYTES&&native_flags==0)||
                  (s->cls==NVG_RM_RUSD&&!d->device&&arg->length==NVG_WORKER_RUSD_BYTES&&native_flags==1)||
                  /* a heap that was made mappable by the MAP_FIXED request only (request_flags kept from its alloc) takes only it */
                  (s->cls==NVG_HEAP_MAP_KIND&&(arg->offset?arg->offset<s->map.bytes&&arg->length<=s->map.bytes-arg->offset&&s->map.request_flags!=NVG_MAP_FIXED_CUDA_FLAGS:
                    (arg->length==s->map.bytes||(r->va_default&&arg->length<s->map.bytes&&s->map.request_flags!=NVG_MAP_FIXED_CUDA_FLAGS)))&&   /* NVENC maps the 512 bytes it asked of a page */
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_map_claim(nvg_vfd target,size_t bytes,int prot,int flags,int64_t off,uint64_t *out){
    if(!out)return 14;
    if(flags!=1||(off!=0&&off!=(int64_t)NVG_WORKER_MAP_OFFSET))return 95;
    if(!((bytes&&bytes<=NVG_WORKER_HEAP_MAX&&(!(bytes&4095u)||bytes==512)&&(prot==3||(prot==2&&bytes==NVG_WORKER_MAP_BYTES)))||
         ((bytes==NVG_WORKER_RUSD_BYTES||bytes==NVG_WORKER_RUSD_PAGE)&&prot==1)))return 95;
    nvg_lock_timed(&lock,&lock_wait);int j=find(target),rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* The guest's mmap(fixed, MAP_SHARED|MAP_FIXED) of a NVG_MAP_FIXED_CUDA_FLAGS mapping: the caller (guest_consumers.c)
 * has checked that the guest holds [fixed, fixed+bytes); here the mapping must be exactly that request, alive, unclaimed,
 * read-write and whole. The guest's range then shows the same pages as the host mapping. */
int nvg_vfd_map_claim_fixed(nvg_vfd target,size_t bytes,int prot,uint64_t fixed,int64_t off){
    if(prot!=3||(off!=0&&off!=(int64_t)NVG_WORKER_MAP_OFFSET)||!fixed||(fixed&4095u)||!bytes||bytes>NVG_WORKER_HEAP_MAX||
       fixed>UINT64_MAX-bytes)return 95;
    nvg_lock_timed(&lock,&lock_wait);int j=find(target),rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_map_update(nvg_vfd fd,struct nvg_linux_update_map *arg){
    if(!arg)return 14;
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd),rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_map_unmap(nvg_vfd fd,struct nvg_linux_unmap_mem *arg){
    if(!arg)return 14;
    if(arg->flags&~3u)return 95;
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd),rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_map_munmap(uint64_t address,size_t bytes){
    nvg_lock_timed(&lock,&lock_wait);int rc=2;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    /* PA5 (k1-results/pa5-paso10: surface imports held vfd's lock 94 ms, 31 ms peaks in lanczos): the grant and the
     * dup run without vfd's lock; slot reserved (NVG_HEAP_PENDING), both objects pinned, recorded only if the
     * reservation is still there. */
    const uint32_t client=r->handle,dev=r->device_native,sid=e->surf_id,splane=e->surf_plane;const uint64_t ssize=e->surf_size;
    const uintptr_t cookie=s->cookie;const unsigned js=(unsigned)(s-objects),je=(unsigned)(e-objects);
    r->heaps[k].handle=NVG_HEAP_PENDING;if(k>=r->heaps_hw)r->heaps_hw=k+1;
    s->refs++;e->refs++;
    nvg_lock_release(&lock,&lock_wait);
    struct nvg_surf_share g={.version=NVG_SURF_SHARE_VERSION,.surface=sid,.plane=splane,.client=client,.size=ssize,.status=UINT32_MAX};
    struct nvg_dup55 q={.status=UINT32_MAX};
    int rc=surface_share(context,cookie,NVG_ESC_SURF_VRAM,&g),dup_sent=0;
    if(!rc&&(g.version!=NVG_SURF_SHARE_VERSION||g.surface!=sid||g.client!=client||g.status==UINT32_MAX))rc=5;
    fprintf(stderr,"NVG_SURFACE_GRANT rc=%d status=0x%x surface=%u plane=0x%x size=0x%llx granted=0x%llx block=0x%x\n",
        rc,g.status,sid,splane,(unsigned long long)ssize,(unsigned long long)g.size,g.block);
    /* refused by the kernel, or not usable here: the ICD sees a failed import and the plugin keeps its copy path */
    /* a ranged plane grant (plane bit 0x20000000) carries offset << 32 | bytes in its size word */
    const uint64_t need=(splane&0x20000000u)?(ssize&0xffffffffu):ssize;
    if(!rc&&(g.status||!g.source_client||!g.source_memory||!g.size||(g.size&65535u)||g.size<need||g.source_client==client))rc=22;
    if(!rc){
        dup_sent=1;
        q=(struct nvg_dup55){.client=client,.parent=dev,.object=input->object,.source_client=g.source_client,
            .source_object=g.source_memory,.status=UINT32_MAX};
        rc=va_dup(context,cookie,&q);
        if(!rc&&(q.client!=client||q.parent!=dev||q.object!=input->object||q.source_client!=g.source_client||
           q.source_object!=g.source_memory||q.flags||q.status==UINT32_MAX))rc=5;
        fprintf(stderr,"NVG_SURFACE_DUP rc=%d status=0x%x\n",rc,q.status);
    }
    nvg_lock_timed(&lock,&lock_wait);
    r=find_discovery_root(&objects[js],client);
    if(!r||k>=r->heaps_hw||r->heaps[k].handle!=NVG_HEAP_PENDING){
        fprintf(stderr,"NVG_SURFACE_IMPORT_ROOT_GONE client=0x%x rc=%d status=0x%x\n",client,rc,q.status);
        release_object(je);release_object(js);return rc?rc:16;
    }
    r->heaps[k].handle=0;
    if(rc){if(dup_sent)NVG_UNCERTAIN(s);release_object(je);release_object(js);return rc;}
    if(!q.status)r->heaps[k]=(struct discovery_heap_extra){.handle=input->object,.owner=r->handle,.imported=need,.size=g.size};
    arg->status=q.status;release_object(je);release_object(js);return 0;
}
int nvg_vfd_enable_surface_share(nvg_surf_share_fn fn){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=(!ready||!root_discovery||!register_query||!va_dup||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&surface_share)rc=16;
    if(!rc)surface_share=fn;
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Mark a freshly opened control descriptor as a surface token. It must hold nothing yet. */
int nvg_vfd_surface_token(nvg_vfd fd,uint32_t surface,uint32_t plane,uint64_t size){
    if(!surface||!size)return 22;
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* SURF_DIRTY on the connection of a root that can reach the GPU (the first attached one; the kernel checks the task
 * holds the surface). */
int nvg_vfd_surface_dirty(uint32_t surface,uint32_t plane,uint32_t block,uint32_t *status){
    if(!status)return 14;
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* SURF_VRAM again, without a token or a dup, on the root SURF_DIRTY uses (the one the import granted to: one root per
 * process). The kernel answers it as the grant it already holds (NVGA: no second share for the same client) after it
 * brought the plane's video memory up to date with what the CPU wrote since (NVGA-A4-superficies.md §9.3): a reader
 * calls it when IOSurfaceGetSeed moved. The answer's block names the video memory: another one means it moved. */
int nvg_vfd_surface_refresh(uint32_t surface,uint32_t plane,uint64_t size,uint32_t *status,uint32_t *block){
    if(!status||!block)return 14;
    if(!surface||!size)return 22;
    nvg_lock_timed(&lock,&lock_wait);
    int rc=95;
    if(ready&&surface_share){
        rc=19;
        for(unsigned j=0;rc==19&&j<objects_hw;j++){
            struct object *o=&objects[j];
            if(!o->refs||o->device||o->root_uncertain||!o->card_known)continue;
            for(unsigned k=0;k<o->roots_hw;k++){
                struct discovery_root *r=&o->roots[k];
                if(!r->handle||!root_access(r)||!r->device_native)continue;
                /* PA5 (k1-results/pa5-paso7: ~5 ms per call inside the kext, 1.8 s of vfd's lock in VideoToolbox probes):
                 * the share runs without vfd's lock, the object pinned; it touches no vfd state afterwards. */
                const uint32_t client=r->handle;const uintptr_t cookie=o->cookie;
                o->refs++;
                nvg_lock_release(&lock,&lock_wait);
                struct nvg_surf_share g={.version=NVG_SURF_SHARE_VERSION,.surface=surface,.plane=plane,.client=client,
                    .size=size,.status=UINT32_MAX};
                rc=surface_share(context,cookie,NVG_ESC_SURF_VRAM,&g);
                if(!rc&&(g.version!=NVG_SURF_SHARE_VERSION||g.surface!=surface||g.client!=client||g.status==UINT32_MAX))rc=5;
                if(!rc){*status=g.status;*block=g.status?0:g.block;}
                nvg_lock_timed(&lock,&lock_wait);
                release_object(j);
                break;
            }
        }
    }
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);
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
                /* PA5 (k1-results/pa5-free: imports held vfd's lock 80 ms, 33 ms peaks): the slot is reserved and both
                 * objects pinned; RM's index query and import run without vfd's lock, recorded only if the reservation
                 * is still there. */
                const uint32_t client=r->handle,dev=r->device_native;const uintptr_t scookie=s->cookie,ecookie=e->cookie;
                const uint64_t esize=e->export_size,emap=e->export_map_bytes;
                const unsigned js=(unsigned)(s-objects),je=(unsigned)(e-objects);
                r->heaps[k].handle=NVG_HEAP_PENDING;if(k>=r->heaps_hw)r->heaps_hw=k+1;
                s->refs++;e->refs++;
                nvg_lock_release(&lock,&lock_wait);
                uint32_t idx=0;
                rc=index_query(context,ecookie,&idx);
                if(!rc&&idx>INT32_MAX)rc=5;
                struct nvg_rm_control q={.status=UINT32_MAX};
                struct nvg_import_fd data={0};int sent=0;
                if(!rc){sent=1;
                    data=(struct nvg_import_fd){.fd=(int32_t)idx,.type=1,.device=dev,.parent=dev,.object=input->object};
                    const struct nvg_import_fd before=data;
                    q=(struct nvg_rm_control){.client=client,.object=client,.cmd=NVG_IMPORT_OBJECT_FD,
                        .params=(uintptr_t)&data,.size=sizeof(data),.status=UINT32_MAX};
                    rc=root_discovery(context,scookie,&q);
                    if(!rc&&(q.client!=client||q.object!=client||q.cmd!=NVG_IMPORT_OBJECT_FD||q.flags||
                       q.params!=(uintptr_t)&data||q.size!=sizeof(data)||q.status==UINT32_MAX||
                       memcmp(&data,&before,sizeof(data))))rc=5;
                }
                nvg_lock_timed(&lock,&lock_wait);
                r=find_discovery_root(&objects[js],client);
                if(!r||k>=r->heaps_hw||r->heaps[k].handle!=NVG_HEAP_PENDING){
                    fprintf(stderr,"NVG_IMPORT_FD_ROOT_GONE client=0x%x rc=%d status=0x%x\n",client,rc,q.status);
                    if(!rc)rc=16;
                }else{
                    r->heaps[k].handle=0;
                    /* a transport failure may have committed the dup: the root's names are no longer known */
                    if(rc){if(sent)NVG_UNCERTAIN(s);}
                    else{
                        if(!q.status){
                            r->heaps[k]=(struct discovery_heap_extra){.handle=input->object,.owner=r->handle,.size=esize};
                            /* B5: the import of a plainly mappable heap of this process maps as the heap did (the same
                             * pages: a device made again after a GPU fault reads the old device's host-visible memory) */
                            if(emap)
                                r->heaps[k].mapping=(struct discovery_subres){.guest=input->object,.native=input->object,
                                    .cls=NVG_HEAP_MAP_KIND,.map={.bytes=emap}};
                        }
                        arg->status=q.status;
                    }
                }
                fprintf(stderr,"NVG_IMPORT_FD_NATIVE rc=%d status=0x%x size=0x%llx\n",rc,q.status,(unsigned long long)esize);
                release_object(je);release_object(js);
            }
        }
    }
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);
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
static int free_discovery_heap_at(struct object *o,struct discovery_root *r,struct nvg_rm_free *arg,int unlocked){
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
        if(!extra->virt){
            /* RM frees a memory that is still mapped into a VA: it unmaps those mappings first (resserv 620.85.02,
             * clientFreeResource_IMPL: _clientUnmapInterBackRefMappings). The ICD counts on it when it tears down a
             * lost device (WindowServer on reinicio30: 34 such frees were refused here, so the memory stayed allocated
             * in RM and its name taken). Each bind of this memory is therefore unbound through RM, as its single
             * unmaps are, and then it is freed. What a live channel still runs on stays pinned, and that is checked
             * before anything is touched. */
            for(unsigned k=0;k<r->heaps_hw;k++)if(r->heaps[k].bound_memory==extra->handle&&(!r->heaps[k].handle||!r->heaps[k].virt||worker_channel_dependency(r,r->heaps[k].handle))){
                fprintf(stderr,"NVG_HEAP_FREE_PINNED object=0x%x reason=dma dependency=0x%x\n",arg->object,r->heaps[k].handle);return 16;
            }
            for(unsigned k=0;k<SPARSE_N(r);k++)if(r->sparse_binds[k].sparse&&r->sparse_binds[k].memory==extra->handle&&!find_extra_heap(r,r->sparse_binds[k].sparse)){
                fprintf(stderr,"NVG_HEAP_FREE_PINNED object=0x%x reason=sparse dependency=0x%x\n",arg->object,r->sparse_binds[k].sparse);return 16;
            }
            for(unsigned k=0;k<SPARSE_N(r);k++)if(r->sparse_binds[k].sparse&&r->sparse_binds[k].memory==extra->handle){
                struct discovery_heap_extra *sp=find_extra_heap(r,r->sparse_binds[k].sparse);
                const uint64_t at=r->sparse_binds[k].offset;
                uint32_t status=0;int rc=sparse_unbind(o,r,sp,&r->sparse_binds[k],&status);
                fprintf(stderr,"NVG_HEAP_FREE_UNBOUND object=0x%x dma=0x%x at=0x%llx rc=%d status=0x%x\n",arg->object,sp->handle,(unsigned long long)at,rc,status);
                if(rc)return rc;
                if(status){arg->status=status;return 0;}
            }
        }
        if(extra->virt)for(unsigned k=0;k<SPARSE_N(r);k++)if(r->sparse_binds[k].sparse==extra->handle){   /* sparse binds and R10 further binds */
            uint32_t status=0;int rc=sparse_unbind(o,r,extra,&r->sparse_binds[k],&status);if(rc)return rc;if(status){arg->status=status;return 0;}
        }
        /* GL's import mapping goes with its memory, as in RM: unmapped here if GL frees the memory first */
        if(extra->imported)for(unsigned k=0;k<r->heaps_hw;k++)if(r->heaps[k].gl_va&&r->heaps[k].bound_memory==extra->handle){
            uint32_t status=0;int rc=unbind_extra_heap(o,r,&r->heaps[k],0,&status);if(rc)return rc;if(status){arg->status=status;return 0;}
        }
        if(!extra->virt)for(unsigned k=0;k<r->heaps_hw;k++)if(r->heaps[k].bound_memory==extra->handle){   /* the first bind of a VA: as above */
            const uint32_t dma=r->heaps[k].handle;const uint64_t at=r->heaps[k].bound_offset;
            uint32_t status=0;int rc=unbind_extra_heap(o,r,&r->heaps[k],0,&status);
            fprintf(stderr,"NVG_HEAP_FREE_UNBOUND object=0x%x dma=0x%x at=0x%llx rc=%d status=0x%x\n",arg->object,dma,(unsigned long long)at,rc,status);
            if(rc)return rc;
            if(status){arg->status=status;return 0;}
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
    while(extra&&extra->gl_mapped){uint32_t status=0;int rc=gl_legacy_unmap(o,r,extra,&status);if(rc)return rc;if(status){arg->status=status;return 0;}}
    if(extra&&extra->mapping.map_target){
        if(getenv("NVG_VM_TRACE"))fprintf(stderr,"NVG_VM_TRACE heap free 0x%x with mapping address=0x%llx claimed=%u\n",arg->object,(unsigned long long)extra->mapping.map.address,extra->mapping.claimed);
        uint32_t status=0;int rc=release_subres_mapping(o,r,&extra->mapping,0,&status);if(rc)return rc;if(status){arg->status=status;return 0;}}
    struct nvg_rm_free q={.root=r->handle,.parent=r->device_native,.object=*slot,.status=UINT32_MAX};
    int rc;
    if(unlocked&&extra){
        /* PA5 (k1-results/pa5-free: heap frees held vfd's lock 54 ms): every dependency is gone, so RM's free of
         * the memory itself runs without vfd's lock. The entry is kept pending (handle NVG_HEAP_PENDING), the
         * object pinned; afterwards it is cleared, or given back if RM refused. The caller returns at once. */
        const uint32_t client=r->handle,handle=extra->handle,parent=r->device_native;const uintptr_t cookie=o->cookie;
        const unsigned j=(unsigned)(o-objects),k=(unsigned)(extra-r->heaps);
        extra->handle=NVG_HEAP_PENDING;o->refs++;
        nvg_lock_release(&lock,&lock_wait);
        rc=root_free(context,cookie,&q);
        nvg_lock_timed(&lock,&lock_wait);
        r=find_discovery_root(&objects[j],client);
        if(!r||k>=r->heaps_hw||r->heaps[k].handle!=NVG_HEAP_PENDING){
            fprintf(stderr,"NVG_HEAP_FREE_ROOT_GONE client=0x%x rc=%d status=0x%x\n",client,rc,q.status);
            release_object(j);return rc?rc:16;
        }
        extra=&r->heaps[k];extra->handle=handle;slot=&extra->handle;
        if(!rc&&(q.root!=client||q.parent!=parent||q.object!=handle||q.status==UINT32_MAX))rc=5;
        o=&objects[j];release_object(j);   /* o stays valid: the fd holds its own reference */
    }else{
        rc=root_free(context,o->cookie,&q);
        if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.object!=*slot||q.status==UINT32_MAX))rc=5;
    }
    if(rc){NVG_UNCERTAIN(o);return rc;}
    if(!q.status){
        /* a later heap may get the same handle: no UVM record keeps naming this one */
        if(extra)for(unsigned k=0;k<uvm_maps_hw;k++)if(uvm_maps[k].serial&&uvm_maps[k].client==r->handle&&uvm_maps[k].memory==extra->handle)uvm_maps[k].serial=0;
        if(extra)*extra=(struct discovery_heap_extra){0};else *slot=0;
    }
    fprintf(stderr,"NVG_HEAP_FREE_NATIVE object=0x%x result=0x%x\n",q.object,q.status);
    arg->status=q.status;return 0;
}
static int free_discovery_heap(struct object *o,struct discovery_root *r,struct nvg_rm_free *arg){return free_discovery_heap_at(o,r,arg,0);}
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
    if(kind==4?!typed_sparse(in->type):in->type!=0&&!notifier&&!gl_typed&&!va_typed&&!(kind==1&&generic_phys_heap_profile(in)))NVG_EXTRA_REFUSE(95,"type_attr");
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
    /* PA5 (k1-results/pa5-paso2: 529 ms of vfd's lock held here across 23 processes): the slot is reserved, the object
     * pinned, and RM allocates without vfd's lock; afterwards the root is found again, and the allocation is recorded
     * only if the reservation is still there (a root freed meanwhile took the memory with it in RM). */
    r->heaps[k].handle=NVG_HEAP_PENDING;if(k>=r->heaps_hw)r->heaps_hw=k+1;
    struct discovery_heap_extra *const reserved=r->heaps;const uint32_t client=r->handle;const unsigned j=(unsigned)(o-objects);
    struct nvg_heap32 q={.root=r->handle,.parent=r->device_native,.function=2,.vaspace=virt?vn:0,.status=UINT32_MAX};
    q.data.alloc.owner=notifier?r->device_native:in->owner;q.data.alloc.memory=in->memory;q.data.alloc.type=in->type;q.data.alloc.flags=in->flags;q.data.alloc.attr=in->attr;
    q.data.alloc.attr2=in->attr2;q.data.alloc.size=in->size;q.data.alloc.alignment=in->alignment;
    q.data.alloc.range_begin=in->range_begin;q.data.alloc.range_end=in->range_end;
    if(fixed)q.data.alloc.offset=in->offset;
    if(dims){q.data.alloc.width=in->width;q.data.alloc.height=in->height;}
    const uintptr_t cookie=o->cookie;
    o->refs++;
    nvg_lock_release(&lock,&lock_wait);
    int rc=heap_query(context,cookie,&q);
    nvg_lock_timed(&lock,&lock_wait);
    r=find_discovery_root(&objects[j],client);
    if(!r||r->heaps!=reserved||r->heaps[k].handle!=NVG_HEAP_PENDING){
        fprintf(stderr,"NVG_HEAP_EXTRA_ROOT_GONE client=0x%x rc=%d status=0x%x\n",client,rc,q.status);
        release_object(j);return rc?rc:16;
    }
    r->heaps[k].handle=0;
    if(!rc&&(q.root!=r->handle||q.parent!=r->device_native||q.function!=2||q.vaspace!=(virt?vn:0)||q.ivc||
        q.status==UINT32_MAX||(!q.status&&(!q.data.alloc.memory||((!virt||sparse)&&q.data.alloc.memory!=in->memory)))||
        (q.status&&q.data.alloc.memory!=in->memory&&!(fixed&&!in->memory))))rc=5;   /* B5: a refused fixed VA may echo a name RM never made */
    if(!rc&&!q.status){
        uint32_t obj=q.data.alloc.memory;
        if(root_native_used(r,obj)||root_guest_used(r,obj))rc=5;
        else{
            r->heaps[k]=(struct discovery_heap_extra){.handle=obj,.owner=in->owner,.virt=virt,.va=vn,.sysmem=!virt&&((q.data.alloc.attr>>25)&3u)!=0,.sparse=sparse,.gl_sparse=kind==3&&gl_sparse_va_profile(in),.gl_image=kind==1&&gl_phys_profile(in),.gl_va=kind==2&&gl_va_profile(in)?in->size:0,.size=q.data.alloc.size,.offset=q.data.alloc.offset};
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
            if(!virt&&!r->heaps[k].mapping.native&&(in->flags==0x400du||in->flags==0x1400du||in->flags==0x410du||(generic_phys_heap_profile(in)&&!(in->flags&0x8000u))||
               (!own_va(r)&&r->legacy_native&&in->flags==0x1c101u))&&   /* NVENC's own client says MAP_NOT_REQUIRED and maps: RM decides */
                 /* 0x410d: Zink's host-visible VIDMEM */
               q.data.alloc.size>=in->size&&q.data.alloc.size<=NVG_WORKER_HEAP_MAX&&
               (!(q.data.alloc.size&4095u)||q.data.alloc.size==512))
                r->heaps[k].mapping=(struct discovery_subres){.guest=obj,.native=obj,.cls=NVG_HEAP_MAP_KIND,.map={.bytes=q.data.alloc.size}};
            /* The same request for the client's own memory of any other page size, placement or alignment: what libcuda asks
             * differs by card, and RM has already said yes to the memory. */
            if(!virt&&!r->heaps[k].mapping.native&&in->owner==r->handle&&(in->flags&0x8000u)&&generic_phys_heap_profile(in)&&
               q.data.alloc.size>=in->size&&!(q.data.alloc.size&4095u))
                r->heaps[k].mapping=(struct discovery_subres){.guest=obj,.native=obj,.cls=NVG_HEAP_MAP_KIND,.device_ok=r->heaps[k].sysmem,
                    .map={.bytes=q.data.alloc.size,.request_flags=NVG_MAP_FIXED_CUDA_FLAGS}};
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
    release_object(j);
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
