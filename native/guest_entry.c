/* SysV variadic entry points for the experimental guest descriptor profile.
 * The fixed-argument internal helpers are not direct substitutes for open/fcntl. */
#include "guest_fd.h"
#include "uvm_fd.h"
#include "vfd.h"
#include <stdarg.h>
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <stdlib.h>
#include <pthread.h>
#include <stdio.h>
#include "nvg_note.h"   /* refusals reach the unified log too */
#include <errno.h>
#include <time.h>
#include "io_trace.h"
#ifdef __APPLE__
#include <mach/mach.h>
#include <mach/mach_vm.h>
#endif
/* Stage 92: read only the exact device-class input in this worker's own
 * address space. Never forward or allocate based on this diagnostic.
 * The Linux caller uses size=0 for this class; pointer validity alone
 * does not prove the caller intended the full native structure. */
static void trace_device_alloc64(const struct nvg_rm_alloc64 *x){
    if(x->cls!=NVG_RM_DEVICE||!x->params||x->rights||x->flags||
       x->size||!x->root||x->parent!=x->root||!x->object)return;
#ifdef __APPLE__
    struct nvg_device_params d={0};
    mach_vm_size_t copied=0;
    kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),
        (mach_vm_address_t)x->params,sizeof(d),
        (mach_vm_address_t)(uintptr_t)&d,&copied);
    if(kr!=KERN_SUCCESS||copied!=sizeof(d)){
        fprintf(stderr,"NVG_DEVICE_ALLOC64_INPUT unavailable kr=%d bytes=%llu\n",
            (int)kr,(unsigned long long)copied);
        return;
    }
    fprintf(stderr,"NVG_DEVICE_ALLOC64_INPUT diagnostic_only=1 bytes=%zu device=%u share=0x%x target_client=0x%x target_device=0x%x flags=0x%x va_size=0x%llx va_start=0x%llx va_limit=0x%llx va_mode=%u pad=0x%x pad2=0x%x\n",
        sizeof(d),d.device,d.share,d.target_client,d.target_device,d.flags,
        (unsigned long long)d.va_size,(unsigned long long)d.va_start,
        (unsigned long long)d.va_limit,d.va_mode,d.pad,d.pad2);
#else
    fprintf(stderr,"NVG_DEVICE_ALLOC64_INPUT unavailable platform=non_darwin\n");
#endif
}
NVG_IO_ENABLE(nvg_ioctl_trace_enable)
int *nvg_errno_location(void);
static int ioctl_result(int fd,unsigned long request,int rc){
    if(nvg_io_take()||rc<0){
        int saved=errno;
        fprintf(stderr,"NVG_IOCTL fd=%d request=0x%lx rc=%d guest_errno=%d\n",fd,request,rc,rc<0?*nvg_errno_location():0);
        fflush(stderr);errno=saved;
    }
    return rc;
}
static unsigned mode_arg(int flags,va_list ap){
    return (flags&0x40)?va_arg(ap,unsigned int):0;
}
int nvg_guest_open_abi(const char *p,int flags,...){
    va_list ap;va_start(ap,flags);unsigned mode=mode_arg(flags,ap);va_end(ap);
    return nvg_guest_open(p,flags,mode);
}
int nvg_guest_openat_abi(int dir,const char *p,int flags,...){
    va_list ap;va_start(ap,flags);unsigned mode=mode_arg(flags,ap);va_end(ap);
    return nvg_guest_openat(dir,p,flags,mode);
}
int nvg_guest_dup_abi(int fd){return nvg_guest_dup(fd,0,0);}
int nvg_guest_pipe_abi(int out[2]){return nvg_guest_pipe2(out,0);}
int nvg_guest_fcntl_abi(int fd,int cmd,...){
    int arg=0;
    switch(cmd){
        case 0:case 2:case 4:case 1030:{
            va_list ap;va_start(ap,cmd);arg=va_arg(ap,int);va_end(ap);break;
        }
        case 1:case 3:break;
        case 5:case 6:case 7:{   /* record locks: a struct flock pointer */
            va_list ap;va_start(ap,cmd);void *l=va_arg(ap,void*);va_end(ap);return nvg_guest_lock(fd,cmd,l);
        }
        default:*nvg_errno_location()=95;return -1;
    }
    return nvg_guest_fcntl(fd,cmd,arg);
}

/* Translate only the already reviewed unprivileged zero-parameter
 * root allocation. FINN_SERIALIZED is equivalent here only because
 * there is no payload to deserialize; do not drop actual rights. */
static int alloc64(int fd,struct nvg_rm_alloc64 *arg){
    if(!arg){*nvg_errno_location()=14;return -1;}
    struct nvg_rm_alloc64 x=*arg;
    if(nvg_io_take()){
        int saved=errno;
        fprintf(stderr,"NVG_ALLOC64 root=0x%x parent=0x%x object=0x%x class=0x%x params_present=%d rights_present=%d size=%u flags=0x%x status=0x%x\n",
            x.root,x.parent,x.object,x.cls,!!x.params,!!x.rights,x.size,x.flags,x.status);
        trace_device_alloc64(&x);
#ifdef __APPLE__
        /* Public NV0005_ALLOC_PARAMETERS. Capture identifiers only; the
         * OS-event data field is a Linux event token, not a native pointer. */
        if((x.cls==0x79u||x.cls==0x5u)&&x.params&&!x.flags&&!x.rights&&(!x.size||x.size==24)){
            struct {uint32_t client,resource,cls,index;uint64_t data;} p={0};mach_vm_size_t copied=0;
            if(mach_vm_read_overwrite(mach_task_self(),x.params,sizeof(p),(mach_vm_address_t)(uintptr_t)&p,&copied)==KERN_SUCCESS&&copied==sizeof(p))
                nvg_note_trail("NVG_RM_EVENT_INPUT diagnostic_only=1 client=0x%llx resource=0x%llx class=0x%llx index=0x%llx data_present=%llu",
                    p.client,p.resource,p.cls,p.index,!!p.data);
        }
        /* Diagnostic only: the current standalone channel path does not
         * establish ownership for ICD clients. Capture the reviewed scalar
         * layout, but keep the allocation refused pending that proof. */
        if(x.cls==NVG_RM_TSG&&x.params&&!x.size&&!x.flags&&!x.rights){
            struct nvg_tsg_params t={0};mach_vm_size_t copied=0;
            kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),x.params,sizeof(t),(mach_vm_address_t)(uintptr_t)&t,&copied);
            if(kr==KERN_SUCCESS&&copied==sizeof(t))
                fprintf(stderr,"NVG_TSG_ALLOC64_INPUT diagnostic_only=0 error=0x%x ecc=0x%x vaspace=0x%x engine=0x%x vgpu=%u reserved=0x%x reserved2=0x%x internal_flags=0x%x\n",
                    t.error,t.ecc,t.vaspace,t.engine,t.vgpu,t.reserved,t.reserved2,t.internal_flags);
            else fprintf(stderr,"NVG_TSG_ALLOC64_INPUT unavailable kr=%d bytes=%llu\n",(int)kr,(unsigned long long)copied);
        }
#endif
        fflush(stderr);errno=saved;
    }
    /* NV_MEMORY_MAPPER: typed 24-byte allocation parameters, size zero or exact. */
    if(x.cls==0xfeu){
        uint32_t p[6]={0};
        if(x.flags||x.rights||!x.root||!x.parent||!x.object||!x.params||(x.size&&x.size!=sizeof(p))){*nvg_errno_location()=95;return -1;}
#ifdef __APPLE__
        mach_vm_size_t copied=0;
        if(mach_vm_read_overwrite(mach_task_self(),x.params,sizeof(p),(mach_vm_address_t)(uintptr_t)&p,&copied)!=KERN_SUCCESS||copied!=sizeof(p)){*nvg_errno_location()=14;return -1;}
#else
        memcpy(p,(const void*)(uintptr_t)x.params,sizeof(p));
#endif
        struct nvg_rm_alloc a={.root=x.root,.parent=x.parent,.object=x.object,.cls=x.cls,.params=(uintptr_t)p,.size=sizeof(p),.status=x.status};
        int rc=nvg_guest_root_alloc(fd,&a);
        if(!rc)arg->status=a.status;
        return rc;
    }
    /* NV01_MEMORY_LOCAL_USER (0x40) with NV_MEMORY_ALLOCATION_PARAMS (nvos.h 620.70.06, 128 bytes; size zero means the
     * class size, as RM's rmapiParamsCopyInit does). RM's own NVOS32_FUNCTION_ALLOC_SIZE is this very allocation:
     * rmapi_deprecated_vidheapctrl.c copies the AllocSize fields into NV_MEMORY_ALLOCATION_PARAMS and RmAllocs class
     * 0x40 on hObjectParent (0x3e when VIRTUAL, 0x3e/0x40 by attr LOCATION). So the request is sent as that ALLOC_SIZE,
     * with the caller's handle (MEMORY_HANDLE_PROVIDED, which only names the handle: mem_list.c is its sole other user),
     * through the same owned-root, profile, range and VA checks as every heap allocation, and RM's outputs are copied
     * back. Fields ALLOC_SIZE cannot carry (pitch, internalflags, tag, a range without USE_BEGIN_END) must be zero, VIRTUAL
     * and non-VIDMEM are refused here: what reaches RM is exactly what the caller asked for. libcuda asks for it at
     * cuDevicePrimaryCtxRetain after UVM_REGISTER_GPU_VASPACE (k1cuctx2, 2026-12-04).
     * NV01_MEMORY_SYSTEM (0x3e) is the same ALLOC_SIZE with attr LOCATION other than VIDMEM (RM picks 0x3e exactly then,
     * rmapi_deprecated_vidheapctrl.c), so it takes this path with that one difference: LOCATION must not be VIDMEM, as
     * 0x40's must be. libcuda asks for it right after its UVM 0x49/0x21 (k1cuctx8). */
    if(x.cls==0x40u||x.cls==0x3eu){
        const int sysmem=x.cls==0x3eu;const char *tag=sysmem?"MEMSYS":"MEMLOCAL";
        struct mem_alloc {uint32_t owner,type,flags,width,height;int32_t pitch;uint32_t attr,attr2,format,compr,zcull,pad;
            uint64_t range_lo,range_hi,size,alignment,offset,limit,address;uint32_t ctag,vaspace,internal,tag;int32_t numa;uint32_t pad2;} m={0};
        _Static_assert(sizeof(struct mem_alloc)==128&&offsetof(struct mem_alloc,range_lo)==48&&offsetof(struct mem_alloc,address)==96&&
                       offsetof(struct mem_alloc,ctag)==104&&offsetof(struct mem_alloc,numa)==120,"NV_MEMORY_ALLOCATION_PARAMS");
        if(x.flags||x.rights||!x.root||!x.parent||!x.object||!x.params||(x.size&&x.size!=sizeof(m))){*nvg_errno_location()=95;return -1;}
#ifdef __APPLE__
        mach_vm_size_t copied=0;
        if(mach_vm_read_overwrite(mach_task_self(),x.params,sizeof(m),(mach_vm_address_t)(uintptr_t)&m,&copied)!=KERN_SUCCESS||copied!=sizeof(m)){*nvg_errno_location()=14;return -1;}
#else
        memcpy(&m,(const void*)(uintptr_t)x.params,sizeof(m));
#endif
        /* unbudgeted: every field, so a refused profile names itself */
        fprintf(stderr,"NVG_%s_INPUT class=0x%x root=0x%x parent=0x%x object=0x%x owner=0x%x type=%u flags=0x%x width=%u height=%u pitch=%d attr=0x%x attr2=0x%x format=%u compr=0x%x zcull=0x%x range=0x%llx-0x%llx size=0x%llx alignment=0x%llx offset=0x%llx limit=0x%llx address=0x%llx ctag=0x%x vaspace=0x%x internal=0x%x tag=0x%x numa=%d\n",
            tag,x.cls,x.root,x.parent,x.object,m.owner,m.type,m.flags,m.width,m.height,m.pitch,m.attr,m.attr2,m.format,m.compr,m.zcull,
            (unsigned long long)m.range_lo,(unsigned long long)m.range_hi,(unsigned long long)m.size,(unsigned long long)m.alignment,
            (unsigned long long)m.offset,(unsigned long long)m.limit,(unsigned long long)m.address,m.ctag,m.vaspace,m.internal,m.tag,m.numa);
        const uint32_t use_begin_end=0x00020000u,is_virtual=0x00080000u;   /* NVOS32_ALLOC_FLAGS_USE_BEGIN_END, _VIRTUAL */
        if(m.pitch||m.internal||m.tag||m.pad||m.pad2||(m.flags&is_virtual)||(!((m.attr>>25)&3u))!=!sysmem||   /* ATTR_LOCATION 26:25: VIDMEM (0) for 0x40 only */
           (!(m.flags&use_begin_end)&&(m.range_lo||m.range_hi))){
            fprintf(stderr,"NVG_%s_REFUSED reason=%s\n",tag,(m.flags&is_virtual)||(!((m.attr>>25)&3u))!=!sysmem?"location_or_virtual_not_this_class":"fields_alloc_size_cannot_carry");*nvg_errno_location()=95;return -1;
        }
        struct nvg_heap32 q={.root=x.root,.parent=x.parent,.function=2,.vaspace=m.vaspace};
        struct nvg_heap_alloc *a=&q.data.alloc;
        *a=(struct nvg_heap_alloc){.owner=m.owner,.memory=x.object,.type=m.type,.flags=m.flags|0x00004000u,.attr=m.attr,.format=m.format,
            .compr=m.compr,.zcull=m.zcull,.width=m.width,.height=m.height,.size=m.size,.alignment=m.alignment,.offset=m.offset,
            .limit=m.limit,.address=m.address,.range_begin=m.range_lo,.range_end=m.range_hi,.attr2=m.attr2,.ctag=m.ctag,.numa=m.numa};
        int rc=nvg_guest_heap(fd,&q);
        fprintf(stderr,"NVG_%s_RESULT rc=%d errno=%d status=0x%x memory=0x%x size=0x%llx offset=0x%llx attr=0x%x attr2=0x%x\n",
            tag,rc,rc?*nvg_errno_location():0,rc?0u:q.status,a->memory,(unsigned long long)a->size,(unsigned long long)a->offset,a->attr,a->attr2);
        if(rc)return rc;
        if(!q.status&&a->memory!=x.object){   /* RM named it otherwise: not the caller's handle, so undo */
            struct nvg_rm_free f={.root=x.root,.parent=x.parent,.object=a->memory};(void)nvg_guest_root_free(fd,&f);
            *nvg_errno_location()=5;return -1;
        }
        if(!q.status){   /* ALLOC_SIZE's _COPY_OUT fields, as RM returns them */
            m.size=a->size;m.offset=a->offset;m.attr=a->attr;m.attr2=a->attr2;m.format=a->format;m.limit=a->limit;
            m.address=a->address;m.compr=a->compr;m.zcull=a->zcull;m.ctag=a->ctag;
#ifdef __APPLE__
            if(mach_vm_write(mach_task_self(),x.params,(vm_offset_t)(uintptr_t)&m,(mach_msg_type_number_t)sizeof(m))!=KERN_SUCCESS){
#else
            if(0){
#endif
                struct nvg_rm_free f={.root=x.root,.parent=x.parent,.object=x.object};(void)nvg_guest_root_free(fd,&f);
                *nvg_errno_location()=14;return -1;
            }
#ifndef __APPLE__
            memcpy((void*)(uintptr_t)x.params,&m,sizeof(m));
#endif
        }
        arg->status=q.status;return 0;
    }
    /* NV_CONFIDENTIAL_COMPUTE: NV_CONFIDENTIAL_COMPUTE_ALLOC_PARAMS {hClient}, size zero (class size) or 4. */
    if(x.cls==NVG_RM_CONF_COMPUTE){
        uint32_t client=0;
        if(x.flags||x.rights||!x.root||!x.object||!x.params||(x.size&&x.size!=sizeof(client))){*nvg_errno_location()=95;return -1;}
#ifdef __APPLE__
        mach_vm_size_t copied=0;
        if(mach_vm_read_overwrite(mach_task_self(),x.params,sizeof(client),(mach_vm_address_t)(uintptr_t)&client,&copied)!=KERN_SUCCESS||copied!=sizeof(client)){*nvg_errno_location()=14;return -1;}
#else
        memcpy(&client,(const void*)(uintptr_t)x.params,sizeof(client));
#endif
        struct nvg_rm_alloc a={.root=x.root,.parent=x.parent,.object=x.object,.cls=x.cls,.params=(uintptr_t)&client,.size=sizeof(client),.status=x.status};
        int rc=nvg_guest_root_alloc(fd,&a);
        if(!rc)arg->status=a.status;
        return rc;
    }
    /* NV01_EVENT_OS_EVENT: typed NV0005_ALLOC_PARAMETERS only. */
    if(x.cls==NVG_RM_OS_EVENT||x.cls==NVG_RM_EVENT){
        if(x.flags||x.rights||!x.root||!x.parent||!x.object||!x.params||(x.size&&x.size!=sizeof(struct nvg_rm_event_params))){*nvg_errno_location()=95;return -1;}
        struct nvg_rm_event_params p={0};
#ifdef __APPLE__
        mach_vm_size_t copied=0;
        if(mach_vm_read_overwrite(mach_task_self(),x.params,sizeof(p),(mach_vm_address_t)(uintptr_t)&p,&copied)!=KERN_SUCCESS||copied!=sizeof(p)){*nvg_errno_location()=14;return -1;}
#else
        memcpy(&p,(const void*)(uintptr_t)x.params,sizeof(p));
#endif
        nvg_note_trail("NVG_RM_EVENT_INPUT diagnostic_only=0 client=0x%llx parent=0x%llx object=0x%llx event_client=0x%llx resource=0x%llx class=0x%llx index=0x%llx data=%llu",
            x.root,x.parent,x.object,p.client,p.resource,p.cls,p.index,p.data);
        struct nvg_rm_alloc a={.root=x.root,.parent=x.parent,.object=x.object,.cls=x.cls,.params=(uintptr_t)&p,.size=sizeof(p),.status=x.status};
        int rc=nvg_guest_alloc_event(fd,&a,p.data);
        if(!rc)arg->status=a.status;
        return rc;
    }
    /* Size zero is the observed legacy ALLOC64 convention. Stage 93
     * supports just the verified class-specific layout, no rights or FINN. */
    if(x.cls==NVG_RM_DEVICE&&!x.size&&!x.flags&&!x.rights&&x.root&&
       x.parent==x.root&&x.object&&x.params){
#ifdef __APPLE__
        struct nvg_device_params d={0};
        mach_vm_size_t copied=0;
        kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),
            (mach_vm_address_t)x.params,sizeof(d),(mach_vm_address_t)(uintptr_t)&d,&copied);
        if(kr!=KERN_SUCCESS||copied!=sizeof(d)){*nvg_errno_location()=14;return -1;}
        struct nvg_rm_alloc a={.root=x.root,.parent=x.parent,.object=x.object,
            .cls=x.cls,.params=(uintptr_t)&d,.size=sizeof(d),.status=x.status};
        int rc=nvg_guest_root_alloc(fd,&a);
        if(!rc){
            arg->status=a.status;
            if(nvg_io_take()){
                int saved=errno;
                fprintf(stderr,"NVG_DEVICE_ALLOC64_RESULT guest_object=0x%x status=0x%x source=native_rm\n",x.object,a.status);
                fflush(stderr);errno=saved;
            }
        }
        return rc;
#else
        *nvg_errno_location()=95;return -1;
#endif
    }
    if(x.cls==NVG_RM_SUBDEVICE&&!x.size&&!x.flags&&!x.rights&&x.root&&
       x.parent&&x.parent!=x.root&&x.object&&x.params){
#ifdef __APPLE__
        struct nvg_subdevice_params sub={0};
        mach_vm_size_t copied=0;
        kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),
            (mach_vm_address_t)x.params,sizeof(sub),(mach_vm_address_t)(uintptr_t)&sub,&copied);
        if(kr!=KERN_SUCCESS||copied!=sizeof(sub)){*nvg_errno_location()=14;return -1;}
        if(nvg_io_take()){
            int saved=errno;
            fprintf(stderr,"NVG_SUBDEVICE_ALLOC64_INPUT bytes=%zu instance=%u\n",sizeof(sub),sub.subdevice);
            fflush(stderr);errno=saved;
        }
        struct nvg_rm_alloc a={.root=x.root,.parent=x.parent,.object=x.object,
            .cls=x.cls,.params=(uintptr_t)&sub,.size=sizeof(sub),.status=x.status};
        int rc=nvg_guest_root_alloc(fd,&a);
        if(!rc){
            arg->status=a.status;
            if(nvg_io_take()){
                int saved=errno;
                fprintf(stderr,"NVG_SUBDEVICE_ALLOC64_RESULT guest_object=0x%x status=0x%x source=native_rm\n",x.object,a.status);
                fflush(stderr);errno=saved;
            }
        }
        return rc;
#else
        *nvg_errno_location()=95;return -1;
#endif
    }
    /* Native channel and engine creation use the class-specific ABI, even
     * when Linux's legacy ALLOC64 size field is zero. */
    if(x.cls==NVG_RM_GPFIFO||x.cls==NVG_RM_GPFIFO_A||x.cls==NVG_RM_COPY||x.cls==NVG_RM_2D||
       x.cls==NVG_RM_3D||x.cls==NVG_RM_COMPUTE||x.cls==0xdau||x.cls==NVG_RM_CONTEXT_DMA||x.cls==0x9072u||x.cls==0xcd40u||x.cls==NVG_RM_OFA||NVG_RM_VIDEO_CLASS(x.cls)){
        if(x.flags||x.rights||!x.root||!x.parent||!x.object){*nvg_errno_location()=95;return -1;}
        union {struct nvg_channel_params channel;struct nvg_context_dma notifier;uint32_t engine[4];struct {uint32_t memory,max_memory;uint64_t flags;} sem;} p={0};
        size_t size=x.cls==NVG_RM_GPFIFO||x.cls==NVG_RM_GPFIFO_A?sizeof(p.channel):x.cls==0xdau?sizeof(p.sem):
            x.cls==NVG_RM_CONTEXT_DMA?sizeof(p.notifier):x.cls==0x9072u?12:x.cls==NVG_RM_OFA?(x.params?12:0):
            x.params?(x.cls==NVG_RM_COPY?8:NVG_RM_VIDEO_CLASS(x.cls)?NVG_BSP_PARAMS_BYTES:16):0;
        if((x.size&&x.size!=size)||!!x.params!=!!size){*nvg_errno_location()=95;return -1;}
        if(size){
#ifdef __APPLE__
            mach_vm_size_t copied=0;
            if(mach_vm_read_overwrite(mach_task_self(),x.params,size,(mach_vm_address_t)(uintptr_t)&p,&copied)!=KERN_SUCCESS||copied!=size){*nvg_errno_location()=14;return -1;}
#else
            memcpy(&p,(const void*)(uintptr_t)x.params,size);
#endif
        }
        struct nvg_rm_alloc a={.root=x.root,.parent=x.parent,.object=x.object,.cls=x.cls,
            .params=size?(uintptr_t)&p:0,.size=(uint32_t)size,.status=x.status};
        int rc=nvg_guest_root_alloc(fd,&a);
        if(!rc){
            if(!a.status&&(x.cls==NVG_RM_GPFIFO||x.cls==NVG_RM_GPFIFO_A||((x.cls==NVG_RM_2D||x.cls==NVG_RM_3D||x.cls==NVG_RM_COMPUTE||x.cls==0xcd40u)&&size==16))){
#ifdef __APPLE__
                if(mach_vm_write(mach_task_self(),x.params,(vm_offset_t)(uintptr_t)&p,(mach_msg_type_number_t)size)!=KERN_SUCCESS){
                    struct nvg_rm_free free_channel={.root=x.root,.parent=x.parent,.object=x.object};
                    (void)nvg_guest_root_free(fd,&free_channel);*nvg_errno_location()=14;return -1;
                }
#else
                memcpy((void*)(uintptr_t)x.params,&p,size);
#endif
            }
            arg->status=a.status;
            if(nvg_io_take())fprintf(stderr,"NVG_ALLOC64_RESULT class=0x%x status=0x%x source=native_rm\n",x.cls,a.status);
        }
        return rc;
    }
    if((x.cls==NVG_RM_TSG||x.cls==NVG_RM_CTXSHARE)&&!x.size&&!x.flags&&!x.rights&&x.root&&x.parent&&x.parent!=x.root&&x.object&&x.params){
        union {struct nvg_tsg_params tsg;struct nvg_ctxshare_params ctx;} t={0};
        size_t size=x.cls==NVG_RM_TSG?sizeof(t.tsg):sizeof(t.ctx);
#ifdef __APPLE__
        mach_vm_size_t copied=0;
        kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),x.params,size,(mach_vm_address_t)(uintptr_t)&t,&copied);
        if(kr!=KERN_SUCCESS||copied!=size){*nvg_errno_location()=14;return -1;}
#else
        memcpy(&t,(const void*)(uintptr_t)x.params,size);
#endif
        if(x.cls==NVG_RM_CTXSHARE&&nvg_io_take())fprintf(stderr,"NVG_CTXSHARE_INPUT vaspace=0x%x flags=0x%x subctx=%u reserved=0x%x\n",t.ctx.vaspace,t.ctx.flags,t.ctx.subctx,t.ctx.reserved);
        struct nvg_rm_alloc a={.root=x.root,.parent=x.parent,.object=x.object,.cls=x.cls,
            .params=(uintptr_t)&t,.size=size,.status=x.status};
        int rc=nvg_guest_root_alloc(fd,&a);
        if(!rc)arg->status=a.status;
        return rc;
    }
    if((x.cls==NVG_RM_HOPPER_USERMODE||x.cls==NVG_RM_RUSD||x.cls==NVG_RM_ZBC||x.cls==NVG_RM_BINAPI)&&
       !x.size&&!x.flags&&!x.rights&&x.root&&x.parent&&x.parent!=x.root&&x.object){
        size_t size=x.cls==NVG_RM_RUSD?sizeof(struct nvg_rusd_params):
            x.cls==NVG_RM_HOPPER_USERMODE&&x.params?sizeof(struct nvg_usermode_params):
            x.cls==NVG_RM_BINAPI&&x.params?sizeof(struct nvg_binapi_params):0;
        union {struct nvg_rusd_params rusd;struct nvg_usermode_params um;struct nvg_binapi_params bin;} p={0};
        if((size&&!x.params)||(!size&&x.params)){*nvg_errno_location()=95;return -1;}
        if(size){
#ifdef __APPLE__
            mach_vm_size_t copied=0;
            kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),x.params,size,(mach_vm_address_t)(uintptr_t)&p,&copied);
            if(kr!=KERN_SUCCESS||copied!=size){*nvg_errno_location()=14;return -1;}
#else
            memcpy(&p,(const void*)(uintptr_t)x.params,size);
#endif
        }
        if(nvg_io_take()){
            int saved=errno;
            fprintf(stderr,"NVG_SUBRESOURCE_INPUT class=0x%x bytes=%zu bar1=%u priv=%u mask=0x%llx\n",
                x.cls,size,x.cls==NVG_RM_HOPPER_USERMODE?p.um.bar1:0,
                x.cls==NVG_RM_HOPPER_USERMODE?p.um.priv:0,
                (unsigned long long)(x.cls==NVG_RM_RUSD?p.rusd.mask:0));fflush(stderr);errno=saved;
        }
        struct nvg_rm_alloc a={.root=x.root,.parent=x.parent,.object=x.object,.cls=x.cls,
            .params=size?(uintptr_t)&p:0,.size=(uint32_t)size,.status=x.status};
        int rc=nvg_guest_root_alloc(fd,&a);
        if(!rc){
            arg->status=a.status;
            if(nvg_io_take()){
                int saved=errno;
                fprintf(stderr,"NVG_SUBRESOURCE_RESULT class=0x%x guest_object=0x%x status=0x%x source=native_rm\n",
                    x.cls,x.object,a.status);fflush(stderr);errno=saved;
            }
        }
        return rc;
    }
    if(x.cls==NVG_RM_DISPLAY_COMMON&&!x.size&&!x.flags&&!x.rights&&!x.params&&
       x.root&&x.parent&&x.parent!=x.root&&x.object){
        struct nvg_rm_alloc a={.root=x.root,.parent=x.parent,.object=x.object,.cls=x.cls,.status=x.status};
        int rc=nvg_guest_root_alloc(fd,&a);
        if(!rc){
            arg->status=a.status;
            if(nvg_io_take()){
                int saved=errno;
                fprintf(stderr,"NVG_DISPLAY_COMMON_RESULT guest_object=0x%x status=0x%x source=native_rm\n",x.object,a.status);
                fflush(stderr);errno=saved;
            }
        }
        return rc;
    }
    if(x.cls==NVG_RM_LEGACY_VIRTUAL&&!x.size&&!x.flags&&!x.rights&&x.root&&
       x.parent&&x.parent!=x.root&&x.object&&x.params){
        struct nvg_legacy_virtual p={0};
#ifdef __APPLE__
        mach_vm_size_t copied=0;
        kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),(mach_vm_address_t)x.params,
            sizeof(p),(mach_vm_address_t)(uintptr_t)&p,&copied);
        if(kr!=KERN_SUCCESS||copied!=sizeof(p)){*nvg_errno_location()=14;return -1;}
#else
        memcpy(&p,(const void*)(uintptr_t)x.params,sizeof(p));
#endif
        if(nvg_io_take()){
            int saved=errno;
            fprintf(stderr,"NVG_LEGACY_VIRTUAL_INPUT offset=0x%llx limit=0x%llx vaspace=0x%x pad=0x%x\n",
                (unsigned long long)p.offset,(unsigned long long)p.limit,p.vaspace,p.pad);
            fflush(stderr);errno=saved;
        }
        struct nvg_rm_alloc a={.root=x.root,.parent=x.parent,.object=x.object,.cls=x.cls,
            .params=(uintptr_t)&p,.size=sizeof(p),.status=x.status};
        int rc=nvg_guest_root_alloc(fd,&a);
        if(!rc){
            if(!a.status){
#ifdef __APPLE__
                kr=mach_vm_write(mach_task_self(),(mach_vm_address_t)x.params,
                    (vm_offset_t)(uintptr_t)&p,(mach_msg_type_number_t)sizeof(p));
                if(kr!=KERN_SUCCESS){
                    struct nvg_rm_free f={.root=x.root,.parent=x.parent,.object=x.object};
                    (void)nvg_guest_root_free(fd,&f);*nvg_errno_location()=14;return -1;
                }
#else
                memcpy((void*)(uintptr_t)x.params,&p,sizeof(p));
#endif
            }
            arg->status=a.status;
            if(nvg_io_take()){
                int saved=errno;
                fprintf(stderr,"NVG_LEGACY_VIRTUAL_RESULT status=0x%x limit=0x%llx source=native_rm\n",a.status,(unsigned long long)p.limit);
                fflush(stderr);errno=saved;
            }
        }
        return rc;
    }
    /* NV50_MEMORY_VIRTUAL with NV_MEMORY_ALLOCATION_PARAMS (nvos.h, 128 bytes; NVOS64 size 0 means RM's own size):
     * libcuda's reservation in its second VA space after UVM_REGISTER_GPU. vfd admits only that exact profile. */
    if(x.cls==NVG_RM_VIRTUAL_MEMORY&&(!x.size||x.size==sizeof(struct nvg_mem_alloc_params))&&!x.flags&&!x.rights&&
       x.root&&x.parent&&x.parent!=x.root&&x.object&&x.params){
        struct nvg_mem_alloc_params m={0};
#ifdef __APPLE__
        mach_vm_size_t copied=0;
        kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),(mach_vm_address_t)x.params,sizeof(m),(mach_vm_address_t)(uintptr_t)&m,&copied);
        if(kr!=KERN_SUCCESS||copied!=sizeof(m)){*nvg_errno_location()=14;return -1;}
#else
        memcpy(&m,(const void*)(uintptr_t)x.params,sizeof(m));
#endif
        if(nvg_io_take()){
            int saved=errno;
            fprintf(stderr,"NVG_MEMVIRT_INPUT owner=0x%x type=%u flags=0x%x attr=0x%x attr2=0x%x range=0x%llx-0x%llx size=0x%llx align=0x%llx offset=0x%llx va=0x%x\n",
                    m.owner,m.type,m.flags,m.attr,m.attr2,(unsigned long long)m.range_lo,(unsigned long long)m.range_hi,
                    (unsigned long long)m.size,(unsigned long long)m.alignment,(unsigned long long)m.offset,m.vaspace);
            fflush(stderr);errno=saved;
        }
        struct nvg_rm_alloc a={.root=x.root,.parent=x.parent,.object=x.object,.cls=x.cls,
            .params=(uintptr_t)&m,.size=sizeof(m),.status=x.status};
        int rc=nvg_guest_root_alloc(fd,&a);
        if(!rc&&!a.status){
#ifdef __APPLE__
            kr=mach_vm_write(mach_task_self(),(mach_vm_address_t)x.params,(vm_offset_t)(uintptr_t)&m,(mach_msg_type_number_t)sizeof(m));
            if(kr!=KERN_SUCCESS){
                struct nvg_rm_free f={.root=x.root,.parent=x.parent,.object=x.object};
                (void)nvg_guest_root_free(fd,&f);*nvg_errno_location()=14;return -1;
            }
#else
            memcpy((void*)(uintptr_t)x.params,&m,sizeof(m));
#endif
        }
        if(!rc)arg->status=a.status;
        return rc;
    }
    if(x.cls==NVG_RM_VASPACE&&!x.size&&!x.flags&&!x.rights&&x.root&&
       x.parent&&x.parent!=x.root&&x.object&&x.params){
#ifdef __APPLE__
        struct nvg_va_params va={0};
        mach_vm_size_t copied=0;
        kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),
            (mach_vm_address_t)x.params,sizeof(va),(mach_vm_address_t)(uintptr_t)&va,&copied);
        if(kr!=KERN_SUCCESS||copied!=sizeof(va)){*nvg_errno_location()=14;return -1;}
        if(nvg_io_take()){
            int saved=errno;
            fprintf(stderr,"NVG_VASPACE_ALLOC64_INPUT bytes=%zu index=%u flags=0x%x size=0x%llx start=0x%llx limit=0x%llx big_page=%u base=0x%llx pasid=%u\n",
                sizeof(va),va.index,va.flags,(unsigned long long)va.size,
                (unsigned long long)va.start_internal,(unsigned long long)va.limit_internal,
                va.big_page,(unsigned long long)va.base,va.pasid);
            fflush(stderr);errno=saved;
        }
        struct nvg_rm_alloc a={.root=x.root,.parent=x.parent,.object=x.object,
            .cls=x.cls,.params=(uintptr_t)&va,.size=sizeof(va),.status=x.status};
        int rc=nvg_guest_root_alloc(fd,&a);
        if(!rc){
            if(!a.status){
                kr=mach_vm_write(mach_task_self(),(mach_vm_address_t)x.params,
                    (vm_offset_t)(uintptr_t)&va,(mach_msg_type_number_t)sizeof(va));
                if(kr!=KERN_SUCCESS){
                    struct nvg_rm_free f={.root=x.root,.parent=x.parent,.object=x.object};
                    int fr=nvg_guest_root_free(fd,&f);
                    if(nvg_io_take()){
                        int saved=errno;
                        fprintf(stderr,"NVG_VASPACE_COPYBACK_FAILED kr=%d rollback_rc=%d status=0x%x\n",(int)kr,fr,f.status);
                        fflush(stderr);errno=saved;
                    }
                    *nvg_errno_location()=14;return -1;
                }
            }
            arg->status=a.status;
            if(nvg_io_take()){
                int saved=errno;
                fprintf(stderr,"NVG_VASPACE_ALLOC64_RESULT guest_object=0x%x status=0x%x base=0x%llx size=0x%llx source=native_rm\n",
                    x.object,a.status,(unsigned long long)va.base,(unsigned long long)va.size);
                fflush(stderr);errno=saved;
            }
        }
        return rc;
#else
        *nvg_errno_location()=95;return -1;
#endif
    }
    /* R3: a class with no adapter here goes to RM as asked, under RM's name for its parent (vfd.c nvg_vfd_generic_alloc
     * decides which classes may and copies the parameters); the parameter size must be given, since RM's per-class
     * size is not known here */
    /* paramsSize 0 with parameters is legal on Linux (RM takes the class's own size); here the size must be known to copy
     * them, so it is filled in for the classes whose parameter struct is known (GT200_DEBUGGER, libcuda cuc16) */
    if(x.cls==NVG_RM_DEBUGGER&&x.params&&!x.size)x.size=12;
    if(x.cls==0xa0bcu&&x.params&&!x.size)x.size=20;   /* NVENC_SW_SESSION (libnvidia-encode): NVA0BC_ALLOC_PARAMETERS */
    if(x.cls!=NVG_ROOT_CLIENT&&x.cls!=NVG_ROOT_LEGACY&&x.root&&x.parent&&x.object&&!x.rights&&!(x.flags&~NVG_ALLOC64_FINN_SERIALIZED)&&
       !(x.flags&NVG_ALLOC64_FINN_SERIALIZED)&&(x.size||!x.params)){
        struct nvg_rm_alloc a={.root=x.root,.parent=x.parent,.object=x.object,.cls=x.cls,.params=x.params,.size=x.size,.status=x.status};
        int rc=nvg_guest_generic_alloc(fd,&a);
        if(!rc)arg->status=a.status;
        return rc;
    }
    if((x.cls!=NVG_ROOT_CLIENT&&x.cls!=NVG_ROOT_LEGACY)||x.root||x.parent||x.object||x.params||x.rights||x.size||
       (x.flags&~NVG_ALLOC64_FINN_SERIALIZED)){
        *nvg_errno_location()=95;return -1;
    }
    /* Legacy guest root requests are deliberately normalized to the
     * already reviewed nonprivileged native client class, never a
     * privileged root. Preserve the guest's class in the output. */
    struct nvg_rm_alloc a={.cls=NVG_ROOT_CLIENT,.status=x.status};
    int rc=nvg_guest_root_alloc(fd,&a);
    if(!rc){
        arg->root=a.root;arg->object=a.object;arg->status=a.status;
        if(nvg_io_take()){
            int saved=errno;
            fprintf(stderr,"NVG_ALLOC64_RESULT guest_class=0x%x native_class=0x%x root=0x%x object=0x%x status=0x%x\n",x.cls,a.cls,a.root,a.object,a.status);
            fflush(stderr);errno=saved;
        }
    }
    return rc;
}
/* Capture only fixed-size, reviewed request headers. Never dereference
 * nested guest pointers for diagnostic purposes. */
static int control_result(int fd,struct nvg_rm_control *arg){
    if(arg&&nvg_io_take()){
        int saved=errno;
        fprintf(stderr,"NVG_CONTROL client=0x%x object=0x%x cmd=0x%x flags=0x%x params_present=%d size=%u\n",
            arg->client,arg->object,arg->cmd,arg->flags,!!arg->params,arg->size);
        if(arg->params&&((arg->cmd==NVG_GPU_ATTACH_IDS&&arg->size==132)||
                          (arg->cmd==NVG_GPU_DETACH_IDS&&arg->size==128))){
            /* Exact known fixed layout, only first ID and tail validity. */
            uint32_t ids[32];memcpy(ids,(const void*)(uintptr_t)arg->params,sizeof(ids));
            unsigned tail=0,first_end=32;
            for(unsigned k=0;k<32;k++){
                if(ids[k]==UINT32_MAX&&first_end==32)first_end=k;
                if(k&&ids[k]!=UINT32_MAX)tail++;
            }
            fprintf(stderr,"NVG_GPU_ASSOC_REQUEST cmd=0x%x first=0x%x second=0x%x terminator=%u non_sentinel_tail=%u\n",arg->cmd,ids[0],ids[1],first_end,tail);
        }
        fflush(stderr);errno=saved;
    }
#ifdef __APPLE__
    if(arg&&arg->cmd==0x3d05u&&arg->size==24&&arg->params&&nvg_io_take()){
        int saved=errno;uint32_t words[6]={0};mach_vm_size_t copied=0;
        kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),(mach_vm_address_t)arg->params,
            sizeof(words),(mach_vm_address_t)(uintptr_t)words,&copied);
        if(kr==KERN_SUCCESS&&copied==sizeof(words))
            fprintf(stderr,"NVG_EXPORT_FD_INPUT type=%u device=0x%x parent=0x%x object=0x%x fd=%d flags=0x%x\n",
                words[0],words[1],words[2],words[3],(int32_t)words[4],words[5]);
        fflush(stderr);errno=saved;
    }
#endif
#ifdef __APPLE__
    /* Fixed 12-byte RS_SHARE_POLICY of NV0000 SET_INHERITED_SHARE_POLICY (0xd04); diagnostics only. */
    if(arg&&arg->cmd==0xd04u&&arg->size==12&&arg->params&&nvg_io_take()){
        int saved=errno;uint32_t w[3]={0};mach_vm_size_t copied=0;
        kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),(mach_vm_address_t)arg->params,sizeof(w),(mach_vm_address_t)(uintptr_t)w,&copied);
        if(kr==KERN_SUCCESS&&copied==sizeof(w))
            fprintf(stderr,"NVG_SHARE_POLICY_INPUT target=0x%x access_mask=0x%x type=%u action=0x%x tail=0x%x\n",w[0],w[1],w[2]&0xffffu,(w[2]>>16)&0xffu,w[2]>>24);
        fflush(stderr);errno=saved;
    }
#endif
#ifdef __APPLE__
    /* Trace the scalar request; the registry admits only the two-second profile. */
    if(arg&&arg->cmd==0x2080200au&&arg->size==8&&arg->params&&nvg_io_take()){
        int saved=errno;uint32_t v[2]={0};mach_vm_size_t copied=0;
        kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),arg->params,sizeof(v),(mach_vm_address_t)(uintptr_t)v,&copied);
        if(kr==KERN_SUCCESS&&copied==sizeof(v))
            fprintf(stderr,"NVG_PERF_BOOST_INPUT diagnostic_only=0 flags=0x%x duration=%u\n",v[0],v[1]);
        fflush(stderr);errno=saved;
    }
#endif
    int rc=nvg_guest_gpu_info(fd,arg);
    if(rc<0&&arg)fprintf(stderr,"NVG_CONTROL_REFUSED client=0x%x object=0x%x cmd=0x%x size=%u errno=%d\n",arg->client,arg->object,arg->cmd,arg->size,*nvg_errno_location());
#ifdef __APPLE__
    /* A refused PERF_BOOST always shows what was asked (the INPUT line above is budgeted): flags and duration decide
     * whether it is the two-second profile the registry admits or something it must keep refusing (indefinite boost). */
    if(rc<0&&arg&&arg->cmd==0x2080200au&&arg->size==8&&arg->params){
        int saved=errno;uint32_t v[2]={0};mach_vm_size_t copied=0;
        kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),arg->params,sizeof(v),(mach_vm_address_t)(uintptr_t)v,&copied);
        if(kr==KERN_SUCCESS&&copied==sizeof(v))
            fprintf(stderr,"NVG_PERF_BOOST_REFUSED_INPUT client=0x%x object=0x%x flags=0x%x duration=%u\n",arg->client,arg->object,v[0],v[1]);
        fflush(stderr);errno=saved;
    }
    /* A refused NV2081 BINAPI control (one long enough to carry a handle: shorter ones go to RM, vfd.c
     * worker_binapi_query) shows the bytes the caller sent so the request can be identified (k1pst NVML P-state). */
    if(rc<0&&arg&&(arg->cmd>>16)==0x2081u&&arg->size&&arg->size<=16&&arg->params){
        int saved=errno;unsigned char v[16]={0};mach_vm_size_t copied=0;
        kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),arg->params,arg->size,(mach_vm_address_t)(uintptr_t)v,&copied);
        if(kr==KERN_SUCCESS&&copied==arg->size){
            char hex[33]={0};for(unsigned k=0;k<arg->size;k++)snprintf(hex+2*k,3,"%02x",v[k]);
            fprintf(stderr,"NVG_BINAPI_REFUSED_INPUT client=0x%x object=0x%x cmd=0x%x size=%u bytes=%s diagnostic_only=1\n",arg->client,arg->object,arg->cmd,arg->size,hex);
        }
        fflush(stderr);errno=saved;
    }
#endif
    if(!rc&&arg&&nvg_io_take()){
        int saved=errno;
        fprintf(stderr,"NVG_CONTROL_RESULT cmd=0x%x status=0x%x\n",arg->cmd,arg->status);
        if(arg->cmd==NVG_EXPORT_OBJECT_FD)
            fprintf(stderr,"NVG_EXPORT_FD_RESULT status=0x%x source=native_rm\n",arg->status);
        if(!arg->status&&arg->cmd==NVG_ARCH_INFO&&arg->size==sizeof(struct nvg_arch_info)&&arg->params){
            struct nvg_arch_info a;memcpy(&a,(const void*)(uintptr_t)arg->params,sizeof(a));
            fprintf(stderr,"NVG_ARCH_INFO_RESULT architecture=0x%x implementation=0x%x revision=0x%x subrevision=0x%x source=native_rm\n",
                a.architecture,a.implementation,a.revision,(unsigned)a.subrevision);
        }
        if(!arg->status&&arg->cmd==NVG_GPU_ID_INFO_LEGACY&&arg->size==40&&arg->params){
            struct nvg_gpu_info_legacy info;memcpy(&info,(const void*)(uintptr_t)arg->params,sizeof(info));
            fprintf(stderr,"NVG_GPU_LEGACY_ID gpu=0x%x device=%u subdevice=%u flags=0x%x numa=%d name_present=%d\n",
                info.gpu_id,info.device,info.subdevice,info.flags,info.numa,!!info.name);
        }
        if(!arg->status&&arg->cmd==NVG_GPU_ACTIVE_IDS&&arg->size==sizeof(struct nvg_gpu_active_ids)&&arg->params){
            struct nvg_gpu_active_ids data;memcpy(&data,(const void*)(uintptr_t)arg->params,sizeof(data));
            fprintf(stderr,"NVG_GPU_ACTIVE count=%u first=0x%x gpu_instance=0x%x compute_instance=0x%x\n",
                data.count,data.devices[0].gpu_id,data.devices[0].gpu_instance,data.devices[0].compute_instance);
        }
        fflush(stderr);errno=saved;
    }
    return rc;
}
static int free_result(int fd,struct nvg_rm_free *arg){
    if(arg&&nvg_io_take()){
        int saved=errno;
        fprintf(stderr,"NVG_FREE root=0x%x parent=0x%x object=0x%x\n",arg->root,arg->parent,arg->object);
        fflush(stderr);errno=saved;
    }
    int rc=nvg_guest_root_free(fd,arg);
    if(rc<0&&arg)fprintf(stderr,"NVG_FREE_REFUSED root=0x%x parent=0x%x object=0x%x errno=%d\n",arg->root,arg->parent,arg->object,*nvg_errno_location());
    if(!rc&&arg&&nvg_io_take()){
        int saved=errno;
        fprintf(stderr,"NVG_FREE_RESULT status=0x%x\n",arg->status);
        fflush(stderr);errno=saved;
    }
    return rc;
}
/* Stage 98: NVOS32, NVIDIA 620.70.06 nvos.h. Diagnostic only.
 * Capture the fixed header and selected scalar fields, never nested
 * addresses, callbacks or descriptors. No native heap operation yet. */
struct nvg_heap_diag {
    uint32_t root,parent,function,vaspace;
    int16_t ivc;uint16_t pad;
    uint32_t status;
    uint64_t total,free;
    unsigned char data[144];
};
_Static_assert(sizeof(struct nvg_heap_diag)==184,"NVOS32 diagnostic ABI");
_Static_assert(offsetof(struct nvg_heap_diag,data)==40,"NVOS32 union offset");
#ifdef __APPLE__
static uint32_t heap_u32(const struct nvg_heap_diag *h,unsigned off){
    uint32_t n;memcpy(&n,h->data+off,sizeof(n));return n;
}
static uint64_t heap_u64(const struct nvg_heap_diag *h,unsigned off){
    uint64_t n;memcpy(&n,h->data+off,sizeof(n));return n;
}
#endif
static int heap_diag(int fd,void *arg){
    if(!arg){*nvg_errno_location()=14;return -1;}
#ifdef __APPLE__
    if(nvg_io_take()){
        int saved=errno;
        struct nvg_heap_diag h={0};mach_vm_size_t copied=0;
        kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),
            (mach_vm_address_t)(uintptr_t)arg,sizeof(h),
            (mach_vm_address_t)(uintptr_t)&h,&copied);
        if(kr==KERN_SUCCESS&&copied==sizeof(h)){
            fprintf(stderr,"NVG_HEAP32_INPUT diagnostic_only=0 root=0x%x parent=0x%x function=%u vaspace=0x%x ivc=%d status=0x%x total=0x%llx free=0x%llx\n",
                h.root,h.parent,h.function,h.vaspace,(int)h.ivc,h.status,
                (unsigned long long)h.total,(unsigned long long)h.free);
            if(h.function==5)
                fprintf(stderr,"NVG_HEAP32_INFO attr=0x%x\n",heap_u32(&h,0));
            else if(h.function==2)
                fprintf(stderr,"NVG_HEAP32_ALLOC_SIZE owner=0x%x memory=0x%x type=%u flags=0x%x attr=0x%x size=0x%llx alignment=0x%llx attr2=0x%x numa=%d\n",
                    heap_u32(&h,0),heap_u32(&h,4),heap_u32(&h,8),heap_u32(&h,12),heap_u32(&h,16),
                    (unsigned long long)heap_u64(&h,48),(unsigned long long)heap_u64(&h,56),heap_u32(&h,104),(int32_t)heap_u32(&h,112));
            if(h.function==2)fprintf(stderr,"NVG_HEAP32_RANGE offset=0x%llx limit=0x%llx range_begin=0x%llx range_end=0x%llx address_present=%u\n",(unsigned long long)heap_u64(&h,64),(unsigned long long)heap_u64(&h,72),(unsigned long long)heap_u64(&h,88),(unsigned long long)heap_u64(&h,96),!!heap_u64(&h,80));
            else if(h.function==18)
                fprintf(stderr,"NVG_HEAP32_ALIGNMENT type=%u attr=0x%x flags=0x%x size=0x%llx height=%u width=%u pitch=%u attr2=0x%x\n",
                    heap_u32(&h,0),heap_u32(&h,4),heap_u32(&h,8),(unsigned long long)heap_u64(&h,16),
                    heap_u32(&h,24),heap_u32(&h,28),heap_u32(&h,32),heap_u32(&h,52));
        }else fprintf(stderr,"NVG_HEAP32_INPUT unavailable kr=%d bytes=%llu\n",(int)kr,(unsigned long long)copied);
        fflush(stderr);errno=saved;
    }
#endif
#ifdef __APPLE__
    struct nvg_heap32 q={0};mach_vm_size_t copied=0;
    kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),(mach_vm_address_t)(uintptr_t)arg,
        sizeof(q),(mach_vm_address_t)(uintptr_t)&q,&copied);
    if(kr!=KERN_SUCCESS||copied!=sizeof(q)){*nvg_errno_location()=14;return -1;}
    int rc=nvg_guest_heap(fd,&q);
    if(rc<0){
        int saved=errno;
        fprintf(stderr,"NVG_HEAP32_REFUSED function=%u root=0x%x parent=0x%x va=0x%x ivc=%d errno=%d\n",q.function,q.root,q.parent,q.vaspace,(int)q.ivc,*nvg_errno_location());
        if(q.function==18){
            struct nvg_heap_diag h;memcpy(&h,&q,sizeof(h));
            fprintf(stderr,"NVG_HEAP32_ALIGNMENT_REFUSED type=%u attr=0x%x flags=0x%x size=0x%llx height=%u width=%u pitch=%u attr2=0x%x\n",
                heap_u32(&h,0),heap_u32(&h,4),heap_u32(&h,8),(unsigned long long)heap_u64(&h,16),heap_u32(&h,24),heap_u32(&h,28),heap_u32(&h,32),heap_u32(&h,52));
        }
        errno=saved;
    }
    if(!rc){
        kr=mach_vm_write(mach_task_self(),(mach_vm_address_t)(uintptr_t)arg,
            (vm_offset_t)(uintptr_t)&q,(mach_msg_type_number_t)sizeof(q));
        if(kr!=KERN_SUCCESS){
            if(q.function==2&&!q.status){
                struct nvg_rm_free f={.root=q.root,.parent=q.parent,.object=q.data.alloc.memory};
                (void)nvg_guest_root_free(fd,&f);
            }
            *nvg_errno_location()=14;return -1;
        }
        if(nvg_io_take()){
            int saved=errno;
            fprintf(stderr,"NVG_HEAP32_RESULT function=%u status=0x%x memory=0x%x size=0x%llx source=native_rm\n",
                q.function,q.status,q.function==2?q.data.alloc.memory:q.data.release.memory,
                (unsigned long long)(q.function==2?q.data.alloc.size:0));
            fflush(stderr);errno=saved;
        }
    }
    return rc;
#else
    return nvg_guest_heap(fd,arg);
#endif
}
static int dup_diag(int fd,void *arg){
    if(!arg){*nvg_errno_location()=14;return -1;}
#ifdef __APPLE__
    if(nvg_io_take()){
        int saved=errno;struct nvg_dup55 d={0};mach_vm_size_t copied=0;
        kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),(mach_vm_address_t)(uintptr_t)arg,
            sizeof(d),(mach_vm_address_t)(uintptr_t)&d,&copied);
        if(kr==KERN_SUCCESS&&copied==sizeof(d))
            fprintf(stderr,"NVG_DUP55_INPUT client=0x%x parent=0x%x object=0x%x source_client=0x%x source_object=0x%x flags=0x%x status=0x%x\n",
                d.client,d.parent,d.object,d.source_client,d.source_object,d.flags,d.status);
        fflush(stderr);errno=saved;
    }
#endif
#ifdef __APPLE__
    struct nvg_dup55 q={0};mach_vm_size_t copied=0;
    kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),(mach_vm_address_t)(uintptr_t)arg,
        sizeof(q),(mach_vm_address_t)(uintptr_t)&q,&copied);
    if(kr!=KERN_SUCCESS||copied!=sizeof(q)){*nvg_errno_location()=14;return -1;}
    int rc=nvg_guest_va_dup(fd,&q);
    if(!rc){
        kr=mach_vm_write(mach_task_self(),(mach_vm_address_t)(uintptr_t)arg,
            (vm_offset_t)(uintptr_t)&q,(mach_msg_type_number_t)sizeof(q));
        if(kr!=KERN_SUCCESS){
            if(!q.status){struct nvg_rm_free f={.root=q.client,.parent=q.parent,.object=q.object};(void)nvg_guest_root_free(fd,&f);}
            *nvg_errno_location()=14;return -1;
        }
        if(nvg_io_take()){
            int saved=errno;
            fprintf(stderr,"NVG_DUP55_RESULT object=0x%x status=0x%x source=native_rm\n",q.object,q.status);
            fflush(stderr);errno=saved;
        }
    }
    return rc;
#else
    return nvg_guest_va_dup(fd,arg);
#endif
}
/* Unknown words are refused before reading a variadic argument. */
/* Collect exact scalar fields of the next Linux reference memory
 * requests, without touching pointed-to memory or forwarding IOCTLs.
 * Refusal is unchanged; diagnostics inform the persistent map design. */
static int next_memory_diag(int fd,unsigned long request,void *arg){
    union {struct nvg_linux_alloc_mem a;struct nvg_linux_map_mem m;
        struct nvg_linux_update_map u;struct nvg_linux_unmap_mem f;} p={0};
    size_t size=request==NVG_IOCTL_ALLOC_MEMORY_FD?sizeof(p.a):request==NVG_IOCTL_MAP_MEMORY_FD?sizeof(p.m):
        request==NVG_IOCTL_UPDATE_MAPPING?sizeof(p.u):sizeof(p.f);
    if(!arg){*nvg_errno_location()=14;return -1;}
#ifdef __APPLE__
    mach_vm_size_t copied=0;
    kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),(uintptr_t)arg,size,(mach_vm_address_t)(uintptr_t)&p,&copied);
    if(kr!=KERN_SUCCESS||copied!=size){*nvg_errno_location()=14;return -1;}
#else
    memcpy(&p,arg,size);
#endif
    if(nvg_io_take()){
        int saved=errno;
        if(request==NVG_IOCTL_ALLOC_MEMORY_FD)
            fprintf(stderr,"NVG_ALLOC_MEMORY_INPUT root=0x%x parent=0x%x object=0x%x class=0x%x flags=0x%x limit=0x%llx memory_present=%d map_fd=%d status=0x%x\n",p.a.root,p.a.parent,p.a.object,p.a.cls,p.a.flags,(unsigned long long)p.a.limit,!!p.a.memory,p.a.fd,p.a.status);
        else if(request==NVG_IOCTL_MAP_MEMORY_FD)
            fprintf(stderr,"NVG_MAP_MEMORY_INPUT root=0x%x device=0x%x object=0x%x offset=0x%llx length=0x%llx flags=0x%x linear_present=%d map_fd=%d status=0x%x\n",p.m.root,p.m.device,p.m.memory,(unsigned long long)p.m.offset,(unsigned long long)p.m.length,p.m.flags,!!p.m.linear,p.m.fd,p.m.status);
        else if(request==NVG_IOCTL_UPDATE_MAPPING)
            fprintf(stderr,"NVG_UPDATE_MAPPING_INPUT root=0x%x device=0x%x object=0x%x old_present=%d new_present=%d status=0x%x\n",p.u.root,p.u.device,p.u.memory,!!p.u.old_address,!!p.u.new_address,p.u.status);
        else fprintf(stderr,"NVG_UNMAP_MEMORY_INPUT root=0x%x device=0x%x object=0x%x linear_present=%d flags=0x%x status=0x%x\n",p.f.root,p.f.device,p.f.memory,!!p.f.linear,p.f.flags,p.f.status);
        fflush(stderr);errno=saved;
    }
    if(request==NVG_IOCTL_ALLOC_MEMORY_FD&&(p.a.cls==NVG_RM_REGISTER_MEMORY||p.a.cls==NVG_RM_LEGACY_LOCAL_USER)){
        int rc=nvg_guest_alloc_register_memory(fd,&p.a);
        if(!rc){
#ifdef __APPLE__
            if(mach_vm_write(mach_task_self(),(uintptr_t)arg,(vm_offset_t)(uintptr_t)&p.a,sizeof(p.a))!=KERN_SUCCESS){
                *nvg_errno_location()=14;return -1;
            }
#else
            memcpy(arg,&p.a,sizeof(p.a));
#endif
            if(nvg_io_take()){
                int saved=errno;
                fprintf(stderr,p.a.cls==NVG_RM_REGISTER_MEMORY?"NVG_REGISTER_MEMORY_RESULT object=0x%x limit=0x%llx status=0x%x source=native_rm\n":"NVG_LEGACY_FB_RESULT object=0x%x limit=0x%llx status=0x%x source=native_rm\n",
                    p.a.object,(unsigned long long)p.a.limit,p.a.status);fflush(stderr);errno=saved;
            }
        }
        return rc;
    }
    /* X4: NVOS02 of NV01_MEMORY_SYSTEM, as RM's own shim does it (vfd.c nvg_vfd_alloc_system_memory) */
    if(request==NVG_IOCTL_ALLOC_MEMORY_FD&&p.a.cls==NVG_RM_SYSTEM_MEMORY){
        int rc=nvg_guest_alloc_system_memory(fd,&p.a);
        if(!rc){
#ifdef __APPLE__
            if(mach_vm_write(mach_task_self(),(uintptr_t)arg,(vm_offset_t)(uintptr_t)&p.a,sizeof(p.a))!=KERN_SUCCESS){*nvg_errno_location()=14;return -1;}
#else
            memcpy(arg,&p.a,sizeof(p.a));
#endif
        }
        {int saved=errno;fprintf(stderr,"NVG_SYSMEM_RESULT rc=%d object=0x%x flags=0x%x limit=0x%llx mapped=%d status=0x%x\n",
            rc,p.a.object,p.a.flags,(unsigned long long)p.a.limit,!!p.a.memory,p.a.status);fflush(stderr);errno=saved;}
        return rc;
    }
    /* NVOS02 of NV01_MEMORY_SYSTEM_OS_DESCRIPTOR: this process's own pages, pinned by RM (vfd.c) */
    if(request==NVG_IOCTL_ALLOC_MEMORY_FD&&p.a.cls==NVG_RM_OS_DESCRIPTOR){
        const uint64_t address=p.a.memory;
        int rc=nvg_guest_alloc_os_descriptor(fd,&p.a);
        if(!rc){
            p.a.memory=address;
#ifdef __APPLE__
            if(mach_vm_write(mach_task_self(),(uintptr_t)arg,(vm_offset_t)(uintptr_t)&p.a,sizeof(p.a))!=KERN_SUCCESS){*nvg_errno_location()=14;return -1;}
#else
            memcpy(arg,&p.a,sizeof(p.a));
#endif
        }
        {int saved=errno,ge=*nvg_errno_location();fprintf(stderr,"NVG_OSDESC_RESULT rc=%d errno=%d object=0x%x flags=0x%x address=0x%llx limit=0x%llx status=0x%x\n",
            rc,rc?ge:0,p.a.object,p.a.flags,(unsigned long long)address,(unsigned long long)p.a.limit,p.a.status);fflush(stderr);errno=saved;*nvg_errno_location()=ge;}
        return rc;
    }
    if(request==NVG_IOCTL_MAP_MEMORY_FD||request==NVG_IOCTL_UPDATE_MAPPING||request==NVG_IOCTL_UNMAP_MEMORY){
        int rc=request==NVG_IOCTL_MAP_MEMORY_FD?nvg_guest_map_prepare(fd,&p.m):
            request==NVG_IOCTL_UPDATE_MAPPING?nvg_guest_map_update(fd,&p.u):nvg_guest_map_unmap(fd,&p.f);
        if(!rc){
#ifdef __APPLE__
            if(mach_vm_write(mach_task_self(),(uintptr_t)arg,(vm_offset_t)(uintptr_t)&p,size)!=KERN_SUCCESS){*nvg_errno_location()=14;return -1;}
#else
            memcpy(arg,&p,size);
#endif
        }
        return rc;
    }
    /* every refused NVOS02 says its class and flags, not only under NVG_IO_TRACE (K1 15-dic: each Metal process saw
     * 4-6 of these refused with no word of what they were) */
    if(request==NVG_IOCTL_ALLOC_MEMORY_FD){
        static int said;
        if(__atomic_fetch_add(&said,1,__ATOMIC_RELAXED)<16){
            int saved=errno;
            fprintf(stderr,"NVG_ALLOC_MEMORY_REFUSED class=0x%x flags=0x%x limit=0x%llx memory_present=%d map_fd=%d\n",
                    p.a.cls,p.a.flags,(unsigned long long)p.a.limit,!!p.a.memory,p.a.fd);
            fflush(stderr);errno=saved;
        }
    }
    *nvg_errno_location()=95;return -1;
}
/* An ioctl on /dev/nvidia-uvm: passed through to nvidia-uvm in NVGUVM.kext
 * with the address of its parameters, which are in this process (nvidia-uvm
 * copies them in and out itself, and answers a bad address with EFAULT).
 * What is translated is only what names something of this process by the
 * guest's own numbers, in a copy, with the guest's values given back:
 *   - a uvmFd (UVM_MM_INITIALIZE, the tools' event trackers) becomes the kext
 *     number of that descriptor's connection, or -1 when it is not a UVM
 *     descriptor, which nvidia-uvm itself refuses (NV_ERR_INVALID_ARGUMENT);
 *   - an RM client must be a live root of this process with its device, and
 *     an RM object (VA space, channel, memory) is translated through vfd.c's
 *     tracked ownership; anything else is refused here with EINVAL and
 *     NVG_UVM_HANDLE_REFUSED, never sent;
 *   - hSmcPartRef must be 0: there is no MIG partition on this GPU.
 * Observed, never invented: UVM_INITIALIZE and UVM_REGISTER_GPU_VASPACE that
 * returned 0 with rmStatus NV_OK (they gate the UVM-owned VA space in vfd.c),
 * and UVM_UNREGISTER_GPU_VASPACE. */
static int uvm_trace(void){
    static int v=-1;
    if(v<0){const char *e=getenv("NVG_OPTIONAL_TRACE");v=e&&*e&&strcmp(e,"0");}
    return v;
}
static int uvm_copy(void *dst,const void *src,size_t size,int in){
#ifdef __APPLE__
    if(in){
        mach_vm_size_t copied=0;
        return mach_vm_read_overwrite(mach_task_self(),(uintptr_t)src,(mach_vm_size_t)size,(mach_vm_address_t)(uintptr_t)dst,&copied)==KERN_SUCCESS&&copied==(mach_vm_size_t)size?0:14;
    }
    return mach_vm_write(mach_task_self(),(uintptr_t)dst,(vm_offset_t)(uintptr_t)src,(mach_msg_type_number_t)size)==KERN_SUCCESS?0:14;
#else
    (void)in;memcpy(dst,src,size);return 0;
#endif
}
static uint32_t u32_at(const unsigned char *p,int32_t off){uint32_t v;memcpy(&v,p+off,4);return v;}
static void u32_put(unsigned char *p,int32_t off,uint32_t v){memcpy(p+off,&v,4);}
static int uvm_translated(uint32_t token,uint32_t cmd,void *arg,const struct nvg_uvm_xlat *x){
    if(!arg)return 14;
    unsigned char small[64],*p=x->size<=sizeof(small)?small:malloc(x->size);
    if(!p)return 12;
    int rc=uvm_copy(p,arg,x->size,1);
    uint32_t guest_fd=0,guest_object=0,client=0;int restore_client=0;
    if(!rc&&x->fd>=0){
        int32_t kernel_fd=-1;uint32_t target=0;guest_fd=u32_at(p,x->fd);
        if(!nvg_guest_uvm_token((int32_t)guest_fd,&target)&&nvg_uvm_kernel_fd(target,&kernel_fd))kernel_fd=-1;
        u32_put(p,x->fd,(uint32_t)kernel_fd);
    }
    if(!rc&&x->client>=0){
        client=u32_at(p,x->client);
        /* UVM_REGISTER_GPU's hClient/hSmcPartRef name a MIG partition, and RM reads them only when MIG is in use
         * (nv_gpu_ops.c nvGpuOpsGetGpuInfo); libcuda sends 0/0 without MIG. NVRM's UVM table still wants a client
         * this process owns, so a 0 becomes the one client that holds nvidia-uvm's VA space (nvg_vfd_uvm_sole_client),
         * none or several refuse it; the partition must still be 0 (x->zero below), and the guest gets its 0 back. */
        if(cmd==NVG_UVM_REGISTER_GPU&&!client){
            uint32_t sole=0;
            if(nvg_vfd_uvm_sole_client(&sole)){fprintf(stderr,"NVG_UVM_HANDLE_REFUSED cmd=%u client=0x0 reason=no_sole_uvm_client\n",cmd);rc=22;}
            else{u32_put(p,x->client,sole);restore_client=1;}
        }
        else if(nvg_vfd_uvm_client(client)){fprintf(stderr,"NVG_UVM_HANDLE_REFUSED cmd=%u client=0x%x reason=client\n",cmd,client);rc=22;}
    }
    if(!rc&&x->object>=0){
        uint32_t native=0;guest_object=u32_at(p,x->object);
        if(nvg_vfd_uvm_object(client,x->object_kind,guest_object,&native)){
            fprintf(stderr,"NVG_UVM_HANDLE_REFUSED cmd=%u client=0x%x object=0x%x kind=%d\n",cmd,client,guest_object,x->object_kind);rc=22;
        }else u32_put(p,x->object,native);
    }
    if(!rc&&x->zero>=0&&u32_at(p,x->zero)){
        fprintf(stderr,"NVG_UVM_HANDLE_REFUSED cmd=%u client=0x%x smc_partition=0x%x\n",cmd,client,u32_at(p,x->zero));rc=22;
    }
    if(!rc){
        rc=nvg_uvm_call(token,cmd,p);
        if(x->fd>=0)u32_put(p,x->fd,guest_fd);
        if(x->object>=0)u32_put(p,x->object,guest_object);
        if(restore_client)u32_put(p,x->client,0);
        const uint32_t status=u32_at(p,x->status);
        if(!rc&&!status){
            uint64_t serial=0;
            if(cmd==NVG_UVM_INITIALIZE)nvg_uvm_note_initialized(token);
            else if(cmd==NVG_UVM_REGISTER_GPU_VASPACE&&!nvg_uvm_serial(token,&serial))nvg_vfd_uvm_va_registered(client,guest_object,serial);
            else if(cmd==NVG_UVM_UNREGISTER_GPU_VASPACE&&!nvg_uvm_serial(token,&serial))nvg_vfd_uvm_va_unregistered(serial);
            else if(cmd==NVG_UVM_MAP_EXTERNAL_ALLOCATION&&!nvg_uvm_serial(token,&serial)){
                uint64_t base,length,offset;memcpy(&base,p,8);memcpy(&length,p+8,8);memcpy(&offset,p+16,8);   /* base, length, offset */
                nvg_vfd_uvm_mapped(serial,client,guest_object,base,length,offset);
            }
        }
        if(uvm_trace()){fprintf(stderr,"NVG_UVM request=0x%x rc=%d rmStatus=0x%x\n",cmd,rc,rc?0u:status);fflush(stderr);}
        if(!rc)rc=uvm_copy(arg,p,x->size,0);
    }
    if(p!=small)free(p);
    return rc;
}
#include "host_stack_linux.h"
/* Diagnostic (NVG_VM_TRACE=1): the return addresses of the frame-pointer chain, bounded to this thread's stack. */
__attribute__((noinline)) static void uvm_backtrace(uint32_t cmd){
    const char *e=getenv("NVG_VM_TRACE");if(!e||e[0]!='1')return;
    pthread_t self=pthread_self();
#ifdef __APPLE__
    uintptr_t top=(uintptr_t)pthread_get_stackaddr_np(self),bottom=top-pthread_get_stacksize_np(self);
#else
    uintptr_t top,bottom;nvg_linux_stack(self,&bottom,&top);
#endif
    uintptr_t *fp=(uintptr_t*)__builtin_frame_address(0);
    fprintf(stderr,"NVG_UVM_BACKTRACE request=0x%x",cmd);
    for(int i=0;i<24&&(uintptr_t)fp>=bottom&&(uintptr_t)fp+16<=top&&!((uintptr_t)fp&7);i++){
        fprintf(stderr," 0x%lx",(unsigned long)fp[1]);
        uintptr_t *next=(uintptr_t*)fp[0];
        if(next<=fp)break;
        fp=next;
    }
    fputc('\n',stderr);fflush(stderr);
}
/* Offset of rmStatus in each nvidia-uvm 620.70.06 parameter block (x86_64 Linux layout of uvm_ioctl.h), for NVG_UVM
 * trace lines only; -1 for commands not listed. */
static int uvm_status_offset(uint32_t cmd){
    switch(cmd){
    case 25:return 28; case 26:return 16; case 27:return 48; case 28:return 8; case 33:return 9260; case 34:return 8;
    case 35:return 16; case 37:return 36; case 38:return 16; case 39:return 4; case 42:return 36; case 43:return 16;
    case 46:return 32; case 47:return 32; case 51:return 72; case 65:return 32; case 66:return 32; case 68:return 9240;
    case 69:return 0; case 70:return 20; case 72:return 16; case 73:return 16; case 74:return 32; case 75:return 4;
    case 82:return 4; case 2047:return 4;
    default:return -1;
    }
}
static int uvm_ioctl(uint32_t token,unsigned long request,void *arg){
    const uint32_t cmd=(uint32_t)request;   /* Linux's ioctl command is an unsigned int */
    struct nvg_uvm_xlat x;int rc;
    int saved=errno;
    if(cmd==0x25||cmd==0x26)uvm_backtrace(cmd);
    if(!nvg_uvm_xlat(cmd,&x))rc=uvm_translated(token,cmd,arg,&x);
    else{
        rc=nvg_uvm_call(token,cmd,arg);
        if(uvm_trace()){   /* rmStatus of the untranslated calls too: read only, offset from Linux's uvm_ioctl.h layout */
            const int off=uvm_status_offset(cmd);uint32_t st=0;
            if(!rc&&off>=0&&arg&&!uvm_copy(&st,(const char*)arg+off,4,1))fprintf(stderr,"NVG_UVM request=0x%x rc=%d rmStatus=0x%x\n",cmd,rc,st);
            else fprintf(stderr,"NVG_UVM request=0x%x rc=%d\n",cmd,rc);
            fflush(stderr);
        }
        /* UVM_CREATE_EXTERNAL_RANGE {base,length,rmStatus}: recorded once nvidia-uvm said NV_OK. UVM_FREE {base,rmStatus}
         * and UVM_UNMAP_EXTERNAL {base,length,gpuUuid,rmStatus} drop records whatever the outcome (only ever narrower). */
        if(uvm_trace()&&(cmd==0x44u||cmd==0x49u||cmd==0x22u)&&arg){   /* base and length (ALLOC_SEMAPHORE_POOL, CREATE_EXTERNAL_RANGE, FREE) */
            uint64_t bl[2]={0,0};
            if(!uvm_copy(bl,arg,cmd==0x22u?8:16,1))fprintf(stderr,"NVG_UVM_RANGE request=0x%x base=0x%llx length=0x%llx\n",cmd,(unsigned long long)bl[0],(unsigned long long)bl[1]);
        }
        if((cmd==0x49u||cmd==0x22u||cmd==0x42u)&&arg){
            unsigned char q[24];uint64_t serial=0,base=0,length=0;uint32_t status=1;
            if(!uvm_copy(q,arg,cmd==0x22u?16:24,1)&&!nvg_uvm_serial(token,&serial)){
                memcpy(&base,q,8);
                if(cmd==0x49u){memcpy(&length,q+8,8);memcpy(&status,q+16,4);if(!rc&&!status)nvg_vfd_uvm_range_created(serial,base,length);}
                else if(cmd==0x42u){memcpy(&length,q+8,8);nvg_vfd_uvm_unmapped(serial,base,length);}
                else nvg_vfd_uvm_freed(serial,base);
            }
        }
    }
    errno=saved;
    if(rc){*nvg_errno_location()=rc;return -1;}
    return 0;
}
/* NVG_SLOW_US=N (diagnostics, off by default): every guest ioctl that takes N microseconds or more prints one line,
 *   NVG_SLOW kind=ioctl fd=<fd> request=0x<req> nr=0x<nr> us=<us> rc=<rc> w=<first four u32 of the argument>
 * (for an RM escape w is hRoot/hClient, parent/object, then the new handle and class (ALLOC) or cmd (CONTROL); MAP_MEMORY_DMA
 * hClient, hDevice, hDma, hMemory). K1 boot 12: a vkAllocateMemory took ~3.5 ms through the ICD while the RM's own VRAM
 * alloc takes ~19 us (k1alloc). Only reads the caller's argument; nothing is changed or refused. */
static long slow_us(void){
    static long v=-1;
    if(v<0){const char *e=getenv("NVG_SLOW_US");long n=e?strtol(e,NULL,10):0;v=n>0&&n<=10000000?n:0;}
    return v;
}
static uint64_t mono_us(void){struct timespec t;clock_gettime(CLOCK_MONOTONIC,&t);return (uint64_t)t.tv_sec*1000000u+(uint64_t)t.tv_nsec/1000u;}
static void slow_words(const void *arg,uint32_t w[4]){
    memset(w,0,4*sizeof w[0]);
    if(!arg)return;
#ifdef __APPLE__
    mach_vm_size_t copied=0;
    if(mach_vm_read_overwrite(mach_task_self(),(uintptr_t)arg,4*sizeof w[0],(mach_vm_address_t)(uintptr_t)w,&copied)!=KERN_SUCCESS||
       copied!=4*sizeof w[0])memset(w,0,4*sizeof w[0]);
#else
    memcpy(w,arg,4*sizeof w[0]);
#endif
}
static int ioctl_abi_inner(int fd,unsigned long request,...){
    {
        uint32_t token;
        if(!nvg_guest_uvm_token(fd,&token)){
            va_list ap;va_start(ap,request);void *arg=va_arg(ap,void *);va_end(ap);
            return ioctl_result(fd,request,uvm_ioctl(token,request,arg));
        }
    }
    if(request==NVG_IOCTL_CONTEXT_DMA39){
        va_list ap;va_start(ap,request);void *arg=va_arg(ap,void*);va_end(ap);
        if(!arg){*nvg_errno_location()=14;return ioctl_result(fd,request,-1);}
        struct nvg_context_dma39 p={0};
#ifdef __APPLE__
        mach_vm_size_t copied=0;
        if(mach_vm_read_overwrite(mach_task_self(),(uintptr_t)arg,sizeof(p),(mach_vm_address_t)(uintptr_t)&p,&copied)!=KERN_SUCCESS||copied!=sizeof(p)){*nvg_errno_location()=14;return ioctl_result(fd,request,-1);}
#else
        memcpy(&p,arg,sizeof(p));
#endif
        int rc=nvg_guest_context_dma39(fd,&p);
        if(!rc){
#ifdef __APPLE__
            if(mach_vm_write(mach_task_self(),(uintptr_t)arg,(vm_offset_t)(uintptr_t)&p,sizeof(p))!=KERN_SUCCESS){*nvg_errno_location()=14;return ioctl_result(fd,request,-1);}
#else
            memcpy(arg,&p,sizeof(p));
#endif
        }
        return ioctl_result(fd,request,rc);
    }
    if(request==NVG_IOCTL_ALLOC_MEMORY_FD||request==NVG_IOCTL_MAP_MEMORY_FD||
       request==NVG_IOCTL_UPDATE_MAPPING||request==NVG_IOCTL_UNMAP_MEMORY){
        va_list ap;va_start(ap,request);void *arg=va_arg(ap,void *);va_end(ap);
        return ioctl_result(fd,request,next_memory_diag(fd,request,arg));
    }
    if(request==NVG_IOCTL_CHECK_VERSION){
        va_list ap;va_start(ap,request);
        struct nvg_rm_version *arg=va_arg(ap,struct nvg_rm_version *);
        va_end(ap);return ioctl_result(fd,request,nvg_guest_version(fd,arg));
    }
    if(request==NVG_IOCTL_REGISTER_FD){
        va_list ap;va_start(ap,request);
        const struct nvg_rm_register *arg=va_arg(ap,const struct nvg_rm_register *);
        va_end(ap);
        if(arg&&nvg_io_take()){
            int saved=errno;
            fprintf(stderr,"NVG_REGISTER_FD device_fd=%d control_fd=%d\n",fd,arg->ctl_fd);
            fflush(stderr);errno=saved;
        }
        return ioctl_result(fd,request,nvg_guest_register(fd,arg));
    }
    if(request==NVG_IOCTL_NUMA_INFO){
        va_list ap;va_start(ap,request);
        struct nvg_numa_info *arg=va_arg(ap,struct nvg_numa_info *);
        va_end(ap);
        if(arg&&nvg_io_take()){
            int saved=errno;
            fprintf(stderr,"NVG_NUMA_REQUEST fd=%d offline_capacity=%u\n",fd,arg->count);
            fflush(stderr);errno=saved;
        }
        int rc=nvg_guest_numa_info(fd,arg);
        if(!rc&&nvg_io_take()){
            int saved=errno;
            fprintf(stderr,"NVG_NUMA_RESULT source=guest_disabled_topology nid=%d status=%d mem_size=%llu offline_count=%u\n",
                arg->nid,arg->status,(unsigned long long)arg->mem_size,arg->count);
            fflush(stderr);errno=saved;
        }
        return ioctl_result(fd,request,rc);
    }
    if(request==NVG_IOCTL_ATTACH_GPUS_FD){
        va_list ap;va_start(ap,request);
        const struct nvg_attach_fd *arg=va_arg(ap,const struct nvg_attach_fd *);
        va_end(ap);
        if(!arg){*nvg_errno_location()=14;return ioctl_result(fd,request,-1);}
        struct nvg_attach_fd input={0};
#ifdef __APPLE__
        mach_vm_size_t copied=0;
        kern_return_t kr=mach_vm_read_overwrite(mach_task_self(),(mach_vm_address_t)(uintptr_t)arg,
            sizeof(input),(mach_vm_address_t)(uintptr_t)&input,&copied);
        if(kr!=KERN_SUCCESS||copied!=sizeof(input)){*nvg_errno_location()=14;return ioctl_result(fd,request,-1);}
#else
        memcpy(&input,arg,sizeof(input));
#endif
        unsigned count=0,first_slot=0;uint32_t first=0;
        for(unsigned k=0;k<NVG_ATTACH_FD_MAX;k++)if(input.ids[k]){
            if(!count){first=input.ids[k];first_slot=k;}count++;
        }
        if(nvg_io_take()){
            int saved=errno;
            fprintf(stderr,"NVG_ATTACH_FD_INPUT fd=%d gpu=0x%x nonzero=%u first_slot=%u\n",fd,first,count,first_slot);
            fflush(stderr);errno=saved;
        }
        int rc=nvg_guest_attach_gpus_fd(fd,&input);
        if(!rc&&nvg_io_take()){
            int saved=errno;
            fprintf(stderr,"NVG_ATTACH_FD_RESULT fd=%d gpu=0x%x source=registered_native_device\n",fd,first);
            fflush(stderr);errno=saved;
        }
        return ioctl_result(fd,request,rc);
    }
    if(request==NVG_IOCTL_HEAP32){
        va_list ap;va_start(ap,request);
        void *arg=va_arg(ap,void *);
        va_end(ap);return ioctl_result(fd,request,heap_diag(fd,arg));
    }
    if(request==NVG_IOCTL_RM_SHARE){   /* the guest runs in this task: its parameters are read and written in place */
        va_list ap;va_start(ap,request);
        struct nvg_share57 *arg=va_arg(ap,struct nvg_share57 *);
        va_end(ap);
        if(!arg){*nvg_errno_location()=14;return ioctl_result(fd,request,-1);}
        struct nvg_share57 q=*arg;int rc=nvg_guest_rm_share(fd,&q);
        if(!rc)arg->status=q.status;
        return ioctl_result(fd,request,rc);
    }
    if(request==NVG_IOCTL_DUP_OBJECT){
        va_list ap;va_start(ap,request);
        void *arg=va_arg(ap,void *);
        va_end(ap);return ioctl_result(fd,request,dup_diag(fd,arg));
    }
    if(request==NVG_IOCTL_RM_ALLOC64){
        va_list ap;va_start(ap,request);
        struct nvg_rm_alloc64 *arg=va_arg(ap,struct nvg_rm_alloc64 *);
        va_end(ap);int rc=alloc64(fd,arg);
        if(rc<0&&arg){
            int saved=errno,ge=*nvg_errno_location();
            fprintf(stderr,"NVG_ALLOC64_REFUSED root=0x%x parent=0x%x object=0x%x class=0x%x params_present=%u rights_present=%u size=%u flags=0x%x errno=%d\n",
                arg->root,arg->parent,arg->object,arg->cls,!!arg->params,!!arg->rights,arg->size,arg->flags,ge);
            errno=saved;*nvg_errno_location()=ge;
        }
        return ioctl_result(fd,request,rc);
    }
    if(request==NVG_IOCTL_RM_ALLOC){
        va_list ap;va_start(ap,request);
        struct nvg_rm_alloc *arg=va_arg(ap,struct nvg_rm_alloc *);
        va_end(ap);
        if(arg&&(arg->cls==NVG_RM_DEVICE||arg->cls==NVG_RM_SUBDEVICE||arg->cls==NVG_RM_VASPACE)&&arg->object){*nvg_errno_location()=95;return ioctl_result(fd,request,-1);}
        return ioctl_result(fd,request,nvg_guest_root_alloc(fd,arg));
    }
    if(request==NVG_IOCTL_RM_FREE){
        va_list ap;va_start(ap,request);
        struct nvg_rm_free *arg=va_arg(ap,struct nvg_rm_free *);
        va_end(ap);return ioctl_result(fd,request,free_result(fd,arg));
    }
    /* Linux OS event registration: typed nv_ioctl_alloc/free_os_event_t on
     * the event file itself. The registry sends it on that file's own reference-driver
     * connection with the connection identity as fd; readiness later comes
     * from the reference driver's selector 6 event count (poll), never synthesized. */
    if(request==NVG_IOCTL_ALLOC_OS_EVENT||request==NVG_IOCTL_FREE_OS_EVENT){
        va_list ap;va_start(ap,request);void *arg=va_arg(ap,void*);va_end(ap);
        if(!arg){*nvg_errno_location()=14;return ioctl_result(fd,request,-1);}
        struct nvg_os_event p={0};
#ifdef __APPLE__
        mach_vm_size_t copied=0;
        if(mach_vm_read_overwrite(mach_task_self(),(uintptr_t)arg,sizeof(p),(mach_vm_address_t)(uintptr_t)&p,&copied)!=KERN_SUCCESS||copied!=sizeof(p)){
            *nvg_errno_location()=14;return ioctl_result(fd,request,-1);
        }
#else
        memcpy(&p,arg,sizeof(p));
#endif
        fprintf(stderr,"NVG_OS_EVENT_INPUT diagnostic_only=0 op=%s ioctl_fd=%d client=0x%x device=0x%x event_fd=%u status=0x%x\n",request==NVG_IOCTL_ALLOC_OS_EVENT?"alloc":"free",fd,p.client,p.device,p.fd,p.status);
        int rc=nvg_guest_os_event(fd,request==NVG_IOCTL_FREE_OS_EVENT,&p);
        if(rc<0)fprintf(stderr,"NVG_OS_EVENT_REFUSED op=%s fd=%d errno=%d\n",request==NVG_IOCTL_ALLOC_OS_EVENT?"alloc":"free",fd,*nvg_errno_location());
        else{
#ifdef __APPLE__
            if(mach_vm_write(mach_task_self(),(uintptr_t)arg,(vm_offset_t)(uintptr_t)&p,sizeof(p))!=KERN_SUCCESS){*nvg_errno_location()=14;return ioctl_result(fd,request,-1);}
#else
            memcpy(arg,&p,sizeof(p));
#endif
        }
        return ioctl_result(fd,request,rc);
    }
    if(request==NVG_IOCTL_RM_CONTROL){
        va_list ap;va_start(ap,request);
        struct nvg_rm_control *arg=va_arg(ap,struct nvg_rm_control *);
        va_end(ap);return ioctl_result(fd,request,control_result(fd,arg));
    }
    if(request==NVG_IOCTL_DMA_MAP||request==NVG_IOCTL_DMA_UNMAP){
        va_list ap;va_start(ap,request);void *arg=va_arg(ap,void *);va_end(ap);
        union {struct nvg_dma_map m;struct nvg_dma_unmap u;} p={0};
        size_t size=request==NVG_IOCTL_DMA_MAP?sizeof(p.m):sizeof(p.u);
        if(!arg){*nvg_errno_location()=14;return ioctl_result(fd,request,-1);}
#ifdef __APPLE__
        mach_vm_size_t copied=0;
        if(mach_vm_read_overwrite(mach_task_self(),(uintptr_t)arg,size,(mach_vm_address_t)(uintptr_t)&p,&copied)!=KERN_SUCCESS||copied!=size){*nvg_errno_location()=14;return ioctl_result(fd,request,-1);}
#else
        memcpy(&p,arg,size);
#endif
        if(nvg_io_take()){
            int saved=errno;
            if(request==NVG_IOCTL_DMA_MAP)fprintf(stderr,"NVG_DMA_MAP_INPUT root=0x%x device=0x%x dma=0x%x memory=0x%x offset=0x%llx length=0x%llx flags=0x%x flags2=0x%x kind=0x%x dma_offset=0x%llx\n",p.m.root,p.m.device,p.m.dma,p.m.memory,(unsigned long long)p.m.offset,(unsigned long long)p.m.length,p.m.flags,p.m.flags2,p.m.kind,(unsigned long long)p.m.dma_offset);
            else fprintf(stderr,"NVG_DMA_UNMAP_INPUT root=0x%x device=0x%x dma=0x%x memory=0x%x flags=0x%x dma_offset=0x%llx size=0x%llx\n",p.u.root,p.u.device,p.u.dma,p.u.memory,p.u.flags,(unsigned long long)p.u.dma_offset,(unsigned long long)p.u.size);
            fflush(stderr);errno=saved;
        }
        int rc=request==NVG_IOCTL_DMA_MAP?nvg_guest_dma_map(fd,&p.m):nvg_guest_dma_unmap(fd,&p.u);
        if(rc<0&&request==NVG_IOCTL_DMA_MAP)
            fprintf(stderr,"NVG_DMA_MAP_REFUSED root=0x%x device=0x%x dma=0x%x memory=0x%x offset=0x%llx length=0x%llx flags=0x%x flags2=0x%x kind=0x%x dma_offset=0x%llx errno=%d\n",p.m.root,p.m.device,p.m.dma,p.m.memory,(unsigned long long)p.m.offset,(unsigned long long)p.m.length,p.m.flags,p.m.flags2,p.m.kind,(unsigned long long)p.m.dma_offset,*nvg_errno_location());
        else if(rc<0)
            fprintf(stderr,"NVG_DMA_UNMAP_REFUSED root=0x%x device=0x%x dma=0x%x memory=0x%x flags=0x%x dma_offset=0x%llx size=0x%llx errno=%d\n",p.u.root,p.u.device,p.u.dma,p.u.memory,p.u.flags,(unsigned long long)p.u.dma_offset,(unsigned long long)p.u.size,*nvg_errno_location());
        if(!rc){
#ifdef __APPLE__
            if(mach_vm_write(mach_task_self(),(uintptr_t)arg,(vm_offset_t)(uintptr_t)&p,size)!=KERN_SUCCESS){*nvg_errno_location()=14;return ioctl_result(fd,request,-1);}
#else
            memcpy(arg,&p,size);
#endif
        }
        return ioctl_result(fd,request,rc);
    }
    if(request==NVG_IOCTL_WAIT_OPEN_COMPLETE){
        va_list ap;va_start(ap,request);struct nvg_wait_open *w=va_arg(ap,struct nvg_wait_open *);va_end(ap);
        const int r=nvg_guest_wait_open(fd,w);
        if(getenv("NVG_CONTROL_DUMP")){int e=*nvg_errno_location();fprintf(stderr,"NVG_WAIT_OPEN fd=%d rc=%d errno=%d\n",fd,r,r?e:0);*nvg_errno_location()=e;}
        return ioctl_result(fd,request,r);
    }
    size_t bytes=(request>>16)&0x3fff;
    if((request&~UINT64_C(0x3fff0000))!=UINT64_C(0xc00046c8)||
       !bytes||bytes%sizeof(struct nvg_rm_card)||bytes/sizeof(struct nvg_rm_card)>NVG_CARD_MAX){
        *nvg_errno_location()=25;return ioctl_result(fd,request,-1);
    }
    va_list ap;va_start(ap,request);
    struct nvg_rm_card *arg=va_arg(ap,struct nvg_rm_card *);
    va_end(ap);return ioctl_result(fd,request,nvg_guest_card(fd,arg,bytes/sizeof(*arg)));
}
/* K1 24H241 (16:47): every call the ICD made goes to the facade's ring (not to the log), so that a failure inside the
 * driver is preceded by what it asked and got (nvg_note.h). */
int nvg_guest_ioctl_abi(int fd,unsigned long request,...){
    va_list ap;va_start(ap,request);void *arg=va_arg(ap,void *);va_end(ap);
    const long limit=slow_us();
    uint32_t sw[4]={0,0,0,0};
    uint64_t t0=0;
    if(limit){slow_words(arg,sw);t0=mono_us();}   /* before the call: an ioctl may rewrite its argument */
    int rc=ioctl_abi_inner(fd,request,arg);
    int saved=errno;
    if(limit){
        const uint64_t us=mono_us()-t0;
        if(us>=(uint64_t)limit){
            int e=*nvg_errno_location();
            fprintf(stderr,"NVG_SLOW kind=ioctl fd=%d request=0x%lx nr=0x%lx us=%llu rc=%d w=0x%x,0x%x,0x%x,0x%x\n",fd,request,
                    request&0xfful,(unsigned long long)us,rc,sw[0],sw[1],sw[2],sw[3]);
            fflush(stderr);errno=saved;*nvg_errno_location()=e;
        }
    }
    /* trail lines keep their numbers; the text is made only if the ring is flushed (nvg_note.h) */
    if(rc||!arg)nvg_note_trail("ioctl fd=%lld 0x%llx rc=%lld errno=%lld",(long long)fd,request,(long long)rc,(long long)(rc<0?*nvg_errno_location():0));
    else if(request==NVG_IOCTL_RM_CONTROL){const struct nvg_rm_control *c=arg;
        nvg_note_trail("control object=0x%llx cmd=0x%llx size=%llu status=0x%llx",c->object,c->cmd,c->size,c->status);}
    else if(request==NVG_IOCTL_HEAP32){const struct nvg_heap32 *h=arg;
        nvg_note_trail("heap32 fn=%llu status=0x%llx type=%llu flags=0x%llx attr=0x%llx size=0x%llx free=0x%llx",h->function,h->status,
            h->data.alloc.type,h->data.alloc.flags,h->data.alloc.attr,h->data.alloc.size,h->free);}
    else if(request==NVG_IOCTL_RM_ALLOC64){const struct nvg_rm_alloc64 *a=arg;
        nvg_note_trail("alloc parent=0x%llx object=0x%llx class=0x%llx status=0x%llx",a->parent,a->object,a->cls,a->status);}
    else nvg_note_trail("ioctl fd=%lld 0x%llx ok",(long long)fd,request);
    errno=saved;
    return rc;
}
