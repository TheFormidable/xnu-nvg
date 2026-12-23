/* /dev/nvidia-uvm descriptors (uvm_fd.c, guest_fd.c, guest_entry.c) over a
 * recording transport that stands in for NVGUVM.kext ABI 2. It checks the
 * plumbing only: which connection each ioctl reaches, with which address, the
 * kext numbers the connections are bound to, the uvmFd rewrite, and what the
 * guest sees. The kext's own answers are nvidia-uvm's (the reference driver). */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "../guest_fd.h"
#include "../uvm_fd.h"
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include "../vfd.h"
int *nvg_errno_location(void);
static int present,opened,closed,calls,fail_call,fail_bind;static long ret_value;static uint32_t init_status=0x1000;
static uintptr_t last_cookie;static uint32_t last_cmd;static uint64_t last_arg;static int32_t seen_fd;
static int bound[8],open_rc;
static int op(void *c,uintptr_t *out){(void)c;if(!present)return 19;if(open_rc)return open_rc;*out=(uintptr_t)++opened;return 0;}
static int bind(void *c,uintptr_t cookie,int kfd){(void)c;if(fail_bind)return fail_bind;bound[cookie]=kfd;return 0;}
static int call(void *c,uintptr_t cookie,uint32_t cmd,uint64_t arg,long *ret){
    (void)c;calls++;last_cookie=cookie;last_cmd=cmd;last_arg=arg;
    if(fail_call)return fail_call;
    if(cmd==NVG_UVM_MM_INITIALIZE){   /* what nvidia-uvm would read: the kext's number */
        memcpy(&seen_fd,(void*)(uintptr_t)arg,4);
        uint32_t st=seen_fd<0?0x1fu:0x1000u+(uint32_t)cookie;memcpy((char*)(uintptr_t)arg+4,&st,4);
    }else if(cmd==NVG_UVM_INITIALIZE&&arg){uint32_t st=init_status?init_status+(uint32_t)cookie:0;memcpy((char*)(uintptr_t)arg+8,&st,4);}
    *ret=ret_value;return 0;
}
static void cl(void *c,uintptr_t cookie){(void)c;assert(cookie);closed++;}
static int mmaps,munmaps;static long mmap_ret;static uint64_t mm_args[5];static uintptr_t mm_cookie;
static int fmmap(void *c,uintptr_t cookie,uint64_t addr,uint64_t len,uint32_t prot,uint64_t off,long *ret){
    (void)c;mmaps++;mm_cookie=cookie;mm_args[0]=addr;mm_args[1]=len;mm_args[2]=prot;mm_args[3]=off;*ret=mmap_ret;return 0;
}
static int fmunmap(void *c,uintptr_t cookie,uint64_t addr,uint64_t len,long *ret){
    (void)c;munmaps++;mm_cookie=cookie;mm_args[0]=addr;mm_args[1]=len;*ret=0;return 0;
}
/* the kernel's side of a managed mapping, played with mprotect: a read fault makes the page readable, a write fault
 * writable, as nvidia-uvm maps a page read-only or read/write */
#include <sys/mman.h>
#include <signal.h>
static volatile int faults,fault_writes;static volatile long fault_ret;static volatile uint64_t fault_addr;
static int ffault(void *c,uintptr_t cookie,uint64_t addr,int write,long *ret){
    (void)c;(void)cookie;faults++;fault_writes+=write;fault_addr=addr;*ret=fault_ret;
    if(!fault_ret)mprotect((void*)(uintptr_t)(addr&~4095ull),4096,write?PROT_READ|PROT_WRITE:PROT_READ);
    return 0;
}
static volatile sig_atomic_t chained;static void *chain_page;
static void chain_handler(int sig,siginfo_t *info,void *uc){(void)sig;(void)uc;chained++;mprotect((void*)((uintptr_t)info->si_addr&~(uintptr_t)4095),4096,PROT_READ|PROT_WRITE);}
static const struct nvg_uvm_ops fake={op,bind,call,cl,fmmap,fmunmap,ffault};
struct init {uint64_t flags;uint32_t status,pad;};
struct mm {int32_t fd;uint32_t status;};
int main(void){
    int *err=nvg_errno_location();
    struct nvg_uvm_xlat x;
    assert(!nvg_uvm_set_ops(&fake,NULL));
    assert(!nvg_uvm_xlat(NVG_UVM_MM_INITIALIZE,&x)&&x.size==8&&x.fd==0&&x.status==4&&x.client<0);
    assert(!nvg_uvm_xlat(NVG_UVM_TOOLS_INIT_EVENT_TRACKER_V2,&x)&&x.size==56&&x.fd==44&&x.status==48);
    assert(!nvg_uvm_xlat(NVG_UVM_REGISTER_GPU,&x)&&x.size==40&&x.client==28&&x.zero==32&&x.status==36&&x.object<0);
    assert(!nvg_uvm_xlat(NVG_UVM_REGISTER_GPU_VASPACE,&x)&&x.size==32&&x.client==20&&x.object==24&&x.object_kind==NVG_UVM_OBJ_VASPACE);
    assert(!nvg_uvm_xlat(NVG_UVM_MAP_EXTERNAL_ALLOCATION,&x)&&x.size==9264&&x.object==9256&&x.object_kind==NVG_UVM_OBJ_MEMORY);
    assert(!nvg_uvm_xlat(NVG_UVM_UNREGISTER_CHANNEL,&x)&&x.size==12&&x.client==0&&x.object==4&&x.object_kind==NVG_UVM_OBJ_CHANNEL);
    assert(nvg_uvm_xlat(39,&x)==-1&&nvg_uvm_xlat(NVG_UVM_DEINITIALIZE,&x)==-1);
    /* No kext: ENODEV, exactly as before the device existed. */
    assert(nvg_guest_open("/dev/nvidia-uvm",0x80002,0)<0&&*err==19&&!opened);
    assert(nvg_uvm_set_ops(&fake,NULL)==16);   /* transport fixed after first use */
    present=1;
    assert(nvg_guest_open("/dev/nvidia-uvm",0,0)<0&&*err==22);          /* O_RDONLY */
    assert(nvg_guest_open("/dev/nvidia-uvm",0x80042,0)<0&&*err==22);    /* O_CREAT */
    /* A sandbox that denies the user client (WebKit: iokit-open-user-client XnuNvgUVMC) is the same as no UVM: with
     * EACCES the Vulkan driver failed the whole device; ENODEV is what it saw before UVM existed. */
    open_rc=13;assert(nvg_guest_open("/dev/nvidia-uvm",2,0)<0&&*err==19&&!opened);
    open_rc=1;assert(nvg_guest_open("/dev/nvidia-uvm",2,0)<0&&*err==19&&!opened);
    open_rc=12;assert(nvg_guest_open("/dev/nvidia-uvm",2,0)<0&&*err==12);open_rc=0;   /* other errors as they are */
    /* a connection the kext cannot bind is closed and the open fails with its error */
    fail_bind=16;assert(nvg_guest_open("/dev/nvidia-uvm",2,0)<0&&*err==16&&opened==1&&closed==1);fail_bind=0;
    int a=nvg_guest_open("/dev/nvidia-uvm",0x80002,0);assert(a>=3&&opened==2&&bound[2]==NVG_UVM_KERNEL_FD_BASE);
    assert(nvg_guest_getfd(a)==1&&nvg_guest_device_role(a)==0);
    assert(!nvg_guest_fork_allowed());   /* a GPU connection is never forked */
    int b=nvg_guest_open("/dev/nvidia-uvm",2,0);assert(b>=3&&b!=a&&opened==3&&bound[3]==NVG_UVM_KERNEL_FD_BASE+1);
    /* UVM_INITIALIZE goes through a copy (observed), on this descriptor's connection; a failure is not noted. */
    struct init in={2,0,0};
    assert(!nvg_guest_ioctl_abi(a,NVG_UVM_INITIALIZE,&in));
    assert(last_cmd==NVG_UVM_INITIALIZE&&last_cookie==2&&in.status==0x1002&&in.flags==2&&!nvg_uvm_any_initialized());
    init_status=0;assert(!nvg_guest_ioctl_abi(a,NVG_UVM_INITIALIZE,&in)&&in.status==0&&nvg_uvm_any_initialized());
    uint64_t serial_a=0,serial_b=0;uint32_t tok;
    assert(!nvg_guest_uvm_token(a,&tok)&&!nvg_uvm_serial(tok,&serial_a)&&serial_a&&nvg_uvm_serial_live(serial_a));
    assert(!nvg_guest_uvm_token(b,&tok)&&!nvg_uvm_serial(tok,&serial_b)&&serial_b&&serial_b!=serial_a);
    /* Any other command passes through with the guest's own address. */
    unsigned char pm[8]={0};
    assert(!nvg_guest_ioctl_abi(a,NVG_UVM_PAGEABLE_MEM_ACCESS,pm)&&last_arg==(uint64_t)(uintptr_t)pm&&last_cmd==39);
    /* RM handles: a client that is not a live root of this process is refused here, never sent. */
    int before=calls;unsigned char reg[40]={0};uint32_t h=0xc1d00001u;memcpy(reg+28,&h,4);
    assert(nvg_guest_ioctl_abi(a,NVG_UVM_REGISTER_GPU,reg)<0&&*err==22&&calls==before);
    unsigned char vas[32]={0};memcpy(vas+20,&h,4);h=0x5c000008u;memcpy(vas+24,&h,4);
    assert(nvg_guest_ioctl_abi(a,NVG_UVM_REGISTER_GPU_VASPACE,vas)<0&&*err==22&&calls==before);
    unsigned char *ext=calloc(1,9264);assert(ext);
    assert(nvg_guest_ioctl_abi(a,NVG_UVM_MAP_EXTERNAL_ALLOCATION,ext)<0&&*err==22&&calls==before);free(ext);
    /* Any command reaches nvidia-uvm, which answers it; its negative return is the errno. */
    unsigned char big[40]={0};
    ret_value=-22;assert(nvg_guest_ioctl_abi(a,23,big)<0&&*err==22&&last_cmd==23&&last_arg==(uint64_t)(uintptr_t)big);
    ret_value=-14;assert(nvg_guest_ioctl_abi(a,23,(void*)0)<0&&*err==14&&last_arg==0);   /* nvidia-uvm: copy_from_user of NULL */
    before=calls;assert(nvg_guest_ioctl_abi(a,NVG_UVM_INITIALIZE,(void*)0)<0&&*err==14&&calls==before);   /* a copied ioctl: EFAULT here */
    ret_value=0;
    /* UVM_MM_INITIALIZE goes on the caller's connection, with uvmFd rewritten to the kext's number for a's. */
    struct mm m={a,0};
    assert(!nvg_guest_ioctl_abi(b,NVG_UVM_MM_INITIALIZE,&m)&&last_cookie==3&&seen_fd==NVG_UVM_KERNEL_FD_BASE);
    assert(m.status==0x1003&&m.fd==a&&last_arg!=(uint64_t)(uintptr_t)&m);   /* a copy; the guest's uvmFd kept */
    /* ...and a uvmFd that is not /dev/nvidia-uvm reaches nvidia-uvm as -1, which it refuses. */
    int ctl_like=nvg_guest_open("/dev/null",2,0);
    if(ctl_like>=0){m=(struct mm){ctl_like,0};assert(!nvg_guest_ioctl_abi(b,NVG_UVM_MM_INITIALIZE,&m)&&seen_fd==-1&&m.status==0x1f&&m.fd==ctl_like);}
    m=(struct mm){999,0};assert(!nvg_guest_ioctl_abi(b,NVG_UVM_MM_INITIALIZE,&m)&&seen_fd==-1&&m.status==0x1f);
    before=calls;assert(nvg_guest_ioctl_abi(b,NVG_UVM_MM_INITIALIZE,(void*)0)<0&&*err==14&&calls==before);
    /* A transport error is the ioctl's errno. */
    fail_call=1;struct init in2={0,0,0};
    assert(nvg_guest_ioctl_abi(b,NVG_UVM_INITIALIZE,&in2)<0&&*err==1);fail_call=0;
    /* mmap of the fd: the kext's MMAP on this connection; munmap of a range holding it: the kext's MUNMAP for the whole
     * mapping, and the pieces around it back to the caller. */
    {
        uint64_t rb[8],rl[8];int rest=-1;
        assert(!nvg_guest_uvm_token(a,&tok));
        assert(nvg_uvm_mmap(tok,0x406e00001ull,0x200000,3,0x406e00000ull)==22&&!mmaps);   /* unaligned */
        mmap_ret=-95;assert(nvg_uvm_mmap(tok,0x406e00000ull,0x200000,3,0x406e00000ull)==95&&mmaps==1);mmap_ret=0;
        assert(nvg_uvm_munmap_range(0x406e00000ull,0x200000,rb,rl,&rest)==-1);   /* a refused mmap is not remembered */
        assert(!nvg_uvm_mmap(tok,0x406e00000ull,0x200000,3,0x406e00000ull)&&mmaps==2&&mm_cookie==2);
        assert(mm_args[0]==0x406e00000ull&&mm_args[1]==0x200000&&mm_args[2]==3&&mm_args[3]==0x406e00000ull);
        assert(nvg_uvm_mmap(tok,0x406f00000ull,0x1000,3,0x406f00000ull)==16&&mmaps==2);   /* overlaps */
        assert(nvg_uvm_munmap_range(0x500000000ull,0x1000,rb,rl,&rest)==-1&&rest==0);     /* not UVM's */
        assert(nvg_uvm_munmap_range(0x406e00000ull,0x1000,rb,rl,&rest)==22&&!munmaps);     /* part of it */
        assert(!nvg_uvm_munmap_range(0x406d00000ull,0x400000,rb,rl,&rest)&&munmaps==1&&mm_args[0]==0x406e00000ull&&mm_args[1]==0x200000);
        assert(rest==2&&rb[0]==0x406d00000ull&&rl[0]==0x100000&&rb[1]==0x407000000ull&&rl[1]==0x100000);
        assert(nvg_uvm_munmap_range(0x406e00000ull,0x200000,rb,rl,&rest)==-1);   /* gone */
        assert(!nvg_uvm_mmap(tok,0x406e00000ull,0x200000,3,0x406e00000ull)&&mmaps==3);   /* dropped with its connection below */        /* a managed mapping: MMAP with the reserved flag, and the process's faults inside it go to the kernel */
        {
            struct sigaction old;memset(&old,0,sizeof old);old.sa_sigaction=chain_handler;old.sa_flags=SA_SIGINFO;sigemptyset(&old.sa_mask);
            assert(!sigaction(SIGSEGV,&old,NULL)&&!sigaction(SIGBUS,&old,NULL));   /* the process's own handlers, set before */
            volatile unsigned char *r=mmap(NULL,0x4000,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(r!=MAP_FAILED);
            chain_page=mmap(NULL,0x1000,PROT_NONE,MAP_PRIVATE|MAP_ANONYMOUS,-1,0);assert(chain_page!=MAP_FAILED);
            uint64_t b=(uint64_t)(uintptr_t)r;int before=mmaps;
            assert(nvg_uvm_fault(b,0)==-1);                                        /* no managed mapping yet */
            assert(nvg_uvm_mmap_faulting(tok,b,0x4000,7,b)==22);
            assert(!nvg_uvm_mmap_faulting(tok,b,0x4000,3,b)&&mmaps==before+1&&mm_args[2]==0x103&&mm_args[0]==b);
            assert(nvg_uvm_fault(b+0x4000,0)==-1&&!faults);                        /* past its end */
            unsigned char v=r[0x1005];                                             /* read: one fault, read access */
            assert(v==0&&faults==1&&fault_writes==0&&fault_addr==b+0x1005);
            r[0x1006]=7;                                                           /* write to the read-only page: a write fault */
            assert(faults==2&&fault_writes==1&&r[0x1006]==7&&faults==2);
            r[0x2000]=9;assert(faults==3&&fault_writes==2&&r[0x2000]==9);          /* first touch by a write */
            assert(nvg_uvm_fault(b+0x3000,1)==0&&faults==4);                       /* asked directly */
            fault_ret=-14;assert(nvg_uvm_fault(b,0)==14&&faults==5);fault_ret=0;   /* nvidia-uvm's SIGBUS: an errno */
            *(volatile unsigned char *)chain_page=1;                               /* a fault elsewhere: the process's handler */
            assert(chained==1&&faults==5);
            assert(!nvg_uvm_munmap_range(b,0x4000,rb,rl,&rest)&&mm_args[0]==b&&mm_args[1]==0x4000);
            assert(nvg_uvm_fault(b,0)==-1);                                        /* gone with the mapping */
            assert(!nvg_uvm_mmap_faulting(tok,b,0x4000,3,b));                      /* dropped with its connection below */
            munmap(chain_page,0x1000);
        }
    }
    /* dup shares the open file: same connection, closed with the last descriptor. */
    int d=nvg_guest_dup(a,3,1);assert(d>=3);
    struct init in3={0,0,0};assert(!nvg_guest_ioctl_abi(d,NVG_UVM_INITIALIZE,&in3)&&last_cookie==2);
    m=(struct mm){d,0};assert(!nvg_guest_ioctl_abi(b,NVG_UVM_MM_INITIALIZE,&m)&&seen_fd==NVG_UVM_KERNEL_FD_BASE);
    int e=nvg_guest_dup2(b,d);assert(e==d&&closed==1);   /* replacing d leaves a's connection open */
    assert(!nvg_guest_ioctl_abi(d,NVG_UVM_INITIALIZE,&in3)&&last_cookie==3);
    assert(!nvg_guest_close(a)&&closed==2&&!nvg_uvm_serial_live(serial_a)&&nvg_uvm_serial_live(serial_b));
    assert(!nvg_guest_close(b)&&closed==2&&!nvg_guest_close(d)&&closed==3&&!nvg_uvm_any_initialized()&&!nvg_uvm_serial_live(serial_b));
    assert(nvg_guest_ioctl_abi(a,NVG_UVM_INITIALIZE,&in3)<0);
    {uint64_t rb[8],rl[8];int rest;assert(nvg_uvm_munmap_range(0x406e00000ull,0x200000,rb,rl,&rest)==-1&&munmaps==2);}
    uint32_t t;assert(nvg_guest_uvm_token(a,&t)==9);
    if(ctl_like>=0){assert(nvg_guest_uvm_token(ctl_like,&t)==25);assert(!nvg_guest_close(ctl_like));}
    assert(nvg_guest_fork_allowed());
    puts("UVM_FD PASS: /dev/nvidia-uvm absent without the kext (ENODEV); each open bound to its kext number; open, dup, dup2 and close share and release one connection; ioctls pass through with the guest's address and nvidia-uvm's return; a uvmFd is rewritten in a copy; RM handles of no live root refused unsent; UVM_INITIALIZE noted only on NV_OK; serials end with their connection; mmap and munmap of the fd reach the kext's MMAP/MUNMAP, whole mappings only, dropped with their connection");
    return 0;
}
