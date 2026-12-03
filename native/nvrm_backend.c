/* Integrated, explicitly activated capability and version-query backend.
 * No IOKit operations at library load. Control and device clients; no arbitrary RM escapes. */
#include "nvrm_backend.h"
#include "vfd.h"
#include "blackwell_packet.h"
#include <pthread.h>
#include <string.h>
#include <stdio.h>
#ifdef __APPLE__
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <unistd.h>
#include <stdatomic.h>
#include <time.h>
static pthread_mutex_t lifecycle=PTHREAD_MUTEX_INITIALIZER;
static pthread_mutex_t diagnostic=PTHREAD_MUTEX_INITIALIZER;
static struct nvg_nvrm_stats stats;
static int active;
static void record(unsigned operation,int ok,uint32_t status){
    pthread_mutex_lock(&diagnostic);
    switch(operation){
        case 0:if(ok)stats.opened++;else stats.open_failed++;break;
        case 1:if(ok)stats.caps_ok++;else stats.caps_failed++;break;
        case 2:if(ok)stats.closed++;else stats.close_failed++;break;
    }
    if(!ok)stats.last_io_status=status;
    pthread_mutex_unlock(&diagnostic);
}
static int open_type(unsigned type,uintptr_t *out){
    if(geteuid()==0){record(0,0,0);return 13;}
    CFMutableDictionaryRef match=IOServiceMatching("NVRM");
    if(!match){record(0,0,0);return 12;}
    io_iterator_t it=IO_OBJECT_NULL;
    kern_return_t kr=IOServiceGetMatchingServices(kIOMainPortDefault,match,&it);
    if(kr!=KERN_SUCCESS){record(0,0,(uint32_t)kr);return 19;}
    io_service_t svc=IOIteratorNext(it),extra=IOIteratorNext(it);
    IOObjectRelease(it);
    if(extra)IOObjectRelease(extra);
    if(!svc||extra){
        if(svc)IOObjectRelease(svc);
        record(0,0,0);return 19;
    }
    io_connect_t conn=IO_OBJECT_NULL;
    kr=IOServiceOpen(svc,mach_task_self(),type,&conn);
    IOObjectRelease(svc);
    if(kr!=KERN_SUCCESS||conn==IO_OBJECT_NULL){
        record(0,0,(uint32_t)kr);return 13;
    }
    *out=(uintptr_t)conn;record(0,1,0);return 0;
}
static int open_control(void *ctx,uintptr_t *out){(void)ctx;return open_type(0,out);}
static int open_device(void *ctx,uintptr_t *out){(void)ctx;return open_type(1,out);}
static int query_index(void *ctx,uintptr_t cookie,uint32_t *out){
    (void)ctx;
    uint64_t value=0;uint32_t count=1;
    kern_return_t kr=IOConnectCallScalarMethod((io_connect_t)cookie,2,NULL,0,&value,&count);
    if(kr!=KERN_SUCCESS||count!=1||value>INT32_MAX){
        pthread_mutex_lock(&diagnostic);stats.last_io_status=(uint32_t)kr;
        pthread_mutex_unlock(&diagnostic);return 5;
    }
    *out=(uint32_t)value;return 0;
}
/* This profile uses unbound client indices in a dedicated process.
 * Never mix with clients bound by selector 3 in the same process. */
static int register_device(void *ctx,uintptr_t cookie,uint32_t index){
    (void)ctx;
    const uint64_t command=NVG_ESC_REGISTER_FD;
    struct nvg_rm_register input={.ctl_fd=(int32_t)index},output={0};
    size_t length=sizeof(output);
    kern_return_t kr=IOConnectCallMethod((io_connect_t)cookie,1,&command,1,
        &input,sizeof(input),NULL,NULL,&output,&length);
    if(kr!=KERN_SUCCESS||length!=sizeof(output)){
        pthread_mutex_lock(&diagnostic);stats.last_io_status=(uint32_t)kr;
        pthread_mutex_unlock(&diagnostic);return 5;
    }
    return 0;
}
/* Only these two fixed root operations; all inputs built by VFD. */
static int alloc_root(void *ctx,uintptr_t cookie,struct nvg_rm_alloc *arg){
    (void)ctx;
    const uint64_t command=NVG_ESC_RM_ALLOC;
    struct nvg_rm_alloc response={.status=UINT32_MAX};
    size_t length=sizeof(response);
    kern_return_t kr=IOConnectCallMethod((io_connect_t)cookie,1,&command,1,
        arg,sizeof(*arg),NULL,NULL,&response,&length);
    if(kr!=KERN_SUCCESS||length!=sizeof(response)){
        pthread_mutex_lock(&diagnostic);stats.last_io_status=(uint32_t)kr;
        pthread_mutex_unlock(&diagnostic);return 5;
    }
    *arg=response;return 0;
}
static int native_va_dup(void *ctx,uintptr_t cookie,struct nvg_dup55 *arg){
    (void)ctx;
    const uint64_t command=0x34;
    struct nvg_dup55 response={.status=UINT32_MAX};
    size_t length=sizeof(response);
    kern_return_t kr=IOConnectCallMethod((io_connect_t)cookie,1,&command,1,
        arg,sizeof(*arg),NULL,NULL,&response,&length);
    if(kr!=KERN_SUCCESS||length!=sizeof(response)){
        pthread_mutex_lock(&diagnostic);stats.last_io_status=(uint32_t)kr;
        pthread_mutex_unlock(&diagnostic);return 5;
    }
    *arg=response;return 0;
}
/* NVRM's surface share escapes (rm_root.h): only SURF_VRAM and SURF_DIRTY, the struct as VFD built it. */
static int native_surf_share(void *ctx,uintptr_t cookie,uint32_t escape,struct nvg_surf_share *arg){
    (void)ctx;
    if(escape!=NVG_ESC_SURF_VRAM&&escape!=NVG_ESC_SURF_DIRTY)return 95;
    if(arg->version!=NVG_SURF_SHARE_VERSION)return 22;
    const uint64_t command=escape;
    struct nvg_surf_share response={.status=UINT32_MAX};
    size_t length=sizeof(response);
    kern_return_t kr=IOConnectCallMethod((io_connect_t)cookie,1,&command,1,
        arg,sizeof(*arg),NULL,NULL,&response,&length);
    if(kr!=KERN_SUCCESS||length!=sizeof(response)){
        pthread_mutex_lock(&diagnostic);stats.last_io_status=(uint32_t)kr;
        pthread_mutex_unlock(&diagnostic);return 5;
    }
    *arg=response;return 0;
}
/* Exact native deprecated NVOS02 call, device connection only, no
 * mapping descriptor or user address. RM decides access and heap size. */
static int native_legacy_local(void *ctx,uintptr_t cookie,struct nvg_linux_alloc_mem *arg){
    (void)ctx;
    if(geteuid()==0||arg->cls!=NVG_RM_LEGACY_LOCAL_USER||arg->flags!=0x10000u||
       arg->fd!=-1||arg->memory||arg->limit!=UINT64_C(0xffffffff))return 95;
    const uint64_t command=NVG_ESC_ALLOC_MEMORY_FD;
    struct nvg_linux_alloc_mem response={.status=UINT32_MAX};
    size_t length=sizeof(response);
    kern_return_t kr=IOConnectCallMethod((io_connect_t)cookie,1,&command,1,
        arg,sizeof(*arg),NULL,NULL,&response,&length);
    if(kr!=KERN_SUCCESS||length!=sizeof(response)){
        pthread_mutex_lock(&diagnostic);stats.last_io_status=(uint32_t)kr;
        pthread_mutex_unlock(&diagnostic);return 5;
    }
    *arg=response;return 0;
}
static int native_heap(void *ctx,uintptr_t cookie,struct nvg_heap32 *arg){
    (void)ctx;
    const uint64_t command=NVG_ESC_HEAP32;
    struct nvg_heap32 response={.status=UINT32_MAX};
    size_t length=sizeof(response);
    kern_return_t kr=IOConnectCallMethod((io_connect_t)cookie,1,&command,1,
        arg,sizeof(*arg),NULL,NULL,&response,&length);
    if(kr!=KERN_SUCCESS||length!=sizeof(response)){
        pthread_mutex_lock(&diagnostic);stats.last_io_status=(uint32_t)kr;
        pthread_mutex_unlock(&diagnostic);return 5;
    }
    *arg=response;return 0;
}
static int query_gpu_info(void *ctx,uintptr_t cookie,struct nvg_rm_control *arg){
    (void)ctx;
    const uint64_t command=NVG_ESC_RM_CONTROL;
    struct nvg_rm_control response={.status=UINT32_MAX};
    size_t length=sizeof(response);
    kern_return_t kr=IOConnectCallMethod((io_connect_t)cookie,1,&command,1,
        arg,sizeof(*arg),NULL,NULL,&response,&length);
    if(kr!=KERN_SUCCESS||length!=sizeof(response)){
        pthread_mutex_lock(&diagnostic);stats.last_io_status=(uint32_t)kr;
        pthread_mutex_unlock(&diagnostic);return 5;
    }
    *arg=response;return 0;
}
static int free_root(void *ctx,uintptr_t cookie,struct nvg_rm_free *arg){
    (void)ctx;
    const uint64_t command=NVG_ESC_RM_FREE;
    struct nvg_rm_free response={.status=UINT32_MAX};
    size_t length=sizeof(response);
    kern_return_t kr=IOConnectCallMethod((io_connect_t)cookie,1,&command,1,
        arg,sizeof(*arg),NULL,NULL,&response,&length);
    if(kr!=KERN_SUCCESS||length!=sizeof(response)){
        pthread_mutex_lock(&diagnostic);stats.last_io_status=(uint32_t)kr;
        pthread_mutex_unlock(&diagnostic);return 5;
    }
    *arg=response;return 0;
}
static int query_caps(void *ctx,uintptr_t cookie,uint64_t *out){
    (void)ctx;
    uint64_t word=0;uint32_t count=1;
    kern_return_t kr=IOConnectCallScalarMethod((io_connect_t)cookie,7,NULL,0,&word,&count);
    if(kr!=KERN_SUCCESS||count!=1){record(1,0,(uint32_t)kr);return 5;}
    *out=word;record(1,1,0);return 0;
}
static int query_version(void *ctx,uintptr_t cookie,struct nvg_rm_version *out){
    (void)ctx;
    /* Fixed selector and command, exact input and output structure.
     * Never forward a caller-controlled escape number or kernel pointer. */
    const uint64_t command=NVG_ESC_CHECK_VERSION;
    struct nvg_rm_version input={.cmd=NVG_VERSION_QUERY},response={0};
    size_t length=sizeof(response);
    kern_return_t kr=IOConnectCallMethod((io_connect_t)cookie,1,&command,1,
        &input,sizeof(input),NULL,NULL,&response,&length);
    if(kr!=KERN_SUCCESS||length!=sizeof(response)){
        pthread_mutex_lock(&diagnostic);
        stats.last_io_status=(uint32_t)kr;
        pthread_mutex_unlock(&diagnostic);
        return 5;
    }
    *out=response;return 0;
}
static int query_card(void *ctx,uintptr_t cookie,struct nvg_rm_card *out){
    (void)ctx;
    const uint64_t command=NVG_ESC_CARD_INFO;
    struct nvg_rm_card input={0},response={0};
    size_t length=sizeof(response);
    kern_return_t kr=IOConnectCallMethod((io_connect_t)cookie,1,&command,1,
        &input,sizeof(input),NULL,NULL,&response,&length);
    if(kr!=KERN_SUCCESS||length!=sizeof(response)){
        pthread_mutex_lock(&diagnostic);
        stats.last_io_status=(uint32_t)kr;
        pthread_mutex_unlock(&diagnostic);
        return 5;
    }
    *out=response;return 0;
}
static void close_control(void *ctx,uintptr_t cookie){
    (void)ctx;
    kern_return_t kr=IOServiceClose((io_connect_t)cookie);
    record(2,kr==KERN_SUCCESS,(uint32_t)kr);
}
static int map_escape(io_connect_t conn,uint64_t command,const void *in,void *out,size_t size){
    size_t length=size;
    kern_return_t kr=IOConnectCallMethod(conn,1,&command,1,in,size,NULL,NULL,out,&length);
    if(kr==KERN_SUCCESS&&length==size)return 0;
    pthread_mutex_lock(&diagnostic);stats.last_io_status=(uint32_t)kr;
    pthread_mutex_unlock(&diagnostic);return 5;
}
static void map_error(kern_return_t kr){
    pthread_mutex_lock(&diagnostic);stats.last_io_status=(uint32_t)kr;pthread_mutex_unlock(&diagnostic);
}
/* The same Fable token mapping protocol used by the verified map-only
 * probe, retained across Linux ioctl/mmap/update/unmap. One token per
 * independently opened destination device. No direct MMIO access here. */
static int persistent_end(void *ctx,uintptr_t control,uintptr_t target,uint32_t root,uint32_t sub,uint32_t memory,struct nvg_persistent_map *p,int cpu_only,uint32_t *status){
    (void)ctx;const uint32_t token=0x80000001u;uint64_t token_arg=token;*status=0;
    if(p->io_live){
        kern_return_t kr=IOConnectUnmapMemory64((io_connect_t)target,token,mach_task_self(),p->address);
        if(kr!=KERN_SUCCESS){map_error(kr);return 5;}
        p->io_live=0;
        kr=IOConnectCallScalarMethod((io_connect_t)target,8,&token_arg,1,NULL,NULL);
        if(kr!=KERN_SUCCESS){map_error(kr);return 5;}
    }
    if(!cpu_only&&p->rm_live){
        struct nvg_unmap_request q={.root=root,.device=sub,.memory=memory,.linear=p->linear,.status=UINT32_MAX},reply={.status=UINT32_MAX};
        int rc=map_escape((io_connect_t)control,NVG_ESC_UNMAP,&q,&reply,sizeof(reply));
        if(rc)return rc;
        if(reply.root!=root||reply.device!=sub||reply.memory!=memory||reply.linear!=q.linear||reply.status==UINT32_MAX)return 5;
        *status=reply.status;if(!reply.status)p->rm_live=0;
    }
    return 0;
}
static int persistent_start(void *ctx,uintptr_t control,uintptr_t target,uint32_t root,uint32_t sub,uint32_t memory,struct nvg_persistent_map *p,uint32_t *status){
    (void)ctx;
    uint32_t index=0;uint64_t caps=0;int rc=query_index(NULL,target,&index);
    if(!rc)rc=query_caps(NULL,target,&caps);
    if(rc){p->safe_failure=1;return rc;}
    if(index>INT32_MAX||!(caps&1)){p->safe_failure=1;return 95;}
    if(!nvg_worker_map_profile(p->bytes,p->request_flags)){p->safe_failure=1;return 95;}
    struct nvg_map_request q={.root=root,.device=sub,.memory=memory,.length=p->bytes,.flags=p->request_flags,.status=UINT32_MAX,.fd=(int32_t)index},reply={.status=UINT32_MAX};
    rc=map_escape((io_connect_t)control,NVG_ESC_MAP,&q,&reply,sizeof(reply));
    if(rc)return rc;
    *status=reply.status;
    unsigned mismatch=(reply.root!=root?1u:0u)|(reply.device!=sub?2u:0u)|
        (reply.memory!=memory?4u:0u)|(reply.offset?8u:0u)|(reply.length!=q.length?16u:0u)|
        (reply.fd!=q.fd?32u:0u);
    fprintf(stderr,"NVG_MAP_RM_REPLY status=0x%x flags=0x%x bytes=%llu identity_mismatch=0x%x linear_present=%u\n",
        reply.status,reply.flags,(unsigned long long)reply.length,mismatch,!!reply.linear);
    if(reply.status==UINT32_MAX||mismatch)return 5;
    if(reply.status)return 0;
    p->linear=reply.linear;p->rm_live=1;p->reply_flags=reply.flags;
    /* RM mapping_cpu.c updates MAPPING to DIRECT or REFLECTED.
     * This is output metadata, not permission to accept new input flags. */
    if(!nvg_map_reply_profile_valid(reply.flags,p->request_flags)){
        uint32_t cleanup_status=0;
        int cr=persistent_end(NULL,control,target,root,sub,memory,p,0,&cleanup_status);
        if(!cr&&!cleanup_status&&!p->rm_live&&!p->io_live)p->safe_failure=1;
        fprintf(stderr,"NVG_MAP_REPLY_ROLLBACK rc=%d status=0x%x\n",cr,cleanup_status);
        return 5;
    }
    mach_vm_address_t addr=0;mach_vm_size_t len=0;
    IOOptionBits options=kIOMapAnywhere|(p->request_flags==1?kIOMapReadOnly:0);
    kern_return_t kr=IOConnectMapMemory64((io_connect_t)target,0x80000001u,mach_task_self(),&addr,&len,options);
    fprintf(stderr,"NVG_MAP_IOKIT_REPLY kr=0x%x bytes=%llu address_present=%u\n",(unsigned)kr,(unsigned long long)len,!!addr);
    if(kr!=KERN_SUCCESS){map_error(kr);rc=5;}
    else{p->address=addr;p->io_live=1;uint64_t rounded=(p->bytes+4095u)&~UINT64_C(4095);
        if(!addr||(len!=p->bytes&&len!=rounded)||addr>UINTPTR_MAX-rounded)rc=5;}
    if(rc){
        uint32_t cleanup_status=0;
        int cr=persistent_end(NULL,control,target,root,sub,memory,p,0,&cleanup_status);
        if(!cr&&!cleanup_status&&!p->rm_live&&!p->io_live)p->safe_failure=1;
        fprintf(stderr,"NVG_MAP_IOKIT_ROLLBACK rc=%d status=0x%x rm=%u io=%u\n",cr,cleanup_status,p->rm_live,p->io_live);
    }
    return rc;
}
static int persistent_update(void *ctx,uintptr_t control,uint32_t root,uint32_t sub,uint32_t memory,struct nvg_persistent_map *p,uint32_t *status){
    (void)ctx;
    if(!p->io_live||!p->rm_live||!p->address)return 22;
    struct nvg_linux_update_map q={.root=root,.device=sub,.memory=memory,.old_address=p->linear,.new_address=p->address,.status=UINT32_MAX},reply={.status=UINT32_MAX};
    int rc=map_escape((io_connect_t)control,0x5e,&q,&reply,sizeof(reply));
    if(rc)return rc;
    if(reply.root!=root||reply.device!=sub||reply.memory!=memory||reply.old_address!=q.old_address||
        reply.new_address!=q.new_address||reply.status==UINT32_MAX)return 5;
    *status=reply.status;if(!reply.status)p->linear=p->address;
    return 0;
}
static uint8_t pattern(uint64_t i){return (uint8_t)((i*131u)^(i>>8)^0xa5u);}
typedef int (*mapped_action)(volatile uint8_t*,void*);
static int memory_pass(uintptr_t cookie,uint32_t root,uint32_t sub,uint32_t memory,
                       int local,uint64_t bytes,int write,int zero,struct nvg_map_result *out,struct nvg_notification *sample,uint32_t *gp_put,int map_only,const struct nvg_release_packet *packet,int packet_mode,mapped_action action,void *action_ctx){
    uintptr_t map_cookie=0;uint32_t index=0;uint64_t caps=0;
    const uint32_t token=0x80000001u;
    uint64_t token_arg=token;
    mach_vm_address_t addr=0;mach_vm_size_t len=0;
    int rc=0,rm_mapped=0,io_mapped=0;
    out->phase=1;
    if((rc=open_type(local?1:0,&map_cookie)))return rc;
    io_connect_t conn=(io_connect_t)map_cookie;
    struct nvg_map_request request={.root=root,.device=sub,.memory=memory,.length=bytes,
        .status=UINT32_MAX,.flags=local?0:1u<<15},reply={.status=UINT32_MAX};
    if((rc=query_index(NULL,map_cookie,&index)))goto done;
    if((rc=query_caps(NULL,map_cookie,&caps)))goto done;
    if(!(caps&1)){rc=95;goto done;}
    request.fd=(int32_t)index;
    out->phase=2;
    rc=map_escape((io_connect_t)cookie,NVG_ESC_MAP,&request,&reply,sizeof(reply));
    if(rc)goto done;
    out->status=reply.status;
    if(reply.status){rc=5;goto done;}
    rm_mapped=1;
    if(reply.root!=root||reply.device!=sub||reply.memory!=memory||reply.offset||
       reply.length!=bytes||reply.fd!=request.fd){rc=5;goto done;}
    out->phase=3;
    kern_return_t kr=IOConnectMapMemory64(conn,token,mach_task_self(),&addr,&len,kIOMapAnywhere);
    if(kr!=KERN_SUCCESS){map_error(kr);rc=5;goto done;}
    io_mapped=1;
    if(!addr||len!=bytes||addr>UINTPTR_MAX-bytes){rc=5;goto done;}
    out->phase=4;
    if(action){rc=action((volatile uint8_t*)(uintptr_t)addr,action_ctx);goto done;}
    if(map_only){if(write||sample||gp_put||!local||bytes!=NVG_USERMODE_BYTES)rc=22;goto done;}
    volatile uint8_t *p=(volatile uint8_t*)(uintptr_t)addr;
    if(packet){
        if(local||bytes!=NVG_ARENA_BYTES||packet_mode<1||packet_mode>3||write||sample||gp_put){rc=22;goto done;}
        /* Only an owned, bound arena BEFORE channel creation. */
        if(packet_mode==1){
            for(uint64_t i=0;i<bytes;i++)if(p[i]){rc=5;goto done;}
            for(uint64_t i=0;i<bytes;i++)p[i]=nvg_packet_byte(packet,i);
            atomic_thread_fence(memory_order_seq_cst);
        }
        for(uint64_t i=0;i<bytes;i++){
            if(p[i]!=(packet_mode==3?0:nvg_packet_byte(packet,i))){rc=5;goto done;}
            out->verified++;
        }
        if(packet_mode==2){
            for(uint64_t i=0;i<bytes;i++)p[i]=0;
            atomic_thread_fence(memory_order_seq_cst);
            for(uint64_t i=0;i<bytes;i++){if(p[i]){rc=5;goto done;}out->verified++;}
        }
        goto done;
    }
    if(gp_put){
        if(write||!local||bytes<NVG_USERD_GPPUT_OFFSET+4){rc=22;goto done;}
        const volatile uint32_t *reg=(const volatile uint32_t *)(p+NVG_USERD_GPPUT_OFFSET);
        uint32_t first=*reg;
        atomic_thread_fence(memory_order_acquire);
        if(first!=*reg){rc=5;goto done;}
        *gp_put=first;
        goto done;
    }
    if(sample){
        /* Slot 1 only, no writes; read two consistent snapshots. */
        const volatile struct nvg_notification *slot=(const volatile struct nvg_notification *)(p+sizeof(*sample));
        if(write||local||bytes!=NVG_NOTIFIER_BYTES){rc=22;goto done;}
        struct nvg_notification first=*slot;
        atomic_thread_fence(memory_order_acquire);
        struct nvg_notification second=*slot;
        if(memcmp(&first,&second,sizeof(first))){rc=5;goto done;}
        *sample=second;
        goto done;
    }
    if(write){
        for(uint64_t i=0;i<bytes;i++)p[i]=zero?0:pattern(i);
        atomic_thread_fence(memory_order_seq_cst);
    }
    for(uint64_t i=0;i<bytes;i++){
        if(p[i]!=(zero?0:pattern(i))){rc=5;break;}
        out->verified++;
    }
done:
    if(io_mapped){
        kern_return_t kr2=IOConnectUnmapMemory64(conn,token,mach_task_self(),addr);
        if(kr2!=KERN_SUCCESS){map_error(kr2);rc=5;}
        else{
            kr2=IOConnectCallScalarMethod(conn,8,&token_arg,1,NULL,NULL);
            if(kr2!=KERN_SUCCESS){map_error(kr2);rc=5;}
        }
    }
    if(rm_mapped){
        struct nvg_unmap_request u={.root=root,.device=sub,.memory=memory,.linear=reply.linear,.status=UINT32_MAX},ur={.status=UINT32_MAX};
        int urc=map_escape((io_connect_t)cookie,NVG_ESC_UNMAP,&u,&ur,sizeof(ur));
        if(urc||ur.status||ur.root!=root||ur.device!=sub||ur.memory!=memory||ur.linear!=u.linear){
            out->status=ur.status;rc=5;
        }
    }
    close_control(NULL,map_cookie);
    if(!rc)out->phase=write?5:8;
    return rc;
}
static int memory_roundtrip(void *ctx,uintptr_t cookie,uint32_t root,uint32_t sub,uint32_t memory,
                            int local,uint64_t bytes,struct nvg_map_result *out){
    (void)ctx;
    out->bytes=bytes;
    int rc=memory_pass(cookie,root,sub,memory,local,bytes,1,0,out,NULL,NULL,0,NULL,0,NULL,NULL);
    if(!rc)rc=memory_pass(cookie,root,sub,memory,local,bytes,0,0,out,NULL,NULL,0,NULL,0,NULL,NULL);
    return rc;
}
static int zero_roundtrip(void *ctx,uintptr_t cookie,uint32_t root,uint32_t sub,uint32_t memory,
                            int local,uint64_t bytes,struct nvg_map_result *out){
    (void)ctx;
    out->bytes=bytes;
    int rc=memory_pass(cookie,root,sub,memory,local,bytes,1,1,out,NULL,NULL,0,NULL,0,NULL,NULL);
    if(!rc)rc=memory_pass(cookie,root,sub,memory,local,bytes,0,1,out,NULL,NULL,0,NULL,0,NULL,NULL);
    return rc;
}
static int read_notifier(void *ctx,uintptr_t cookie,uint32_t root,uint32_t sub,uint32_t memory,
                         uint64_t bytes,struct nvg_notification *sample){
    (void)ctx;
    struct nvg_map_result out={0};
    return memory_pass(cookie,root,sub,memory,0,bytes,0,0,&out,sample,NULL,0,NULL,0,NULL,NULL);
}
static int read_userd(void *ctx,uintptr_t cookie,uint32_t root,uint32_t sub,uint32_t memory,
                      uint64_t bytes,uint32_t *gp_put){
    (void)ctx;
    struct nvg_map_result out={0};
    return memory_pass(cookie,root,sub,memory,1,bytes,0,0,&out,NULL,gp_put,0,NULL,0,NULL,NULL);
}
static int map_usermode(void *ctx,uintptr_t cookie,uint32_t root,uint32_t sub,uint32_t memory,
                        struct nvg_map_result *out){
    (void)ctx;
    out->bytes=NVG_USERMODE_BYTES;
    return memory_pass(cookie,root,sub,memory,1,NVG_USERMODE_BYTES,0,0,out,NULL,NULL,1,NULL,0,NULL,NULL);
}
static int stage_packet(void *ctx,uintptr_t cookie,uint32_t root,uint32_t sub,uint32_t memory,
                        uint64_t bytes,uint64_t va,struct nvg_map_result *out){
    (void)ctx;
    struct nvg_release_packet packet;
    int rc=nvg_build_release(va,bytes,&packet);
    if(rc)return rc;
    out->bytes=bytes;
    for(int pass=1;!rc&&pass<=3;pass++)
        rc=memory_pass(cookie,root,sub,memory,0,bytes,0,0,out,NULL,NULL,0,&packet,pass,NULL,NULL);
    return rc;
}
/* Four simultaneously live, owned mappings. The only MMIO write is
 * NVC361_NOTIFY_CHANNEL_PENDING, using the current owned notifier token.
 * Nothing is published until every mapping and initial condition succeeds. */
struct submit_context {
    uintptr_t cookie;uint32_t root,sub,objects[5],token;
    uint64_t sizes[5];volatile uint8_t *maps[5];unsigned depth;
    struct nvg_release_packet packets[NVG_WRAP_COUNT];
    unsigned count;
    struct nvg_copy_packet copies[NVG_VRAM_COUNT];
    struct nvg_submit_result *out;
};
static uint64_t monotonic_ns(void){
    struct timespec ts;
    if(clock_gettime(CLOCK_MONOTONIC,&ts))return 0;
    return (uint64_t)ts.tv_sec*UINT64_C(1000000000)+(uint64_t)ts.tv_nsec;
}
static int token_valid(const struct nvg_notification *n,uint32_t token){
    return n->info32==token&&!n->info16&&n->status==NVG_TOKEN_NOTIFY_STATUS&&(n->timestamp[0]||n->timestamp[1]);
}
/* CE signals its own completion after a non-pipelined virtual copy.
 * The CPU initializes source only, never destination or semaphores. */
static int copy_once(struct submit_context *s){
    struct nvg_submit_result *r=s->out;
    volatile uint8_t *arena=s->maps[0];
    volatile uint32_t *put=(volatile uint32_t*)(s->maps[1]+NVG_USERD_GPPUT_OFFSET);
    const volatile struct nvg_notification *slot=(const volatile struct nvg_notification*)(s->maps[2]+16);
    volatile uint32_t *bell=(volatile uint32_t*)(s->maps[3]+0x90);
    int vram=s->count==NVG_VRAM_COUNT;
    volatile uint8_t *local=s->maps[4];
    r->phase=5;r->expected=s->count;
    if(*put){r->failure=1;return 0;}
    struct nvg_notification n=*slot;
    if(!token_valid(&n,s->token)){r->failure=2;return 0;}
    for(uint64_t i=0;i<s->sizes[0];i++)if(arena[i]){r->failure=3;return 0;}
    if(vram)for(uint64_t i=0;i<NVG_VRAM_BYTES;i++)if(local[i]){r->failure=15;return 0;}
    for(unsigned i=0;i<NVG_COPY_BYTES;i++)arena[NVG_COPY_SRC+i]=nvg_copy_pattern(i);
    for(unsigned j=0;j<s->count;j++){
        const struct nvg_copy_packet *p=&s->copies[j];
        for(unsigned k=0;k<NVG_COPY_WORDS*4;k++)arena[NVG_CMD_OFFSET+j*NVG_COPY_STRIDE+k]=nvg_copy_packet_byte(p,k);
        for(unsigned k=0;k<8;k++)arena[j*8+k]=(uint8_t)(p->entry[k/4]>>(8*(k%4)));
    }
    atomic_thread_fence(memory_order_seq_cst);
    for(uint64_t i=0;i<s->sizes[0];i++){
        uint8_t expected=0;
        if(i<s->count*8u){const struct nvg_copy_packet *p=&s->copies[i/8];expected=(uint8_t)(p->entry[(i%8)/4]>>(8*(i%4)));}
        else if(i>=NVG_CMD_OFFSET&&i<NVG_CMD_OFFSET+s->count*NVG_COPY_STRIDE){
            uint64_t off=i-NVG_CMD_OFFSET;expected=nvg_copy_packet_byte(&s->copies[off/NVG_COPY_STRIDE],(unsigned)(off%NVG_COPY_STRIDE));
        }else if(i>=NVG_COPY_SRC&&i<NVG_COPY_SRC+NVG_COPY_BYTES)expected=nvg_copy_pattern(i-NVG_COPY_SRC);
        if(arena[i]!=expected){r->failure=4;return 0;}
    }
    uint64_t all_start=monotonic_ns();
    if(!all_start){r->failure=5;return 0;}
    r->token_match=1;
    for(unsigned j=0;j<s->count;j++){
        const volatile uint32_t *sem=(const volatile uint32_t*)(arena+NVG_SEM_OFFSET+j*NVG_SEM_STRIDE);
        if(*put!=j||*sem){r->failure=6;break;}
        uint64_t start=monotonic_ns();
        if(!start){r->failure=5;break;}
        n=*slot;
        if(!token_valid(&n,s->token)){r->failure=2;r->token_match=0;break;}
        *put=j+1;r->published=j+1;
        atomic_thread_fence(memory_order_seq_cst);
        n=*slot;
        if(!token_valid(&n,s->token)){r->failure=2;r->token_match=0;break;}
        *bell=n.info32;r->doorbell++;
        atomic_thread_fence(memory_order_seq_cst);
        r->phase=6;
        for(unsigned poll=0;poll<10000000;poll++){
            r->value=*sem;
            if(r->value==nvg_release_value(j))break;
            uint64_t now=monotonic_ns();
            if(!now){r->failure=5;break;}
            if(now-start>=UINT64_C(2000000000))break;
            if(now-start<UINT64_C(100000)){
#if defined(__x86_64__)
                __asm__ __volatile__("pause" ::: "memory");
#endif
            }else{struct timespec delay={0,50000};(void)nanosleep(&delay,NULL);}
        }
        if(r->value!=nvg_release_value(j)){r->timed_out=!r->failure;break;}
        atomic_thread_fence(memory_order_acquire);
        uint64_t finish=monotonic_ns();
        if(!finish){r->failure=5;break;}
        uint64_t ns=finish-start;r->submit_ns+=ns;
        if(!r->waves||ns<r->min_wave_ns)r->min_wave_ns=ns;
        if(ns>r->max_wave_ns)r->max_wave_ns=ns;
        unsigned offset=nvg_copy_offset(j%2),len=nvg_copy_length(j%2);
        unsigned downloaded=vram?(j<2?0:offset+len):offset+len;
        unsigned uploaded=vram?(j<2?offset+len:NVG_COPY_BYTES):0;
        for(unsigned i=0;i<NVG_COPY_BYTES;i++){
            uint8_t expected=i<downloaded?nvg_copy_pattern(i):0;
            if(arena[NVG_COPY_SRC+i]!=nvg_copy_pattern(i)||arena[NVG_COPY_DST+i]!=expected){r->failure=13;break;}
        }
        /* BAR1 is mapped allocation memory, not MMIO registers. Aligned
         * 64-bit reads compare every byte while reducing PCIe read count. */
        if(vram)for(uint64_t i=0;!r->failure&&i<NVG_VRAM_BYTES;i+=8){
            uint64_t expected=0;
            if(i>=NVG_VRAM_DATA&&i<NVG_VRAM_DATA+uploaded)
                for(unsigned k=0;k<8;k++)expected|=(uint64_t)nvg_copy_pattern(i-NVG_VRAM_DATA+k)<<(8*k);
            if(*(const volatile uint64_t*)(local+i)!=expected)r->failure=16;
        }
        for(uint64_t i=NVG_COPY_SRC+NVG_COPY_BYTES;!r->failure&&i<NVG_COPY_DST;i++)if(arena[i])r->failure=14;
        for(uint64_t i=NVG_COPY_DST+NVG_COPY_BYTES;!r->failure&&i<NVG_ARENA_BYTES;i++)if(arena[i])r->failure=14;
        uint64_t checked=monotonic_ns();
        if(!checked||checked<finish){r->failure=5;break;}
        r->verify_ns+=checked-finish;
        if(r->failure)break;
        r->completed++;r->waves++;r->reserved+=len;
    }
    uint64_t finish=monotonic_ns();if(finish>=all_start)r->elapsed_ns=finish-all_start;
    r->put=*put;r->phase=7;
    return 0;
}
static int release_once(struct submit_context *s){
    struct nvg_submit_result *r=s->out;
    volatile uint8_t *arena=s->maps[0];
    volatile uint32_t *put=(volatile uint32_t*)(s->maps[1]+NVG_USERD_GPPUT_OFFSET);
    const volatile struct nvg_notification *slot=(const volatile struct nvg_notification*)(s->maps[2]+16);
    volatile uint32_t *bell=(volatile uint32_t*)(s->maps[3]+0x90);
    r->phase=5;
    r->expected=s->count;
    if(*put){r->failure=1;return 0;}
    struct nvg_notification n=*slot;
    if(!token_valid(&n,s->token)){r->failure=2;return 0;}
    for(uint64_t i=0;i<s->sizes[0];i++)if(arena[i]){r->failure=3;return 0;}
    /* Stage all disjoint packets while GPPut is zero. No CPU writes to any
     * semaphore destination, even for subsequent waves. */
    for(unsigned j=0;j<s->count;j++){
        const struct nvg_release_packet *p=&s->packets[j];
        for(unsigned k=0;k<24;k++)arena[NVG_CMD_OFFSET+j*NVG_CMD_STRIDE+k]=nvg_packet_byte(p,NVG_CMD_OFFSET+k);
        if(j<nvg_submit_ring(s->count)/2||s->count!=NVG_WRAP_COUNT)
            for(unsigned k=0;k<8;k++)arena[j*8+k]=nvg_packet_byte(p,k);
    }
    atomic_thread_fence(memory_order_seq_cst);
    for(uint64_t i=0;i<s->sizes[0];i++){
        uint8_t expected=0;
        if(i<(s->count==NVG_WRAP_COUNT?NVG_WRAP_RING/2:s->count)*8u)expected=nvg_packet_byte(&s->packets[i/8],i%8);
        else if(i>=NVG_CMD_OFFSET&&i<NVG_CMD_OFFSET+s->count*NVG_CMD_STRIDE){
            uint64_t off=i-NVG_CMD_OFFSET;
            if(off%NVG_CMD_STRIDE<24)expected=nvg_packet_byte(&s->packets[off/NVG_CMD_STRIDE],NVG_CMD_OFFSET+off%NVG_CMD_STRIDE);
        }
        if(arena[i]!=expected){r->failure=4;return 0;}
    }
    const unsigned widths[]={1,1,2,4,8,16,32,64,128};
    unsigned waves=nvg_submit_waves(s->count);
    uint64_t all_start=monotonic_ns();
    if(!all_start){r->failure=5;return 0;}
    r->token_match=1;
    for(unsigned w=0;w<waves;w++){
        unsigned first=r->published,end=first+(s->count==NVG_WRAP_COUNT?NVG_WRAP_RING/2:widths[w]);
        if(*put!=nvg_submit_put(s->count,first)){r->failure=6;break;}
        for(unsigned j=first;j<end;j++){
            const volatile uint32_t *sem=(const volatile uint32_t*)(arena+NVG_SEM_OFFSET+j*NVG_SEM_STRIDE);
            if(*sem){r->failure=7;break;}
        }
        if(r->failure)break;
        if(s->count==NVG_WRAP_COUNT&&w){
            /* Prior wave completed in full. Only ring entries are reused;
             * command bytes and semaphore destinations remain disjoint. */
            if(r->completed!=first){r->failure=9;break;}
            for(unsigned j=first;j<end;j++){
                unsigned idx=nvg_submit_put(s->count,j);
                for(unsigned k=0;k<8;k++)arena[idx*8+k]=nvg_packet_byte(&s->packets[j],k);
            }
            atomic_thread_fence(memory_order_seq_cst);
            for(unsigned j=first;j<end;j++){
                unsigned idx=nvg_submit_put(s->count,j);
                for(unsigned k=0;k<8;k++)if(arena[idx*8+k]!=nvg_packet_byte(&s->packets[j],k)){r->failure=10;break;}
                if(r->failure)break;
            }
            if(r->failure)break;
        }
        uint64_t start=monotonic_ns();
        if(!start){r->failure=5;break;}
        n=*slot;
        if(!token_valid(&n,s->token)){r->token_match=0;r->failure=2;break;}
        *put=nvg_submit_put(s->count,end);r->published=end;
        atomic_thread_fence(memory_order_seq_cst);
        n=*slot;
        if(!token_valid(&n,s->token)){r->token_match=0;r->failure=2;break;}
        *bell=n.info32;r->doorbell++;
        atomic_thread_fence(memory_order_seq_cst);
        r->phase=6;
        for(unsigned poll=0;poll<10000000;poll++){
            while(r->completed<end){
                unsigned j=r->completed;
                const volatile uint32_t *sem=(const volatile uint32_t*)(arena+NVG_SEM_OFFSET+j*NVG_SEM_STRIDE);
                r->value=*sem;
                if(r->value!=nvg_release_value(j))break;
                r->completed++;
            }
            if(r->completed==end)break;
            uint64_t now=monotonic_ns();
            if(!now){r->failure=5;break;}
            if(now-start>=UINT64_C(2000000000))break;
            /* Bounded adaptive polling: spin for at most 100 us per wave,
             * then yield with 50 us requested sleep until the deadline. */
            if(now-start<UINT64_C(100000)){
#if defined(__x86_64__)
                __asm__ __volatile__("pause" ::: "memory");
#endif
            }else{
                struct timespec delay={0,50000};(void)nanosleep(&delay,NULL);
            }
        }
        if(r->completed!=end){r->timed_out=!r->failure;break;}
        uint64_t finish=monotonic_ns();
        if(!finish){r->failure=5;break;}
        uint64_t ns=finish-start;
        if(!r->waves||ns<r->min_wave_ns)r->min_wave_ns=ns;
        if(ns>r->max_wave_ns)r->max_wave_ns=ns;
        r->waves++;
        /* Check every earlier completion remains intact. */
        for(unsigned j=0;j<end;j++){
            const volatile uint32_t *sem=(const volatile uint32_t*)(arena+NVG_SEM_OFFSET+j*NVG_SEM_STRIDE);
            if(*sem!=nvg_release_value(j)){r->failure=8;break;}
        }
        if(r->failure)break;
    }
    uint64_t finish=monotonic_ns();
    if(finish>=all_start)r->elapsed_ns=finish-all_start;
    r->put=*put;r->phase=7;
    /* Semantic refusal is separate from mapping/transport failure so the
     * caller can disable the channel and tear down without retry. */
    return 0;
}
static int map_submit_next(volatile uint8_t *addr,void *opaque){
    struct submit_context *s=opaque;
    unsigned i=s->depth++;
    s->maps[i]=addr;
    int rc;
    if(s->depth==(s->count==NVG_VRAM_COUNT?5u:4u))rc=nvg_is_copy(s->count)?copy_once(s):release_once(s);
    else{
        unsigned j=s->depth;struct nvg_map_result result={0};
        rc=memory_pass(s->cookie,s->root,s->sub,s->objects[j],j==1||j==3||j==4,
            s->sizes[j],0,0,&result,NULL,NULL,0,NULL,0,map_submit_next,s);
    }
    s->maps[i]=NULL;s->depth--;
    return rc;
}
static int submit_release(void *ctx,uintptr_t cookie,uint32_t root,uint32_t sub,
                          uint32_t arena,uint32_t userd,uint32_t notifier,uint32_t usermode,
                          uint64_t bytes,uint64_t userd_bytes,uint64_t va,uint32_t token,unsigned count,uint32_t class_engine,uint32_t transfer,uint64_t transfer_base,
                          struct nvg_submit_result *out){
    (void)ctx;
    struct submit_context s={.cookie=cookie,.root=root,.sub=sub,.objects={arena,userd,notifier,usermode,transfer},
        .token=token, .sizes={bytes,userd_bytes,NVG_NOTIFIER_BYTES,NVG_USERMODE_BYTES,NVG_VRAM_BYTES},.count=count,.out=out};
    if(!token||userd_bytes!=UINT64_C(0x80000)||!nvg_submit_waves(count))return 22;
    if(count==NVG_VRAM_COUNT){if(!transfer||!transfer_base)return 22;for(unsigned i=0;i<count;i++)if(nvg_build_vram_copy(va,bytes,transfer_base,i,class_engine,&s.copies[i]))return 22;}
    else if(transfer||transfer_base)return 22;
    else if(count==NVG_COPY_COUNT){for(unsigned i=0;i<count;i++)if(nvg_build_copy(va,bytes,i,class_engine,&s.copies[i]))return 22;}
    else {if(class_engine)return 22;for(unsigned i=0;i<count;i++)if(nvg_build_release_at(va,bytes,i,&s.packets[i]))return 22;}
    struct nvg_map_result result={0};out->phase=1;
    int rc=memory_pass(cookie,root,sub,arena,0,bytes,0,0,&result,NULL,NULL,0,NULL,0,map_submit_next,&s);
    if(!rc)out->phase=8;
    return rc;
}
static int bind_dma(void *ctx,uintptr_t cookie,struct nvg_dma_map *arg){
    (void)ctx;
    struct nvg_dma_map out={.status=UINT32_MAX};
    int rc=map_escape((io_connect_t)cookie,NVG_ESC_DMA_MAP,arg,&out,sizeof(out));
    if(!rc)*arg=out;
    return rc;
}
static int unbind_dma(void *ctx,uintptr_t cookie,struct nvg_dma_unmap *arg){
    (void)ctx;
    struct nvg_dma_unmap out={.status=UINT32_MAX};
    int rc=map_escape((io_connect_t)cookie,NVG_ESC_DMA_UNMAP,arg,&out,sizeof(out));
    if(!rc)*arg=out;
    return rc;
}
/* Linux OS-event escapes 0xce/0xcf on the event file's own connection;
 * exact 16-byte nv_ioctl_alloc_os_event_t in and out. */
static int native_os_event(void *ctx,uintptr_t cookie,uint32_t cmd,struct nvg_os_event *arg){
    (void)ctx;
    if(cmd!=NVG_ESC_ALLOC_OS_EVENT&&cmd!=NVG_ESC_FREE_OS_EVENT)return 22;
    struct nvg_os_event out={.status=UINT32_MAX};
    int rc=map_escape((io_connect_t)cookie,cmd,arg,&out,sizeof(out));
    if(!rc)*arg=out;
    return rc;
}
/* Fable selector 6 (nvrm_evwait.h): two scalars in (seen count, sleep us),
 * one out (count, reason). The kernel bounds the sleep at 100 ms. */
static int native_event_wait(void *ctx,uintptr_t cookie,uint32_t seen,uint32_t us,uint64_t *out){
    (void)ctx;
    if(us>NVG_EVENT_WAIT_MAX_US)return 22;
    uint64_t in[2]={seen,us},value=0;uint32_t count=1;
    kern_return_t kr=IOConnectCallScalarMethod((io_connect_t)cookie,6,in,2,&value,&count);
    if(kr!=KERN_SUCCESS||count!=1){
        pthread_mutex_lock(&diagnostic);stats.last_io_status=(uint32_t)kr;
        pthread_mutex_unlock(&diagnostic);return 5;
    }
    *out=value;return 0;
}
static int start_backend(int registration,int roots){
    if(geteuid()==0)return 13;
    pthread_mutex_lock(&lifecycle);
    int rc=16;
    if(!active){
        struct nvg_vfd_ops ops={open_control,query_caps,close_control};
        /* Caller serializes lifecycle and starts before guest activity. */
        rc=nvg_vfd_init_dma(&ops,NULL,query_version,query_card,open_device,query_index,registration?register_device:NULL,roots?alloc_root:NULL,roots?free_root:NULL,roots>=2?query_gpu_info:NULL,roots>=3?memory_roundtrip:NULL,roots==4?bind_dma:NULL,roots==4?unbind_dma:NULL);
        if(!rc&&roots==1){rc=nvg_vfd_enable_root_discovery(query_gpu_info);if(!rc&&registration)rc=nvg_vfd_enable_heap(native_heap);if(!rc&&registration)rc=nvg_vfd_enable_va_dup(native_va_dup);if(!rc&&registration)rc=nvg_vfd_enable_legacy_local(native_legacy_local);if(!rc&&registration)rc=nvg_vfd_enable_persistent_map(persistent_start,persistent_update,persistent_end);if(!rc&&registration)rc=nvg_vfd_enable_worker_dma(bind_dma,unbind_dma);if(!rc&&registration)rc=nvg_vfd_enable_os_events(native_os_event,native_event_wait);if(!rc&&registration)rc=nvg_vfd_enable_surface_share(native_surf_share);if(rc)(void)nvg_vfd_shutdown();}
        if(!rc&&roots==4){rc=nvg_vfd_enable_zero_probe(zero_roundtrip);if(!rc)rc=nvg_vfd_enable_notifier_probe(read_notifier);if(!rc)rc=nvg_vfd_enable_userd_probe(read_userd);if(!rc)rc=nvg_vfd_enable_usermode_probe(map_usermode);if(!rc)rc=nvg_vfd_enable_packet_probe(stage_packet);if(!rc)rc=nvg_vfd_enable_submit_probe(submit_release);if(rc)(void)nvg_vfd_shutdown();}
        if(!rc){
            pthread_mutex_lock(&diagnostic);memset(&stats,0,sizeof(stats));
            pthread_mutex_unlock(&diagnostic);active=1;
        }
    }
    pthread_mutex_unlock(&lifecycle);return rc;
}
int nvg_nvrm_start(void){return start_backend(0,0);}
int nvg_nvrm_start_registration_probe(void){return start_backend(1,0);}
int nvg_nvrm_start_root_probe(void){return start_backend(0,1);}
/* Combined registration and discovery; never bind selector 3 or enable child allocation. */
int nvg_nvrm_start_worker_roots(void){return start_backend(1,1);}
int nvg_nvrm_start_hierarchy_probe(void){return start_backend(0,2);}
int nvg_nvrm_start_mapping_probe(void){return start_backend(0,3);}
int nvg_nvrm_start_dma_probe(void){return start_backend(0,4);}
int nvg_nvrm_stop(void){
    pthread_mutex_lock(&lifecycle);
    int rc=active?nvg_vfd_shutdown():22;
    if(!rc){
        active=0;
        pthread_mutex_lock(&diagnostic);
        if(stats.close_failed||stats.opened!=stats.closed)rc=5;
        pthread_mutex_unlock(&diagnostic);
    }
    pthread_mutex_unlock(&lifecycle);return rc;
}
int nvg_nvrm_stats(struct nvg_nvrm_stats *out){
    if(!out)return 22;
    pthread_mutex_lock(&diagnostic);*out=stats;pthread_mutex_unlock(&diagnostic);
    return 0;
}
#else
/* Linux CI never substitutes a fake physical device. */
int nvg_nvrm_start(void){return 95;}
int nvg_nvrm_start_registration_probe(void){return 95;}
int nvg_nvrm_start_root_probe(void){return 95;}
int nvg_nvrm_start_worker_roots(void){return 95;}
int nvg_nvrm_start_hierarchy_probe(void){return 95;}
int nvg_nvrm_start_mapping_probe(void){return 95;}
int nvg_nvrm_start_dma_probe(void){return 95;}
int nvg_nvrm_stop(void){return 95;}
int nvg_nvrm_stats(struct nvg_nvrm_stats *out){
    if(!out)return 22;
    memset(out,0,sizeof(*out));return 0;
}
#endif
