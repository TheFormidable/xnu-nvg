#include "guest_fd.h"
#include "vfd.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned allocs,frees,queries,closes;
int *nvg_errno_location(void);
static int op(void *p,uintptr_t *c){(void)p;*c=17;return 0;}
static int caps(void *p,uintptr_t c,uint64_t *v){(void)p;(void)c;*v=7;return 0;}
static void cl(void *p,uintptr_t c){(void)p;assert(c==17);closes++;}
static int card(void *p,uintptr_t c,struct nvg_rm_card *v){
    (void)p;assert(c==17);v->valid=1;v->pci.vendor_id=0x10de;v->pci.device_id=0x2d83;v->gpu_id=0x100;return 0;
}
static int info(void *p,uintptr_t c,struct nvg_rm_control *q){
    (void)p;assert(c==17&&q->client==101&&q->object==101&&q->cmd==0x205&&q->size==32);
    struct nvg_gpu_info *v=(void*)(uintptr_t)q->params;assert(v->gpu_id==0x100);
    queries++;v->device=5;v->subdevice=2;q->status=0;return 0;
}
static int alloc(void *p,uintptr_t c,struct nvg_rm_alloc *v){
    (void)p;assert(c==17);allocs++;
    if(v->cls==0x41){assert(!v->params);v->object=101;}
    else if(v->cls==0x80){
        struct nvg_device_params *d=(void*)(uintptr_t)v->params;
        assert(v->root==101&&v->parent==101&&v->size==56&&d->device==5&&d->share==101&&!d->pad&&!d->pad2);
        v->object=102;
    }else{
        struct nvg_subdevice_params *s=(void*)(uintptr_t)v->params;
        assert(v->cls==0x2080&&v->root==101&&v->parent==102&&v->size==4&&s->subdevice==2);
        v->object=103;
    }
    v->status=0;return 0;
}
static int release(void *p,uintptr_t c,struct nvg_rm_free *v){
    (void)p;assert(c==17&&v->root==101);
    assert(v->object==103-frees&&v->parent==(frees==2?0:102-frees));frees++;v->status=0;return 0;
}
int main(void){
    struct nvg_vfd_ops ops={op,caps,cl};
    assert(!nvg_vfd_init_hierarchy(&ops,NULL,NULL,card,NULL,NULL,NULL,alloc,release,info));
    int fd=nvg_guest_open("/dev/nvidiactl",2,0),*e=nvg_errno_location();assert(fd>=3);
    struct nvg_rm_alloc root={.cls=0x41};
    assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&root)&&root.object==101);
    struct nvg_gpu_info data={.gpu_id=0x100};
    struct nvg_rm_control q={.client=101,.object=101,.cmd=0x205,.params=(uintptr_t)&data,.size=sizeof(data)};
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&q)==-1&&*e==22&&!queries);
    struct nvg_rm_card c={0};
    assert(!nvg_guest_ioctl_abi(fd,NVG_CARD_REQUEST(1),&c));
    data.gpu_id=0x101;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&q)==-1&&*e==22&&!queries);
    data.gpu_id=0x100;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&q)&&!q.status&&data.device==5&&data.subdevice==2);
    struct nvg_device_params d={.device=5,.share=101,.flags=1,.pad=123,.pad2=456};
    struct nvg_rm_alloc dev={.root=101,.parent=101,.cls=0x80,.params=(uintptr_t)&d,.size=sizeof(d)};
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&dev)==-1&&*e==95&&allocs==1);
    d.flags=0;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&dev)&&dev.object==102&&dev.params==(uintptr_t)&d);
    struct nvg_subdevice_params s={.subdevice=2};
    struct nvg_rm_alloc sub={.root=101,.parent=102,.cls=0x2080,.params=(uintptr_t)&s,.size=sizeof(s)};
    assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&sub)&&sub.object==103);
    struct nvg_rm_free f={.root=101,.object=101};
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16&&!frees);
    f.object=102;f.parent=101;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16);
    f.object=103;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==22);
    f.parent=102;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f));
    f.object=102;f.parent=101;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f));
    f.object=101;f.parent=0;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f));
    assert(allocs==3&&queries==1&&frees==3&&!nvg_guest_close(fd)&&closes==1&&!nvg_vfd_shutdown());
    puts("RM_HIERARCHY_FIXTURE PASS: queried instances, typed parameters, owned hierarchy and reverse free");
}
