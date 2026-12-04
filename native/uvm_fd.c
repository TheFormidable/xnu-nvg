/* /dev/nvidia-uvm: process-local tokens over connections to NVGUVM.kext.
 * A dup shares the connection (one open file); the connection closes when its
 * last token closes and no call is running on it. No GPU state is kept here:
 * nvidia-uvm in the kext answers every ioctl, so nothing here can report a
 * capability the kernel side did not grant. */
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
/* The user-client ABI of NVGUVM.kext, version 2 (nvguvm_abi.h). */
#define NVGUVM_SELECTOR_SET_FD 0xFFFF0001u
static int iokit_error(kern_return_t kr){
    switch(kr){
        case kIOReturnSuccess:return 0;
        case kIOReturnBadArgument:return 22;
        case kIOReturnNotPermitted:return 1;
        case kIOReturnNoMemory:return 12;
        case kIOReturnBusy:return 16;
        case kIOReturnNotOpen:return 9;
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
    if(version!=2)fprintf(stderr,"NVG_UVM_REFUSED kext_abi=%lld supported=2\n",version);
    else{
        io_connect_t conn=IO_OBJECT_NULL;
        kern_return_t kr=IOServiceOpen(svc,mach_task_self(),0,&conn);
        if(kr==KERN_SUCCESS){*cookie=(uintptr_t)conn;rc=0;}
        else rc=kr==kIOReturnNotPermitted||kr==kIOReturnNotPrivileged?13:iokit_error(kr);
    }
    IOObjectRelease(svc);
    return rc;
}
static int iokit_bind(void *c,uintptr_t cookie,int kernel_fd){
    (void)c;
    uint64_t in=(uint64_t)kernel_fd;
    return iokit_error(IOConnectCallScalarMethod((io_connect_t)cookie,NVGUVM_SELECTOR_SET_FD,&in,1,NULL,NULL));
}
static int iokit_call(void *c,uintptr_t cookie,uint32_t cmd,uint64_t arg,long *ret){
    (void)c;
    uint64_t out=0;uint32_t n=1;
    kern_return_t kr=IOConnectCallScalarMethod((io_connect_t)cookie,cmd,&arg,1,&out,&n);
    if(kr==kIOReturnSuccess&&n!=1)return 5;
    if(kr==kIOReturnSuccess)*ret=(long)(int64_t)out;
    return iokit_error(kr);
}
static void iokit_close(void *c,uintptr_t cookie){(void)c;IOServiceClose((io_connect_t)cookie);}
static const struct nvg_uvm_ops native_ops={iokit_open,iokit_bind,iokit_call,iokit_close};
#endif

int nvg_uvm_set_ops(const struct nvg_uvm_ops *o,void *c){
    pthread_mutex_lock(&lock);
    int rc=used?16:0;
    if(!rc){ops=o;context=c;}
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_uvm_fd_param(uint32_t cmd,size_t *size,size_t *fd_offset){
    switch(cmd){
        case NVG_UVM_MM_INITIALIZE:*size=8;*fd_offset=0;return 0;   /* {NvS32 uvmFd; NV_STATUS rmStatus;} */
        case NVG_UVM_TOOLS_INIT_EVENT_TRACKER:
        case NVG_UVM_TOOLS_INIT_EVENT_TRACKER_V2:
            /* {NvU64 queueBuffer, queueBufferSize, controlBuffer; NvProcessorUuid processor; NvU32 allProcessors,
             *  uvmFd; NV_STATUS rmStatus;} with 8-byte alignment */
            *size=56;*fd_offset=44;return 0;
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
        /* the kext's number for this open, so that a uvmFd naming it (rewritten to it) finds its file */
        if(!rc&&(rc=ops->bind(context,cookie,NVG_UVM_KERNEL_FD_BASE+c)))ops->close(context,cookie);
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
int nvg_uvm_kernel_fd(uint32_t id,int32_t *out){
    pthread_mutex_lock(&lock);
    int i=find(id),rc=0;
    if(i<0)rc=9;
    else *out=NVG_UVM_KERNEL_FD_BASE+(int32_t)tokens[i].connection;
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_uvm_call(uint32_t id,uint32_t cmd,void *arg){
    pthread_mutex_lock(&lock);
    int i=find(id);
    if(i<0){pthread_mutex_unlock(&lock);return 9;}
    unsigned c=tokens[i].connection;connections[c].busy++;
    uintptr_t cookie=connections[c].cookie;
    pthread_mutex_unlock(&lock);
    /* No lock across the kernel call: a long ioctl must not stall opens and
     * closes. busy keeps the connection open until the call returns. */
    long ret=0;
    int rc=ops->call(context,cookie,cmd,(uint64_t)(uintptr_t)arg,&ret);
    if(!rc&&ret<0)rc=(int)-ret;
    else if(!rc&&ret>0)rc=5;   /* nvidia-uvm's ioctls return 0 or a negative errno */
    pthread_mutex_lock(&lock);
    connections[c].busy--;release_connection(c);
    pthread_mutex_unlock(&lock);
    return rc;
}
