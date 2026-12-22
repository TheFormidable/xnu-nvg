#include "../guest_fd.h"
#include "../vfd.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned allocs,frees,closes,mode;
int *nvg_errno_location(void);
static int op(void *p,uintptr_t *c){(void)p;*c=17;return 0;}
static int caps(void *p,uintptr_t c,uint64_t *v){(void)p;(void)c;*v=7;return 0;}
static void cl(void *p,uintptr_t c){(void)p;assert(c==17);closes++;}
static unsigned discoveries,multi;
static int physical_card(void *p,uintptr_t c,struct nvg_rm_card *v){
    (void)p;assert(c==17);v->valid=1;v->pci.vendor_id=0x10de;
    v->pci.device_id=0x2d83;v->gpu_id=0x100;return 0;
}
static int discover(void *p,uintptr_t c,struct nvg_rm_control *q){
    (void)p;assert(c==17&&(q->client==0x12345678||(multi&&q->client==0x12345679))&&q->object==q->client&&!q->flags);
    discoveries++;
    if(mode==2)return 5;
    q->status=mode==1?0x1f:0;
    if(q->cmd==NVG_GPU_PROBED_IDS){
        struct nvg_gpu_probed_ids *x=(void*)(uintptr_t)q->params;assert(q->size==384);
        memset(x->ids,0xff,sizeof(x->ids));memset(x->excluded,0xff,sizeof(x->excluded));
        x->ids[0]=mode==3?0x101:0x100;
    }else if(q->cmd==NVG_GPU_ATTACHED_IDS){
        struct nvg_gpu_attached_ids *x=(void*)(uintptr_t)q->params;assert(q->size==128);
        memset(x->ids,0xff,sizeof(x->ids));x->ids[0]=0x100;
    }else if(q->cmd==NVG_GPU_ACTIVE_IDS){
        struct nvg_gpu_active_ids *x=(void*)(uintptr_t)q->params;
        assert(q->size==3076&&!x->count);
        x->count=mode==3?257:1;
        x->devices[0]=(struct nvg_gpu_active_device){0x100,UINT32_MAX,UINT32_MAX};
        x->devices[255].gpu_id=0xdead;
    }else if(q->cmd==NVG_GPU_ATTACH_IDS||q->cmd==NVG_GPU_DETACH_IDS){
        uint32_t *ids=(void*)(uintptr_t)q->params;
        assert(q->size==(q->cmd==NVG_GPU_ATTACH_IDS?132u:128u)&&ids[0]==0x100);
        for(unsigned i=1;i<32;i++)assert(ids[i]==UINT32_MAX);
        if(q->cmd==NVG_GPU_ATTACH_IDS)((struct nvg_gpu_attach_ids*)ids)->failed_id=UINT32_MAX;
    }else if(q->cmd==NVG_GPU_INIT_STATUS){
        struct nvg_gpu_init_status *x=(void*)(uintptr_t)q->params;
        assert(q->size==8&&x->gpu_id==0x100);
        x->status=0x123;
        if(mode==3)x->gpu_id=0x101;
    }else if(q->cmd==NVG_GPU_DEVICE_IDS){
        struct nvg_gpu_device_ids *x=(void*)(uintptr_t)q->params;
        assert(q->size==4);
        x->mask=mode==3?3u:32u;
    }else if(q->cmd==NVG_GPU_PCI_INFO){
        struct nvg_gpu_pci_info *x=(void*)(uintptr_t)q->params;assert(q->size==12&&x->gpu_id==0x100);
        x->bus=1;
    }else{
        struct nvg_gpu_info *x=(void*)(uintptr_t)q->params;assert(q->cmd==NVG_GPU_ID_INFO&&q->size==32&&x->gpu_id==0x100);
        x->device=5;x->flags=0x10;x->subdevice=1;x->sli=2;x->board=0x100;x->instance=3;x->numa=-1;
        if(mode==3)x->gpu_id=0x101;
    }
    return 0;
}
static int alloc(void *p,uintptr_t c,struct nvg_rm_alloc *v){
    (void)p;assert(c==17&&v->cls==0x41&&!v->root&&!v->parent&&!v->object&&!v->params&&!v->size);
    allocs++;
    if(mode==1){v->status=0x1f;return 0;}
    if(mode==2)return 5;
    v->status=0;v->object=0x12345678+(multi?allocs-1:0);return 0;
}
static int release(void *p,uintptr_t c,struct nvg_rm_free *v){
    (void)p;assert(c==17&&(v->root==0x12345678||(multi&&v->root==0x12345679))&&v->object==v->root&&!v->parent);
    frees++;v->status=mode==3?0x1f:0;return 0;
}
int main(void){
    struct nvg_vfd_ops ops={op,caps,cl};
    int *e=nvg_errno_location();
    assert(!nvg_vfd_init_roots(&ops,NULL,NULL,NULL,NULL,NULL,NULL,alloc,release));
    int c=nvg_guest_open("/dev/nvidiactl",2,0),a=nvg_guest_dup(c,3,0);assert(c>=3&&a>=3);
    struct nvg_rm_alloc x={.cls=0x41,.params=1};
    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC,&x)==-1&&*e==95&&!allocs);
    x.params=0;mode=1;
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC,&x)&&x.status==0x1f&&!x.object);
    mode=0;assert(!nvg_guest_ioctl_abi(a,NVG_IOCTL_RM_ALLOC,&x)&&!x.status&&x.object==0x12345678);
    struct nvg_rm_alloc y={.cls=0x41};
    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC,&y)==-1&&*e==16&&allocs==2);
    struct nvg_rm_free f={.root=x.object,.object=x.object+1};
    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_FREE,&f)==-1&&*e==22&&!frees);
    f.object=x.object;mode=3;
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_FREE,&f)&&f.status==0x1f);
    assert(!nvg_guest_close(c)&&!closes);
    mode=0;assert(!nvg_guest_ioctl_abi(a,NVG_IOCTL_RM_FREE,&f)&&!f.status&&frees==2);
    assert(nvg_guest_ioctl_abi(a,NVG_IOCTL_RM_FREE,&f)==-1&&*e==22);
    mode=2;struct nvg_rm_alloc before=y;
    assert(nvg_guest_ioctl_abi(a,NVG_IOCTL_RM_ALLOC,&y)==-1&&*e==5&&!memcmp(&before,&y,sizeof(y)));
    assert(nvg_guest_ioctl_abi(a,NVG_IOCTL_RM_ALLOC,&y)==-1&&*e==16&&allocs==3);
    assert(!nvg_guest_close(a)&&closes==1&&nvg_guest_empty()&&!nvg_vfd_shutdown());
    puts("RM_ROOT_FIXTURE PASS: exact root class, real status separation, owned handle, aliases, free and ambiguous failure");
    mode=0;allocs=frees=closes=0;
    assert(!nvg_vfd_init_roots(&ops,NULL,NULL,NULL,NULL,NULL,NULL,alloc,release));
    c=nvg_guest_open("/dev/nvidiactl",2,0);assert(c>=3);
    struct {uint64_t pre;struct nvg_rm_alloc64 a;uint64_t post;} b={
        .pre=123,.a={.cls=NVG_ROOT_CLIENT,.pad=0xa5a5a5a5},.post=456};
    struct nvg_rm_alloc64 old=b.a;
    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,(struct nvg_rm_alloc64*)NULL)==-1&&*e==14&&!allocs);
    b.a.rights=1;old=b.a;
    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&b.a)==-1&&*e==95&&!allocs&&!memcmp(&old,&b.a,sizeof(old)));
    b.a.rights=0;b.a.flags=2;old=b.a;
    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&b.a)==-1&&*e==95&&!allocs&&!memcmp(&old,&b.a,sizeof(old)));
    b.a.flags=NVG_ALLOC64_FINN_SERIALIZED;b.a.params=1;b.a.size=4;old=b.a;
    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&b.a)==-1&&*e==95&&!allocs&&!memcmp(&old,&b.a,sizeof(old)));
    b.a.params=0;b.a.size=0;b.a.cls=0x80;old=b.a;
    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&b.a)==-1&&*e==95&&!allocs&&!memcmp(&old,&b.a,sizeof(old)));
    b.a.cls=NVG_ROOT_CLIENT;mode=1;
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&b.a)&&b.a.status==0x1f&&!b.a.object&&allocs==1);
    mode=0;
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&b.a)&&!b.a.status&&b.a.object==0x12345678&&allocs==2);
    assert(b.a.flags==NVG_ALLOC64_FINN_SERIALIZED&&b.a.pad==0xa5a5a5a5&&b.pre==123&&b.post==456);
    f=(struct nvg_rm_free){.root=b.a.object,.object=b.a.object};
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_FREE,&f)&&!f.status&&frees==1);
    b.a=(struct nvg_rm_alloc64){.cls=NVG_ROOT_CLIENT};old=b.a;mode=2;
    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&b.a)==-1&&*e==5&&!memcmp(&old,&b.a,sizeof(old)));
    assert(!nvg_guest_close(c)&&closes==1&&nvg_guest_empty()&&!nvg_vfd_shutdown());
    puts("RM_ALLOC64_ROOT_FIXTURE PASS: 48-byte layout, exact root translation, rights/flags refusal, status and canaries");
    mode=0;allocs=frees=closes=0;
    assert(!nvg_vfd_init_roots(&ops,NULL,NULL,NULL,NULL,NULL,NULL,alloc,release));
    c=nvg_guest_open("/dev/nvidiactl",2,0);assert(c>=3);
    b.a=(struct nvg_rm_alloc64){.cls=NVG_ROOT_LEGACY,.rights=1};old=b.a;
    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&b.a)==-1&&*e==95&&!allocs&&!memcmp(&old,&b.a,sizeof(old)));
    b.a.rights=0;b.a.parent=1;old=b.a;
    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&b.a)==-1&&*e==95&&!allocs&&!memcmp(&old,&b.a,sizeof(old)));
    b.a=(struct nvg_rm_alloc64){.cls=NVG_ROOT_LEGACY};
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&b.a)&&!b.a.status&&b.a.object==0x12345678&&allocs==1);
    assert(b.a.cls==NVG_ROOT_LEGACY&&!b.a.rights&&!b.a.flags&&b.pre==123&&b.post==456);
    /* Callback above asserts native class is exactly 0x41. */
    f=(struct nvg_rm_free){.root=b.a.object,.object=b.a.object};
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_FREE,&f)&&!f.status&&frees==1);
    assert(!nvg_guest_close(c)&&closes==1&&nvg_guest_empty()&&!nvg_vfd_shutdown());
    puts("RM_ALLOC64_LEGACY_ROOT_FIXTURE PASS: class zero guest, class 0x41 native, real handle and free");
    mode=0;allocs=frees=closes=0;
    assert(!nvg_vfd_init_roots(&ops,NULL,NULL,physical_card,NULL,NULL,NULL,alloc,release));
    assert(!nvg_vfd_enable_root_discovery(discover));
    c=nvg_guest_open("/dev/nvidiactl",2,0);assert(c>=3);
    b.a=(struct nvg_rm_alloc64){.cls=NVG_ROOT_LEGACY};
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&b.a)&&!b.a.status);
    struct {uint64_t before;struct nvg_gpu_probed_ids ids;uint64_t after;} p={.before=123,.after=456};
    struct nvg_rm_control q={.client=b.a.object,.object=b.a.object,.cmd=NVG_GPU_PROBED_IDS,.params=(uintptr_t)&p.ids,.size=sizeof(p.ids)};
    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)==-1&&*e==22&&!discoveries);
    struct nvg_rm_card card={0};assert(!nvg_guest_card(c,&card,1));
    q.object++;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)==-1&&*e==22&&!discoveries);q.object--;
    q.size--;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)==-1&&*e==95&&!discoveries);q.size++;
    struct nvg_gpu_probed_ids prior=p.ids;
    mode=3;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)==-1&&*e==5&&!memcmp(&prior,&p.ids,sizeof(prior)));
    mode=2;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)==-1&&*e==5&&!memcmp(&prior,&p.ids,sizeof(prior)));
    mode=1;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&q.status==0x1f&&!memcmp(&prior,&p.ids,sizeof(prior)));
    mode=0;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status&&p.ids.ids[0]==0x100&&p.ids.ids[1]==UINT32_MAX&&p.ids.excluded[0]==UINT32_MAX);
    assert(p.before==123&&p.after==456);
    struct nvg_gpu_attached_ids ids={0};q.cmd=NVG_GPU_ATTACHED_IDS;q.params=(uintptr_t)&ids;q.size=sizeof(ids);
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&ids.ids[0]==0x100);
    struct nvg_gpu_pci_info pci={.gpu_id=0x100};q.cmd=NVG_GPU_PCI_INFO;q.params=(uintptr_t)&pci;q.size=sizeof(pci);
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&pci.bus==1);
    struct nvg_gpu_info info={.gpu_id=0x100};q.cmd=NVG_GPU_ID_INFO;q.params=(uintptr_t)&info;q.size=sizeof(info);
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&info.device==5&&discoveries==7);
    struct nvg_rm_alloc child={.root=b.a.object,.parent=b.a.object,.cls=NVG_RM_DEVICE};
    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC,&child)==-1&&*e==95&&allocs==1);
    assert(!nvg_guest_worker_close_rm()&&frees==1&&closes==1&&nvg_guest_empty()&&!nvg_vfd_shutdown());
    puts("RM_ROOT_DISCOVERY_FIXTURE PASS: four typed real-callback queries, bounds, ownership, child refusal and terminal root free");
    multi=1;mode=0;allocs=frees=closes=discoveries=0;
    assert(!nvg_vfd_init_roots(&ops,NULL,NULL,physical_card,NULL,NULL,NULL,alloc,release));
    assert(!nvg_vfd_enable_root_discovery(discover));
    c=nvg_guest_open("/dev/nvidiactl",2,0);assert(c>=3&&!nvg_guest_card(c,&card,1));
    b.a=(struct nvg_rm_alloc64){.cls=NVG_ROOT_LEGACY};
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&b.a)&&b.a.object==0x12345678);
    struct nvg_rm_alloc64 second={.cls=NVG_ROOT_LEGACY};
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&second)&&second.object==0x12345679);
    q=(struct nvg_rm_control){.client=b.a.object,.object=b.a.object,.cmd=NVG_GPU_PROBED_IDS,.params=(uintptr_t)&p.ids,.size=384};
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status);
    q.client=q.object=second.object;
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status);
    struct {uint64_t pre;struct nvg_gpu_active_ids data;uint32_t post;} active={.pre=123,.post=456};
    q.cmd=NVG_GPU_ACTIVE_IDS;q.params=(uintptr_t)&active.data;q.size=sizeof(active.data);
    mode=3;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)==-1&&*e==5&&!active.data.count);
    mode=0;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status&&active.data.count==1);
    assert(active.data.devices[0].gpu_id==0x100&&active.data.devices[0].gpu_instance==UINT32_MAX&&
        active.data.devices[0].compute_instance==UINT32_MAX&&!active.data.devices[255].gpu_id&&active.pre==123&&active.post==456);
    struct nvg_gpu_attach_ids at={0};at.ids[0]=NVG_GPU_ALL_IDS;at.ids[1]=NVG_GPU_INVALID_ID;
    q.cmd=NVG_GPU_ATTACH_IDS;q.params=(uintptr_t)&at;q.size=132;
    at.ids[1]=0x101;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)==-1&&*e==22);
    at.ids[1]=NVG_GPU_INVALID_ID;
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status&&at.ids[0]==NVG_GPU_ALL_IDS);
    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)==-1&&*e==16);
    q.cmd=NVG_GPU_DETACH_IDS;q.size=128;q.client=q.object=b.a.object;
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status);   /* no attach of its own: RM decides */
    q.client=q.object=second.object;
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status);
    f=(struct nvg_rm_free){.root=second.object,.object=b.a.object};
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_FREE,&f)&&f.status==0x57&&!frees);   /* another client's root, unknown here: RM's NV_ERR_OBJECT_NOT_FOUND */
    f.object=second.object;f.parent=second.object+1;
    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_FREE,&f)==-1&&*e==22&&!frees);
    f.parent=second.object;
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_FREE,&f)&&!f.status&&frees==1&&f.parent==second.object);
    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)==-1&&*e==22);
    assert(!nvg_guest_worker_close_rm()&&frees==2&&closes==1&&nvg_guest_empty()&&!nvg_vfd_shutdown());
    puts("RM_MULTI_ROOT_FIXTURE PASS: distinct clients, active device query, terminated GPU list, self-parent root free and cleanup");
    multi=0;mode=0;allocs=frees=closes=discoveries=0;
    assert(!nvg_vfd_init_roots(&ops,NULL,NULL,physical_card,NULL,NULL,NULL,alloc,release));
    assert(!nvg_vfd_enable_root_discovery(discover));
    c=nvg_guest_open("/dev/nvidiactl",2,0);assert(c>=3&&!nvg_guest_card(c,&card,1));
    b.a=(struct nvg_rm_alloc64){.cls=NVG_ROOT_LEGACY};
    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&b.a)&&!b.a.status);
    struct {uint64_t pre;struct nvg_gpu_info_legacy data;uint64_t post;} legacy={
        .pre=123,.data={.gpu_id=0x100,.name=1,.flags=0xdead},.post=456};
    struct nvg_gpu_info_legacy orig=legacy.data;
    q=(struct nvg_rm_control){.client=b.a.object,.object=b.a.object,.cmd=NVG_GPU_ID_INFO_LEGACY,
        .params=(uintptr_t)&legacy.data,.size=40,.status=0xbeef};
    q.size=39;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)==-1&&*e==95&&!discoveries);q.size=40;
    mode=2;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)==-1&&*e==5&&q.status==0xbeef&&!memcmp(&orig,&legacy.data,40));
    mode=3;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)==-1&&*e==5&&!memcmp(&orig,&legacy.data,40));
    mode=1;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&q.status==0x1f&&!memcmp(&orig,&legacy.data,40));
    mode=0;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status);
    assert(q.cmd==NVG_GPU_ID_INFO_LEGACY&&q.size==40&&q.params==(uintptr_t)&legacy.data);
    assert(legacy.data.gpu_id==0x100&&legacy.data.flags==0x10&&legacy.data.device==5&&legacy.data.subdevice==1&&
           legacy.data.name==1&&legacy.data.sli==2&&legacy.data.board==0x100&&legacy.data.instance==3&&legacy.data.numa==-1&&
           legacy.pre==123&&legacy.post==456);
    struct nvg_gpu_init_status init={.gpu_id=0x100};
    q.cmd=NVG_GPU_INIT_STATUS;q.params=(uintptr_t)&init;q.size=8;
    mode=3;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)==-1&&*e==5&&init.gpu_id==0x100&&!init.status);
    mode=0;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status&&init.status==0x123);
    struct nvg_gpu_device_ids mask={0};
    q.cmd=NVG_GPU_DEVICE_IDS;q.params=(uintptr_t)&mask;q.size=4;
    mode=3;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)==-1&&*e==5&&!mask.mask);
    mode=0;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status&&mask.mask==32);
    assert(!nvg_guest_worker_close_rm()&&frees==1&&closes==1&&nvg_guest_empty()&&!nvg_vfd_shutdown());
    puts("RM_LEGACY_ID_FIXTURE PASS: exact V2 translation, untouched nested name pointer, init status and device mask");
}
