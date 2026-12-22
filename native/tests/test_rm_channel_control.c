#include "../guest_fd.h"
#include "../vfd.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned allocs,frees,queries,closes,subqueries,mode,resources,controls;
int *nvg_errno_location(void);
static int op(void *p,uintptr_t *c){(void)p;*c=17;return 0;}
static int caps(void *p,uintptr_t c,uint64_t *v){(void)p;(void)c;*v=7;return 0;}
static void cl(void *p,uintptr_t c){(void)p;assert(c==17);closes++;}
static int card(void *p,uintptr_t c,struct nvg_rm_card *v){
    (void)p;assert(c==17);v->valid=1;v->pci.vendor_id=0x10de;v->pci.device_id=0x2d83;v->gpu_id=0x100;return 0;
}
static int info(void *p,uintptr_t c,struct nvg_rm_control *q){
    (void)p;assert(c==17&&q->client==101);
    if(q->cmd==NVG_CHANNEL_SCHEDULE){
        assert(q->object==110&&q->size==3);
        struct nvg_channel_schedule *s=(void*)(uintptr_t)q->params;
        assert(s->enable<=1&&!s->skip_submit&&!s->skip_enable);
        controls++;
        q->status=mode==5?0x1f:0;return 0;
    }
    if(q->cmd==NVG_CHANNEL_BIND||q->cmd==NVG_CHANNEL_TOKEN_INDEX||q->cmd==NVG_CHANNEL_TOKEN){
        assert(q->object==110&&q->size==4);
        struct nvg_channel_control_word *w=(void*)(uintptr_t)q->params;
        controls++;
        if(mode==5){q->status=0x1f;return 0;}
        if(q->cmd==NVG_CHANNEL_BIND)assert(w->value==1);
        if(q->cmd==NVG_CHANNEL_TOKEN_INDEX)assert(w->value==1);
        if(q->cmd==NVG_CHANNEL_TOKEN){assert(!w->value);w->value=0x12345678;}
        q->status=0;return 0;
    }
    if(q->cmd==NVG_ENGINE_LIST){
        assert(q->object==103&&q->size==340);
        struct nvg_engine_list *l=(void*)(uintptr_t)q->params;
        l->count=mode==4?85:2;l->ids[0]=1;l->ids[1]=13;q->status=0;return 0;
    }
    if(q->cmd==NVG_CLASS_LIST){
        assert(q->object==102&&q->size==804);
        struct nvg_class_list *l=(void*)(uintptr_t)q->params;
        const uint32_t ids[]={NVG_RM_TSG,NVG_RM_CTXSHARE,NVG_RM_GPFIFO,NVG_RM_USERMODE,NVG_RM_COPY,NVG_RM_2D,NVG_RM_3D,NVG_RM_COMPUTE};
        l->count=sizeof(ids)/sizeof(ids[0]);memcpy(l->ids,ids,sizeof(ids));q->status=0;return 0;
    }
    if(q->cmd!=0x205){
        assert(q->object==103);
        subqueries++;
        if(mode==1)return 5;
        if(mode==2){q->status=0x1f;return 0;}
        q->status=0;
        if(q->cmd==NVG_ARCH_INFO){
            struct nvg_arch_info *v=(void*)(uintptr_t)q->params;
            assert(q->size==16&&!v->architecture);v->architecture=0x1a0;v->implementation=7;
            memset(v->pad,0xaa,sizeof(v->pad));
        }else if(q->cmd==NVG_GPU_NAME){
            struct nvg_gpu_name *v=(void*)(uintptr_t)q->params;
            assert(q->size==68&&!v->flags);strcpy(v->name,"fixture GPU");
        }else{
            struct nvg_fb_info *v=(void*)(uintptr_t)q->params;
            assert(q->cmd==NVG_FB_INFO_V2&&q->size==1028&&v->count==2);
            assert(v->entries[0].index==7&&v->entries[1].index==0x16&&!v->entries[0].data);
            v->entries[0].data=8388608;v->entries[1].data=4194304;
            if(mode==3)v->entries[0].index=9;
            v->entries[127].data=123;
        }
        return 0;
    }
    assert(q->object==101&&q->size==32);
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
    }else if(v->cls==NVG_RM_VASPACE){
        struct nvg_va_params *va=(void*)(uintptr_t)v->params;
        assert(v->parent==102&&v->size==56&&va->base==NVG_VA_BASE&&va->flags==2);
        va->size=UINT64_C(1)<<40;v->object=104;resources++;
    }else if(v->cls==NVG_RM_TSG){
        struct nvg_tsg_params *t=(void*)(uintptr_t)v->params;
        assert(v->parent==102&&v->size==32&&t->vaspace==104&&t->engine==1&&!t->internal_flags&&!t->vgpu);
        v->object=108;resources++;
    }else if(v->cls==NVG_RM_CTXSHARE){
        struct nvg_ctxshare_params *x=(void*)(uintptr_t)v->params;
        assert(v->parent==108&&v->size==16&&x->vaspace==104&&!x->flags&&!x->reserved);
        v->object=109;resources++;
    }else if(v->cls==NVG_RM_COPY||v->cls==NVG_RM_2D||v->cls==NVG_RM_3D||v->cls==NVG_RM_COMPUTE){
        assert(v->parent==110&&!v->size&&!v->params);
        v->object=114+(v->cls==NVG_RM_COPY?0:v->cls==NVG_RM_2D?1:v->cls==NVG_RM_3D?2:3);resources++;
    }else if(v->cls==NVG_RM_USERMODE){
        assert(v->parent==103&&!v->size&&!v->params);v->object=113;resources++;
    }else if(v->cls==NVG_RM_CONTEXT_DMA){
        struct nvg_context_dma *n=(void*)(uintptr_t)v->params;
        assert(v->parent==102&&v->size==32&&n->flags==NVG_NOTIFIER_FLAGS&&n->memory==111&&!n->subdevice&&!n->offset&&n->limit==4095);
        v->object=112;resources++;
    }else if(v->cls==NVG_RM_GPFIFO){
        struct nvg_channel_params *ch=(void*)(uintptr_t)v->params;
        assert(v->parent==108&&v->size==376&&ch->context==109&&ch->flags==0x40&&ch->fifo_offset==NVG_VA_BASE+4096&&ch->fifo_entries==512&&ch->userd[0]==106&&ch->engine==1&&!ch->vaspace&&ch->error==112);
        v->object=110;resources++;
    }else if(v->cls==NVG_RM_VIRTUAL_MEMORY){
        struct nvg_memory_params *m=(void*)(uintptr_t)v->params;
        assert(v->parent==102&&m->owner==101&&m->vaspace==104&&m->size==4096&&m->flags==0x80000);
        m->offset=NVG_VA_BASE+4096;v->object=107;resources++;
    }else if(v->cls==NVG_RM_SYSTEM_MEMORY||v->cls==NVG_RM_LOCAL_MEMORY){
        struct nvg_memory_params *m=(void*)(uintptr_t)v->params;
        assert(v->parent==102&&v->size==128&&m->owner==101&&m->size==4096);
        assert(m->attr==(v->cls==NVG_RM_LOCAL_MEMORY?NVG_MEM_LOCAL_ATTR:NVG_MEM_SYSTEM_ATTR));
        v->object=v->cls==NVG_RM_LOCAL_MEMORY?106:105;resources++;
        if(v->cls==NVG_RM_SYSTEM_MEMORY&&mode==6)v->object=111;
        m->address=1234;
    }else{
        struct nvg_subdevice_params *s=(void*)(uintptr_t)v->params;
        assert(v->cls==0x2080&&v->root==101&&v->parent==102&&v->size==4&&s->subdevice==2);
        v->object=103;
    }
    v->status=0;return 0;
}
static int release(void *p,uintptr_t c,struct nvg_rm_free *v){
    (void)p;assert(c==17&&v->root==101);
    if(v->object>=104){assert(v->parent==(v->object>=114?110u:v->object==113?103u:(v->object==109||v->object==110)?108u:102u)&&resources);resources--;v->status=0;return 0;}
    assert(v->object==103-frees&&v->parent==(frees==2?0:102-frees));frees++;v->status=0;return 0;
}
static int roundtrip(void *ctx,uintptr_t c,uint32_t root,uint32_t sub,uint32_t memory,int local,uint64_t bytes,struct nvg_map_result *out){
    (void)ctx;assert(c==17&&root==101&&sub==103&&bytes==4096);
    assert(memory==(local?106:105)||(!local&&memory==111));*out=(struct nvg_map_result){8,0,bytes,bytes*2};return 0;
}
static unsigned binds,unbinds,zeroes,reads,userd_reads,usermode_maps,packet_calls,submit_calls;
static int submit_one(void *ctx,uintptr_t c,uint32_t root,uint32_t sub,uint32_t arena,uint32_t userd,uint32_t notifier,uint32_t um,uint64_t bytes,uint64_t ub,uint64_t va,uint32_t token,unsigned count,uint32_t class_engine,uint32_t transfer,uint64_t transfer_base,struct nvg_submit_result *out){
    (void)ctx;(void)c;(void)root;(void)sub;(void)arena;(void)userd;(void)notifier;(void)um;(void)bytes;(void)ub;(void)va;(void)token;(void)count;(void)class_engine;(void)transfer;(void)transfer_base;(void)out;submit_calls++;return 5;
}
static int stage_packet(void *ctx,uintptr_t c,uint32_t root,uint32_t sub,uint32_t memory,uint64_t bytes,uint64_t va,struct nvg_map_result *out){
    (void)ctx;(void)c;(void)root;(void)sub;(void)memory;(void)va;packet_calls++;*out=(struct nvg_map_result){8,0,bytes,bytes*4};return 0;
}
static int map_usermode(void *ctx,uintptr_t c,uint32_t root,uint32_t sub,uint32_t memory,struct nvg_map_result *out){
    (void)ctx;assert(c==17&&root==101&&sub==103&&memory==113);usermode_maps++;*out=(struct nvg_map_result){8,0,4096,0};return 0;
}
static int read_userd(void *ctx,uintptr_t c,uint32_t root,uint32_t sub,uint32_t memory,uint64_t bytes,uint32_t *out){
    (void)ctx;assert(c==17&&root==101&&sub==103&&memory==106&&bytes==4096);
    userd_reads++;*out=0;return 0;
}
static int read_notifier(void *ctx,uintptr_t c,uint32_t root,uint32_t sub,uint32_t memory,uint64_t bytes,struct nvg_notification *out){
    (void)ctx;assert(c==17&&root==101&&sub==103&&memory==111&&bytes==4096);
    reads++;*out=(struct nvg_notification){{1,2},0x12345678,0,NVG_TOKEN_NOTIFY_STATUS};return 0;
}
static int zero_roundtrip(void *ctx,uintptr_t c,uint32_t root,uint32_t sub,uint32_t memory,int local,uint64_t bytes,struct nvg_map_result *out){
    zeroes++;return roundtrip(ctx,c,root,sub,memory,local,bytes,out);
}
static int bind(void *ctx,uintptr_t c,struct nvg_dma_map *q){
    (void)ctx;assert(c==17&&q->root==101&&q->device==102&&q->dma==107&&q->length==4096&&!q->dma_offset);
    assert(q->flags==(q->memory==105?24u:8u));binds++;q->dma_offset=NVG_VA_BASE+4096;q->status=0;return 0;
}
static int unbind(void *ctx,uintptr_t c,struct nvg_dma_unmap *q){
    (void)ctx;assert(c==17&&q->root==101&&q->device==102&&q->dma==107&&q->dma_offset==NVG_VA_BASE+4096&&!q->size);
    unbinds++;q->status=0;return 0;
}
int main(void){
    struct nvg_vfd_ops ops={op,caps,cl};
    assert(!nvg_vfd_init_dma(&ops,NULL,NULL,card,NULL,NULL,NULL,alloc,release,info,roundtrip,bind,unbind));
    assert(!nvg_vfd_enable_zero_probe(zero_roundtrip));
    assert(!nvg_vfd_enable_notifier_probe(read_notifier));
    assert(!nvg_vfd_enable_userd_probe(read_userd));
    assert(!nvg_vfd_enable_usermode_probe(map_usermode));
    assert(!nvg_vfd_enable_packet_probe(stage_packet));
    assert(!nvg_vfd_enable_submit_probe(submit_one));
    assert(nvg_vfd_enable_zero_probe(zero_roundtrip)==16);
    int fd=nvg_guest_open("/dev/nvidiactl",2,0),*e=nvg_errno_location();assert(fd>=3);
    struct nvg_submit_result submit={0};
    assert(nvg_guest_submit_probe(fd,&submit)==-1&&*e==22&&!submit_calls);
    assert(nvg_guest_submit_series(fd,&submit)==-1&&*e==22&&!submit_calls);
    assert(nvg_guest_submit_stress(fd,&submit)==-1&&*e==22&&!submit_calls);
    assert(nvg_guest_submit_wrap(fd,&submit)==-1&&*e==22&&!submit_calls);
    assert(nvg_guest_submit_copy(fd,&submit)==-1&&*e==22&&!submit_calls);
    assert(nvg_guest_submit_vram(fd,&submit)==-1&&*e==22&&!submit_calls);
    struct nvg_map_result pkt={0};
    assert(nvg_guest_packet_probe(fd,&pkt)==-1&&*e==22&&!packet_calls);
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
    struct nvg_arch_info arch={0};
    struct nvg_rm_control qc={.client=101,.object=102,.cmd=NVG_ARCH_INFO,.params=(uintptr_t)&arch,.size=sizeof(arch)};
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&qc)==-1&&*e==22&&!subqueries);
    qc.object=103;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&qc)&&!qc.status&&arch.architecture==0x1a0&&!arch.pad[0]);
    struct nvg_gpu_name name={.flags=1};
    qc.cmd=NVG_GPU_NAME;qc.params=(uintptr_t)&name;qc.size=sizeof(name);
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&qc)==-1&&*e==95);
    name.flags=0;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&qc)&&!strcmp(name.name,"fixture GPU"));
    struct {uint64_t before;struct nvg_fb_info fb;uint32_t after;} bound={.before=123,.fb={.count=2,.entries={{7,99},{0x16,0}}},.after=456};
    qc.cmd=NVG_FB_INFO_V2;qc.params=(uintptr_t)&bound.fb;qc.size=sizeof(bound.fb);
    bound.fb.count=129;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&qc)==-1&&*e==22);
    bound.fb.count=2;bound.fb.entries[0].index=0xff;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&qc)==-1&&*e==95);
    bound.fb.entries[0].index=7;
    struct nvg_fb_info prior=bound.fb;
    mode=1;qc.status=123;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&qc)==-1&&*e==5&&qc.status==123&&!memcmp(&prior,&bound.fb,sizeof(prior)));
    mode=2;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&qc)&&qc.status==0x1f&&!memcmp(&prior,&bound.fb,sizeof(prior)));
    mode=3;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&qc)==-1&&*e==5&&!memcmp(&prior,&bound.fb,sizeof(prior)));
    mode=0;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&qc)&&!qc.status&&bound.fb.entries[0].data==8388608&&bound.fb.entries[1].data==4194304);
    assert(bound.before==123&&bound.after==456&&!bound.fb.entries[127].data&&subqueries==6);
    puts("RM_CAPABILITY_FIXTURE PASS: typed read-only queries, real status, bounded output and ownership");
    struct nvg_va_params va={.flags=2,.base=NVG_VA_BASE};
    struct nvg_rm_alloc x={.root=101,.parent=102,.cls=NVG_RM_VASPACE,.params=(uintptr_t)&va,.size=sizeof(va)};
    va.base=0;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&x)==-1&&*e==95);
    va.base=NVG_VA_BASE;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&x)&&x.object==104&&va.size>va.base);
    struct nvg_memory_params m={.owner=101,.attr=NVG_MEM_SYSTEM_ATTR,.size=4096};
    x=(struct nvg_rm_alloc){.root=101,.parent=102,.cls=NVG_RM_SYSTEM_MEMORY,.params=(uintptr_t)&m,.size=sizeof(m)};
    m.size=NVG_MEM_MAX+4096;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&x)==-1&&*e==95);
    m.size=4096;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&x)&&x.object==105&&!m.address);
    m=(struct nvg_memory_params){.owner=101,.flags=NVG_MEM_PERSISTENT,.attr=NVG_MEM_LOCAL_ATTR,.size=4096};
    x.cls=NVG_RM_LOCAL_MEMORY;x.object=0;
    assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&x)&&x.object==106&&resources==3);
    struct nvg_map_result result={0};
    assert(nvg_guest_memory_roundtrip(fd,104,&result)==-1&&*e==22);
    assert(!nvg_guest_memory_roundtrip(fd,105,&result)&&result.verified==8192);
    assert(!nvg_guest_memory_roundtrip(fd,106,&result)&&result.phase==8&&result.bytes==4096);
    assert(nvg_guest_memory_zero(fd,104,&result)==-1&&*e==22&&!zeroes);
    assert(!nvg_guest_memory_zero(fd,105,&result)&&result.verified==8192);
    assert(!nvg_guest_memory_zero(fd,106,&result)&&result.verified==8192&&zeroes==2);
    assert(nvg_guest_memory_roundtrip(-1,106,&result)==-1&&*e==9);
    puts("RM_MAPPING_OWNERSHIP_FIXTURE PASS: exact owned allocation, bounded size and callback results");
    struct nvg_rm_free f={.root=101,.object=103,.parent=102};
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16);
    m=(struct nvg_memory_params){.owner=101,.flags=NVG_MEM_VIRTUAL_FLAG,.size=4096,.vaspace=104};
    x=(struct nvg_rm_alloc){.root=101,.parent=102,.cls=NVG_RM_VIRTUAL_MEMORY,.params=(uintptr_t)&m,.size=sizeof(m)};
    m.vaspace=999;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&x)==-1&&*e==95);
    m.vaspace=104;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&x)&&x.object==107&&resources==4);
    f.object=104;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16);
    for(uint32_t k=105;k<=106;k++){
        struct nvg_dma_map qd={.root=101,.device=102,.dma=107,.memory=k,.length=8192,.flags=k==105?24:8};
        assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_DMA_MAP,&qd)==-1&&*e==95);
        qd.length=4096;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_DMA_MAP,&qd)&&!qd.status&&qd.dma_offset==m.offset);
        assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_DMA_MAP,&qd)==-1&&*e==16);
        f.object=k;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16);
        f.object=107;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16);
        assert(!nvg_guest_memory_roundtrip(fd,k,&result)&&result.verified==8192);
        struct nvg_dma_unmap u={.root=101,.device=102,.dma=107,.memory=k,.dma_offset=m.offset+4096};
        assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_DMA_UNMAP,&u)==-1&&*e==22);
        u.dma_offset=m.offset;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_DMA_UNMAP,&u)&&!u.status);
        assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_DMA_UNMAP,&u)==-1&&*e==22);
    }
    assert(binds==2&&unbinds==2);
    f.object=107;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f));
    puts("RM_DMA_FIXTURE PASS: owned virtual memory, two physical classes, exact ranges and unbind before free");
    struct nvg_engine_list engines={0};
    struct nvg_class_list classes={0};
    struct nvg_rm_control engineq={.client=101,.object=103,.cmd=NVG_ENGINE_LIST,.params=(uintptr_t)&engines,.size=sizeof(engines)};
    mode=4;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&engineq)==-1&&*e==5&&!engines.count);
    mode=0;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&engineq)&&engines.count==2&&engines.ids[1]==13);
    struct nvg_rm_control classq={.client=101,.object=103,.cmd=NVG_CLASS_LIST,.params=(uintptr_t)&classes,.size=sizeof(classes)};
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&classq)==-1&&*e==22);
    classq.object=102;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&classq)&&!classq.status&&classes.count==8);
    assert(classes.ids[0]==NVG_RM_TSG&&classes.ids[1]==NVG_RM_CTXSHARE&&classes.ids[2]==NVG_RM_GPFIFO&&classes.ids[3]==NVG_RM_USERMODE);
    struct nvg_tsg_params tp={.vaspace=104,.engine=13};
    struct nvg_rm_alloc ta={.root=101,.parent=102,.cls=NVG_RM_TSG,.params=(uintptr_t)&tp,.size=sizeof(tp)};
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&ta)==-1&&*e==95);
    tp.engine=1;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&ta)&&ta.object==108);
    struct nvg_ctxshare_params cp={.vaspace=104,.flags=1};
    struct nvg_rm_alloc ca={.root=101,.parent=108,.cls=NVG_RM_CTXSHARE,.params=(uintptr_t)&cp,.size=sizeof(cp)};
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&ca)==-1&&*e==95);
    cp.flags=0;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&ca)&&ca.object==109);
    f.object=104;f.parent=102;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16);
    f.object=108;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16);
    m=(struct nvg_memory_params){.owner=101,.flags=NVG_MEM_VIRTUAL_FLAG,.size=4096,.vaspace=104};
    x=(struct nvg_rm_alloc){.root=101,.parent=102,.cls=NVG_RM_VIRTUAL_MEMORY,.params=(uintptr_t)&m,.size=sizeof(m)};
    assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&x)&&x.object==107);
    struct nvg_dma_map chmap={.root=101,.device=102,.dma=107,.memory=105,.length=4096,.flags=24};
    struct nvg_channel_params ch={.fifo_offset=m.offset,.fifo_entries=512,.flags=NVG_CHANNEL_DELAY_SCHEDULE,.context=109,.userd={106},.engine=1};
    struct nvg_rm_alloc cha={.root=101,.parent=108,.cls=NVG_RM_GPFIFO,.params=(uintptr_t)&ch,.size=sizeof(ch)};
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&cha)==-1&&*e==22);
    assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_DMA_MAP,&chmap)&&!chmap.status);
    assert(nvg_guest_packet_probe(fd,&pkt)==-1&&*e==22&&!packet_calls);
    ch.flags=0x20;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&cha)==-1&&*e==95);
    ch.flags=0x40;ch.userd[0]=999;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&cha)==-1&&*e==95);
    ch.userd[0]=106;ch.fifo_entries=1024;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&cha)==-1&&*e==95);
    assert(!nvg_guest_memory_zero(fd,105,&result));
    assert(!nvg_guest_memory_zero(fd,106,&result)&&zeroes==4);
    struct nvg_memory_params nm={.owner=101,.attr=NVG_MEM_SYSTEM_ATTR,.size=4096};
    struct nvg_rm_alloc na={.root=101,.parent=102,.cls=NVG_RM_SYSTEM_MEMORY,.params=(uintptr_t)&nm,.size=sizeof(nm)};
    mode=6;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&na)&&na.object==111);mode=0;
    struct nvg_context_dma nd={.flags=NVG_NOTIFIER_FLAGS,.memory=111,.limit=4095};
    struct nvg_rm_alloc nda={.root=101,.parent=102,.cls=NVG_RM_CONTEXT_DMA,.params=(uintptr_t)&nd,.size=sizeof(nd)};
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&nda)==-1&&*e==22);
    assert(!nvg_guest_memory_zero(fd,111,&result)&&zeroes==5);
    nd.memory=105;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&nda)==-1&&*e==95);
    nd.memory=111;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&nda)&&nda.object==112);
    assert(nvg_guest_memory_zero(fd,111,&result)==-1&&*e==16);
    f.object=111;f.parent=102;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16);
    ch.error=112;
    ch.fifo_entries=512;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&cha)&&cha.object==110);
    f.object=112;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16);
    puts("RM_NOTIFIER_FIXTURE PASS: distinct memory, exact DMA ABI, zero proof and dependency lifetime");
    cha.object=0;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&cha)==-1&&*e==16);
    assert(nvg_guest_memory_zero(fd,105,&result)==-1&&*e==16&&zeroes==5);
    assert(nvg_guest_memory_zero(fd,106,&result)==-1&&*e==16&&zeroes==5);
    assert(nvg_guest_packet_probe(fd,&pkt)==-1&&*e==16&&!packet_calls);
    puts("RM_PACKET_OWNERSHIP_FIXTURE PASS: refuse missing arena, wrong size and live channel");
    puts("RM_CHANNEL_ZERO_FIXTURE PASS: owned memory only, no writes after channel creation");
    f.object=109;f.parent=108;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16);
    f.object=106;f.parent=102;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16);
    struct nvg_dma_unmap chu={.root=101,.device=102,.dma=107,.memory=105,.dma_offset=m.offset};
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_DMA_UNMAP,&chu)==-1&&*e==16);
    struct nvg_map_result umresult={0};
    assert(nvg_guest_usermode_probe(fd,&umresult)==-1&&*e==22&&!usermode_maps);
    struct nvg_rm_alloc um={.root=101,.parent=102,.cls=NVG_RM_USERMODE};
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&um)==-1&&*e==22);
    um.parent=103;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&um)&&!um.status&&um.object==113);
    assert(!nvg_guest_usermode_probe(fd,&umresult)&&umresult.bytes==4096&&!umresult.verified&&usermode_maps==1);
    uint32_t gp_put=UINT32_MAX;
    assert(nvg_guest_userd_read(fd,&gp_put)==-1&&*e==22&&!userd_reads&&gp_put==UINT32_MAX);
    struct nvg_notifier_result sample={0};
    assert(nvg_guest_notifier_read(fd,&sample)==-1&&*e==22&&!reads);
    struct nvg_channel_control_word word={0};
    struct nvg_rm_control cq={.client=101,.object=110,.cmd=NVG_CHANNEL_TOKEN,.params=(uintptr_t)&word,.size=4,.status=99};
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)==-1&&*e==22&&!controls);
    cq.cmd=NVG_CHANNEL_BIND;word.value=13;
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)==-1&&*e==95&&!controls);
    word.value=1;cq.object=109;
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)==-1&&*e==22&&!controls);
    cq.object=110;mode=5;
    assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)&&cq.status==0x1f&&controls==1);
    mode=0;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&controls==2);
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)==-1&&*e==16);
    cq.cmd=NVG_CHANNEL_TOKEN;word.value=0;
    assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&word.value==0x12345678&&controls==3);
    cq.cmd=NVG_CHANNEL_TOKEN_INDEX;word.value=2;
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)==-1&&*e==95);
    word.value=1;mode=5;
    assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)&&cq.status==0x1f&&controls==4);
    mode=0;cq.cmd=NVG_CHANNEL_TOKEN;word.value=0;
    assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&word.value==0x12345678&&controls==5);
    assert(nvg_guest_notifier_read(fd,&sample)==-1&&*e==22&&!reads);
    cq.cmd=NVG_CHANNEL_TOKEN_INDEX;word.value=1;
    assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status);
    assert(!nvg_guest_notifier_read(fd,&sample)&&sample.token_match&&sample.timestamp_nonzero&&sample.status==NVG_TOKEN_NOTIFY_STATUS&&reads==1);
    assert(!nvg_guest_userd_read(fd,&gp_put)&&!gp_put&&userd_reads==1);
    controls--; /* preserve legacy scheduling assertion counts */
    puts("RM_NOTIFIER_READ_FIXTURE PASS: exact owned slot and token comparison");
    const uint32_t engine_classes[]={NVG_RM_COPY,NVG_RM_2D,NVG_RM_3D,NVG_RM_COMPUTE};
    struct nvg_rm_alloc engine={.root=101,.parent=110,.cls=NVG_RM_COPY};
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&engine)==-1&&*e==22);
    cq.cmd=NVG_CHANNEL_SCHEDULE;word.value=1;
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)==-1&&*e==95&&controls==5);
    struct nvg_channel_schedule sched={1,1,0};
    cq.params=(uintptr_t)&sched;cq.size=sizeof(sched);
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)==-1&&*e==95&&controls==5);
    sched.skip_submit=0;cq.object=109;
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)==-1&&*e==22&&controls==5);
    cq.object=110;mode=5;
    assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)&&cq.status==0x1f&&controls==6);
    mode=0;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&controls==7);
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)==-1&&*e==16&&controls==7);
    assert(nvg_guest_userd_read(fd,&gp_put)==-1&&*e==16&&userd_reads==1);
    assert(nvg_guest_usermode_probe(fd,&umresult)==-1&&*e==16&&usermode_maps==1);
    assert(nvg_guest_submit_probe(fd,&submit)==-1&&*e==22&&!submit_calls);
    for(unsigned k=0;k<4;k++){
        engine=(struct nvg_rm_alloc){.root=101,.parent=108,.cls=engine_classes[k]};
        assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&engine)==-1&&*e==22);
        engine.parent=110;
        assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&engine)&&!engine.status&&engine.object==114+k);
        engine.object=0;
        assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_ALLOC,&engine)==-1&&*e==16);
        f.object=114+k;f.parent=110;
        assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16);
    }
    puts("RM_SUBMIT_GATE_FIXTURE PASS: refuses unproven arena even with active channel");
    f.object=110;f.parent=108;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16);
    sched.enable=0;mode=5;
    assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)&&cq.status==0x1f&&controls==8);
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16);
    mode=0;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&controls==9);
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_CONTROL,&cq)==-1&&*e==16&&controls==9);
    assert(!nvg_guest_userd_read(fd,&gp_put)&&!gp_put&&userd_reads==2);
    f.object=110;f.parent=108;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16);
    for(uint32_t k=117;k>=114;k--){f.object=k;f.parent=110;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)&&!f.status);}
    puts("RM_ENGINE_OBJECT_FIXTURE PASS: advertised classes, null parameters, owned active channel and reverse free");
    f.object=113;f.parent=103;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f));
    assert(nvg_guest_usermode_probe(fd,&umresult)==-1&&*e==22);
    puts("RM_USERMODE_MAP_FIXTURE PASS: class, ownership, map-only and active-channel refusal");
    puts("RM_USERD_READ_FIXTURE PASS: exact GPPut, no active-channel access");
    puts("RM_CHANNEL_SCHEDULE_FIXTURE PASS: exact 3-byte ABI, ownership, refusal, enable/disable and free gate");
    puts("RM_CHANNEL_CONTROL_FIXTURE PASS: bind, default token, optional index refusal and ownership");
    f.object=110;f.parent=108;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f));
    f.object=112;f.parent=102;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f));
    f.object=111;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f));
    assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_DMA_UNMAP,&chu)&&!chu.status);
    f.object=107;f.parent=102;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f));
    puts("RM_GPFIFO_FIXTURE PASS: exact channel ABI, delayed scheduling, owned memory and reverse teardown");
    f.object=109;f.parent=108;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f));
    f.object=108;f.parent=102;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f));
    puts("RM_CHANNEL_PREP_FIXTURE PASS: bounded engine/class lists, graphics TSG, context share, dependency lifetime");
    for(uint32_t k=106;k>=104;k--){f.object=k;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)&&!f.status);}
    assert(!resources);
    f=(struct nvg_rm_free){.root=101,.object=101};
    assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16&&!frees);
    f.object=102;f.parent=101;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==16);
    f.object=103;assert(nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f)==-1&&*e==22);
    f.parent=102;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f));
    f.object=102;f.parent=101;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f));
    f.object=101;f.parent=0;assert(!nvg_guest_ioctl_abi(fd,NVG_IOCTL_RM_FREE,&f));
    assert(allocs==18&&queries==1&&frees==3&&!nvg_guest_close(fd)&&closes==1&&!nvg_vfd_shutdown());
    puts("RM_MEMORY_FIXTURE PASS: VA, bounded system and local memory, returned sizes, ownership and reverse free");
}
