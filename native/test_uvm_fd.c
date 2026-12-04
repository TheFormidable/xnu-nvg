/* /dev/nvidia-uvm descriptors (uvm_fd.c, guest_fd.c, guest_entry.c) over a
 * recording transport that stands in for NVGUVM.kext ABI 2. It checks the
 * plumbing only: which connection each ioctl reaches, with which address, the
 * kext numbers the connections are bound to, the uvmFd rewrite, and what the
 * guest sees. The kext's own answers are nvidia-uvm's (nvidia-macos-driver). */
#ifdef __APPLE__
#define _DARWIN_C_SOURCE 1
#else
#define _POSIX_C_SOURCE 200809L
#endif
#include "guest_fd.h"
#include "uvm_fd.h"
#include <assert.h>
#include <stdio.h>
#include <stdint.h>
#include <string.h>
int *nvg_errno_location(void);
static int present,opened,closed,calls,fail_call,fail_bind;static long ret_value;
static uintptr_t last_cookie;static uint32_t last_cmd;static uint64_t last_arg;static int32_t seen_fd;
static int bound[8];
static int op(void *c,uintptr_t *out){(void)c;if(!present)return 19;*out=(uintptr_t)++opened;return 0;}
static int bind(void *c,uintptr_t cookie,int kfd){(void)c;if(fail_bind)return fail_bind;bound[cookie]=kfd;return 0;}
static int call(void *c,uintptr_t cookie,uint32_t cmd,uint64_t arg,long *ret){
    (void)c;calls++;last_cookie=cookie;last_cmd=cmd;last_arg=arg;
    if(fail_call)return fail_call;
    if(cmd==NVG_UVM_MM_INITIALIZE){   /* what nvidia-uvm would read: the kext's number */
        memcpy(&seen_fd,(void*)(uintptr_t)arg,4);
        uint32_t st=seen_fd<0?0x1fu:0x1000u+(uint32_t)cookie;memcpy((char*)(uintptr_t)arg+4,&st,4);
    }else if(cmd==NVG_UVM_INITIALIZE&&arg){uint32_t st=0x1000u+(uint32_t)cookie;memcpy((char*)(uintptr_t)arg+8,&st,4);}
    *ret=ret_value;return 0;
}
static void cl(void *c,uintptr_t cookie){(void)c;assert(cookie);closed++;}
static const struct nvg_uvm_ops fake={op,bind,call,cl};
struct init {uint64_t flags;uint32_t status,pad;};
struct mm {int32_t fd;uint32_t status;};
int main(void){
    int *err=nvg_errno_location();
    size_t sz,off;
    assert(!nvg_uvm_set_ops(&fake,NULL));
    assert(!nvg_uvm_fd_param(NVG_UVM_MM_INITIALIZE,&sz,&off)&&sz==8&&off==0);
    assert(!nvg_uvm_fd_param(NVG_UVM_TOOLS_INIT_EVENT_TRACKER_V2,&sz,&off)&&sz==56&&off==44);
    assert(nvg_uvm_fd_param(NVG_UVM_INITIALIZE,&sz,&off)==-1&&nvg_uvm_fd_param(37,&sz,&off)==-1);
    /* No kext: ENODEV, exactly as before the device existed. */
    assert(nvg_guest_open("/dev/nvidia-uvm",0x80002,0)<0&&*err==19&&!opened);
    assert(nvg_uvm_set_ops(&fake,NULL)==16);   /* transport fixed after first use */
    present=1;
    assert(nvg_guest_open("/dev/nvidia-uvm",0,0)<0&&*err==22);          /* O_RDONLY */
    assert(nvg_guest_open("/dev/nvidia-uvm",0x80042,0)<0&&*err==22);    /* O_CREAT */
    /* a connection the kext cannot bind is closed and the open fails with its error */
    fail_bind=16;assert(nvg_guest_open("/dev/nvidia-uvm",2,0)<0&&*err==16&&opened==1&&closed==1);fail_bind=0;
    int a=nvg_guest_open("/dev/nvidia-uvm",0x80002,0);assert(a>=3&&opened==2&&bound[2]==NVG_UVM_KERNEL_FD_BASE);
    assert(nvg_guest_getfd(a)==1&&nvg_guest_device_role(a)==0);
    assert(!nvg_guest_fork_allowed());   /* a GPU connection is never forked */
    int b=nvg_guest_open("/dev/nvidia-uvm",2,0);assert(b>=3&&b!=a&&opened==3&&bound[3]==NVG_UVM_KERNEL_FD_BASE+1);
    /* An ioctl passes through with the guest's own address, on this descriptor's connection. */
    struct init in={2,0,0};
    assert(!nvg_guest_ioctl_abi(a,NVG_UVM_INITIALIZE,&in));
    assert(last_cmd==NVG_UVM_INITIALIZE&&last_arg==(uint64_t)(uintptr_t)&in&&last_cookie==2&&in.status==0x1002&&in.flags==2);
    /* Any command reaches nvidia-uvm, which answers it; its negative return is the errno. */
    unsigned char big[40]={0};
    ret_value=-22;assert(nvg_guest_ioctl_abi(a,37,big)<0&&*err==22&&last_cmd==37&&last_arg==(uint64_t)(uintptr_t)big);
    ret_value=-14;assert(nvg_guest_ioctl_abi(a,NVG_UVM_INITIALIZE,(void*)0)<0&&*err==14&&last_arg==0);
    ret_value=0;
    /* UVM_MM_INITIALIZE goes on the caller's connection, with uvmFd rewritten to the kext's number for a's. */
    struct mm m={a,0};
    assert(!nvg_guest_ioctl_abi(b,NVG_UVM_MM_INITIALIZE,&m)&&last_cookie==3&&seen_fd==NVG_UVM_KERNEL_FD_BASE);
    assert(m.status==0x1003&&m.fd==a&&last_arg!=(uint64_t)(uintptr_t)&m);   /* a copy; the guest's uvmFd kept */
    /* ...and a uvmFd that is not /dev/nvidia-uvm reaches nvidia-uvm as -1, which it refuses. */
    int ctl_like=nvg_guest_open("/dev/null",2,0);
    if(ctl_like>=0){m=(struct mm){ctl_like,0};assert(!nvg_guest_ioctl_abi(b,NVG_UVM_MM_INITIALIZE,&m)&&seen_fd==-1&&m.status==0x1f&&m.fd==ctl_like);}
    m=(struct mm){999,0};assert(!nvg_guest_ioctl_abi(b,NVG_UVM_MM_INITIALIZE,&m)&&seen_fd==-1&&m.status==0x1f);
    int before=calls;assert(nvg_guest_ioctl_abi(b,NVG_UVM_MM_INITIALIZE,(void*)0)<0&&*err==14&&calls==before);
    /* A transport error is the ioctl's errno. */
    fail_call=1;struct init in2={0,0,0};
    assert(nvg_guest_ioctl_abi(b,NVG_UVM_INITIALIZE,&in2)<0&&*err==1);fail_call=0;
    /* dup shares the open file: same connection, closed with the last descriptor. */
    int d=nvg_guest_dup(a,3,1);assert(d>=3);
    struct init in3={0,0,0};assert(!nvg_guest_ioctl_abi(d,NVG_UVM_INITIALIZE,&in3)&&last_cookie==2);
    m=(struct mm){d,0};assert(!nvg_guest_ioctl_abi(b,NVG_UVM_MM_INITIALIZE,&m)&&seen_fd==NVG_UVM_KERNEL_FD_BASE);
    int e=nvg_guest_dup2(b,d);assert(e==d&&closed==1);   /* replacing d leaves a's connection open */
    assert(!nvg_guest_ioctl_abi(d,NVG_UVM_INITIALIZE,&in3)&&last_cookie==3);
    assert(!nvg_guest_close(a)&&closed==2);
    assert(!nvg_guest_close(b)&&closed==2&&!nvg_guest_close(d)&&closed==3);
    assert(nvg_guest_ioctl_abi(a,NVG_UVM_INITIALIZE,&in3)<0);
    uint32_t t;assert(nvg_guest_uvm_token(a,&t)==9);
    if(ctl_like>=0){assert(nvg_guest_uvm_token(ctl_like,&t)==25);assert(!nvg_guest_close(ctl_like));}
    assert(nvg_guest_fork_allowed());
    puts("UVM_FD PASS: /dev/nvidia-uvm absent without the kext (ENODEV); each open bound to its kext number; open, dup, dup2 and close share and release one connection; ioctls pass through with the guest's address and nvidia-uvm's return; a uvmFd is rewritten to its connection's kext number in a copy");
    return 0;
}
