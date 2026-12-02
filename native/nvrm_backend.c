/* Integrated, explicitly activated capability and version-query backend.
 * No IOKit operations at library load. Control and device clients; no arbitrary RM escapes. */
#include "nvrm_backend.h"
#include "vfd.h"
#include "blackwell_packet.h"
#include <pthread.h>
#include <string.h>
#ifdef __APPLE__
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <unistd.h>
#include <stdatomic.h>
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
static uint8_t pattern(uint64_t i){return (uint8_t)((i*131u)^(i>>8)^0xa5u);}
static int memory_pass(uintptr_t cookie,uint32_t root,uint32_t sub,uint32_t memory,
                       int local,uint64_t bytes,int write,int zero,struct nvg_map_result *out,struct nvg_notification *sample,uint32_t *gp_put,int map_only,const struct nvg_release_packet *packet,int packet_mode){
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
    int rc=memory_pass(cookie,root,sub,memory,local,bytes,1,0,out,NULL,NULL,0,NULL,0);
    if(!rc)rc=memory_pass(cookie,root,sub,memory,local,bytes,0,0,out,NULL,NULL,0,NULL,0);
    return rc;
}
static int zero_roundtrip(void *ctx,uintptr_t cookie,uint32_t root,uint32_t sub,uint32_t memory,
                            int local,uint64_t bytes,struct nvg_map_result *out){
    (void)ctx;
    out->bytes=bytes;
    int rc=memory_pass(cookie,root,sub,memory,local,bytes,1,1,out,NULL,NULL,0,NULL,0);
    if(!rc)rc=memory_pass(cookie,root,sub,memory,local,bytes,0,1,out,NULL,NULL,0,NULL,0);
    return rc;
}
static int read_notifier(void *ctx,uintptr_t cookie,uint32_t root,uint32_t sub,uint32_t memory,
                         uint64_t bytes,struct nvg_notification *sample){
    (void)ctx;
    struct nvg_map_result out={0};
    return memory_pass(cookie,root,sub,memory,0,bytes,0,0,&out,sample,NULL,0,NULL,0);
}
static int read_userd(void *ctx,uintptr_t cookie,uint32_t root,uint32_t sub,uint32_t memory,
                      uint64_t bytes,uint32_t *gp_put){
    (void)ctx;
    struct nvg_map_result out={0};
    return memory_pass(cookie,root,sub,memory,1,bytes,0,0,&out,NULL,gp_put,0,NULL,0);
}
static int map_usermode(void *ctx,uintptr_t cookie,uint32_t root,uint32_t sub,uint32_t memory,
                        struct nvg_map_result *out){
    (void)ctx;
    out->bytes=NVG_USERMODE_BYTES;
    return memory_pass(cookie,root,sub,memory,1,NVG_USERMODE_BYTES,0,0,out,NULL,NULL,1,NULL,0);
}
static int stage_packet(void *ctx,uintptr_t cookie,uint32_t root,uint32_t sub,uint32_t memory,
                        uint64_t bytes,uint64_t va,struct nvg_map_result *out){
    (void)ctx;
    struct nvg_release_packet packet;
    int rc=nvg_build_release(va,bytes,&packet);
    if(rc)return rc;
    out->bytes=bytes;
    for(int pass=1;!rc&&pass<=3;pass++)
        rc=memory_pass(cookie,root,sub,memory,0,bytes,0,0,out,NULL,NULL,0,&packet,pass);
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
static int start_backend(int registration,int roots){
    if(geteuid()==0)return 13;
    pthread_mutex_lock(&lifecycle);
    int rc=16;
    if(!active){
        struct nvg_vfd_ops ops={open_control,query_caps,close_control};
        /* Caller serializes lifecycle and starts before guest activity. */
        rc=nvg_vfd_init_dma(&ops,NULL,query_version,query_card,open_device,query_index,registration?register_device:NULL,roots?alloc_root:NULL,roots?free_root:NULL,roots>=2?query_gpu_info:NULL,roots>=3?memory_roundtrip:NULL,roots==4?bind_dma:NULL,roots==4?unbind_dma:NULL);
        if(!rc&&roots==4){rc=nvg_vfd_enable_zero_probe(zero_roundtrip);if(!rc)rc=nvg_vfd_enable_notifier_probe(read_notifier);if(!rc)rc=nvg_vfd_enable_userd_probe(read_userd);if(!rc)rc=nvg_vfd_enable_usermode_probe(map_usermode);if(!rc)rc=nvg_vfd_enable_packet_probe(stage_packet);if(rc)(void)nvg_vfd_shutdown();}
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
int nvg_nvrm_start_hierarchy_probe(void){return 95;}
int nvg_nvrm_start_mapping_probe(void){return 95;}
int nvg_nvrm_start_dma_probe(void){return 95;}
int nvg_nvrm_stop(void){return 95;}
int nvg_nvrm_stats(struct nvg_nvrm_stats *out){
    if(!out)return 22;
    memset(out,0,sizeof(*out));return 0;
}
#endif
