/* Part of native/vfd.c (audit PC11: vfd.c split by phase). Included once, from vfd.c only:
 * it shares vfd.c's static state and is not a translation unit of its own. */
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
    if(root_discovery)return generic_control(fd,arg);   /* PC2 (Isaac 19-dic): past escape and size, RM checks the rest */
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    if(root_discovery)return generic_control(fd,arg);   /* PC2 (Isaac 19-dic): past escape and size, RM checks the rest */
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    if(root_discovery)return generic_control(fd,arg);   /* PC2 (Isaac 19-dic): past escape and size, RM checks the rest */
    if(!arg->params)return 14;
    union {uint64_t align;uint32_t w[2];unsigned char b[8];} in={0},local;
    memcpy(&in,(const void*)(uintptr_t)arg->params,size);
    const int ok=arg->cmd==0x20808165u?!in.b[0]:arg->cmd==0x2080016cu?in.w[0]<=2&&!in.w[1]:
        arg->cmd==0x2080a006u?!in.w[0]&&(in.w[1]==1||in.w[1]==2):!in.w[0];
    if(!ok)return generic_control(fd,arg);   /* other inline inputs: RM validates */
    local=in;
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
static int worker_readonly_query(nvg_vfd fd,struct nvg_rm_control *arg,int slot){
    if(arg->flags||arg->size!=worker_readonly[slot].size)return 95;
    if(root_discovery)return generic_control(fd,arg);   /* PC2 (Isaac 19-dic): past escape and size, RM checks the rest */
    if(!arg->params)return 14;
    union {uint64_t align;uint32_t words[172];unsigned char bytes[688];} local={0};
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    if(root_discovery)return generic_control(fd,arg);   /* PC2 (Isaac 19-dic): past escape and size, RM checks the rest */
    if(!arg->params)return 14;
    struct nvg_gpu_atomics input,local={0};
    int rc=caps_copyin(&input,arg->params,sizeof(input));if(rc)return rc;
    if(input.cap_type>1||input.dbdf){
        return generic_control(fd,arg);}   /* other capType/dbdf: RM validates */
    local.cap_type=input.cap_type;
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
static int worker_gid_info(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->flags||arg->size!=sizeof(struct nvg_gid_info))return 95;
    if(root_discovery)return generic_control(fd,arg);   /* PC2 (Isaac 19-dic): past escape and size, RM checks the rest */
    if(!arg->params)return 14;
    struct nvg_gid_info input,local={0};
    int rc=caps_copyin(&input,arg->params,sizeof(input));if(rc)return rc;
    if(input.index||(input.flags!=NVG_GID_FLAGS_ASCII&&input.flags!=NVG_GID_FLAGS_BINARY)){
        return generic_control(fd,arg);}   /* other index/flags: RM validates */
    local.flags=input.flags;
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Inline scalar GPU information array. NVIDIA validates 1..73 entries
 * and indexes <73; allow only ordinary index type (no partition IDs).
 * RM's GSP forwarding may mark the reserved high bit internally;
 * only accept an otherwise identical index and restore caller's index. */
static int worker_gpu_info_v2(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->flags||arg->size!=sizeof(struct nvg_gpu_info_v2))return 95;
    if(root_discovery)return generic_control(fd,arg);   /* PC2 (Isaac 19-dic): past escape and size, RM checks the rest */
    if(!arg->params)return 14;
    struct nvg_gpu_info_v2 input,local={0};
    memcpy(&input,(const void*)(uintptr_t)arg->params,sizeof(input));
    if(!input.count||input.count>NVG_GPU_INFO_V2_MAX)return 22;
    local.count=input.count;
    for(unsigned k=0;k<input.count;k++){
        if(input.entries[k].index>=NVG_GPU_INFO_V2_MAX)return 95;
        local.entries[k].index=input.entries[k].index;
    }
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Fixed-layout, read-only initialization queries from Linux reference.
 * No private BINAPI selector or PERF_BOOST forwarding. */
static int worker_engine_query(nvg_vfd fd,struct nvg_rm_control *arg){
    union {struct nvg_engine_partners partners;struct nvg_ce_caps_v2 ce;struct nvg_ce_pce_mask mask;uint8_t persistent;} in={0},out={0};
    size_t size=arg->cmd==NVG_ENGINE_PARTNERS?sizeof(in.partners):
        arg->cmd==NVG_CE_CAPS_V2?sizeof(in.ce):arg->cmd==NVG_CE_PCE_MASK?sizeof(in.mask):1;
    if(arg->flags||arg->size!=size)return 95;
    if(root_discovery)return generic_control(fd,arg);   /* PC2 (Isaac 19-dic): past escape and size, RM checks the rest */
    int rc=caps_copyin(&in,arg->params,size);if(rc)return rc;
    if(arg->cmd==NVG_ENGINE_PARTNERS){
        if(in.partners.engine>=0x54||!in.partners.cls||in.partners.runqueue>3)return 95;
        out.partners.engine=in.partners.engine;out.partners.cls=in.partners.cls;out.partners.runqueue=in.partners.runqueue;
    }else if(arg->cmd==NVG_CE_CAPS_V2||arg->cmd==NVG_CE_PCE_MASK){
        if(!in.mask.engine||in.mask.engine>=0x54)return 95;
        out.mask.engine=in.mask.engine;
    }
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);rc=9;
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
    nvg_lock_release(&lock,&lock_wait);free(local);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* The classes a GPU_GET_CLASSLIST_V2 answer names, of those vfd cares about. */
static void class_list_known(const struct nvg_class_list *c,int *tsg_,int *ctx_,int *channel_,int *usermode_,uint32_t *engine_mask_){
    int tsg=0,ctx=0,channel=0,usermode=0;uint32_t engine_mask=0;
    for(uint32_t j=0;j<c->count;j++){
        if(c->ids[j]==NVG_RM_TSG)tsg=1;
        if(c->ids[j]==NVG_RM_CTXSHARE)ctx=1;
        if(NVG_IS_GPFIFO(c->ids[j])&&c->ids[j]!=NVG_RM_GPFIFO_A)channel|=1;
        if(c->ids[j]==NVG_RM_GPFIFO_A)channel|=2;
        if(c->ids[j]==NVG_RM_USERMODE)usermode=1;
        if(NVG_IS_COPY(c->ids[j]))engine_mask|=1u;
        if(c->ids[j]==NVG_RM_2D)engine_mask|=2u;
        if(NVG_IS_3D(c->ids[j]))engine_mask|=4u;
        if(NVG_IS_COMPUTE(c->ids[j]))engine_mask|=8u;
        if(c->ids[j]==0x9072u)engine_mask|=16u;
        if(NVG_IS_I2M(c->ids[j]))engine_mask|=32u;
        if(NVG_IS_OFA(c->ids[j]))engine_mask|=64u;
        if(NVG_IS_NVDEC(c->ids[j]))engine_mask|=128u;
        if(NVG_IS_NVENC(c->ids[j]))engine_mask|=256u;
    }
    *tsg_=tsg;*ctx_=ctx;*channel_=channel;*usermode_=usermode;*engine_mask_=engine_mask;
}
/* A client that never asked for V2 (NVENC asks the pointer form, NV0080 0x800201): ask RM for it on its device, so
 * that the channel and engine checks know what RM has. */
static void worker_learn_classes(struct object *o,struct discovery_root *r){
    if(r->channel_known||!root_discovery||!r->device_native)return;
    struct nvg_class_list c={0};
    struct nvg_rm_control q={.client=r->handle,.object=r->device_native,.cmd=NVG_CLASS_LIST,
        .params=(uintptr_t)&c,.size=sizeof(c),.status=UINT32_MAX};
    if(root_discovery(context,o->cookie,&q)||q.status||!c.count||c.count>NVG_CLASS_MAX)return;
    int usermode;
    class_list_known(&c,&r->tsg_known,&r->ctx_known,&r->channel_known,&usermode,&r->engine_known);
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
    if(root_discovery&&arg->cmd!=NVG_CLASS_LIST&&arg->cmd!=NVG_ENGINE_LIST)return generic_control(fd,arg);   /* PC2 (Isaac 19-dic): past escape and size, RM checks the rest; the class and engine lists tell vfd what RM has */
    if(!arg->params)return 14;
    nvg_lock_timed(&lock,&lock_wait);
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
                            int tsg,ctx,channel,usermode;uint32_t engine_mask;
                            class_list_known(&local.classes,&tsg,&ctx,&channel,&usermode,&engine_mask);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
static int handle_unknown(struct discovery_root *r,uint32_t h);   /* vfd_generic.inc */
#define NVG_ERR_OBJECT_NOT_FOUND 0x57u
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Additional read-only controls on the existing root-only profile.
 * No child allocation callback or raw user-selected escape is enabled. */
int nvg_vfd_enable_root_discovery(nvg_gpu_info_fn fn){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=(!ready||!root_alloc||!card_query||gpu_info||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&root_discovery)rc=16;
    if(!rc)root_discovery=fn;
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_enable_worker_dma(nvg_dma_map_fn bind,nvg_dma_unmap_fn unbind){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=(!ready||!root_discovery||!register_query||!bind||!unbind)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&(dma_map||dma_unmap))rc=16;
    if(!rc){dma_map=bind;dma_unmap=unbind;}
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_enable_heap(nvg_heap_fn fn){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=(!ready||!root_discovery||!register_query||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&heap_query)rc=16;
    if(!rc)heap_query=fn;
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_enable_legacy_local(nvg_legacy_local_fn fn){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=(!ready||!root_discovery||!register_query||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&legacy_local_query)rc=16;
    if(!rc)legacy_local_query=fn;
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_enable_os_descriptor(nvg_legacy_local_fn fn){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=(!ready||!root_discovery||!register_query||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&os_descriptor_query)rc=16;
    if(!rc)os_descriptor_query=fn;
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_enable_system_memory(nvg_system_memory_fn fn){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=(!ready||!root_discovery||!register_query||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&system_memory_query)rc=16;
    if(!rc)system_memory_query=fn;
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_enable_persistent_map(nvg_pmap_start_fn start,nvg_pmap_update_fn update,nvg_pmap_end_fn end){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=(!ready||!root_discovery||!register_query||!start||!update||!end)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&pmap_start)rc=16;
    if(!rc){pmap_start=start;pmap_update=update;pmap_end=end;}
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_enable_va_dup(nvg_dup_fn fn){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=(!ready||!root_discovery||!register_query||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&va_dup)rc=16;
    if(!rc)va_dup=fn;
    nvg_lock_release(&lock,&lock_wait);return rc;
}
int nvg_vfd_enable_rm_share(nvg_share_fn fn){
    nvg_lock_timed(&lock,&lock_wait);
    int rc=(!ready||!root_discovery||!register_query||!fn)?22:0;
    for(int i=0;!rc&&i<handles_hw;i++)if(handles[i].token)rc=16;
    if(!rc&&rm_share)rc=16;
    if(!rc)rm_share=fn;
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Read-only queries on the owned NV_CONFIDENTIAL_COMPUTE object (ctrlcb33.h), outputs only:
 * GET_CAPABILITIES (six NvU8), GET_GPUS_STATE and GET_GPUS_TDISP_STATE (one NvBool). The guest's
 * object name is translated to RM's; nothing of the guest's buffer is sent. */
static int cc_control(nvg_vfd fd,struct nvg_rm_control *arg){
    size_t size=arg->cmd==0xcb330101u?6:(arg->cmd==0xcb330104u||arg->cmd==0xcb33010du)?1:0;
    if(!size||arg->flags||arg->size!=size)return 95;
    if(!arg->params)return 14;
    uint8_t out[8]={0};
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);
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
static uint32_t handle_native(struct discovery_root *r,uint32_t h);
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
    nvg_lock_timed(&lock,&lock_wait);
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
            if(!native)native=handle_native(r,in.object);   /* any other object of this root: RM knows its address space, or says it has none */
            if(!native||native==r->handle)rc=22;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Read-only ZBC range query on an owned class 0x9096 resource. */
/* The ICD requests a documented, client-scoped two-second P-state
 * boost. No custom clock, voltage or power setting.
 * The one other request seen is forwarded too (NVG_CUDA_PERF_BOOST=0 turns it off; 2508c38b:docs/historico/cuda-perf-boost.md): libcuda's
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
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);rc=9;
    if(ready&&i>=0){
        struct object *o=&objects[handles[i].object];
        struct discovery_root *r=find_discovery_root(o,arg->client);
        if(o->device)rc=25;
        else if(!root_discovery||!register_query)rc=95;
        else if(o->root_uncertain)rc=16;
        else if(!r||!root_access(r)||!r->numa_known||!o->card_known||!r->subdevice_native||arg->object!=r->subdevice_guest)rc=22;
        else{
            /* PA5 (k1-results/pa5-retencion: 322 ms held across 23 processes): RM is called without vfd's lock, the
             * object pinned; the root is found again before its boost flag is recorded */
            const uint32_t client=r->handle,sub=r->subdevice_native;const uintptr_t cookie=o->cookie;const unsigned j=(unsigned)(o-objects);
            o->refs++;
            nvg_lock_release(&lock,&lock_wait);
            struct nvg_rm_control q={.client=client,.object=sub,.cmd=arg->cmd,.params=(uintptr_t)p,.size=sizeof(p),.status=UINT32_MAX};
            rc=root_discovery(context,cookie,&q);
            if(!rc&&(q.client!=client||q.object!=sub||q.cmd!=arg->cmd||q.flags||q.params!=(uintptr_t)p||q.size!=sizeof(p)||q.status==UINT32_MAX))rc=5;
            nvg_lock_timed(&lock,&lock_wait);
            r=find_discovery_root(&objects[j],client);
            if(!rc)arg->status=q.status;
            if(!rc&&!q.status&&cuda&&r)r->cuda_boost=1;
            if(!rc&&!q.status&&clear&&r)r->cuda_boost=0;
            release_object(j);
            fprintf(stderr,"NVG_PERF_BOOST_NATIVE rc=%d status=0x%x flags=0x%x duration=%u kind=%s\n",rc,q.status,in[0],in[1],
                    icd?"icd-2s":cuda?"cuda-until-clear":"clear");
        }
    }
    nvg_lock_release(&lock,&lock_wait);return rc;
}
static int worker_zbc_range(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->flags||arg->size!=sizeof(struct nvg_zbc_table_size))return 95;
    if(root_discovery)return generic_control(fd,arg);   /* PC2 (Isaac 19-dic): past escape and size, RM checks the rest */
    struct nvg_zbc_table_size in={0};
    int rc=caps_copyin(&in,arg->params,sizeof(in));if(rc)return rc;
    if(in.type<1||in.type>3)return 95;
    struct nvg_zbc_table_size out={.type=in.type};
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Legacy nested engine-list pointer is never passed to RM: use V2. */
static int worker_zbc_entry(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->flags||arg->size!=sizeof(struct nvg_zbc_entry))return 95;
    if(root_discovery)return generic_control(fd,arg);   /* PC2 (Isaac 19-dic): past escape and size, RM checks the rest */
    struct nvg_zbc_entry in={0};
    int rc=caps_copyin(&in,arg->params,sizeof(in));if(rc)return rc;
    if(in.type<1||in.type>3)return 95;
    struct nvg_zbc_entry out={.index=in.index,.type=in.type};
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* NVIDIA ctrl9096.h: client-owned ZBC clear values, no raw register writes.
 * RM chooses the table entry, enforces capacity, and owns its lifetime. */
static int worker_zbc_set(nvg_vfd fd,struct nvg_rm_control *arg){
    const uint32_t color_formats[]={0,1,2,4,8,12,16,20,22,24,28,32,36,40,44,48,52,56,60,64};
    unsigned type=arg->cmd==0x90960101u?1:arg->cmd==0x90960102u?2:3;
    uint32_t size=type==1?40:12,fmt=type==1?8:1,skip=type==1?36:8;
    if(arg->flags||arg->size!=size)return 95;
    if(root_discovery)return generic_control(fd,arg);   /* PC2 (Isaac 19-dic): past escape and size, RM checks the rest */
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
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);rc=9;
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
    nvg_lock_release(&lock,&lock_wait);free(guest);free(native);free(chid);return rc;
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
    if(root_discovery)return generic_control(fd,arg);   /* PC2 (Isaac 19-dic): past escape and size, RM checks the rest */
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd),rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
static int worker_context_properties(nvg_vfd fd,struct nvg_rm_control *arg){
    struct {uint32_t engine,alignment,size;} p={0};
    if(arg->flags||arg->size!=sizeof(p))return 95;
    int rc=caps_copyin(&p,arg->params,sizeof(p));if(rc)return rc;
    if(p.engine>=0x1au)return 95;
    uint32_t engine=p.engine;p.alignment=p.size=0;
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd);rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Enable, soft-disable or release this client's recovery watchdog request, never hard-disable it (0x2080220a, which
 * blocks other clients' enables). SOFT_DISABLE (libcuda's cuInit, 2026-12-04) never overrides an enable request:
 * kwdtWatchdogChangeState (620.70.06 kernel_watchdog.c) only counts it, and disables the watchdog only when no
 * client holds an enable or disable request, which is the state RM initializes the watchdog to. Released with the
 * Subdevice (RM_CLIENT_DESTRUCTION). */
static int worker_watchdog(nvg_vfd fd,struct nvg_rm_control *arg){
    if(arg->flags||arg->params||arg->size)return 95;
    if(root_discovery)return generic_control(fd,arg);   /* PC2 (Isaac 19-dic): past escape and size, RM checks the rest */
    nvg_lock_timed(&lock,&lock_wait);int i=find(fd),rc=9;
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
    nvg_lock_release(&lock,&lock_wait);return rc;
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
        nvg_lock_timed(&lock,&lock_wait);int discovery=root_discovery!=NULL;nvg_lock_release(&lock,&lock_wait);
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
    nvg_lock_timed(&lock,&lock_wait);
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
    nvg_lock_release(&lock,&lock_wait);return rc;
}
/* Only one device and one subdevice under this generated root. No shared
 * clients, arbitrary VA settings, caller-selected handles or nested pointers. */
static int engine_slot(uint32_t cls){
    return NVG_IS_COPY(cls)?0:cls==NVG_RM_2D?1:NVG_IS_3D(cls)?2:NVG_IS_COMPUTE(cls)?3:-1;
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
    }else if(NVG_IS_GPFIFO(arg->cls)&&arg->cls!=NVG_RM_GPFIFO_A){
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
        }else if(NVG_IS_GPFIFO(arg->cls)&&arg->cls!=NVG_RM_GPFIFO_A){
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
