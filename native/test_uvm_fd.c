/* /dev/nvidia-uvm descriptors (uvm_fd.c, guest_fd.c, guest_entry.c) over a
 * recording transport that stands in for NVGUVM.kext. It checks the plumbing
 * only: which connection each ioctl reaches, at what size, and what the guest
 * sees. The kext's own answers are the kext's (nvidia-macos-driver). */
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
static int present,opened,closed,calls,fail_call;
static uintptr_t last_cookie;static uint32_t last_cmd;static size_t last_size;
static int op(void *c,uintptr_t *out){(void)c;if(!present)return 19;*out=(uintptr_t)++opened;return 0;}
static int call(void *c,uintptr_t cookie,uint32_t cmd,void *p,size_t n){
    (void)c;calls++;last_cookie=cookie;last_cmd=cmd;last_size=n;
    if(fail_call)return fail_call;
    if(n>=8){uint32_t st=0x1000u+(uint32_t)cookie;memcpy((char*)p+n-(n==16?8:4),&st,4);}   /* rmStatus marks the connection */
    return 0;
}
static void cl(void *c,uintptr_t cookie){(void)c;assert(cookie);closed++;}
static const struct nvg_uvm_ops fake={op,call,cl};
struct init {uint64_t flags;uint32_t status,pad;};
struct mm {int32_t fd;uint32_t status;};
int main(void){
    int *err=nvg_errno_location();
    assert(!nvg_uvm_set_ops(&fake,NULL));
    assert(nvg_uvm_param_size(NVG_UVM_INITIALIZE)==16&&nvg_uvm_param_size(NVG_UVM_DEINITIALIZE)==0);
    assert(nvg_uvm_param_size(NVG_UVM_PAGEABLE_MEM_ACCESS)==8&&nvg_uvm_param_size(NVG_UVM_MM_INITIALIZE)==8);
    assert(nvg_uvm_param_size(37)==-1);   /* UVM_REGISTER_GPU: not routed in version 1 */
    /* No kext: ENODEV, exactly as before the device existed. */
    assert(nvg_guest_open("/dev/nvidia-uvm",0x80002,0)<0&&*err==19&&!opened);
    assert(nvg_uvm_set_ops(&fake,NULL)==16);   /* transport fixed after first use */
    present=1;
    assert(nvg_guest_open("/dev/nvidia-uvm",0,0)<0&&*err==22);          /* O_RDONLY */
    assert(nvg_guest_open("/dev/nvidia-uvm",0x80042,0)<0&&*err==22);    /* O_CREAT */
    int a=nvg_guest_open("/dev/nvidia-uvm",0x80002,0);assert(a>=3&&opened==1);
    assert(nvg_guest_getfd(a)==1&&nvg_guest_device_role(a)==0);
    assert(!nvg_guest_fork_allowed());   /* a GPU connection is never forked */
    int b=nvg_guest_open("/dev/nvidia-uvm",2,0);assert(b>=3&&b!=a&&opened==2);
    /* UVM_INITIALIZE: in and out at 16 bytes, on this descriptor's connection. */
    struct init in={2,0,0};
    assert(!nvg_guest_ioctl_abi(a,NVG_UVM_INITIALIZE,&in));
    assert(last_cmd==NVG_UVM_INITIALIZE&&last_size==16&&last_cookie==1&&in.status==0x1001&&in.flags==2);
    /* UVM_DEINITIALIZE has no structure and ignores its argument. */
    assert(!nvg_guest_ioctl_abi(a,NVG_UVM_DEINITIALIZE,(void*)0)&&last_size==0);
    /* An ioctl version 1 does not route: EINVAL, the kext is not asked. */
    int before=calls;unsigned char big[40]={0};
    assert(nvg_guest_ioctl_abi(a,37,big)<0&&*err==22&&calls==before);
    assert(nvg_guest_ioctl_abi(a,0x30000003,big)<0&&*err==22&&calls==before);
    assert(nvg_guest_ioctl_abi(a,NVG_UVM_INITIALIZE,(void*)0)<0&&*err==14&&calls==before);
    /* UVM_MM_INITIALIZE goes to the connection uvmFd names, not the caller's. */
    struct mm m={a,0};
    assert(!nvg_guest_ioctl_abi(b,NVG_UVM_MM_INITIALIZE,&m)&&last_cookie==1&&m.status==0x1001&&m.fd==a);
    /* ...and a uvmFd that is not /dev/nvidia-uvm gets NV_ERR_INVALID_ARGUMENT without the kext. */
    int ctl_like=nvg_guest_open("/dev/null",2,0);before=calls;
    if(ctl_like>=0){m=(struct mm){ctl_like,0};assert(!nvg_guest_ioctl_abi(b,NVG_UVM_MM_INITIALIZE,&m)&&m.status==0x1f&&calls==before);}
    m=(struct mm){999,0};assert(!nvg_guest_ioctl_abi(b,NVG_UVM_MM_INITIALIZE,&m)&&m.status==0x1f&&calls==before);
    /* A transport error is the ioctl's errno. */
    fail_call=1;struct init in2={0,0,0};
    assert(nvg_guest_ioctl_abi(b,NVG_UVM_INITIALIZE,&in2)<0&&*err==1);fail_call=0;
    /* dup shares the open file: same connection, closed with the last descriptor. */
    int d=nvg_guest_dup(a,3,1);assert(d>=3);
    struct init in3={0,0,0};assert(!nvg_guest_ioctl_abi(d,NVG_UVM_INITIALIZE,&in3)&&last_cookie==1);
    int e=nvg_guest_dup2(b,d);assert(e==d&&closed==0);   /* replacing d leaves a's connection open */
    assert(!nvg_guest_ioctl_abi(d,NVG_UVM_INITIALIZE,&in3)&&last_cookie==2);
    assert(!nvg_guest_close(a)&&closed==1);
    assert(!nvg_guest_close(b)&&closed==1&&!nvg_guest_close(d)&&closed==2);
    assert(nvg_guest_ioctl_abi(a,NVG_UVM_INITIALIZE,&in3)<0);
    uint32_t t;assert(nvg_guest_uvm_token(a,&t)==9);
    if(ctl_like>=0){assert(nvg_guest_uvm_token(ctl_like,&t)==25);assert(!nvg_guest_close(ctl_like));}
    assert(nvg_guest_fork_allowed());
    puts("UVM_FD PASS: /dev/nvidia-uvm absent without the kext (ENODEV); open, dup, dup2 and close share and release one connection; ioctls reach the kext at their exact size; unrouted ioctls are EINVAL without it; UVM_MM_INITIALIZE reaches the descriptor uvmFd names");
    return 0;
}
