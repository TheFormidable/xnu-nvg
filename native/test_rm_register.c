#include "guest_fd.h"
#include "vfd.h"
#include <assert.h>
#include <stdio.h>
static unsigned calls,closes,mode;
static uintptr_t order[8];
int *nvg_errno_location(void);
static int ctl(void *p,uintptr_t *c){(void)p;*c=17;return 0;}
static int dev(void *p,uintptr_t *c){(void)p;*c=23;return 0;}
static int caps(void *p,uintptr_t c,uint64_t *o){(void)p;assert(c==17);*o=7;return 0;}
static void cl(void *p,uintptr_t c){(void)p;order[closes++]=c;}
static int idx(void *p,uintptr_t c,uint32_t *o){(void)p;*o=(uint32_t)c+100;return 0;}
static int reg(void *p,uintptr_t c,uint32_t i){(void)p;assert(c==23&&i==117);calls++;return mode?5:0;}
int main(void){
    struct nvg_vfd_ops ops={ctl,caps,cl};
    int *e=nvg_errno_location();
    for(mode=0;mode<2;mode++){
        calls=closes=0;
        assert(!nvg_vfd_init_registration(&ops,NULL,NULL,NULL,dev,idx,reg));
        int c=nvg_guest_open("/dev/nvidiactl",2,0),d=nvg_guest_open("/dev/nvidia0",2,0);
        assert(c>=3&&d>=3);
        struct nvg_rm_register x={.ctl_fd=d};
        assert(nvg_guest_ioctl_abi(d,NVG_IOCTL_REGISTER_FD,&x)==-1&&*e==22);
        x.ctl_fd=-1;assert(nvg_guest_ioctl_abi(d,NVG_IOCTL_REGISTER_FD,&x)==-1&&*e==9);
        assert(nvg_guest_ioctl_abi(d,NVG_IOCTL_REGISTER_FD,(struct nvg_rm_register*)NULL)==-1&&*e==14);
        x.ctl_fd=c;
        assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_REGISTER_FD,&x)==-1&&*e==25&&!calls);
        int a=nvg_guest_dup(d,3,0);assert(a>=3);
        int rc=nvg_guest_ioctl_abi(a,NVG_IOCTL_REGISTER_FD,&x);
        assert(rc==(mode?-1:0)&&calls==1&&x.ctl_fd==c);
        if(mode)assert(*e==5);
        assert(nvg_guest_ioctl_abi(d,NVG_IOCTL_REGISTER_FD,&x)==-1&&*e==16&&calls==1);
        assert(!nvg_guest_close(c)&&!closes);
        int pipefd[2];assert(!nvg_guest_pipe2(pipefd,0)&&pipefd[0]==c);
        assert(!nvg_guest_close(pipefd[0])&&!nvg_guest_close(pipefd[1]));
        assert(!nvg_guest_close(d)&&!closes&&nvg_vfd_shutdown()==16);
        assert(!nvg_guest_close(a)&&closes==2&&order[0]==23&&order[1]==17);
        assert(nvg_guest_empty()&&!nvg_vfd_shutdown());
    }
    puts("RM_REGISTER_FIXTURE PASS: typed fd translation, duplicate refusal, retained control, alias cleanup and ambiguous error lifetime");
}
