#include "../guest_fd.h"
#include "../vfd.h"
#include <assert.h>
#include <stdio.h>
static unsigned opens,closes,indexes;
int *nvg_errno_location(void);
static int control(void *p,uintptr_t *c){(void)p;opens++;*c=17;return 0;}
static int device(void *p,uintptr_t *c){(void)p;opens++;*c=23;return 0;}
static int caps(void *p,uintptr_t c,uint64_t *out){(void)p;assert(c==17);*out=7;return 0;}
static void close_cb(void *p,uintptr_t c){(void)p;assert(c==17||c==23);closes++;}
static int index_cb(void *p,uintptr_t c,uint32_t *out){(void)p;indexes++;*out=(uint32_t)c;return 0;}
int main(void){
    struct nvg_vfd_ops ops={control,caps,close_cb};
    assert(nvg_vfd_init_devices(&ops,NULL,NULL,NULL,device,NULL)==22);
    assert(!nvg_vfd_init_devices(&ops,NULL,NULL,NULL,device,index_cb));
    int *e=nvg_errno_location();
    assert(nvg_guest_open("/dev/nvidia1",2,0)==-1&&*e==19);
    assert(nvg_guest_open("/dev/nvidia0",0,0)==-1&&*e==22);
    int ctl=nvg_guest_open("/dev/nvidiactl",2,0),dev=nvg_guest_open("/dev/nvidia0",2|0x80000,0);
    assert(ctl>=3&&dev>=3&&ctl!=dev&&opens==2);
    uint32_t ci=0,di=0;
    assert(!nvg_guest_nvrm_index(ctl,&ci)&&ci==17);
    assert(!nvg_guest_nvrm_index(dev,&di)&&di==23);
    assert(nvg_guest_getfd(dev)==1&&nvg_guest_fcntl(dev,3,0)==(2|0x8000));
    struct nvg_rm_version version={.cmd=50};
    struct nvg_rm_card card={0};
    assert(nvg_guest_ioctl_abi(dev,NVG_IOCTL_CHECK_VERSION,&version)==-1&&*e==25);
    assert(nvg_guest_ioctl_abi(dev,NVG_CARD_REQUEST(1),&card)==-1&&*e==25);
    assert(nvg_guest_ioctl_abi(dev,0xc00446c9ul,(struct nvg_rm_register*)NULL)==-1&&*e==14);
    uint64_t word=0;assert(nvg_guest_caps(dev,&word)==-1&&*e==25);
    assert(nvg_guest_read(dev,&word,8)==-1&&*e==95);
    int alias=nvg_guest_dup(dev,3,0);assert(alias>=3&&alias!=dev);
    assert(!nvg_guest_close(dev)&&!closes);
    assert(nvg_guest_nvrm_index(dev,&di)==-1&&*e==9);
    assert(!nvg_guest_nvrm_index(alias,&di)&&di==23&&indexes==3);
    assert(nvg_guest_dup2(alias,ctl)==ctl&&closes==1);
    assert(!nvg_guest_close(alias)&&closes==1&&nvg_vfd_shutdown()==16);
    assert(!nvg_guest_close(ctl)&&closes==2&&nvg_guest_empty()&&!nvg_vfd_shutdown());
    assert(!nvg_vfd_init(&ops,NULL));
    assert(nvg_guest_open("/dev/nvidia0",2,0)==-1&&*e==19);
    assert(!nvg_vfd_shutdown());
    puts("RM_DEVICE_FIXTURE PASS: control/device roles, physical-index callback, alias replacement, refusal and cleanup");
}
