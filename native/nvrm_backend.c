/* Integrated, explicitly activated capability and version-query backend.
 * No IOKit operations at library load. Control and device clients; no arbitrary RM escapes. */
#include "nvrm_backend.h"
#include "vfd.h"
#include <pthread.h>
#include <string.h>
#ifdef __APPLE__
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#include <unistd.h>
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
static int start_backend(int registration,int roots){
    if(geteuid()==0)return 13;
    pthread_mutex_lock(&lifecycle);
    int rc=16;
    if(!active){
        struct nvg_vfd_ops ops={open_control,query_caps,close_control};
        /* Caller serializes lifecycle and starts before guest activity. */
        rc=nvg_vfd_init_hierarchy(&ops,NULL,query_version,query_card,open_device,query_index,registration?register_device:NULL,roots?alloc_root:NULL,roots?free_root:NULL,roots==2?query_gpu_info:NULL);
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
int nvg_nvrm_stop(void){return 95;}
int nvg_nvrm_stats(struct nvg_nvrm_stats *out){
    if(!out)return 22;
    memset(out,0,sizeof(*out));return 0;
}
#endif
