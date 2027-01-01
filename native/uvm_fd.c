/* /dev/nvidia-uvm: process-local tokens over connections to the UVM kernel (NVGRM's XnuNvgUVM, or NVGUVM.kext).
 * A dup shares the connection (one open file); the connection closes when its
 * last token closes and no call is running on it. No GPU state is kept here:
 * nvidia-uvm in the kext answers every ioctl, so nothing here can report a
 * capability the kernel side did not grant. */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#endif
#ifdef __linux__
#define _GNU_SOURCE 1   /* REG_ERR: the page-fault error code in the signal context */
#endif
#include "uvm_fd.h"
#include <pthread.h>
#include <stdatomic.h>
#include <string.h>
#include <stdio.h>
#include "nvg_note.h"   /* refusals reach the unified log too */
#ifdef NVG_UVM_IOKIT   /* the Mac build (build_abi_runtime.sh), and tests/test_uvm_door.c over stand-ins of these */
#include <CoreFoundation/CoreFoundation.h>
#include <IOKit/IOKitLib.h>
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
/* What nvg_uvm_mmap mapped: the kext holds these pages in the process until MUNMAP or the connection's last close. */
enum { MAPPINGS=64 };
struct mapping {uint64_t base,length;unsigned connection;int live,faulting;};
static struct mapping mappings[MAPPINGS];
/* The faulting mappings once more, readable without the lock by the fault handler: end is 0 for a free slot and is
 * written last when a mapping appears and first when it goes. */
static _Atomic uint64_t fault_base[MAPPINGS],fault_end[MAPPINGS];
static void fault_range(int m,uint64_t base,uint64_t end){
    atomic_store(&fault_end[m],0);
    if(end){atomic_store(&fault_base[m],base);atomic_store(&fault_end[m],end);}
}

#ifdef NVG_UVM_IOKIT
/* The user-client contract of NVGUVM.kext ABI 2 and of NVGRM's XnuNvgUVM ABI 1 (the same selectors). XnuNvgUVM ABI 2
 * adds MMAP and MUNMAP (kernel/xnu/include/nvxnu_uvm.h). */
#define NVGUVM_SELECTOR_SET_FD 0xFFFF0001u
#define NVGUVM_SELECTOR_MMAP   0xFFFF0002u
#define NVGUVM_SELECTOR_MUNMAP 0xFFFF0003u
#define NVGUVM_SELECTOR_FAULT  0xFFFF0004u   /* XnuNvgUVM with the XnuNvgUVMFault property */
#define NVGUVM_MMAP_RESERVED   0x100u
static long long service_fault;       /* the open service's XnuNvgUVMFault; 0: it serves no faults */
static long long service_mmap_abi;   /* the ABI from which the open service has MMAP; 0: none */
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
struct uvm_service {const char *service,*abi_key;long long abi,abi_max,mmap_abi;};
static const struct uvm_service nvguvm_service={"NVGUVM","NVGUVMABI",2,2,0},xnvg_service={"XnuNvgUVM","XnuNvgUVMABI",1,2,2};
static const struct uvm_service *uvm_service(void){
    io_iterator_t it=IO_OBJECT_NULL;int n=0;
    if(IOServiceGetMatchingServices(kIOMainPortDefault,IOServiceMatching("XnuNvgRM"),&it)==KERN_SUCCESS){
        for(io_service_t s;(s=IOIteratorNext(it));n++)IOObjectRelease(s);
        IOObjectRelease(it);
    }
    return n?&xnvg_service:&nvguvm_service;
}
/* An app in the sandbox (the App Store's) may open user clients of an IOAccelerator and of nothing else: macOS refuses it
 * XnuNvgUVM. NVGA hands it the same connection, as it does with the RM's (rmt_xnvg.c): open type NVGA_UC_RMT_UVM of
 * kernel/accel/include/nvga_abi.h. Asked for only then, so nobody else's open changes; a kernel from before that type
 * refuses it, and the answer stays the first one. */
#define NVGA_OPEN_UVM 0x4e470102u
static int accelerator_open(io_connect_t *conn){
    io_service_t acc=IOServiceGetMatchingService(kIOMainPortDefault,IOServiceMatching("NVGAccelerator"));
    if(!acc)return 0;
    io_connect_t c=IO_OBJECT_NULL;
    kern_return_t kr=IOServiceOpen(acc,mach_task_self(),NVGA_OPEN_UVM,&c);
    IOObjectRelease(acc);
    if(kr!=KERN_SUCCESS)return 0;
    *conn=c;return 1;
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
    if(version<u->abi||version>u->abi_max)fprintf(stderr,"NVG_UVM_REFUSED service=%s abi=%lld supported=%lld-%lld\n",u->service,version,u->abi,u->abi_max);
    else{
        service_mmap_abi=u->mmap_abi&&version>=u->mmap_abi?version:0;
        {
            long long level=0;
            CFTypeRef f=service_mmap_abi?IORegistryEntryCreateCFProperty(svc,CFSTR("XnuNvgUVMFault"),kCFAllocatorDefault,0):NULL;
            if(f&&CFGetTypeID(f)==CFNumberGetTypeID())CFNumberGetValue((CFNumberRef)f,kCFNumberLongLongType,&level);
            if(f)CFRelease(f);
            service_fault=level;
        }
        io_connect_t conn=IO_OBJECT_NULL;
        kern_return_t kr=IOServiceOpen(svc,mach_task_self(),0,&conn);
        int denied=kr==kIOReturnNotPermitted||kr==kIOReturnNotPrivileged;
        if(denied&&u==&xnvg_service&&accelerator_open(&conn))kr=KERN_SUCCESS;
        if(kr==KERN_SUCCESS){*cookie=(uintptr_t)conn;rc=0;}
        else rc=denied?13:iokit_error(kr);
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
static int iokit_scalar(uintptr_t cookie,uint32_t sel,const uint64_t *in,uint32_t nin,long *ret){
    if(!service_mmap_abi)return 19;   /* a kernel without uvm_mmap: ENODEV, as Linux for a device with no mmap */
    uint64_t out=0;uint32_t n=1;
    kern_return_t kr=IOConnectCallScalarMethod((io_connect_t)cookie,sel,in,nin,&out,&n);
    if(kr==kIOReturnSuccess&&n!=1)return 5;
    if(kr==kIOReturnSuccess)*ret=(long)(int64_t)out;
    return iokit_error(kr);
}
static int iokit_mmap(void *c,uintptr_t cookie,uint64_t addr,uint64_t len,uint32_t prot,uint64_t off,long *ret){
    (void)c;uint64_t in[4]={addr,len,prot,off};
    if((prot&NVGUVM_MMAP_RESERVED)&&service_fault<1)return 19;   /* a kernel that serves no faults keeps no managed mapping */
    return iokit_scalar(cookie,NVGUVM_SELECTOR_MMAP,in,4,ret);
}
static int iokit_munmap(void *c,uintptr_t cookie,uint64_t addr,uint64_t len,long *ret){
    (void)c;uint64_t in[2]={addr,len};
    return iokit_scalar(cookie,NVGUVM_SELECTOR_MUNMAP,in,2,ret);
}
static int iokit_fault(void *c,uintptr_t cookie,uint64_t addr,int write,long *ret){
    (void)c;uint64_t in[2]={addr,write?1u:0u};
    if(service_fault<1)return 19;
    return iokit_scalar(cookie,NVGUVM_SELECTOR_FAULT,in,2,ret);
}
static const struct nvg_uvm_ops native_ops={iokit_open,iokit_bind,iokit_call,iokit_close,iokit_mmap,iokit_munmap,iokit_fault};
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
        /* the kext's last close unmaps what this open mapped (uvm_release closes each vma, as Linux's exit) */
        for(int m=0;m<MAPPINGS;m++)if(mappings[m].live&&mappings[m].connection==c){fault_range(m,0,0);mappings[m]=(struct mapping){0};}
        ops->close(context,k->cookie);*k=(struct connection){0};
    }
}
int nvg_uvm_open(int flags,uint32_t *out){
    if(!out)return 22;
    if((flags&3)!=2||(flags&~(3|0x80000|0x8000)))return 22;
    pthread_mutex_lock(&lock);
    used=1;
#ifdef NVG_UVM_IOKIT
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
static int uvm_mmap_kind(uint32_t id,uint64_t addr,uint64_t len,uint32_t prot,uint64_t off,int faulting);
int nvg_uvm_mmap(uint32_t id,uint64_t addr,uint64_t len,uint32_t prot,uint64_t off){return uvm_mmap_kind(id,addr,len,prot,off,0);}
static int fault_handlers(void);
int nvg_uvm_mmap_faulting(uint32_t id,uint64_t addr,uint64_t len,uint32_t prot,uint64_t off){
    if(prot&~3u)return 22;
    int rc=fault_handlers();
    return rc?rc:uvm_mmap_kind(id,addr,len,prot|0x100u,off,1);
}
static int uvm_mmap_kind(uint32_t id,uint64_t addr,uint64_t len,uint32_t prot,uint64_t off,int faulting){
    if(!len||(addr&4095)||(len&4095)||addr+len<addr)return 22;
    pthread_mutex_lock(&lock);
    int i=find(id),slot=-1;
    if(i<0){pthread_mutex_unlock(&lock);return 9;}
    if(!ops->mmap||(faulting&&!ops->fault)){pthread_mutex_unlock(&lock);return 19;}
    for(int m=0;m<MAPPINGS;m++){
        if(mappings[m].live&&addr<mappings[m].base+mappings[m].length&&mappings[m].base<addr+len){pthread_mutex_unlock(&lock);return 16;}
        if(!mappings[m].live&&slot<0)slot=m;
    }
    if(slot<0){pthread_mutex_unlock(&lock);return 12;}
    unsigned c=tokens[i].connection;connections[c].busy++;
    uintptr_t cookie=connections[c].cookie;
    mappings[slot]=(struct mapping){addr,len,c,2,faulting};   /* 2: being mapped, holds the range */
    pthread_mutex_unlock(&lock);
    long ret=0;
    int rc=ops->mmap(context,cookie,addr,len,prot,off,&ret);
    if(!rc&&ret<0)rc=(int)-ret;
    else if(!rc&&ret>0)rc=5;
    pthread_mutex_lock(&lock);
    if(rc)mappings[slot]=(struct mapping){0};
    else{mappings[slot].live=1;if(faulting)fault_range(slot,addr,addr+len);}
    connections[c].busy--;release_connection(c);
    pthread_mutex_unlock(&lock);
    return rc;
}
int nvg_uvm_munmap_range(uint64_t addr,uint64_t len,uint64_t *rest_base,uint64_t *rest_len,int *rest){
    uint64_t end=addr+len;
    *rest=0;
    if(!len||end<addr)return -1;
    pthread_mutex_lock(&lock);
    int any=0;
    for(int m=0;m<MAPPINGS;m++){
        struct mapping *k=&mappings[m];
        if(k->live!=1||!(addr<k->base+k->length&&k->base<end))continue;
        if(k->base<addr||k->base+k->length>end){pthread_mutex_unlock(&lock);return 22;}
        any=1;
    }
    if(!any){pthread_mutex_unlock(&lock);return -1;}
    /* the pieces between UVM mappings, in address order, go back to the caller */
    uint64_t at=addr;int rc=0;
    for(;;){
        int next=-1;
        for(int m=0;m<MAPPINGS;m++)
            if(mappings[m].live==1&&mappings[m].base>=at&&mappings[m].base<end&&(next<0||mappings[m].base<mappings[next].base))next=m;
        uint64_t stop=next<0?end:mappings[next].base;
        if(stop>at){
            if(*rest==8){rc=rc?rc:22;}
            else{rest_base[*rest]=at;rest_len[*rest]=stop-at;(*rest)++;}
        }
        if(next<0)break;
        struct mapping k=mappings[next];
        struct connection *cn=&connections[k.connection];
        long ret=0;int r=ops->munmap?ops->munmap(context,cn->cookie,k.base,k.length,&ret):19;
        if(!r&&ret<0)r=(int)-ret;
        if(r&&!rc)rc=r;
        /* gone either way: a refused MUNMAP leaves the pages to the connection's last close */
        fault_range(next,0,0);
        mappings[next]=(struct mapping){0};
        at=k.base+k.length;
    }
    pthread_mutex_unlock(&lock);
    return rc;
}

/* ---------- faults of managed mappings ----------
 * A managed mapping is an inaccessible reservation with single pages the kernel puts there and takes away again
 * (nvidia-uvm migrating them between the CPU and the GPU). An access to a page that is not there, or a write to one
 * that is read-only, raises SIGSEGV or SIGBUS in the thread: the handler below sends the address to nvidia-uvm's
 * fault handler in the kernel, as Linux's page fault does, and returns so the access runs again. A fault anywhere
 * else goes to the handler the process had (or to the default action, by reinstalling it and returning).
 * The ranges are read without the lock first, so a fault outside them never waits on it. */
int nvg_uvm_fault(uint64_t addr,int write){
    int in=0;
    for(int m=0;m<MAPPINGS&&!in;m++){uint64_t e=atomic_load(&fault_end[m]);in=e&&addr<e&&addr>=atomic_load(&fault_base[m]);}
    if(!in)return -1;
    pthread_mutex_lock(&lock);
    int slot=-1;
    for(int m=0;m<MAPPINGS;m++)
        if(mappings[m].live==1&&mappings[m].faulting&&addr>=mappings[m].base&&addr-mappings[m].base<mappings[m].length){slot=m;break;}
    if(slot<0||!ops||!ops->fault){pthread_mutex_unlock(&lock);return -1;}
    unsigned c=mappings[slot].connection;connections[c].busy++;
    uintptr_t cookie=connections[c].cookie;
    pthread_mutex_unlock(&lock);
    long ret=0;
    int rc=ops->fault(context,cookie,addr,write,&ret);
    if(!rc&&ret<0)rc=(int)-ret;
    else if(!rc&&ret>0)rc=5;
    pthread_mutex_lock(&lock);
    connections[c].busy--;release_connection(c);
    pthread_mutex_unlock(&lock);
    return rc;
}
#include <signal.h>
#include <errno.h>
#if defined(__linux__)
#include <ucontext.h>
#elif defined(__APPLE__)
#include <sys/ucontext.h>
#endif
static struct sigaction fault_old[2];
static const int fault_signal[2]={SIGSEGV,SIGBUS};
static int fault_installed;
static int fault_is_write(void *uc_){
#if defined(__APPLE__)&&defined(__x86_64__)
    ucontext_t *uc=uc_;return uc&&uc->uc_mcontext?(uc->uc_mcontext->__es.__err&2)!=0:1;
#elif defined(__linux__)&&defined(__x86_64__)
    ucontext_t *uc=uc_;return uc?(uc->uc_mcontext.gregs[REG_ERR]&2)!=0:1;
#else
    (void)uc_;return 1;   /* unknown: ask for write access, which serves a read too */
#endif
}
static void fault_signal_handler(int sig,siginfo_t *info,void *uc){
    int saved=errno;
    if(info&&nvg_uvm_fault((uint64_t)(uintptr_t)info->si_addr,fault_is_write(uc))==0){errno=saved;return;}
    const struct sigaction *old=&fault_old[sig==SIGBUS];
    errno=saved;
    if((old->sa_flags&SA_SIGINFO)&&old->sa_sigaction){old->sa_sigaction(sig,info,uc);return;}
    if(old->sa_handler==SIG_IGN)return;
    if(old->sa_handler!=SIG_DFL&&old->sa_handler){old->sa_handler(sig);return;}
    /* the default action: put it back and return; the access faults again and ends the process as it would have */
    struct sigaction dfl;memset(&dfl,0,sizeof dfl);dfl.sa_handler=SIG_DFL;sigemptyset(&dfl.sa_mask);
    sigaction(sig,&dfl,NULL);
}
static int fault_handlers(void){
    pthread_mutex_lock(&lock);
    int rc=0;
    if(!fault_installed){
        struct sigaction sa;memset(&sa,0,sizeof sa);
        sa.sa_sigaction=fault_signal_handler;sa.sa_flags=SA_SIGINFO|SA_NODEFER;sigemptyset(&sa.sa_mask);
        for(int i=0;i<2&&!rc;i++)if(sigaction(fault_signal[i],&sa,&fault_old[i])){rc=12;if(i)sigaction(fault_signal[0],&fault_old[0],NULL);}
        if(!rc)fault_installed=1;
    }
    pthread_mutex_unlock(&lock);
    return rc;
}
