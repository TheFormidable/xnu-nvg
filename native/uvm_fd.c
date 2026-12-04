/* /dev/nvidia-uvm: process-local tokens over connections to NVGUVM.kext.
 * A dup shares the connection (one open file); the connection closes when its
 * last token closes and no call is running on it. No GPU state is kept here:
 * the kext answers every ioctl, and an ioctl it does not route is refused, so
 * nothing here can report a capability the kernel side did not grant. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#endif
#include "uvm_fd.h"
#include <pthread.h>
#include <string.h>
#include <stdio.h>
#if defined(__APPLE__) && defined(NVG_UVM_IOKIT)
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#endif

enum { TOKENS=64, CONNECTIONS=16 };
struct connection {uintptr_t cookie;unsigned tokens,busy;int live;};
struct token {uint32_t id;unsigned connection;};
static struct connection connections[CONNECTIONS];
static struct token tokens[TOKENS];
static uint32_t next_id=1;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static const struct nvg_uvm_ops *ops;
static void *context;
static int used;

#if defined(__APPLE__) && defined(NVG_UVM_IOKIT)
/* The user-client ABI of NVGUVM.kext, version 1 (nvguvm_abi.h). */
static int iokit_error(kern_return_t kr){
    switch(kr){
        case kIOReturnSuccess:return 0;
        case kIOReturnUnsupported:return 22;   /* an ioctl uvm.c does not route: -EINVAL */
        case kIOReturnBadArgument:return 14;   /* not the structure's size: -EFAULT */
        case kIOReturnNotPermitted:return 1;
        case kIOReturnNoMemory:return 12;
        default:return 5;
    }
}
static int iokit_open(void *c,uintptr_t *cookie){
    (void)c;
    io_service_t svc=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("NVGUVM"));
    if(!svc)return 19;   /* no kext: the device does not exist */
    int rc=19;
    CFTypeRef abi=IORegistryEntryCreateCFProperty(svc,CFSTR("NVGUVMABI"),kCFAllocatorDefault,0);
    long long version=0;
    if(abi&&CFGetTypeID(abi)==CFNumberGetTypeID())CFNumberGetValue((CFNumberRef)abi,kCFNumberLongLongType,&version);
    if(abi)CFRelease(abi);
    if(version!=1)fprintf(stderr,"NVG_UVM_REFUSED kext_abi=%lld supported=1\n",version);
    else{
        io_connect_t conn=IO_OBJECT_NULL;
        kern_return_t kr=IOServiceOpen(svc,mach_task_self(),0,&conn);
        if(kr==KERN_SUCCESS){*cookie=(uintptr_t)conn;rc=0;}
        else rc=kr==kIOReturnNotPermitted||kr==kIOReturnNotPrivileged?13:iokit_error(kr);
    }
    IOObjectRelease(svc);
    return rc;
}
static int iokit_call(void *c,uintptr_t cookie,uint32_t cmd,void *params,size_t size){
    (void)c;
    size_t out=size;
    kern_return_t kr=IOConnectCallStructMethod((io_connect_t)cookie,cmd,size?params:NULL,size,size?params:NULL,size?&out:NULL);
    if(kr==kIOReturnSuccess&&out!=size)return 5;
    return iokit_error(kr);
}
static void iokit_close(void *c,uintptr_t cookie){(void)c;IOServiceClose((io_connect_t)cookie);}
static const struct nvg_uvm_ops native_ops={iokit_open,iokit_call,iokit_close};
#endif

int nvg_uvm_set_ops(const struct nvg_uvm_ops *o,void *c){
    pthread_mutex_lock(&lock);
    int rc=used?16:0;
    if(!rc){ops=o;context=c;}
    pthread_mutex_unlock(&lock);return rc;
}
long nvg_uvm_param_size(unsigned long cmd){
    switch(cmd){
        case NVG_UVM_INITIALIZE:return 16;            /* {NvU64 flags; NV_STATUS rmStatus;} */
        case NVG_UVM_DEINITIALIZE:return 0;
        case NVG_UVM_PAGEABLE_MEM_ACCESS:return 8;    /* {NvBool pageableMemAccess; NV_STATUS rmStatus;} */
        case NVG_UVM_MM_INITIALIZE:return 8;          /* {NvS32 uvmFd; NV_STATUS rmStatus;} */
        default:return -1;
    }
}
static int find(uint32_t id){
    for(int i=0;i<TOKENS;i++)if(id&&tokens[i].id==id)return i;
    return -1;
}
static int free_token(void){
    for(int i=0;i<TOKENS;i++)if(!tokens[i].id)return i;
    return -1;
}
static uint32_t issue(int slot,unsigned connection){
    uint32_t id=next_id++;if(!next_id)next_id=1;
    tokens[slot]=(struct token){id,connection};connections[connection].tokens++;
    return id;
}
static void release_connection(unsigned c){
    struct connection *k=&connections[c];
    if(!k->tokens&&!k->busy&&k->live){ops->close(context,k->cookie);*k=(struct connection){0};}
}
int nvg_uvm_open(int flags,uint32_t *out){
    if(!out)return 22;
    if((flags&3)!=2||(flags&~(3|0x80000|0x8000)))return 22;
    pthread_mutex_lock(&lock);
    used=1;
#if defined(__APPLE__) && defined(NVG_UVM_IOKIT)
    if(!ops)ops=&native_ops;
#endif
    int rc=0,t=free_token(),c=-1;
    for(int i=0;i<CONNECTIONS;i++)if(!connections[i].live){c=i;break;}
    if(!ops)rc=19;
    else if(t<0||c<0)rc=24;
    else{
        uintptr_t cookie=0;
        rc=ops->open(context,&cookie);
        if(!rc){connections[c]=(struct connection){cookie,0,0,1};*out=issue(t,(unsigned)c);}
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_uvm_dup(uint32_t id,uint32_t *out){
    if(!out)return 22;
    pthread_mutex_lock(&lock);
    int i=find(id),t=free_token(),rc=0;
    if(i<0)rc=9;
    else if(t<0)rc=24;
    else *out=issue(t,tokens[i].connection);
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_uvm_close(uint32_t id){
    pthread_mutex_lock(&lock);
    int i=find(id),rc=0;
    if(i<0)rc=9;
    else{
        unsigned c=tokens[i].connection;tokens[i]=(struct token){0};
        connections[c].tokens--;release_connection(c);
    }
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_uvm_call(uint32_t id,uint32_t cmd,void *params,size_t size){
    long want=nvg_uvm_param_size(cmd);
    if(want<0)return 22;
    if((size_t)want!=size||(size&&!params))return 14;
    pthread_mutex_lock(&lock);
    int i=find(id);
    if(i<0){pthread_mutex_unlock(&lock);return 9;}
    unsigned c=tokens[i].connection;connections[c].busy++;
    uintptr_t cookie=connections[c].cookie;
    pthread_mutex_unlock(&lock);
    /* No lock across the kernel call: a long ioctl must not stall opens and
     * closes. busy keeps the connection open until the call returns. */
    int rc=ops->call(context,cookie,cmd,params,size);
    pthread_mutex_lock(&lock);
    connections[c].busy--;release_connection(c);
    pthread_mutex_unlock(&lock);
    return rc;
}
