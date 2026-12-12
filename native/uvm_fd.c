/* /dev/nvidia-uvm: process-local tokens over connections to the UVM kernel (NVGRM's XnuNvgUVM, or NVGUVM.kext).
 * A dup shares the connection (one open file); the connection closes when its
 * last token closes and no call is running on it. No GPU state is kept here:
 * nvidia-uvm in the kext answers every ioctl, so nothing here can report a
 * capability the kernel side did not grant. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#endif
#include "uvm_fd.h"
#include <pthread.h>
#include <stdatomic.h>
#include <string.h>
#include <stdio.h>
#include "nvg_note.h"   /* refusals reach the unified log too */
#if defined(__APPLE__) && defined(NVG_UVM_IOKIT)
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
#include <mach/mach.h>
#endif

enum { TOKENS=64, CONNECTIONS=16 };
struct connection {uintptr_t cookie;unsigned tokens,busy;int live,initialized;uint64_t serial;};
struct token {uint32_t id;unsigned connection;};
static struct connection connections[CONNECTIONS];
static struct token tokens[TOKENS];
static uint32_t next_id=1;
static pthread_mutex_t lock=PTHREAD_MUTEX_INITIALIZER;
static const struct nvg_uvm_ops *ops;
static void *context;
static int used;
static uint64_t next_serial;
static _Atomic uint64_t live_serial[CONNECTIONS];   /* the serial of each open connection, read without the lock */
static atomic_uint initialized_count;

#if defined(__APPLE__) && defined(NVG_UVM_IOKIT)
/* The user-client contract of NVGUVM.kext ABI 2 and of NVGRM's XnuNvgUVM ABI 1 (the same selectors). */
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
/* Which kernel serves /dev/nvidia-uvm. NVGRM's own XnuNvgUVM (kernel/docs/K-UVM-nvgrm.md) when our kernel owns the GPU
 * (an XnuNvgRM service is registered, the K1 boot), NVGUVM.kext (the stick's test kext over the reference driver's NVRM) otherwise.
 * Both offer the same user-client contract: open per process, selector SET_FD, one selector per ioctl with the address
 * of its parameters in the task. Never both: the UVM kernel must be the one that owns the RM clients the ioctls name. */
struct uvm_service {const char *service,*abi_key;long long abi;};
static const struct uvm_service nvguvm_service={"NVGUVM","NVGUVMABI",2},xnvg_service={"XnuNvgUVM","XnuNvgUVMABI",1};
static const struct uvm_service *uvm_service(void){
    io_iterator_t it=IO_OBJECT_NULL;int n=0;
    if(IOServiceGetMatchingServices(kIOMainPortDefault,IOServiceMatching("XnuNvgRM"),&it)==KERN_SUCCESS){
        for(io_service_t s;(s=IOIteratorNext(it));n++)IOObjectRelease(s);
        IOObjectRelease(it);
    }
    return n?&xnvg_service:&nvguvm_service;
}
static int iokit_open(void *c,uintptr_t *cookie){
    (void)c;
    const struct uvm_service *u=uvm_service();
    io_service_t svc=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching(u->service));
    if(!svc)return 19;   /* no UVM kernel: the device does not exist */
    int rc=19;
    CFStringRef key=CFStringCreateWithCString(kCFAllocatorDefault,u->abi_key,kCFStringEncodingASCII);
    CFTypeRef abi=key?IORegistryEntryCreateCFProperty(svc,key,kCFAllocatorDefault,0):NULL;
    if(key)CFRelease(key);
    long long version=0;
    if(abi&&CFGetTypeID(abi)==CFNumberGetTypeID())CFNumberGetValue((CFNumberRef)abi,kCFNumberLongLongType,&version);
    if(abi)CFRelease(abi);
    if(version!=u->abi)fprintf(stderr,"NVG_UVM_REFUSED service=%s abi=%lld supported=%lld\n",u->service,version,u->abi);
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
int nvg_uvm_xlat(uint32_t cmd,struct nvg_uvm_xlat *x){
    /* x86_64 layouts of nvidia-uvm 620.70.06's uvm_ioctl.h (offsetof checked on the host against the header) */
    *x=(struct nvg_uvm_xlat){0,-1,-1,-1,-1,-1,0};
    switch(cmd){
        case NVG_UVM_INITIALIZE:x->size=16;x->status=8;return 0;
        case NVG_UVM_REGISTER_GPU_VASPACE:x->size=32;x->client=20;x->object=24;x->object_kind=1;x->status=28;return 0;
        case NVG_UVM_UNREGISTER_GPU_VASPACE:x->size=20;x->status=16;return 0;
        case NVG_UVM_REGISTER_CHANNEL:x->size=56;x->client=20;x->object=24;x->object_kind=2;x->status=48;return 0;
        case NVG_UVM_UNREGISTER_CHANNEL:x->size=12;x->client=0;x->object=4;x->object_kind=2;x->status=8;return 0;
        case NVG_UVM_MAP_EXTERNAL_ALLOCATION:x->size=9264;x->client=9252;x->object=9256;x->object_kind=3;x->status=9260;return 0;
        case NVG_UVM_REGISTER_GPU:x->size=40;x->client=28;x->zero=32;x->status=36;return 0;
        case NVG_UVM_MM_INITIALIZE:x->size=8;x->fd=0;x->status=4;return 0;
        case NVG_UVM_TOOLS_INIT_EVENT_TRACKER:
        case NVG_UVM_TOOLS_INIT_EVENT_TRACKER_V2:x->size=56;x->fd=44;x->status=48;return 0;
        case NVG_UVM_ALLOC_DEVICE_P2P:x->size=56;x->client=44;x->object=48;x->object_kind=3;x->status=52;return 0;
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
    if(!k->tokens&&!k->busy&&k->live){
        atomic_store(&live_serial[c],0);
        if(k->initialized)atomic_fetch_sub(&initialized_count,1);
        ops->close(context,k->cookie);*k=(struct connection){0};
    }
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
        if(!rc){
            connections[c]=(struct connection){cookie,0,0,1,0,++next_serial};
            atomic_store(&live_serial[c],connections[c].serial);
            *out=issue(t,(unsigned)c);
        }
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
int nvg_uvm_serial(uint32_t id,uint64_t *serial){
    pthread_mutex_lock(&lock);
    int i=find(id),rc=0;
    if(i<0)rc=9;
    else *serial=connections[tokens[i].connection].serial;
    pthread_mutex_unlock(&lock);return rc;
}
int nvg_uvm_serial_live(uint64_t serial){
    if(serial)for(int c=0;c<CONNECTIONS;c++)if(atomic_load(&live_serial[c])==serial)return 1;
    return 0;
}
void nvg_uvm_note_initialized(uint32_t id){
    pthread_mutex_lock(&lock);
    int i=find(id);
    if(i>=0){
        struct connection *k=&connections[tokens[i].connection];
        if(k->live&&!k->initialized){k->initialized=1;atomic_fetch_add(&initialized_count,1);}
    }
    pthread_mutex_unlock(&lock);
}
int nvg_uvm_any_initialized(void){return atomic_load(&initialized_count)>0;}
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
