#include "../guest_fd.h"
#include "../vfd.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned queries,closed,mode;
int *nvg_errno_location(void);
static int op(void *p,uintptr_t *c){(void)p;*c=21;return 0;}
static int caps(void *p,uintptr_t c,uint64_t *v){(void)p;(void)c;*v=7;return 0;}
static void cl(void *p,uintptr_t c){(void)p;assert(c==21);closed++;}
static int query(void *p,uintptr_t c,struct nvg_rm_card *v){
    (void)p;assert(c==21&&!v->valid);queries++;
    v->valid=1;v->pci.vendor_id=mode==1?0x1234:0x10de;v->pci.device_id=0x1234;
    v->pci.bus=1;v->gpu_id=7;v->reg_size=0x1000000;v->fb_size=0x10000000;
    memset(v->pad0,0xaa,sizeof(v->pad0));
    return mode==2?5:0;
}
int main(void){
    struct nvg_vfd_ops ops={op,caps,cl};
    assert(!nvg_vfd_init_queries(&ops,NULL,NULL,query));
    int fd=nvg_guest_open("/dev/nvidiactl",2,0),*e=nvg_errno_location();assert(fd>=3);
    struct {uint64_t before;struct nvg_rm_card cards[4];uint64_t after;} g={.before=123,.after=456};
    memset(g.cards,0xaa,sizeof(g.cards));
    assert(nvg_guest_ioctl_abi(fd,NVG_CARD_REQUEST(0))==-1&&*e==25);
    assert(nvg_guest_ioctl_abi(fd,NVG_CARD_REQUEST(129))==-1&&*e==25);
    assert(nvg_guest_ioctl_abi(fd,NVG_CARD_REQUEST(1)^0x10000ul)==-1&&*e==25);
    assert(nvg_guest_ioctl_abi(fd,NVG_CARD_REQUEST(1)|UINT64_C(0x100000000))==-1&&*e==25);
    assert(nvg_guest_ioctl_abi(fd,NVG_CARD_REQUEST(1),(struct nvg_rm_card*)NULL)==-1&&*e==14&&!queries);
    assert(!nvg_guest_ioctl_abi(fd,NVG_CARD_REQUEST(4),g.cards));
    struct nvg_rm_card zero={0};
    assert(g.before==123&&g.after==456&&g.cards[0].valid==1&&g.cards[0].pci.vendor_id==0x10de);
    assert(g.cards[0].gpu_id==7&&!g.cards[0].pad0[0]);
    for(int i=1;i<4;i++)assert(!memcmp(&g.cards[i],&zero,sizeof(zero)));
    unsigned char before[sizeof(g.cards)];memcpy(before,g.cards,sizeof(before));
    mode=1;assert(nvg_guest_ioctl_abi(fd,NVG_CARD_REQUEST(4),g.cards)==-1&&*e==5);
    mode=2;assert(nvg_guest_ioctl_abi(fd,NVG_CARD_REQUEST(4),g.cards)==-1&&*e==5);
    assert(!memcmp(before,g.cards,sizeof(before)));
    int alias=nvg_guest_dup(fd,3,1);assert(alias>=3);
    assert(!nvg_guest_close(fd)&&!closed);
    assert(nvg_guest_ioctl_abi(fd,NVG_CARD_REQUEST(1),g.cards)==-1&&*e==9&&queries==3);
    int pipefd[2];assert(!nvg_guest_pipe2(pipefd,0));
    assert(nvg_guest_ioctl_abi(pipefd[0],NVG_CARD_REQUEST(1),g.cards)==-1&&*e==25);
    assert(!nvg_guest_close(pipefd[0])&&!nvg_guest_close(pipefd[1]));
    mode=0;assert(!nvg_guest_ioctl_abi(alias,NVG_CARD_REQUEST(1),g.cards)&&queries==4);
    assert(!nvg_guest_close(alias)&&closed==1&&!nvg_vfd_shutdown()&&nvg_guest_empty());
    puts("RM_CARD_IOCTL_FIXTURE PASS: Linux card layout, bounded array, real callback, alias and failure atomicity");
}
