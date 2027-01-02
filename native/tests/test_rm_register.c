#ifndef _GNU_SOURCE
#define _GNU_SOURCE   /* glibc: setenv */
#endif
#include "../guest_events.h"
#include "../guest_fd.h"
#include "../vfd.h"
#include "../uvm_fd.h"
#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <sys/mman.h>
#ifdef __APPLE__
#include <mach/mach.h>
#include <mach/mach_vm.h>
#endif
static uint32_t bar_info_bars=2;
static int reservation_held;
static uint8_t sm_rate_value=3;
static int gsp_unterminated;
static int boost_foreign;
static unsigned calls,closes,mode;
static uintptr_t order[32];
int *nvg_errno_location(void);
static int ctl(void *p,uintptr_t *c){(void)p;*c=17;return 0;}
static int dev(void *p,uintptr_t *c){(void)p;*c=23;return 0;}
static int caps(void *p,uintptr_t c,uint64_t *o){(void)p;assert(c==17);*o=7;return 0;}
static void cl(void *p,uintptr_t c){(void)p;order[closes++]=c;}
static int idx(void *p,uintptr_t c,uint32_t *o){(void)p;*o=(uint32_t)c+100;return 0;}
static int reg(void *p,uintptr_t c,uint32_t i){(void)p;assert(c==23&&i==117);calls++;return mode?5:0;}
static unsigned memlocal_allocs,memlocal_frees,cuda_boosts,boost_clears,roots,freed,devices,devices_freed,subs,subs_freed,vas,vas_freed,queries,heap_allocs,heap_frees,xvas,xvas_freed,reserves,reserves_freed,reserve_bad;
/* /dev/nvidia-uvm stand-in: UVM_INITIALIZE answers NV_OK; the translated RM handles nvidia-uvm would receive are kept */
static unsigned uvm_calls;static uint32_t uvm_seen_client,uvm_seen_object,uvm_seen_cmd;
static int uvm_open_fake(void *c,uintptr_t *k){(void)c;*k=1;return 0;}
static int uvm_bind_fake(void *c,uintptr_t k,int fd){(void)c;(void)k;(void)fd;return 0;}
static int uvm_call_fake(void *c,uintptr_t k,uint32_t cmd,uint64_t arg,long *ret){
    (void)c;(void)k;unsigned char *p=(unsigned char*)(uintptr_t)arg;uvm_calls++;uvm_seen_cmd=cmd;*ret=0;
    if(cmd==NVG_UVM_INITIALIZE)memset(p+8,0,4);
    if(cmd==NVG_UVM_REGISTER_GPU_VASPACE){memcpy(&uvm_seen_client,p+20,4);memcpy(&uvm_seen_object,p+24,4);memset(p+28,0,4);}
    if(cmd==NVG_UVM_REGISTER_GPU){memcpy(&uvm_seen_client,p+28,4);memset(p+36,0,4);}
    return 0;
}
static void uvm_close_fake(void *c,uintptr_t k){(void)c;(void)k;}
static const struct nvg_uvm_ops uvm_fake={uvm_open_fake,uvm_bind_fake,uvm_call_fake,uvm_close_fake,NULL,NULL,NULL};
static unsigned surf_grants,surf_dirties,surf_dups,dup_calls,dup_freed,extra_freed,extra_device_freed,export_calls,legacy_allocs,legacy_frees,display_allocs,display_frees,extra_sub_freed,info_v2_calls;
static unsigned subres_allocs,subres_frees,regmem_allocs,regmem_frees,fb_allocs,fb_frees,fb_refuse;
static unsigned map_starts,map_updates,map_cpu_ends,map_rm_ends,map_fail_clean,tsg_allocs,tsg_frees;
static unsigned tsg_schedules,channel_allocs,channel_frees,engine_allocs,engine_frees,channel_schedules,sem_binds,sem_unbinds,sem_frees,notifier_allocs,notifier_frees,ctxprop_calls,zcull_binds,lg_promotions,preempt_modes,ctxbuf_sizes;
static _Alignas(4096) unsigned char heap_map_fixture[524288];
static _Alignas(4096) unsigned char cuda_vid_fixture[0x200000];
static _Alignas(4096) unsigned char cuda_sys_fixture[0x2900000];   /* and of its 41 MiB WC sysmem */
static _Alignas(4096) unsigned char cuda_notifier_fixture[4096];   /* and of its notifier page */   /* the host BAR1 view of libcuda's 2 MiB VIDMEM */
static _Alignas(4096) unsigned char map_fixture[65536],map_fixture2[65536],map_rusd[4096];
static int32_t numa_node=-1;
static int attached_present=1;
static int card(void *p,uintptr_t c,struct nvg_rm_card *out){
    (void)p;assert(c==17);out->valid=1;out->pci.vendor_id=0x10de;
    out->pci.device_id=0x2d83;out->gpu_id=0x100;return 0;
}
static unsigned set_notifications,mapper_allocs,mapper_frees;
/* NV00FE_CTRL_SUBMIT_OPERATIONS fixture (ctrl00fe.h): 56-byte operations at offset 8, processed count at 229384. */
static unsigned mapper_submits;static uint32_t mapper_status;static unsigned char mapper_buf[229392];
static void mop_clear(void){memset(mapper_buf,0,sizeof(mapper_buf));}
static unsigned char *mop(unsigned k){return mapper_buf+8+56u*k;}
static void mop_count(uint32_t n){memcpy(mapper_buf,&n,4);}
static uint32_t mop_processed(void){uint32_t v;memcpy(&v,mapper_buf+229384,4);return v;}
static void mop_put(unsigned k,uint32_t type,uint32_t h,uint64_t voff,uint32_t ph,uint64_t poff,uint64_t size,uint32_t flags,uint32_t kind){
    unsigned char *o=mop(k);memset(o,0xa5,56);   /* union padding the ICD may leave uninitialised */
    memcpy(o,&type,4);
    if(type==1){memcpy(o+8,&h,4);memcpy(o+16,&voff,8);memcpy(o+24,&ph,4);memcpy(o+32,&poff,8);memcpy(o+40,&size,8);memcpy(o+48,&flags,4);memcpy(o+52,&kind,4);}
    else if(type==2){memcpy(o+8,&h,4);memcpy(o+16,&voff,8);memcpy(o+24,&size,8);memcpy(o+32,&flags,4);}
    else{memcpy(o+8,&h,4);memcpy(o+16,&voff,8);}
}static uint32_t last_event_identity,event_other_parent;static unsigned rm_event_allocs,rm_event_frees,vblank_frees_before,vblank_closes_before;
static unsigned generic_allocs,generic_frees,generic_controls,debugger_allocs,memacct_controls;
static int alloc(void *p,uintptr_t c,struct nvg_rm_alloc *a){
    (void)p;assert(c==17);
    if(a->cls==0x4u){   /* R3: NV01_TIMER, no adapter: RM gets RM's parent name and the 8 bytes as asked */
        assert(a->root==0x1234&&a->parent==0x789a&&a->size==8&&((const uint32_t*)(uintptr_t)a->params)[0]==0x11);
        ((uint32_t*)(uintptr_t)a->params)[1]=0x22;generic_allocs++;a->object=0xbee0a004u;a->status=0;return 0;
    }
    if(a->cls==0x83deu){   /* GT200_DEBUGGER: the debuggee by RM's names, 12 bytes even when the guest gave no size */
        const uint32_t *w=(const uint32_t*)(uintptr_t)a->params;
        assert(a->root==0x1234&&a->parent==0x789a&&a->size==12&&w[0]==0&&w[1]==0x1234&&w[2]==0xbee0a004u);
        debugger_allocs++;a->object=0xbee083deu;a->status=0;return 0;
    }
    if(a->cls==NVG_RM_OS_EVENT||a->cls==NVG_RM_EVENT){
        const struct nvg_rm_event_params *e=(const void*)(uintptr_t)a->params;
        assert(a->root==0x1234&&a->size==24);
        if(a->parent!=0x789a&&a->parent!=0xbee19072u){   /* another object of the root, by RM's name: RM's own answer */
            assert(a->parent&&(a->parent>>16)!=0xfade&&e->client==0x1234&&!e->resource);event_other_parent=a->parent;a->status=0x57;return 0;
        }
        if(a->parent==0xbee19072u)assert(!e->resource&&e->index==9);
        else assert((e->resource==0x789a||!e->resource)&&(e->index==0x10000005u||e->index==0x3800000cu));
        assert(e->client==0x1234&&e->cls==0x79&&e->data==last_event_identity);
        a->object=0xbee08000u+rm_event_allocs++;a->status=0;return 0;
    }
    if(a->cls==NVG_RM_CONTEXT_DMA){
        const struct nvg_context_dma *p=(void*)(uintptr_t)a->params;
        assert(a->root==0x1234&&a->parent==0x6789&&a->size==sizeof(*p));
        assert(p->flags==NVG_NOTIFIER_FLAGS&&p->memory==1&&p->limit==4095&&!p->offset&&!p->subdevice);
        a->object=0xbee07000u;a->status=0;notifier_allocs++;return 0;
    }
    if(a->cls==NVG_RM_GPFIFO&&a->parent==0xbee03010u){   /* libcuda's bare channel in its copy TSG (cuc6): no subcontext, TSG's engine */
        struct nvg_channel_params *p=(void*)(uintptr_t)a->params;
        assert(a->root==0x1234&&a->size==376&&p->flags==0x100&&!p->context&&!p->engine&&p->fifo_entries==512&&p->fifo_offset==0x8000000&&p->handle_vaspace==0x89ab);
        a->object=0xbee04010u;p->cid=9;p->subdevice_id=1;a->status=0;return 0;
    }
    if(a->cls==NVG_RM_GPFIFO){
        struct nvg_channel_params *p=(void*)(uintptr_t)a->params;
        assert(a->root==0x1234&&a->size==376);
        assert(a->parent==(p->context?0xbee03000u:0x6789u)&&(!p->context||p->context==0xbee03001u));
        assert(p->engine==1&&p->flags==(p->context?0:NVG_CHANNEL_DELAY_SCHEDULE)&&p->fifo_entries==512&&p->fifo_offset==0x8000000&&p->handle_vaspace==0x89ab&&p->userd[0]==1&&p->error==(p->context?1u:0xbee07000u));   /* the TSG channel's error is memory, libcuda's form */
        a->object=0xbee04000u+channel_allocs++;p->cid=7;p->subdevice_id=1;a->status=0;return 0;
    }
    if(a->cls==NVG_RM_COPY&&a->params&&((uint32_t *)(uintptr_t)a->params)[1]==9){a->status=0x22;return 0;}   /* an instance RM has not: its answer */
    if(a->cls==NVG_RM_COPY&&a->parent==0xbee04010u){   /* libcuda's copy object in its COPY4 channel, {0, 4} unchanged */
        const uint32_t *p=(void*)(uintptr_t)a->params;assert(a->root==0x1234&&a->size==8&&!p[0]&&p[1]==4);
        a->object=0xbee20000u;a->status=0;return 0;
    }
    if(a->cls==NVG_RM_COPY||a->cls==NVG_RM_2D||a->cls==NVG_RM_3D||a->cls==NVG_RM_COMPUTE||a->cls==0x9072u||a->cls==0xcd40u||NVG_RM_VIDEO_CLASS(a->cls)){
        assert(a->root==0x1234&&a->parent==0xbee04000u);
        if(a->cls==NVG_RM_3D){uint32_t *p=(void*)(uintptr_t)a->params;assert(a->size==16&&p[0]==2&&!p[1]&&p[2]==16&&!p[3]);p[3]=0x12;}
        else if(a->cls==NVG_RM_COMPUTE&&a->params){const uint32_t *p=(void*)(uintptr_t)a->params;assert(a->size==16&&p[0]<=1&&(!p[1]||p[1]==4)&&p[2]==0xbd932a20u&&p[3]==0x7ff7);}   /* libcuda's, unchanged */
        else if(a->cls==0x9072u){const uint32_t *p=(void*)(uintptr_t)a->params;assert(a->size==12&&p[0]==1&&!p[1]&&!p[2]);}
        else if(NVG_RM_VIDEO_CLASS(a->cls)){const uint32_t *p=(void*)(uintptr_t)a->params;if(p[2]==8){a->status=0x22;return 0;}assert(a->size==NVG_BSP_PARAMS_BYTES&&p[0]==NVG_BSP_PARAMS_BYTES&&!p[1]&&!p[2]);}
        else if(a->cls==NVG_RM_COPY&&a->params){const uint32_t *p=(void*)(uintptr_t)a->params;assert(a->size==8&&!p[0]&&p[1]<=1);}   /* libcuda's, unchanged: {0, 0} on an RTX 50, {0, 1} on an RTX 40 */
        else assert(!a->params&&!a->size);
        a->object=0xbee10000u+a->cls;engine_allocs++;a->status=0;return 0;
    }
    if(a->cls==0xfeu){
        const uint32_t *m=(const void*)(uintptr_t)a->params;
        assert(a->root==0x1234&&a->parent==0x789a&&a->size==24&&m[0]==0xbee06000u&&m[1]==8192&&m[2]==1&&!m[3]&&m[4]==0x100&&!m[5]);
        a->object=0xbee09000u+mapper_allocs++;a->status=0;return 0;
    }
    if(a->cls==0xdau){
        const uint32_t *p=(const void*)(uintptr_t)a->params;
        assert(a->root==0x1234&&a->parent==0x789a&&a->size==16&&p[0]==1&&!p[1]&&!p[2]&&!p[3]);
        a->object=0xbee06000u;a->status=0;return 0;
    }
    if(a->cls==NVG_RM_CTXSHARE){
        const struct nvg_ctxshare_params *p=(const void*)(uintptr_t)a->params;
        if(a->parent==0xbee03020u){assert(p->vaspace==0x89ac&&!p->flags&&!p->subctx);a->object=0xbee03021u;a->status=0;return 0;}   /* R4 */
        assert(a->root==0x1234&&a->parent==0xbee03000u&&a->size==sizeof(*p));
        assert(p->vaspace==0x89ab&&(p->flags<=1?!p->subctx:(p->flags==2&&p->subctx==1))&&!p->reserved);
        a->object=p->flags==2?0xbee03002u:0xbee03001u;a->status=0;return 0;
    }
    if(a->cls==NVG_RM_TSG){
        const struct nvg_tsg_params *t=(const void*)(uintptr_t)a->params;
        assert(a->root==0x1234&&a->parent==0x6789&&a->size==sizeof(*t));
        if(t->vaspace==0x89ac){   /* R4: a TSG on the second VA space, sent as its native handle */
            assert(t->engine==1&&!t->error&&!t->ecc);tsg_allocs++;a->object=0xbee03020;a->status=0;return 0;
        }
        if(t->engine==0xd){   /* libcuda's copy-engine TSG (cuc5) */
            assert(t->vaspace==0x89ab&&!t->error&&!t->ecc&&!t->vgpu&&!t->reserved&&!t->reserved2&&!t->internal_flags);
            tsg_allocs++;a->object=0xbee03010;a->status=0;return 0;
        }
        assert(t->vaspace==0x89ab&&t->engine==1&&!t->error&&!t->ecc&&!t->vgpu&&!t->reserved&&!t->reserved2&&!t->internal_flags);
        tsg_allocs++;a->object=0xbee03000;a->status=0;return 0;
    }
    if(a->cls==NVG_RM_REGISTER_MEMORY){
        assert(a->root==0x1234&&a->parent==0x6789&&!a->params&&!a->size);
        a->object=0xbee02000u;regmem_allocs++;a->status=0;return 0;
    }
    if(a->cls==NVG_RM_DEVICE&&a->root==0x1235){assert(a->parent==0x1235&&a->size==56);assert(((struct nvg_device_params*)(uintptr_t)a->params)->share==0x1234);a->object=0x6789;a->status=0;return 0;}
    if(a->cls==NVG_RM_DEVICE){
        assert(a->root==0x1234&&a->parent==a->root&&a->size==56);
        struct nvg_device_params *d=(void*)(uintptr_t)a->params;
        assert(d->device==0&&(d->share==0x1234||!d->share)&&!d->target_client&&!d->target_device);
        /* RM decides the profile (deviceConstruct_IMPL): this stand-in answers INVALID_ARGUMENT to the ones it does not know */
        if(!((d->flags==4&&!d->va_size&&!d->va_mode)||(d->flags==NVG_DEVICE_ADVANCED_FLAGS&&d->va_size==NVG_DEVICE_ADVANCED_VA&&!d->va_mode)||
             (!d->flags&&!d->va_size&&d->va_mode==NVG_DEVICE_VAMODE_MULTIPLE)||(!d->share&&!d->flags&&!d->va_size&&!d->va_mode))){a->status=0x1f;return 0;}
        devices++;a->object=0x6789;a->status=0;return 0;
    }
    if(a->cls==NVG_RM_SUBDEVICE&&a->root==0x1235){
        assert(a->parent==0x6789&&a->size==4);
        assert(!((struct nvg_subdevice_params*)(uintptr_t)a->params)->subdevice);
        a->object=0x789a;a->status=0;return 0;
    }
    if(a->cls==NVG_RM_CONF_COMPUTE){
        assert(a->parent==a->root&&a->size==4&&a->params&&*(const uint32_t*)(uintptr_t)a->params==a->root);
        a->object=0xbee0cc00u;a->status=0;return 0;
    }
    if(a->cls==NVG_RM_BINAPI){assert(a->root==0x1235&&a->parent==0x789a&&((!a->params&&!a->size)||(a->params&&a->size==4&&!((const struct nvg_binapi_params*)(uintptr_t)a->params)->reserved)));a->object=0xbee01010u;a->status=0;return 0;}
    if(NVG_IS_USERMODE(a->cls)||a->cls==NVG_RM_RUSD||a->cls==NVG_RM_ZBC){
        assert((a->root==0x1235||a->root==0x1234)&&a->parent==0x789a);
        if(NVG_IS_USERMODE(a->cls)&&!NVG_USERMODE_HAS_PARAMS(a->cls)){
            assert(!a->params&&!a->size);   /* RS_NONE in RM's resource_list.h */
        }else if(NVG_IS_USERMODE(a->cls)){
            assert(a->size==2);const struct nvg_usermode_params *u=(const void*)(uintptr_t)a->params;assert(u->bar1<=1&&!u->priv);
        }else if(a->cls==NVG_RM_RUSD){
            assert(a->size==8&&((struct nvg_rusd_params*)(uintptr_t)a->params)->mask==(a->root==0x1234?2u:4u));
        }else assert(!a->params&&!a->size);
        a->object=0xbee01000u+subres_allocs++;a->status=0;return 0;
    }
    if(a->cls==NVG_RM_DISPLAY_COMMON){
        assert(a->root==0x1235&&a->parent==0x6789&&!a->params&&!a->size);
        display_allocs++;a->object=0x9abd;a->status=0;return 0;
    }
    if(a->cls==NVG_RM_SUBDEVICE){
        assert(a->root==0x1234&&a->parent==0x6789&&a->size==4);
        struct nvg_subdevice_params *s=(void*)(uintptr_t)a->params;
        assert(s->subdevice==0);subs++;a->object=0x789a;a->status=0;return 0;
    }
    if(a->cls==NVG_RM_LEGACY_VIRTUAL){
        assert(a->root==0x1234&&a->parent==0x6789&&a->size==24);
        struct nvg_legacy_virtual *v=(void*)(uintptr_t)a->params;
        assert(!v->offset&&!v->limit&&v->vaspace==0x89ab&&!v->pad);
        legacy_allocs++;v->limit=UINT64_C(0x1ffffffffffffff);a->object=0x9abd;a->status=0;return 0;
    }
    if(a->cls==NVG_RM_VIRTUAL_MEMORY&&a->size==sizeof(struct nvg_mem_alloc_params)){
        struct nvg_mem_alloc_params *m=(void*)(uintptr_t)a->params;
        assert(a->root==0x1234&&a->parent==0x6789&&a->object==0xfade0035&&m->vaspace==0x89ac&&m->owner==0x1234&&
               m->flags==NVG_CUDA_RESERVE_FLAGS&&m->offset==NVG_VA_CUDA_BASE);
        m->limit=m->size-1-(reserve_bad?1:0);reserves++;a->object=0x89ad;a->status=0;return 0;
    }
    if(a->cls==NVG_RM_VASPACE){
        assert(a->root==0x1234&&a->parent==0x6789&&a->size==56);
        struct nvg_va_params *va=(void*)(uintptr_t)a->params;
        assert(((va->flags==NVG_VA_RETRY_SYS&&(va->base==NVG_VA_BASE||!va->base))||
                (va->flags==NVG_VA_UVM_OWNED&&va->base==NVG_VA_UVM_BASE)||
                (va->flags==NVG_VA_CUDA_FLAGS&&va->base==NVG_VA_CUDA_BASE))&&!va->size&&!va->index&&!va->pasid);
        if(va->flags==NVG_VA_CUDA_FLAGS&&va->base==NVG_VA_CUDA_BASE){va->size=UINT64_C(0x1fffb000000);xvas++;a->object=0x89ac;a->status=0;return 0;}
        if(va->flags==NVG_VA_UVM_OWNED)va->size=UINT64_C(0x1fffffff000);
        else if(!va->base){va->base=UINT64_C(0x100000);va->size=UINT64_C(0x1fffffffff00000);}
        else va->size=UINT64_C(0x10000000000);
        vas++;a->object=0x89ab;a->status=0;return 0;
    }
    assert(a->cls==NVG_ROOT_CLIENT&&!a->root&&!a->parent);
    a->object=0x1234+roots++;a->status=0;return 0;
}
static int refuse_sub_once;   /* F5: RM refuses one child of a client free */
static int release(void *p,uintptr_t c,struct nvg_rm_free *a){
    (void)p;assert(c==17);
    if(refuse_sub_once&&a->object==0x789a){refuse_sub_once=0;a->status=0x1f;return 0;}
    if(a->root==0x1235){
        if(a->object==0xbee01010u){assert(a->parent==0x789a);a->status=0;return 0;}
        if(a->object>=0xbee01000u&&a->object<0xbee01004u){assert(a->parent==0x789a);subres_frees++;}
        else if(a->object==0xbeef0300){assert(a->parent==0x6789);dup_freed++;}
        else if(a->object==0xbeef0400){assert(a->parent==0x6789);}   /* the CUDA IPC import, freed as a heap allocation */
        else if(a->object==0x6789){assert(a->parent==0x1235);extra_device_freed++;}
        else if(a->object==0x789a){assert(a->parent==0x6789);extra_sub_freed++;}
        else if(a->object==0x9abd){assert(a->parent==0x6789);display_frees++;}
        else{assert(a->object==0x1235&&!a->parent);extra_freed++;}
        a->status=0;return 0;
    }
    if(a->object==0xbee0cc00u){assert(a->parent==a->root);a->status=0;return 0;}
    assert(a->root==0x1234);
    if(a->object==0xbee04010u){assert(a->parent==0xbee03010u);a->status=0;return 0;}
    if(a->object==0xbee20000u){assert(a->parent==0xbee04010u);a->status=0;return 0;}
    if(a->object==0xbee07000u){assert(a->parent==0x6789);notifier_frees++;a->status=0;return 0;}
    if(a->object==0xbee04000u||a->object==0xbee04001u){
        assert(a->parent==(a->object==0xbee04000u?0xbee03000u:0x6789u));channel_frees++;a->status=0;return 0;
    }
    if(a->object==0xbee06000u){assert(a->parent==0x789a);sem_frees++;a->status=0;return 0;}
    if(a->object>=0xbee09000u&&a->object<0xbee09100u){assert(a->parent==0x789a);mapper_frees++;a->status=0;return 0;}
    if(a->object>=0xbee08000u&&a->object<0xbee08010u){assert(a->parent==0x789a||a->parent==0xbee19072u);rm_event_frees++;a->status=0;return 0;}
    if(a->object>=0xbee10000u&&a->object<=0xbee1ffffu){assert(a->parent==0xbee04000u);engine_frees++;a->status=0;return 0;}
    if(a->object==0xbee03001u||a->object==0xbee03002u){assert(a->parent==0xbee03000u);a->status=0;return 0;}
    if(a->object==0xbee03021u){assert(a->parent==0xbee03020u);a->status=0;return 0;}
    if(a->object==0xbee03020u){assert(a->parent==0x6789);tsg_frees++;a->status=0;return 0;}
    if(a->object==0xbee03000u||a->object==0xbee03010u){assert(a->parent==0x6789);tsg_frees++;a->status=0;return 0;}
    if(a->object>=0xbee01000u&&a->object<0xbee01004u){assert(a->parent==0x789a);subres_frees++;a->status=0;return 0;}
    if(a->object==0xbeef0013){assert(a->parent==0x6789);fb_frees++;a->status=0;return 0;}
    if(a->object==0xbee02000u){assert(a->parent==0x6789);regmem_frees++;a->status=0;return 0;}
    if(a->object==0x9abd){assert(a->parent==0x6789);legacy_frees++;a->status=0;return 0;}
    if(a->object==1||a->object==2||a->object==3||a->object==0x9ac0||a->object==0x9ac1||a->object==0x9ac2||a->object==0x9ac3||a->object==0x9ac4||a->object==0x9ac5||a->object==0x9ac6||a->object==0x9ac7||a->object==0x9ac8||a->object==0x9aca||a->object==0x9acb||a->object==0x9acc||a->object==0x9acd){assert(a->parent==0x6789);a->status=0;return 0;}
    if(a->object==0x9abe){assert(a->parent==0x6789);a->status=0;return 0;}
    /* the imported surface memory is released with its root, under the device it was dupped into */
    if(a->object==0x7777){assert(a->parent==0x6789&&surf_dups==1);surf_dups=2;a->status=0;return 0;}
    if(a->object==0x5c0c||a->object==0x5c0d||a->object==0x5c0e||a->object==0x5c0f||a->object==0x5c10){memlocal_frees++;a->status=0;return 0;}
    if(a->object==0x3e3e){assert(a->parent==0x6789);a->status=0;return 0;}   /* X4 sysmem */
    if(a->object==0x7171){assert(a->parent==0x6789);a->status=0;return 0;}   /* OS descriptor */
    if(a->object==0xbee0a004u){assert(a->parent==0x789a);generic_frees++;a->status=0;return 0;}   /* R3 */
    if(a->object==0xbee083deu){assert(a->parent==0x789a);a->status=0;return 0;}   /* GT200_DEBUGGER */
    if(a->object==0x8e8eu){assert(a->parent==0x6789);a->status=0;return 0;}   /* R8 */
    if(a->object==0x9abc){assert(a->parent==0x6789);heap_frees++;a->status=0;return 0;}
    if(a->object==0x89ab){assert(a->parent==0x6789);vas_freed++;a->status=0;return 0;}
    if(a->object==0x89ac){assert(a->parent==0x6789&&!(reserves-reserves_freed));xvas_freed++;a->status=0;return 0;}
    if(a->object==0x89ad){assert(a->parent==0x6789);reserves_freed++;a->status=0;return 0;}
    if(a->object==0x789a){assert(a->parent==0x6789);subs_freed++;a->status=0;return 0;}
    if(a->object==0x6789){assert(a->parent==a->root);devices_freed++;a->status=0;return 0;}
    assert(a->object==a->root&&!a->parent);
    freed++;a->status=0;return 0;
}
static unsigned char sysmem_fixture[4096] __attribute__((aligned(4096)));
static int fixture_map_start(void *p,uintptr_t c,uintptr_t d,uint32_t root,uint32_t sub,uint32_t memory,struct nvg_persistent_map *out,uint32_t *status){
    (void)p;assert(c==17&&root==0x1234&&sub==(memory==0x5c0e||memory==0x5c0f||memory==0x5c10||memory==0x3e3e?0x6789u:0x789au));   /* sysmem by the Device, as libcuda */
    if(memory==0x3e3e){   /* X4: NVOS02 sysmem, the shim's RmMapMemory(hDevice, 0, 4 KiB, NONE) */
        assert(out->bytes==0x1000&&!out->request_flags);
        out->linear=0x3e000;out->address=(uintptr_t)sysmem_fixture;out->rm_live=out->io_live=1;out->reply_flags=0x10000;
        *status=0;map_starts++;return 0;
    }
    if(memory==0x5c0f){   /* libcuda's notifier page by MAP_FIXED */
        assert(d==17&&out->bytes==0x1000&&!out->request_flags);
        out->linear=0x789000;out->address=(uintptr_t)cuda_notifier_fixture;out->rm_live=out->io_live=1;out->reply_flags=0x10000;
        *status=0;map_starts++;return 0;
    }
    if(memory==0x5c10){   /* libcuda's cached sysmem by MAP_FIXED|MAPPING_DIRECT: RM gets MAPPING_DIRECT alone */
        assert(d==17&&out->bytes==0x200000&&out->request_flags==0x8000u);
        out->linear=0x89a000;out->address=(uintptr_t)cuda_sys_fixture;out->rm_live=out->io_live=1;out->reply_flags=0x8000;
        *status=0;map_starts++;return 0;
    }
    if(memory==0x5c0e){   /* libcuda's MAP_FIXED sysmem: RM gets native flags 0 */
        assert(d==17&&out->bytes==0x2900000&&!out->request_flags);
        out->linear=0x678000;out->address=(uintptr_t)cuda_sys_fixture;out->rm_live=out->io_live=1;out->reply_flags=0x10000;
        *status=0;map_starts++;return 0;
    }
    if(memory==0x5c0d){   /* libcuda's MAP_FIXED VIDMEM: RM gets native flags 0 */
        assert(d==17&&out->bytes==0x200000&&!out->request_flags);
        out->linear=0x567000;out->address=(uintptr_t)cuda_vid_fixture;out->rm_live=out->io_live=1;out->reply_flags=0x10000;
        *status=0;map_starts++;return 0;
    }
    if(memory==3){assert(d==17&&out->bytes==524288&&out->request_flags==0x8000);}
    else if(memory==2){assert(d==17&&((out->bytes==262144&&!out->offset)||(out->bytes==0x10000&&out->offset==0x10000))&&!out->request_flags);}
    else if(memory==1){assert(d==17&&((out->bytes==131072&&!out->request_flags)||(out->bytes==12288&&out->request_flags==0x8000)));}
    else if(memory==0xbee01002u){assert(d==17&&out->bytes==NVG_WORKER_RUSD_BYTES&&out->request_flags==1);}
    else assert(d==23&&(memory==0xbee01000u||memory==0xbee01001u)&&out->bytes==65536&&!out->request_flags);
    if(map_fail_clean){out->safe_failure=1;*status=0;return 5;}
    out->linear=(memory==1||memory==2||memory==3)?0x456000:memory==0xbee01000u?0x123000:memory==0xbee01001u?0x234000:0x345000;
    out->address=(uintptr_t)((memory==1||memory==2||memory==3)?heap_map_fixture:memory==0xbee01000u?map_fixture:memory==0xbee01001u?map_fixture2:map_rusd);
    out->rm_live=out->io_live=1;out->reply_flags=0x10000|(out->request_flags&1);
    *status=0;map_starts++;return 0;
}
static int fixture_map_update(void *p,uintptr_t c,uint32_t root,uint32_t sub,uint32_t memory,struct nvg_persistent_map *out,uint32_t *status){
    (void)p;assert(c==17&&root==0x1234&&sub==0x789a&&(memory==3||memory==0x5c0d||memory==0xbee01000u||memory==0xbee01001u));
    if(memory==0x5c0d){assert(out->linear==0x567000&&out->address==(uintptr_t)cuda_vid_fixture);out->linear=out->address;*status=0;map_updates++;return 0;}
    assert(out->linear==(memory==3?0x456000:memory==0xbee01000u?0x123000:0x234000)&&out->address==(uintptr_t)(memory==3?heap_map_fixture:memory==0xbee01000u?map_fixture:map_fixture2));
    out->linear=out->address;*status=0;map_updates++;return 0;
}
static int fixture_map_end(void *p,uintptr_t c,uintptr_t d,uint32_t root,uint32_t sub,uint32_t memory,struct nvg_persistent_map *out,int cpu_only,uint32_t *status){
    (void)p;assert(c==17&&root==0x1234&&sub==(memory==0x5c0e||memory==0x5c0f||memory==0x5c10||memory==0x3e3e?0x6789u:0x789au));
    if(memory==1||memory==2||memory==3)assert(d==17&&out->address==(uintptr_t)heap_map_fixture);
    else if(memory==0x5c0d)assert(d==17&&out->address==(uintptr_t)cuda_vid_fixture);
    else if(memory==0x5c0e||memory==0x5c10)assert(d==17&&out->address==(uintptr_t)cuda_sys_fixture);
    else if(memory==0x5c0f)assert(d==17&&out->address==(uintptr_t)cuda_notifier_fixture);
    else if(memory==0xbee01002u)assert(d==17&&out->address==(uintptr_t)map_rusd);
    else if(memory==0x3e3e)assert(d==17&&out->address==(uintptr_t)sysmem_fixture);
    else assert(d==23&&(memory==0xbee01000u||memory==0xbee01001u)&&out->address==(uintptr_t)(memory==0xbee01000u?map_fixture:map_fixture2));
    if(out->io_live){out->io_live=0;map_cpu_ends++;}
    if(!cpu_only&&out->rm_live){out->rm_live=0;map_rm_ends++;}
    *status=0;return 0;
}
static int legacy_local(void *p,uintptr_t c,struct nvg_linux_alloc_mem *a){
    (void)p;assert(c==23&&a->root==0x1234&&a->parent==0x6789&&
        a->object==0xbeef0013&&a->cls==NVG_RM_LEGACY_LOCAL_USER&&a->flags==0x10000&&
        a->limit==UINT64_C(0xffffffff)&&!a->memory&&a->fd==-1&&a->status==UINT32_MAX);
    fb_allocs++;
    if(fb_refuse){a->status=0x56;return 0;}
    a->limit=UINT64_C(0x1dfffffff);a->status=0;return 0;
}
static unsigned sysmem_allocs;static int sysmem_refuse;
static int sysmem_alloc(void *p,uintptr_t c,struct nvg_linux_alloc_mem *a,int default_va){
    assert(!default_va);   /* X4: NVOS02 0x3e with MAPPING=NO_MAP, no fd */
    (void)p;assert(c==23&&a->root==0x1234&&a->parent==0x6789&&a->object==0x3e3e&&a->cls==0x3e&&
        (a->flags==(0x2010u|0x40000000u)||a->flags==(0x1010u|0x40000000u))&&a->limit==0xfff&&!a->memory&&a->fd==-1&&a->status==UINT32_MAX);
    sysmem_allocs++;
    a->status=sysmem_refuse?0x56u:0;return 0;
}
static unsigned osdesc_allocs;static uintptr_t osdesc_cookie;
static int osdesc_alloc(void *p,uintptr_t c,struct nvg_linux_alloc_mem *a){   /* NVOS02 0x71: the exact request, Device by RM's name */
    (void)p;assert(a->root==0x1234&&a->parent==0x6789&&a->object==0x7171&&a->cls==0x71&&a->flags==0x40001010u&&
        a->limit==0x1fffff&&a->memory==0x7f0000200000ull&&a->fd==-1&&a->status==UINT32_MAX);
    osdesc_allocs++;osdesc_cookie=c;a->status=a->limit==0x1fffff&&osdesc_allocs==1?0x57u:0;return 0;
}
static unsigned worker_dma_binds,worker_dma_unbinds;
static unsigned sparse_binds,sparse_unbinds,sparse_rollbacks,sparse_misalign;
static unsigned engine_maps,engine_unmaps;
static unsigned gl_binds,gl_unbinds,r10_binds,r10_unbinds;
static int worker_bind(void *p,uintptr_t c,struct nvg_dma_map *a){
    (void)p;
    if(a->dma==0x9acd){
        assert(c==17&&a->memory==0x7777&&a->length==0x4000&&!a->offset&&a->flags==8&&!a->dma_offset);
        a->dma_offset=0x17000000;gl_binds++;a->status=0;return 0;
    }
    if(a->dma==0x9acc){   /* GL-E2: the surface at the start of the texture's sparse VA */
        assert(c==17&&a->memory==0x7777&&a->length==0x4000&&!a->offset&&a->flags==8&&!a->flags2&&!a->kind&&!a->dma_offset);
        a->dma_offset=0x16000000;gl_binds++;a->status=0;return 0;
    }
    if(a->dma==0x9aca&&(a->length==0x2000||a->flags||a->memory!=0x7777)){a->status=0x1f;return 0;}   /* R10: a part of it reaches RM, which decides */
    if(a->dma==0x9aca){   /* GL-E2: the imported surface into GL's own reservation */
        assert(c==17&&a->root==0x1234&&a->device==0x6789&&a->memory==0x7777&&a->length==0x4000&&!a->offset&&!a->flags&&!a->flags2&&!a->kind&&!a->dma_offset);
        a->dma_offset=0xc000000;gl_binds++;a->status=0;return 0;
    }
    if(a->dma==0x9abd){
        assert(c==17&&a->root==0x1234&&a->device==0x6789&&a->memory==0xbee10000u+0xcec0u&&a->length==0x1000&&!a->offset&&!a->flags&&!a->flags2&&!a->kind&&!a->dma_offset);
        a->dma_offset=0x7f000000;engine_maps++;a->status=0;return 0;
    }
    if(a->dma==0x9ac1){   /* R10: several binds in one ordinary VA */
        assert(c==17&&a->memory==2&&a->length==0x10000&&!a->flags2&&((a->flags==24&&!a->dma_offset)||(a->flags==0x8018&&a->dma_offset==0x9010000)));
        if(!a->dma_offset)a->dma_offset=0x9000000;
        r10_binds++;a->status=0;return 0;
    }
    if(a->dma==0x9ac4){
        /* physical offset 0, or (14th K1, an image NVGMetal placed inside a shared block) 0x10000 for 64 KiB
         * and 0x20000 for 128 KiB: the depth@128 and msaa-8 forms */
        assert(c==17&&a->root==0x1234&&a->device==0x6789&&a->memory==2&&!a->flags2&&
               ((!a->offset&&a->length==0x10000)||(a->offset==0x10000&&a->length==0x10000)||(a->offset==0x20000&&a->length==0x20000))&&
               ((a->flags==0x18&&!a->dma_offset)||(a->flags==0x8018&&a->dma_offset==0x10020000)));   /* memory 2 is system memory: the GPU snoops (bit 4) */
        if(a->flags==0x18)a->dma_offset=sparse_misalign?0x10001000:0x10000000;
        sparse_binds++;a->status=0;return 0;
    }assert(c==17&&a->root==0x1234&&a->device==0x6789&&a->dma==0x9ac0&&a->memory==1&&a->length==131072&&((a->flags==24&&!a->flags2)||(a->flags==0x118&&a->flags2==2)||((a->flags==0x130||a->flags==0x30)&&!a->flags2)));
    worker_dma_binds++;a->dma_offset=0x8000000;a->status=0;return 0;
}
static unsigned sparse_unmaps,sparse_ranges,untracked_unmaps;
static int worker_unbind(void *p,uintptr_t c,struct nvg_dma_unmap *a){
    (void)p;
    if(!a->memory&&!a->size&&((a->dma==0x9abd&&a->dma_offset==0x7f001000)||(a->dma==0x9ac4&&a->dma_offset==0x10000000)||(a->dma==0x9ac1&&a->dma_offset==0x9010000))){
        /* NVOS47 by offset alone, where no mapping starts: RM's answer (rs_server.c serverInterUnmapInternal) */
        assert(c==17&&a->root==0x1234&&a->device==0x6789&&!a->flags);
        untracked_unmaps++;a->status=0x57;return 0;
    }
    if(a->dma==0x9acd){
        assert(c==17&&a->memory==0x7777&&a->dma_offset==0x17000000&&!a->flags&&a->size==0x4000);
        gl_unbinds++;a->status=0;return 0;
    }
    if(a->dma==0x9acc){
        assert(c==17&&a->memory==0x7777&&a->dma_offset==0x16000000&&!a->flags&&a->size==0x4000);
        gl_unbinds++;a->status=0;return 0;
    }
    if(a->dma==0x9aca){
        assert(c==17&&a->root==0x1234&&a->memory==0x7777&&a->dma_offset==0xc000000&&!a->flags);
        gl_unbinds++;a->status=0;return 0;
    }
    if(a->dma==0x9abd){
        assert(c==17&&a->root==0x1234&&a->device==0x6789&&a->memory==0xbee10000u+0xcec0u&&a->dma_offset==0x7f000000&&!a->flags&&(!a->size||a->size==0x1000));
        engine_unmaps++;a->status=0;return 0;
    }
    if(a->dma==0x9ac4&&a->memory&&a->dma_offset==0x10001000){assert(c==17&&a->root==0x1234&&a->device==0x6789&&a->memory==2&&!a->flags&&a->size==0x10000);sparse_rollbacks++;a->status=0;return 0;}
    if(a->dma==0x9ac4&&a->memory){assert(c==17&&a->memory==2&&!a->flags&&(a->dma_offset==0x10000000||a->dma_offset==0x10020000)&&(a->size==0x10000||a->size==0x20000));sparse_unbinds++;a->status=0;return 0;}
    /* Ranges RM takes over the reservation's own mappings without a 64 KiB grid or an end inside it (rs_server.c
     * serverInterUnmapInternal); the depth form the ICD sends is 0x800 into a 64 KiB reservation (13th K1). */
    if(a->dma==0x9ac4&&!a->memory&&a->dma_offset!=0x10010000){
        assert(c==17&&a->root==0x1234&&a->device==0x6789&&!a->flags&&
               ((a->dma_offset==0x10008000&&a->size==0x20000)||(a->dma_offset==0x10000800&&a->size==0x10000)||
                (a->dma_offset==0x10000000+0x2000000-0x10000&&a->size==0x20000)));
        sparse_ranges++;a->status=0;return 0;
    }
    if(a->dma==0x9ac1){assert(c==17&&a->memory==2&&!a->flags&&(a->dma_offset==0x9000000||a->dma_offset==0x9010000)&&(!a->size||a->size==0x10000));r10_unbinds++;a->status=0;return 0;}
    if(a->dma==0x9ac4){assert(c==17&&a->root==0x1234&&a->device==0x6789&&!a->memory&&!a->flags&&a->dma_offset==0x10010000&&a->size==0x20000);sparse_unmaps++;a->status=0;return 0;}assert(c==17&&a->root==0x1234&&a->device==0x6789&&a->dma==0x9ac0&&a->memory==1&&a->dma_offset==0x8000000&&!a->flags);
    worker_dma_unbinds++;a->status=0;return 0;
}
static unsigned osdesc27;
static int heap(void *p,uintptr_t c,struct nvg_heap32 *a){
    if(a->function==NVG_HEAP32_ALLOC_OS_DESCRIPTOR){   /* NVOS32 AllocOsDesc: the process's own pages, named by their address */
        assert(c==17&&a->root==0x1234&&a->parent==0x6789&&!a->vaspace&&a->data.osdesc.memory==0x7171&&a->data.osdesc.flags==0x4000&&
               a->data.osdesc.descriptor==(uintptr_t)heap_map_fixture&&a->data.osdesc.limit==0xfff);
        osdesc27++;a->status=0;return 0;
    }
    if(a->data.alloc.memory==0x8e8eu){   /* R8: a physical form no profile lists goes to RM as asked */
        assert(a->function==2&&!a->vaspace&&a->data.alloc.flags==0x4105u&&a->data.alloc.attr==0x1a800000u&&a->data.alloc.attr2==0x10u&&
               a->data.alloc.size==0x30000&&a->data.alloc.alignment==0x10000&&!a->data.alloc.type);
        a->status=0;return 0;
    }
    {   /* R8: generic physical requests that are not libcuda's exact forms: RM's own refusal */
        const struct nvg_heap_alloc *h=&a->data.alloc;
        int exact=(h->memory==0x5c0e&&h->flags==0xc001&&h->owner==0x1234&&h->attr==0x5a000000u&&!h->attr2&&h->size==0x2900000&&!h->alignment)||
                  (h->memory==0x5c0f&&h->flags==0xc001&&h->type==13&&((h->attr==0x3a000000u&&!h->attr2)||(h->attr==0x3a800000u&&h->attr2==4))&&h->size==0x1000)||
                  (h->memory==0x5c10&&h->flags==0xc001&&h->owner==0x1234&&h->size==0x200000&&
                   (((h->attr==0x3a000000u||h->attr==0x3a800000u)&&h->attr2==4&&!h->alignment)||(h->attr==0xbb000000u&&h->attr2==8&&h->alignment==65536)));
        if((h->memory==0x5c0e||h->memory==0x5c0f||h->memory==0x5c10)&&!exact){a->status=0x1f;return 0;}
    }
    (void)p;assert(c==17&&a->root==0x1234&&a->parent==0x6789&&a->function==2);
    if(a->data.alloc.flags==0x40ac10d&&a->data.alloc.memory==0x9acd){   /* GL-E2: the sparse VA of a buffer over imported memory */
        assert(a->vaspace==0x89ab&&a->data.alloc.attr==0x1002000u&&a->data.alloc.size==0x10000&&a->data.alloc.range_end==UINT64_C(0xdfffffffff));
        a->data.alloc.offset=0x17000000;a->status=0;return 0;
    }
    if(a->data.alloc.flags==0x400d&&a->data.alloc.size==UINT64_C(0x4000000)){
        if(a->data.alloc.attr2!=8){a->status=0x1f;return 0;}   /* R8: RM's own refusal */
        assert(!a->vaspace&&a->data.alloc.owner==0x474c0000u&&a->data.alloc.memory==2&&a->data.alloc.attr==0x42000000u&&a->data.alloc.attr2==8);
        a->status=0;return 0;
    }
    if(a->data.alloc.flags==0x1400d||a->data.alloc.flags==0x1c00d){
        if(a->data.alloc.attr){a->status=0x1f;return 0;}   /* R8: RM's own refusal */
        assert(!a->vaspace&&a->data.alloc.owner==0x474c0000u&&a->data.alloc.memory==3&&
               !a->data.alloc.attr&&a->data.alloc.attr2==4&&!a->data.alloc.range_begin&&
               a->data.alloc.range_end==UINT64_MAX&&
               (a->data.alloc.flags==0x1c00d?a->data.alloc.size==0x78000:(a->data.alloc.size==524288||a->data.alloc.size==512)));
        a->status=0;return 0;
    }
    if(a->data.alloc.flags==0xa0100&&a->data.alloc.attr==0x2a800000u){
        if(!(a->vaspace==0x89ab&&a->data.alloc.attr2==9&&a->data.alloc.size==65536&&a->data.alloc.alignment==512&&
               a->data.alloc.range_begin==0x4000000&&a->data.alloc.range_end==0xdfffffffffu)){a->status=0x1f;return 0;}   /* R12: RM refuses what it does not allow */
        a->data.alloc.memory=0x9ac7;a->data.alloc.offset=0xc000000;a->status=0;return 0;
    }
    if(a->data.alloc.flags==0xa0100&&a->data.alloc.attr==0xaa800000u){
        if(!(a->vaspace==0x89ab&&a->data.alloc.attr2==5&&a->data.alloc.size==65536&&a->data.alloc.alignment==65536)){a->status=0x1f;return 0;}   /* R12: RM refuses what it does not allow */
        a->data.alloc.memory=0x9ac5;a->data.alloc.offset=0xb000000;a->status=0;return 0;
    }
    if(a->data.alloc.flags==0xa0100){
        if(!(a->vaspace==0x89ab&&a->data.alloc.attr==0x11000000u&&a->data.alloc.attr2==5&&
               a->data.alloc.size==524288&&a->data.alloc.alignment==512)){a->status=0x1f;return 0;}   /* R12: RM refuses what it does not allow */
        a->data.alloc.memory=0x9ac2;a->data.alloc.offset=0xa000000;a->status=0;return 0;
    }
    if(a->data.alloc.flags==0x400d&&a->data.alloc.range_end==UINT64_MAX&&a->data.alloc.attr2==5){a->status=0x1f;return 0;}   /* R8: RM's own refusal */
    if(a->data.alloc.flags==0x400d&&a->data.alloc.range_end==UINT64_MAX){
        assert(!a->vaspace&&a->data.alloc.owner==0x474c0000u&&(a->data.alloc.memory==1||a->data.alloc.memory==2)&&!a->data.alloc.range_begin);
        assert((a->data.alloc.attr==0xa2000000u&&a->data.alloc.attr2==8&&a->data.alloc.size==(a->data.alloc.memory==1?131072:262144))||
               (a->data.alloc.attr==0x22800000u&&a->data.alloc.attr2==4&&a->data.alloc.size==8448)||
               (a->data.alloc.attr==0xa2800000u&&a->data.alloc.attr2==8&&a->data.alloc.size==16384)||
               (a->data.alloc.attr==0xa2000000u&&a->data.alloc.attr2==4&&a->data.alloc.size==1048576&&a->data.alloc.memory==2)||
               (a->data.alloc.attr==0xa2800000u&&a->data.alloc.attr2==4&&a->data.alloc.size==16384&&a->data.alloc.memory==2)||
               (a->data.alloc.attr==0x2a000000u&&a->data.alloc.attr2==4&&a->data.alloc.size==16777216)||
               /* final2: WC NONCONTIGUOUS sysmem, 16-96 MiB, after the NVOS02 0x3e page */
               (a->data.alloc.attr==0x4a000000u&&a->data.alloc.attr2==4&&a->data.alloc.size>=16777216&&a->data.alloc.size<=100663296));
        if(a->data.alloc.size==8448)a->data.alloc.size=12288;
        a->status=0;return 0;
    }
    if(a->data.alloc.flags==0xc10d&&a->data.alloc.range_end==UINT64_MAX){
        if(a->data.alloc.size!=65536||a->data.alloc.alignment!=65536){a->status=0x1f;return 0;}   /* R8: RM's own refusal */
        assert(!a->vaspace&&a->data.alloc.owner==0x474c0000u&&a->data.alloc.memory==2&&a->data.alloc.attr==0xa2000000u&&a->data.alloc.attr2==4&&a->data.alloc.alignment==65536&&a->data.alloc.size==65536);
        a->status=0;return 0;
    }
    if(a->data.alloc.flags==0xc001&&a->data.alloc.memory==0x5c0f){   /* libcuda's notifier page, class 0x3e, owned by the Device */
        assert(!a->vaspace&&a->data.alloc.owner==0x6789&&a->data.alloc.type==13&&((a->data.alloc.attr==0x3a000000u&&!a->data.alloc.attr2)||(a->data.alloc.attr==0x3a800000u&&a->data.alloc.attr2==4))&&
               a->data.alloc.size==0x1000&&!a->data.alloc.alignment&&!a->data.alloc.range_begin&&!a->data.alloc.range_end);
        a->data.alloc.limit=0xfff;memlocal_allocs++;a->status=0;return 0;
    }
    if(a->data.alloc.flags==0xc001&&a->data.alloc.memory==0x5c10){   /* libcuda's 2 MiB CACHED sysmem, class 0x3e (cuc1) */
        assert(!a->vaspace&&a->data.alloc.owner==0x1234&&!a->data.alloc.type&&a->data.alloc.size==0x200000&&
               (((a->data.alloc.attr==0x3a000000u||a->data.alloc.attr==0x3a800000u)&&a->data.alloc.attr2==4&&!a->data.alloc.alignment)||(a->data.alloc.attr==0xbb000000u&&a->data.alloc.attr2==8&&a->data.alloc.alignment==65536))&&!a->data.alloc.range_begin&&!a->data.alloc.range_end);
        a->data.alloc.offset=0;a->data.alloc.limit=0x1fffff;memlocal_allocs++;a->status=0;return 0;
    }
    if(a->data.alloc.flags==0xc001&&a->data.alloc.memory==0x5c0e){   /* libcuda's 41 MiB WC sysmem, class 0x3e */
        assert(!a->vaspace&&a->data.alloc.owner==0x1234&&a->data.alloc.attr==0x5a000000u&&!a->data.alloc.attr2&&a->data.alloc.size==0x2900000&&
               !a->data.alloc.alignment&&!a->data.alloc.range_begin&&!a->data.alloc.range_end);
        a->data.alloc.offset=0;a->data.alloc.attr=0x5a000000u;a->data.alloc.limit=0x28fffff;memlocal_allocs++;a->status=0;return 0;
    }
    if(a->data.alloc.memory==0x5c0d&&!(a->data.alloc.flags==0x1c101&&a->data.alloc.owner==0x1234&&a->data.alloc.attr==0x18000000u&&!a->data.alloc.attr2&&
       a->data.alloc.size==0x200000&&a->data.alloc.alignment==0x200000)){a->status=0x1f;return 0;}   /* R8: RM's own refusal of the variants */
    if(a->data.alloc.flags==0x1c101&&a->data.alloc.memory==0x5c0d){   /* libcuda's 2 MiB VIDMEM, class 0x40 */
        assert(!a->vaspace&&a->data.alloc.owner==0x1234&&a->data.alloc.attr==0x18000000u&&!a->data.alloc.attr2&&a->data.alloc.size==0x200000&&
               a->data.alloc.alignment==0x200000&&!a->data.alloc.range_begin&&!a->data.alloc.range_end);
        a->data.alloc.offset=0x40000000;a->data.alloc.attr=0x19000000u;a->data.alloc.limit=0x1fffff;memlocal_allocs++;a->status=0;return 0;
    }
    if(a->data.alloc.flags==0x400d&&a->data.alloc.memory==0x5c0c){   /* class 0x40 sent as RM's own ALLOC_SIZE */
        if(a->data.alloc.attr2!=4){a->status=0x1f;return 0;}   /* R8: RM's own refusal */
        assert(!a->vaspace&&a->data.alloc.owner==0x474c0000u&&!a->data.alloc.attr&&a->data.alloc.attr2==4&&a->data.alloc.size==0x200000&&
               !a->data.alloc.range_begin&&!a->data.alloc.range_end&&!a->data.alloc.alignment);
        a->data.alloc.offset=0x30000000;a->data.alloc.attr=0x800000u;a->data.alloc.limit=0x1fffff;memlocal_allocs++;a->status=0;return 0;
    }
    if(a->data.alloc.flags==0x400d){assert(!a->vaspace&&a->data.alloc.owner==0x474c0000u&&(a->data.alloc.memory==1||a->data.alloc.memory==2)&&a->data.alloc.attr==0x42000000u&&a->data.alloc.attr2==8);a->status=0;return 0;}
    if(a->data.alloc.flags==0x40ac10d&&a->data.alloc.memory!=0x9acd){   /* the attrs this RM allows; any other is RM's refusal, not the registry's */
        static const uint32_t ok[]={0x9000000u,0x1000000u,0x9020004u,0x9021004u,0x9020034u,0xa2020004u,0x1160014u,0x1160024u,0x1160054u};
        unsigned k=0;while(k<sizeof ok/sizeof *ok&&ok[k]!=a->data.alloc.attr)k++;
        if(k==sizeof ok/sizeof *ok||(a->data.alloc.type==1)!=(k>=6)){a->status=0x1f;return 0;}
    }
    if(a->data.alloc.flags==0x40ac10d&&a->data.alloc.type==2&&a->data.alloc.attr==0xa2020004u&&a->data.alloc.size==0x870000){
        /* K1 24H241 16:03: RM rounds a system-memory image's VA reservation to 2 MiB (0x870000 -> 0xa00000) */
        assert(a->vaspace==0x89ab&&a->data.alloc.owner==0x474c0000u&&a->data.alloc.memory==0x9ac7&&a->data.alloc.attr2==4&&
               a->data.alloc.alignment==65536&&!a->data.alloc.width&&!a->data.alloc.height);
        a->data.alloc.size=0xa00000;a->data.alloc.offset=0x14000000;a->status=0;return 0;
    }
    if(a->data.alloc.flags==0x40ac10d&&a->data.alloc.type==2){   /* typed sparse residency color image */
        assert(a->vaspace==0x89ab&&a->data.alloc.owner==0x474c0000u&&a->data.alloc.memory==0x9ac7&&
               (a->data.alloc.attr==0x9020004u||a->data.alloc.attr==0x9021004u||a->data.alloc.attr==0x9020034u||a->data.alloc.attr==0xa2020004u)&&a->data.alloc.attr2==4&&
               a->data.alloc.alignment==65536&&a->data.alloc.size==0x400000&&a->data.alloc.width==1024&&a->data.alloc.height==1024);
        a->data.alloc.offset=0x14000000;a->status=0;return 0;
    }
    if(a->data.alloc.flags==0x40ac10d&&a->data.alloc.type==1){   /* typed multisample DEPTH attachment (14th K1) */
        assert(a->vaspace==0x89ab&&a->data.alloc.owner==0x474c0000u&&a->data.alloc.memory==0x9ac7&&
               (a->data.alloc.attr==0x1160014u||a->data.alloc.attr==0x1160024u||a->data.alloc.attr==0x1160054u)&&a->data.alloc.attr2==4&&
               a->data.alloc.alignment==65536&&a->data.alloc.size==0x10000&&a->data.alloc.width==64&&a->data.alloc.height==64);
        a->data.alloc.offset=0x15000000;a->status=0;return 0;
    }
    if(a->data.alloc.flags==0x40ac10d&&a->data.alloc.attr==0x1000000u){
        assert(a->vaspace==0x89ab&&a->data.alloc.owner==0x474c0000u&&a->data.alloc.memory==0x9ac6&&a->data.alloc.attr2==4&&
               a->data.alloc.alignment==65536&&a->data.alloc.size==0x20000);
        a->data.alloc.offset=0x12000000;a->status=0;return 0;
    }
    if(a->data.alloc.flags==0x40ac10d){
        assert(a->vaspace==0x89ab&&a->data.alloc.owner==0x474c0000u&&a->data.alloc.memory==0x9ac4&&a->data.alloc.attr==0x9000000u&&
               a->data.alloc.attr2==4&&a->data.alloc.alignment==65536&&a->data.alloc.size==0x2000000&&
               a->data.alloc.range_begin==UINT64_C(0x4000000)&&a->data.alloc.range_end==UINT64_C(0xdfffffffff));
        a->data.alloc.offset=0x10000000;a->status=0;return 0;
    }
    if(a->data.alloc.flags==0xa0000&&a->data.alloc.attr==0xaa800000u){
        if(!(a->vaspace==0x89ab&&((a->data.alloc.attr2==9&&a->data.alloc.size==131072)||(a->data.alloc.attr2==5&&a->data.alloc.size==1048576))&&
               a->data.alloc.range_begin==UINT64_C(0x4000000)&&a->data.alloc.range_end==UINT64_C(0xdfffffffff))){a->status=0x1f;return 0;}   /* R12: RM refuses what it does not allow */
        a->data.alloc.memory=a->data.alloc.attr2==5?0x9ac3:0x9ac0;a->data.alloc.offset=0x8000000;a->status=0;return 0;
    }
    if(a->data.alloc.flags==0xa0000&&a->data.alloc.attr==0x2a800000u){   /* 14th K1: host pointer VA, HOST_CACHED */
        assert(a->vaspace==0x89ab&&a->data.alloc.attr2==4&&a->data.alloc.size==0x4000&&
               a->data.alloc.range_begin==UINT64_C(0x4000000)&&a->data.alloc.range_end==UINT64_C(0xdfffffffff));
        a->data.alloc.memory=0x9ac8;a->data.alloc.offset=0xd000000;a->status=0;return 0;
    }
    if(a->data.alloc.flags==0xa0000&&a->data.alloc.attr==0x1022004u){   /* GL-E2: the VA of memory GL imported */
        assert(a->vaspace==0x89ab&&a->data.alloc.attr2==4&&a->data.alloc.size==0x4000&&!a->data.alloc.memory&&
               a->data.alloc.range_begin==UINT64_C(0x4000000)&&a->data.alloc.range_end==UINT64_C(0xdfffffffff));
        a->data.alloc.size=0x10000;   /* RM rounds the VA to the 64 KiB page, as observed */
        a->data.alloc.memory=0x9aca;a->data.alloc.offset=0xc000000;a->status=0;return 0;
    }
    if(a->data.alloc.flags==0x408c100){   /* GL-E2: the sparse VA of a texture over imported memory */
        assert(a->vaspace==0x89ab&&a->data.alloc.attr==0x1022004u&&a->data.alloc.size==0x10000&&a->data.alloc.memory==0x9acc&&
               a->data.alloc.width==64&&a->data.alloc.height==64&&!a->data.alloc.range_end);
        a->data.alloc.offset=0x16000000;a->status=0;return 0;
    }
    if(a->data.alloc.flags==0xc000){   /* GL-E1: NVIDIA's GL image */
        assert(a->data.alloc.attr==0x22004u&&a->data.alloc.attr2==4&&a->data.alloc.size==0x4000&&a->data.alloc.memory==0x9acb);
        a->data.alloc.size=0x10000;a->data.alloc.offset=0x40000000;a->status=0;return 0;
    }
    /* R12: any other VA reservation reaches RM, which refuses what it does not allow (here: anything but the WC family) */
    if(a->data.alloc.flags==0xa0000&&!(a->data.alloc.attr==0x4a800000u&&a->data.alloc.attr2==9)){assert(a->vaspace==0x89ab&&!a->data.alloc.memory);a->status=0x1f;return 0;}
    if(a->data.alloc.flags==0xa0000){assert(a->vaspace==0x89ab&&a->data.alloc.attr==0x4a800000u&&a->data.alloc.attr2==9);a->data.alloc.memory=a->data.alloc.size==131072?0x9ac0:0x9ac1;a->data.alloc.offset=a->data.alloc.size==131072?0x8000000:0x9000000;a->status=0;return 0;}
    if(a->data.alloc.flags==0x80110){assert(a->vaspace==0x89ab&&a->data.alloc.owner==0x1234&&a->data.alloc.size==65536&&a->data.alloc.alignment==65536&&!a->data.alloc.attr&&a->data.alloc.offset==0x4000000);a->data.alloc.memory=0x9abe;a->status=0;return 0;}
    assert(a->data.alloc.owner==0x1234&&a->data.alloc.flags==0x8000&&a->data.alloc.attr==0xa000000&&a->data.alloc.size==4096);
    heap_allocs++;a->data.alloc.memory=0x9abc;a->status=0;return 0;
}
/* Stage 145 zero-copy: NVRM's SURF_VRAM grants surface 77 (client 0x5555, memory 0x6666, 0x7f0000 bytes) and refuses
 * every other surface; SURF_DIRTY answers 0. */
static int surf_share(void *p,uintptr_t c,uint32_t escape,struct nvg_surf_share *q){
    (void)p;assert(c==17&&q->version==NVG_SURF_SHARE_VERSION&&q->client==0x1234);
    if(escape==NVG_ESC_SURF_DIRTY){assert(q->surface==77&&!q->plane&&!q->block);surf_dirties++;q->status=0;return 0;}
    assert(escape==NVG_ESC_SURF_VRAM&&!q->plane&&(q->size==0x7e9000||q->size==0x4000));
    surf_grants++;
    if(q->surface!=77){q->status=0x80000003u;return 0;}
    q->source_client=0x5555;q->source_memory=0x6666;q->size=q->size==0x4000?0x10000:0x7f0000;q->block=9;q->status=0;return 0;
}
static unsigned foreign_dups;
static int dup_va(void *p,uintptr_t c,struct nvg_dup55 *q){
    if(q->source_client==0x7e57c11eu){   /* another process's client (CUDA IPC): only the destination is translated */
        (void)p;assert(c==17&&q->client==0x1235&&q->parent==0x6789&&q->object==0xbeef0400&&q->source_object==0x5c000080&&!q->flags);
        foreign_dups++;q->status=foreign_dups==1?0x1bu:0;return 0;   /* first: RM refuses (insufficient permissions) */
    }
    if(q->source_client==0x5555){
        (void)p;assert(c==17&&q->client==0x1234&&q->parent==0x6789&&q->object==0x7777&&q->source_object==0x6666&&!q->flags);
        surf_dups++;q->status=0;return 0;
    }
    (void)p;assert(c==17&&q->client==0x1235&&q->parent==0x6789&&q->object==0xbeef0300&&
        q->source_client==0x1234&&q->source_object==0x89ab&&!q->flags);
    dup_calls++;q->status=0;return 0;
}
static unsigned rm_r11_calls;
static int discovery(void *p,uintptr_t c,struct nvg_rm_control *q){
    (void)p;assert(c==17&&(q->client==0x1234||q->client==0x1235));
    {   /* R11: inputs outside the known ones reach RM, which answers NV_ERR_INVALID_ARGUMENT */
        int bad=0;
        if(q->cmd==NVG_GPU_GID_INFO&&q->size==268){const struct nvg_gid_info *g=(void*)(uintptr_t)q->params;bad=g->index||(g->flags!=NVG_GID_FLAGS_ASCII&&g->flags!=NVG_GID_FLAGS_BINARY);}
        if(q->cmd==NVG_BUS_GPU_ATOMICS&&q->size==112){const struct nvg_gpu_atomics *g=(void*)(uintptr_t)q->params;bad=g->cap_type>1||g->dbdf;}
        if(q->cmd==NVG_GRMGR_FS_INFO&&q->size==1928){const struct nvg_gr_fs_info *g=(void*)(uintptr_t)q->params;
            for(unsigned k=0;k<g->count&&k<NVG_GRMGR_FS_MAX;k++){uint16_t t=g->q[k].type;int gpc=t==2||t==3||t==4||t==10;
                if((t!=1&&t!=6&&t!=11&&!gpc)||(gpc&&g->q[k].data[0]>=32))bad=1;}}
        if(q->cmd==0x20808159u&&q->size==332){const uint32_t *w=(void*)(uintptr_t)q->params;for(unsigned k=0;k<83;k++)if(w[k]!=(k==0?2u:k==1?0x0cu:k==3?0x25u:0u))bad=1;}
        if((q->cmd==0x20808165u&&q->size==1)||((q->cmd==0x20808164u||q->cmd==0x20808163u)&&q->size==4)||((q->cmd==0x2080016cu||q->cmd==0x2080a006u)&&q->size==8)){
            uint32_t w[2]={0};memcpy(w,(void*)(uintptr_t)q->params,q->size);const unsigned char b0=*(unsigned char*)(uintptr_t)q->params;
            bad=q->cmd==0x20808165u?b0!=0:q->cmd==0x2080016cu?!(w[0]<=2&&!w[1]):q->cmd==0x2080a006u?!(!w[0]&&(w[1]==1||w[1]==2)):w[0]!=0;}
        if(bad){assert(q->object==0x789a);rm_r11_calls++;q->status=0x1f;return 0;}
    }
    if(q->cmd==0x3d0fu||q->cmd==0x3d0eu){   /* MEMACCT_GET_IMPL / GET_LIMITS(current process): RM answers */
        assert(q->client==0x1234&&q->object==0x1234);
        if(q->cmd==0x3d0eu)assert(*(int32_t*)(uintptr_t)q->params==-1);
        memacct_controls++;q->status=q->cmd==0x3d0fu?0:0x56;return 0;
    }
    if(q->cmd==0x20800abcu||q->cmd==0x00040101u){   /* R2: controls with no adapter, on RM's object name */
        assert(q->client==0x1234&&(q->cmd==0x20800abcu?q->object==0x789a:q->object==0xbee0a004u)&&q->size==12);
        uint32_t *w=(uint32_t*)(uintptr_t)q->params;assert(w[0]==0x99);w[1]=0x42;generic_controls++;q->status=0;return 0;
    }
    if(q->cmd==0x20810108u){   /* libcuda's 1376-byte BINAPI control: to RM untouched, on RM's own BINAPI object */
        const uint8_t *b=(const uint8_t*)(uintptr_t)q->params;
        assert(q->client==0x1235&&q->object==0xbee01010u&&q->size==1376&&b[0]==0x11&&b[1375]==0x22);
        ((uint8_t*)(uintptr_t)q->params)[4]=0x33;q->status=0x1f;return 0;   /* RM's own answer */
    }
    if(q->cmd==0x20810107u){   /* X5: BINAPI's 2-byte control, on RM's own BINAPI object */
        assert(q->client==0x1235&&q->object==0xbee01010u&&q->size==2&&((uint8_t*)(uintptr_t)q->params)[0]==0x5a);
        ((uint8_t*)(uintptr_t)q->params)[1]=0x77;q->status=0;return 0;
    }
    if(q->cmd==0x410118u){   /* GET_MEM_PAGE_SIZE, on the client's own physical memory only */
        if(q->object!=0x9acb){q->status=0x56;return 0;}   /* PC2: RM refuses a VA */
        assert(q->client==0x1234&&q->object==0x9acb&&q->size==8);
        *(uint64_t*)(uintptr_t)q->params=0x10000;q->status=0;return 0;
    }
    if(q->cmd==0x2080110bu){   /* X7: FIFO_DISABLE_CHANNELS with RM's names */
        const uint32_t *w=(const uint32_t*)(uintptr_t)q->params;
        assert(q->client==0x1234&&q->object==0x789a&&q->size==536&&w[1]==1&&*(const uint64_t*)(w+4)==0&&w[6]==0x1234&&(w[70]==0xbee04000u||w[70]==0xbee04001u));
        q->status=0;return 0;
    }
    if(q->cmd==0x80170du){   /* FIFO_GET_CHANNELLIST: RM's handles in, ChIDs out, 0 for an unknown handle */
        struct {uint32_t count,pad;uint64_t handles,list;} *l=(void*)(uintptr_t)q->params;
        assert(q->client==0x1234&&q->object==0x6789&&q->size==24&&l->count==2);
        const uint32_t *h=(const uint32_t*)(uintptr_t)l->handles;uint32_t *out=(uint32_t*)(uintptr_t)l->list;
        assert((h[0]==0xbee04000u||h[0]==0xbee04001u)&&!h[1]);
        out[0]=0x20+(h[0]&1);out[1]=0xffffffffu;q->status=0;return 0;
    }
    if(q->cmd==NVG_TSG_SCHEDULE){   /* libcuda's whole-TSG schedule (cuc4): RM's TSG handle, the 3 bytes as asked */
        const struct nvg_channel_schedule *p=(void*)(uintptr_t)q->params;
        assert(q->client==0x1234&&q->object==0xbee03000u&&q->size==3&&p->enable<=1&&!p->skip_submit&&!p->skip_enable);
        tsg_schedules++;q->status=0;return 0;
    }
    if(q->object==0xbee04010u){   /* the copy TSG's bare channel: only the runtime's schedule-off before its free */
        const struct nvg_channel_schedule *p=(void*)(uintptr_t)q->params;
        assert(q->client==0x1234&&q->cmd==NVG_CHANNEL_SCHEDULE&&q->size==3&&!p->enable&&!p->skip_submit&&!p->skip_enable);q->status=0;return 0;
    }
    if(q->cmd==NVG_CHANNEL_BIND||q->cmd==NVG_CHANNEL_TOKEN_INDEX||q->cmd==NVG_CHANNEL_TOKEN||q->cmd==NVG_CHANNEL_SCHEDULE||q->cmd==NVG_CHANNEL_CLASS_ENGINE){
        assert(q->client==0x1234&&(q->object==0xbee04000u||q->object==0xbee04001u));
        if(q->cmd==NVG_CHANNEL_SCHEDULE){
            const struct nvg_channel_schedule *p=(void*)(uintptr_t)q->params;
            assert(q->size==3&&p->enable<=1&&!p->skip_submit&&!p->skip_enable);channel_schedules++;
        }else if(q->cmd==NVG_CHANNEL_CLASS_ENGINE){
            struct nvg_class_engine *p=(void*)(uintptr_t)q->params;
            assert(q->size==16&&p->object>=0xbee10000u&&p->object<=0xbee1ffffu);
            p->class_id=p->object-0xbee10000u;p->engine_id=1;p->class_engine=0x123;
        }else{
            struct nvg_channel_control_word *p=(void*)(uintptr_t)q->params;
            assert(q->size==4);   /* RM checks the value and answers with a status (17-dic: nothing refused before it) */
            if(p->value!=(q->cmd==NVG_CHANNEL_TOKEN?0:q->cmd==NVG_CHANNEL_TOKEN_INDEX&&q->object==0xbee04001u?2:1)){q->status=0x1f;return 0;}
            if(q->cmd==NVG_CHANNEL_TOKEN)p->value=0xaabb;
        }
        q->status=0;return 0;
    }
    if(q->cmd==0xfe0101u){
        const unsigned char *b=(const void*)(uintptr_t)q->params;uint32_t n;memcpy(&n,b,4);
        assert(q->client==0x1234&&q->object==0xbee09000u&&q->size==229392&&n<=4096);
        for(unsigned k=0;k<4096;k++){
            const unsigned char *o=b+8+56u*k;uint32_t t,h,ph,f,kind,pad;uint64_t voff,poff,size;
            memcpy(&t,o,4);memcpy(&pad,o+4,4);assert(!pad);
            if(k>=n){for(unsigned j=0;j<56;j++)assert(!o[j]);continue;}
            memcpy(&h,o+8,4);memcpy(&pad,o+12,4);assert(!pad);memcpy(&voff,o+16,8);
            if(t==1){memcpy(&ph,o+24,4);memcpy(&pad,o+28,4);memcpy(&poff,o+32,8);memcpy(&size,o+40,8);memcpy(&f,o+48,4);memcpy(&kind,o+52,4);
                assert(h==0x9ac4&&ph==1&&!pad&&kind==(f&0x80000u?6u:0u)&&(f&0x10u)&&!(f&~0x80018u)&&!(voff&65535u)&&!(poff&65535u)&&size==0x10000);}
            else if(t==2){memcpy(&size,o+24,8);memcpy(&f,o+32,4);assert(h==0x9ac4&&!f&&size==0x10000);for(unsigned j=36;j<56;j++)assert(!o[j]);}
            else{assert(t==3||t==4);assert(!h||h<16);for(unsigned j=24;j<56;j++)assert(!o[j]);}
        }
        uint32_t done=mapper_status?1:n;memcpy((unsigned char*)(uintptr_t)q->params+229384,&done,4);
        mapper_submits++;q->status=mapper_status;return 0;
    }
    if(q->cmd==0xda0002u||q->cmd==0xda0006u){
        uint32_t *p=(void*)(uintptr_t)q->params;
        assert(q->client==0x1234&&q->object==0xbee06000u&&q->size==40&&p[0]==0xbee04000u&&p[1]==2&&p[2]==12);
        if(p[3]!=35){q->status=0x1f;return 0;}   /* RM checks the notification index (17-dic: no list of ours) */
        if(q->cmd==0xda0002u)sem_binds++;else sem_unbinds++;
        q->status=0;return 0;
    }
    if(q->cmd==0x2080200au){
        const uint32_t *v=(const void*)(uintptr_t)q->params;
        assert(q->client==0x1234&&q->object==0x789a&&q->size==8);
        if(v[0]==0x12u){assert(v[1]==UINT32_MAX);cuda_boosts++;}
        else if(v[0]==0x10u||v[0]==0){assert(!v[1]);boost_clears++;}
        else assert(v[0]==2&&v[1]==2);
        q->status=0;return 0;
    }
    if(q->cmd==0x2080220bu||q->cmd==0x2080220cu||q->cmd==0x20802210u){
        if(q->object!=0x789a){q->status=0x56;return 0;}   /* PC2: RM refuses the device */
        assert(q->object==0x789a&&!q->params&&!q->size);q->status=0;return 0;
    }
    if(q->cmd==0x801707u){
        uint32_t *p=(void*)(uintptr_t)q->params;
        assert(q->client==0x1234&&q->object==0x6789&&q->size==12&&p[0]==8&&!p[1]&&!p[2]);
        p[1]=4096;p[2]=ctxprop_calls++?0x20000:0x50000;q->status=0;return 0;
    }
    if(q->cmd==NVG_EVENT_SET_NOTIFICATION){
        const struct nvg_event_set_notification *n=(const void*)(uintptr_t)q->params;
        assert(q->client==0x1234&&q->object==0x789a&&q->size==20&&n->event==5&&n->action==2&&!n->info32);
        set_notifications++;q->status=0;return 0;
    }
    if(q->cmd==NVG_GR_CTX_BUFFER_SIZE){   /* RM's size for the channel's graphics context */
        struct {uint32_t channel,pad;uint64_t size;} *b=(void*)(uintptr_t)q->params;
        assert(q->client==0x1234&&q->object==0x789a&&q->size==16&&(b->channel==0xbee04000u||b->channel==0xbee04001u)&&!b->pad&&!b->size);
        b->size=0x2a3000u+(b->channel&1);ctxbuf_sizes++;q->status=0;return 0;
    }
    if(q->cmd==NVG_GR_PREEMPTION_MODE){
        const struct nvg_gr_preemption_mode *m=(const void*)(uintptr_t)q->params;
        assert(q->client==0x1234&&q->object==0x789a&&q->size==32&&m->flags==3&&m->gfxp==1&&m->cilp==2&&!m->route_flags&&!m->route);
        assert(m->channel==0xbee04000u||(preempt_modes&&m->channel!=0xbee04000u));
        preempt_modes++;q->status=0;return 0;
    }
    if(q->cmd==NVG_GR_LG_SECTOR_PROMOTION){
        const uint32_t *v=(const void*)(uintptr_t)q->params;
        assert(q->client==0x1234&&q->object==0xbee04000u&&q->size==4);
        if(*v>2){q->status=0x1f;return 0;}
        lg_promotions++;q->status=0;return 0;
    }
    if(q->cmd==NVG_GR_ZCULL_BIND){
        const struct nvg_zcull_bind *z=(const void*)(uintptr_t)q->params;
        assert(q->client==0x1234&&q->object==0x789a&&q->size==24&&z->client==0x1234&&!z->pad);
        assert((z->mode==2&&z->channel==0xbee04000u&&z->va==0x8000000)||(z->mode==1&&z->channel&&z->channel!=0xbee04000u&&!z->va));
        zcull_binds++;q->status=0;return 0;
    }
    if(q->cmd==0x801b02u||q->cmd==0x801c02u){
        uint8_t *p=(void*)(uintptr_t)q->params;
        assert(q->object==0x6789&&q->size==12&&!p[0]);
        p[0]=0x52;q->status=0;return 0;
    }
    if(q->cmd==0x90960101u||q->cmd==0x90960102u||q->cmd==0x90960105u){
        uint32_t *p=(void*)(uintptr_t)q->params;
        assert(q->client==0x1235&&q->object==0xbee01003u&&
               q->size==(q->cmd==0x90960101u?40:12));
        if(p[q->cmd==0x90960101u?9:2]){q->status=0x1f;return 0;}   /* PC2: RM refuses the skip flag itself */
        assert(p[q->cmd==0x90960101u?8:1]==1);
        q->status=0;return 0;
    }
    if(q->cmd==NVG_ZBC_TABLE_ENTRY){
        struct nvg_zbc_entry *z=(void*)(uintptr_t)q->params;
        if(q->object!=0xbee01003u){q->status=0x56;return 0;}
        if(z->index>15){q->status=0x1f;return 0;}   /* PC2: RM's own range check */
        assert(q->client==0x1235&&q->object==0xbee01003u&&q->size==56&&z->type==1&&z->index==3);
        z->valid=1;z->value[0]=0x12345678;q->status=0;return 0;
    }
    if(q->cmd==NVG_ZBC_TABLE_SIZE){
        struct nvg_zbc_table_size *z=(void*)(uintptr_t)q->params;
        if(q->object!=0xbee01003u){q->status=0x56;return 0;}
        if(z->type<1||z->type>3){q->status=0x1f;return 0;}   /* PC2: RM's own type check */
        assert(q->client==0x1235&&q->object==0xbee01003u&&q->size==12);
        z->start=1;z->end=15;q->status=0;return 0;
    }
    if(q->cmd==NVG_ENGINE_PARTNERS){struct nvg_engine_partners *p=(void*)(uintptr_t)q->params;assert(q->object==0x789a&&q->size==144&&p->engine==1&&p->cls==0xca6f&&!p->count);p->count=1;p->ids[0]=2;q->status=0;return 0;}
    if(q->cmd==NVG_CE_CAPS_V2){struct nvg_ce_caps_v2 *p=(void*)(uintptr_t)q->params;assert(q->object==0x789a&&p->engine==2&&!p->caps[0]);p->caps[0]=0x34;q->status=0;return 0;}
    if(q->cmd==NVG_CE_PCE_MASK){struct nvg_ce_pce_mask *p=(void*)(uintptr_t)q->params;assert(q->object==0x789a&&p->engine==2&&!p->mask);p->mask=3;q->status=0;return 0;}
    if(q->cmd==NVG_VIDMEM_PERSISTENCE){assert(q->object==0x789a&&q->size==1);*(uint8_t*)(uintptr_t)q->params=1;q->status=0;return 0;}
    if(q->cmd==NVG_ADDR_SPACE_TYPE){
        assert((q->client==0x1235||q->client==0x1234)&&q->object==q->client&&q->size==12);
        struct nvg_addr_space *a=(void*)(uintptr_t)q->params;
        assert((a->object==(q->client==0x1235?0xbee01000u:0xbee02000u)||(q->client==0x1234&&a->object==0xbee01000u))&&!a->type);a->type=3;q->status=0;return 0;
    }
    if(q->cmd==NVG_GSYNC_ATTACHED_IDS){
        assert(q->client==q->object&&q->size==16);
        struct nvg_gsync_ids *g=(void*)(uintptr_t)q->params;
        for(unsigned k=0;k<4;k++){assert(!g->ids[k]);g->ids[k]=UINT32_MAX;}
        q->status=0;return 0;
    }
    if(q->cmd==0xcb330101u){assert(q->object==0xbee0cc00u&&q->size==6);uint8_t *c=(void*)(uintptr_t)q->params;for(int k=0;k<6;k++)assert(!c[k]);c[1]=0;c[3]=0;q->status=0;return 0;}
    if(q->cmd==0xcb330104u){assert(q->object==0xbee0cc00u&&q->size==1);*(uint8_t*)(uintptr_t)q->params=1;q->status=0;return 0;}
    if(q->cmd==NVG_CLIENT_INHERITED_SHARE){
        assert(q->client==q->object&&q->size==12);
        struct nvg_share_policy *p=(void*)(uintptr_t)q->params;
        assert(p->type==4&&(p->access_mask==1||p->access_mask==4)&&(!p->action||p->action==4)&&p->target==q->client);q->status=0;return 0;
    }
    if(q->cmd==NVG_SYSTEM_BUILD_VERSION_V2){
        assert(q->client==q->object&&q->size==1032);
        struct nvg_build_version_v2 *v=(void*)(uintptr_t)q->params;
        assert(!v->driver_version[0]&&!v->changelist);
        strcpy(v->driver_version,"620.70.06");strcpy(v->version,"rel/gpu_drv/r620/fixture-620.70.06");
        strcpy(v->branch,"r620");strcpy(v->title,"fixture title");v->changelist=7;v->official_changelist=9;
        q->status=0;return 0;
    }
    if(q->cmd==NVG_GPU_MEMOP_ENABLE){
        assert(q->client==q->object&&q->size==4&&!*(uint32_t*)(uintptr_t)q->params);
        *(uint32_t*)(uintptr_t)q->params=boost_foreign?3:1;q->status=0;return 0;
    }
    if(q->cmd==NVG_SYNC_BOOST_GROUP_INFO){
        assert(q->client==q->object&&q->size==2244);
        struct nvg_sync_boost_info *b=(void*)(uintptr_t)q->params;
        assert(!b->count);
        if(boost_foreign){b->count=1;b->groups[0].gpus=1;b->groups[0].ids[0]=0xdead;}
        q->status=0;return 0;
    }
    if(q->cmd==NVG_SYSTEM_FEATURES){
        assert(q->client==q->object&&q->size==4&&!*(uint32_t*)(uintptr_t)q->params);
        *(uint32_t*)(uintptr_t)q->params=0x5;q->status=0;return 0;
    }
    if(q->cmd==NVG_SYSTEM_P2P_CAPS_MATRIX){   /* only our GPU against itself reaches RM, the rest zero */
        uint32_t *p=(void*)(uintptr_t)q->params;assert(q->client==q->object&&q->size==1352);
        assert(p[0]==1&&p[1]<=1&&p[2]==0x100&&p[10]==(p[1]?0x100u:0u));
        for(unsigned k=3;k<338;k++)if(k!=10)assert(!p[k]);
        p[18]=0x1;p[18+64]=0x3;q->status=0;return 0;
    }
    if(q->cmd==NVG_SYSTEM_CPU_INFO){
        assert(q->client==q->object&&q->size==108);
        struct nvg_cpu_info *p=(void*)(uintptr_t)q->params;
        assert(!p->logical&&!p->physical);p->logical=12;p->physical=6;
        memcpy(p->name,"fixture CPU",12);p->cores=6;q->status=0;return 0;
    }
    if(q->client==0x1235&&(q->cmd==NVG_BUS_INFO_V2||q->cmd==NVG_FB_INFO_V2||
        q->cmd==NVG_SUB_GR_INFO||q->cmd==NVG_ECC_STATUS||q->cmd==NVG_ZCULL_INFO||
        q->cmd==NVG_GLOBAL_SM_ORDER||q->cmd==NVG_DISPLAY_CAPS||q->cmd==NVG_TIMER_TIME||q->cmd==NVG_GR_GPC_MASK||q->cmd==NVG_GR_TPC_MASK||q->cmd==NVG_SUB_GR_CAPS_V2||q->cmd==NVG_CE_LCE_SHIM_INFO||q->cmd==NVG_GR_SM_ISSUE_RATE||q->cmd==NVG_GRMGR_FS_INFO)){
        assert(q->object==(q->cmd==NVG_DISPLAY_CAPS?0x9abd:0x789a));
        q->status=0;
        if(q->cmd==NVG_BUS_INFO_V2){
            struct nvg_bus_info_v2 *b=(void*)(uintptr_t)q->params;
            assert(q->size==420&&b->count==2&&b->entries[0].index==3&&b->entries[1].index==0x33&&!b->entries[0].data);
            b->entries[0].data=7;
        }else if(q->cmd==NVG_FB_INFO_V2){
            struct nvg_fb_info *b=(void*)(uintptr_t)q->params;
            assert(q->size==sizeof(*b)&&b->count==2&&b->entries[0].index==8&&b->entries[1].index==0x44);
            b->entries[0].data=8192;b->entries[1].data=1024;
        }else if(q->cmd==NVG_SUB_GR_INFO){
            struct nvg_sub_gr_info *b=(void*)(uintptr_t)q->params;
            assert(q->size==32&&b->count==2&&!b->route.flags&&!b->route.route);
            struct nvg_info_pair *p=(void*)(uintptr_t)b->pointer;
            assert(p[0].index==12&&p[1].index==34&&!p[0].data);p[0].data=0x120;
        }else if(q->cmd==NVG_ECC_STATUS){
            struct nvg_ecc_status *b=(void*)(uintptr_t)q->params;
            assert(q->size==1824&&!b->flags&&!b->route.flags);q->status=0x56;
        }else if(q->cmd==NVG_GLOBAL_SM_ORDER){
            struct nvg_sm_order *b=(void*)(uintptr_t)q->params;
            assert(q->size==10264&&!b->num_sm&&!b->route.flags);b->num_sm=24;b->num_tpc=12;
        }else if(q->cmd==NVG_GRMGR_FS_INFO){
            struct nvg_gr_fs_info *b=(void*)(uintptr_t)q->params;
            assert(q->size==1928&&b->count==3&&b->q[0].type==1&&!b->q[0].data[0]&&b->q[1].type==3&&b->q[1].data[0]==2&&
                   !b->q[1].data[1]&&b->q[2].type==11&&!b->q[3].type&&!b->reserved[0]);
            b->q[0].data[0]=4;b->q[1].data[1]=0xf;b->q[1].data[2]=0x99;b->q[2].data[0]=1;b->q[2].status=0x56;b->q[5].data[0]=7;
        }else if(q->cmd==NVG_GR_SM_ISSUE_RATE){
            struct nvg_sm_issue_rate *b=(void*)(uintptr_t)q->params;
            assert(q->size==32&&!b->route.flags&&!b->rate[0]);b->rate[2]=sm_rate_value;b->pad[0]=0x99;
        }else if(q->cmd==NVG_CE_LCE_SHIM_INFO){
            struct nvg_lce_shim *b=(void*)(uintptr_t)q->params;
            assert(q->size==12&&b->engine==0x34&&!b->shim&&!b->local);b->shim=1;b->local=2;
        }else if(q->cmd==NVG_SUB_GR_CAPS_V2){
            struct nvg_gr_caps_v2 *b=(void*)(uintptr_t)q->params;
            assert(q->size==48&&!b->caps[0]&&!b->caps[22]&&!b->populated&&!b->route.flags);
            b->caps[0]=0x42;b->caps[22]=0x7;b->populated=1;b->pad2[3]=0x99;
        }else if(q->cmd==NVG_GR_TPC_MASK){
            struct nvg_tpc_mask *b=(void*)(uintptr_t)q->params;
            assert(q->size==24&&b->gpc==1&&!b->mask&&!b->route.flags&&!b->route.route);b->mask=0xf;
        }else if(q->cmd==NVG_GR_GPC_MASK){
            struct nvg_gpc_mask *b=(void*)(uintptr_t)q->params;
            assert(q->size==24&&!b->mask&&!b->route.flags&&!b->route.route&&!b->pad);b->mask=0x3;b->pad=0x99;
        }else if(q->cmd==NVG_ZCULL_INFO){
            assert(q->size==40);((uint32_t*)(uintptr_t)q->params)[0]=32;
        }else if(q->cmd==NVG_DISPLAY_CAPS){
            assert(q->size==2);((uint8_t*)(uintptr_t)q->params)[0]=3;
        }else{
            assert(q->size==8);*(uint64_t*)(uintptr_t)q->params=123456;
        }
        return 0;
    }
    if(q->cmd==NVG_HOST_CAPS_V2){
        assert(q->client==0x1235&&q->object==0x6789&&q->size==3);
        uint8_t *t=(void*)(uintptr_t)q->params;assert(!t[0]&&!t[1]&&!t[2]);t[0]=0x21;t[2]=0x04;q->status=0;return 0;
    }
    if(q->cmd==NVG_DMA_CAPS||q->cmd==NVG_DMA_VA_CAPS||q->cmd==0x801307u||
       q->cmd==0x801713u||q->cmd==NVG_GR_CAPS_LEGACY||q->cmd==NVG_GR_INFO_LEGACY){
        assert(q->client==0x1235&&q->object==0x6789);
        if(q->cmd==NVG_DMA_CAPS){
            struct nvg_dma_caps *p=(void*)(uintptr_t)q->params;
            assert(q->size==12&&p->count==8&&!p->caps[0]);p->caps[0]=0x14;
        }else if(q->cmd==NVG_DMA_VA_CAPS){
            struct nvg_va_caps *p=(void*)(uintptr_t)q->params;
            assert(q->size==192&&(p->vaspace==0xbeef0300||!p->vaspace)&&!p->va_bits);
            p->va_bits=57;p->formats=2;p->range_lo=0x100000;
        }else if(q->cmd==0x801307u||q->cmd==0x801713u){
            assert(q->size==(q->cmd==0x801307u?3:2));
            unsigned char *p=(void*)(uintptr_t)q->params;assert(!p[0]);p[0]=0x31;
        }else{
            struct nvg_count_pointer *p=(void*)(uintptr_t)q->params;
            assert(q->size==16&&p->pointer&&!p->pad);
            if(q->cmd==NVG_GR_CAPS_LEGACY){
                assert(p->count==23);((uint8_t*)(uintptr_t)p->pointer)[0]=0x42;
            }else{
                assert(p->count==2);struct nvg_info_pair *x=(void*)(uintptr_t)p->pointer;
                assert(x[0].index==12&&x[1].index==34&&!x[0].data&&!x[1].data);
                x[0].data=0x120;x[1].data=24;
            }
        }
        q->status=0;return 0;
    }
    if(q->cmd==NVG_BUS_GPU_ATOMICS){
        assert(q->client==0x1235&&q->object==0x789a&&q->size==112);
        struct nvg_gpu_atomics *g=(void*)(uintptr_t)q->params;
        assert(g->cap_type<=1&&!g->dbdf);
        g->op[0].supported=1;g->op[0].pad[1]=0x77;g->op[0].attributes=0x19;q->status=0;return 0;
    }
    if(q->cmd==NVG_GPU_GID_INFO){
        if(q->object!=0x789a){q->status=0x56;return 0;}   /* PC2: RM refuses the device */
        assert(q->client==0x1235&&q->object==0x789a&&q->size==268);
        struct nvg_gid_info *g=(void*)(uintptr_t)q->params;
        assert(!g->index&&g->flags==NVG_GID_FLAGS_BINARY);
        memset(g->data,0x5a,16);g->length=16;q->status=0;return 0;
    }
    if(q->cmd==NVG_GPU_INFO_V2){
        assert(q->client==0x1235&&q->object==0x789a&&q->size==588);
        struct nvg_gpu_info_v2 *p=(void*)(uintptr_t)q->params;
        if(p->entries[1].index==73){info_v2_calls++;q->status=0x1f;return 0;}   /* PC2: RM's own check of an index */
        assert(p->count==2&&p->entries[0].index==0x2c&&p->entries[1].index==0x3d);
        p->entries[0].data=0x120;p->entries[1].data=0;p->entries[1].index|=0x80000000u;
        info_v2_calls++;q->status=0;return 0;
    }
    if(q->cmd==NVG_GPU_UUID_FROM_ID){
        assert(q->client==q->object&&q->size==268);
        struct nvg_gpu_uuid *u=(void*)(uintptr_t)q->params;
        assert(u->gpu_id==0x100&&u->flags==2&&!u->length);
        memset(u->uuid,0x5a,16);u->length=16;q->status=0;return 0;
    }
    if(q->cmd==NVG_EXPORT_OBJECT_FD){
        assert(q->client==0x1234&&q->object==0x1234&&q->size==24&&!q->flags);
        const struct nvg_export_fd *x=(void*)(uintptr_t)q->params;
        assert(x->type==1&&x->device==0x6789&&x->parent==0x6789&&x->object==0x9abc&&x->fd==117&&!x->flags);
        export_calls++;q->status=export_calls==1?0x57:0;return 0;
    }
    if(q->cmd==0x20803601u){
        assert(q->object==0x789a&&q->size==72);
        unsigned char *p=(void*)(uintptr_t)q->params;
        /* PC2: inputs reach RM unzeroed */
        p[0]=1;p[4]=1;p[5]=1;memcpy(p+6,"620.70.06",10);p[71]=0x99;if(gsp_unterminated)memset(p+6,'x',64);
        queries++;q->status=0;return 0;
    }
    if(q->cmd==0x20808159u){
        assert(q->object==0x789a&&q->size==332);
        unsigned char *p=(void*)(uintptr_t)q->params;
        uint32_t w[83];memcpy(w,p,sizeof(w));
        for(unsigned k=0;k<83;k++)assert(w[k]==(k==0?2u:k==1?0x0cu:k==3?0x25u:0u));
        if(gsp_unterminated==2){w[3]=0x26;}else{w[2]=7;w[4]=1;w[60]=0x99;}
        memcpy(p,w,sizeof(w));queries++;q->status=gsp_unterminated==1?0x1f:0;return 0;
    }
    if(q->cmd==0x20808165u||q->cmd==0x20808163u||q->cmd==0x20808164u||q->cmd==0x2080016cu||q->cmd==0x2080a006u){
        unsigned char *p=(void*)(uintptr_t)q->params;uint32_t w[2]={0};
        assert(q->object==0x789a&&!q->flags&&q->size==(q->cmd==0x20808165u?1u:q->cmd==0x20808163u||q->cmd==0x20808164u?4u:8u));
        if(q->cmd==0x20808165u)p[0]=gsp_unterminated==2?2:1;
        else if(q->cmd==0x2080016cu){memcpy(w,p,8);assert(w[0]<=2&&!w[1]);w[1]=gsp_unterminated==2?101:100;memcpy(p,w,8);}
        queries++;q->status=gsp_unterminated==1?0x1f:0;return 0;
    }
    if(q->cmd==0x20800131u){
        assert(q->object==0x789a&&q->size==4);
        *(uint32_t*)(uintptr_t)q->params=gsp_unterminated?4:0;queries++;q->status=0;return 0;
    }
    if(q->cmd==0x2080019fu||q->cmd==0x208001a3u||q->cmd==0x2080182bu){   /* cuc10's output-only blocks */
        const uint32_t n=q->cmd==0x2080019fu?688:q->cmd==0x208001a3u?320:28;
        assert(q->object==0x789a&&q->size==n);
        unsigned char *p=(void*)(uintptr_t)q->params;
        /* PC2: inputs reach RM unzeroed */
        p[0]=0x2a;p[n-1]=0x2b;queries++;q->status=0;return 0;
    }
    if(q->cmd==0x20800111u){
        assert(q->object==0x789a&&q->size==64);
        unsigned char *p=(void*)(uintptr_t)q->params;
        /* PC2: inputs reach RM unzeroed */
        memcpy(p,"GB207",6);p[63]=0x77;if(gsp_unterminated)memset(p,'x',64);
        queries++;q->status=0;return 0;
    }
    if(q->cmd==0x20802a0au){
        assert(q->object==0x789a&&q->size==136);
        unsigned char *p=(void*)(uintptr_t)q->params;
        /* PC2: inputs reach RM unzeroed */
        p[0]=0x13;uint64_t present=0x3ff;memcpy(p+128,&present,8);queries++;q->status=0;return 0;
    }
    if(q->cmd==0x20801803u){
        assert(q->object==0x789a&&q->size==200);
        unsigned char *p=(void*)(uintptr_t)q->params;
        /* PC2: inputs reach RM unzeroed */
        uint32_t bars=bar_info_bars;memcpy(p,&bars,4);memset(p+4,0xcc,4);
        uint64_t bar0=16u<<20,bar1=256u<<20;memcpy(p+16,&bar0,8);memcpy(p+40,&bar1,8);
        memset(p+8+24*2,0xdd,24);queries++;q->status=0;return 0;
    }
    if(q->cmd==0x20800145u||q->cmd==0x20800146u){   /* compute-mode reservation: no parameters */
        if(q->object!=0x789a){q->status=0x56;return 0;}
        assert(q->object==0x789a&&!q->size&&!q->params&&!q->flags);
        if(q->cmd==0x20800145u){q->status=reservation_held?0x1fu:0;reservation_held=1;}
        else{q->status=reservation_held?0:0x1fu;reservation_held=0;}
        queries++;return 0;
    }
    if(q->cmd==0x00800280u||q->cmd==0x00800289u||q->cmd==0x20800142u||
       q->cmd==0x20800119u||q->cmd==0x20801801u||q->cmd==0x20801315u||q->cmd==0x20801352u){
        int device=q->cmd==0x00800280u||q->cmd==0x00800289u;
        if(q->object!=(device?0x6789u:0x789au)){q->status=0x56;return 0;}   /* PC2: RM refuses the wrong object */
        unsigned size=q->cmd==0x00800289u?8:q->cmd==0x20801352u?32:
            (q->cmd==0x20801801u||q->cmd==0x20801315u)?16:4;
        assert(q->size==size);
        unsigned char *p=(void*)(uintptr_t)q->params;
        (void)p;   /* PC2: the guest's input bytes reach RM as they are */
        uint32_t value=q->cmd==0x00800280u?1:q->cmd==0x20800142u?0x100:0;
        memcpy(p,&value,sizeof(value));queries++;q->status=0;return 0;
    }
    if(q->cmd==NVG_ARCH_INFO){
        assert(q->object==0x789a&&q->size==16);
        struct nvg_arch_info *x=(void*)(uintptr_t)q->params;
        assert(!x->architecture&&!x->implementation&&!x->revision);
        x->architecture=0x190;x->implementation=7;queries++;q->status=0;return 0;
    }
    if(q->cmd==NVG_GPU_NAME){
        assert(q->object==0x789a&&q->size==sizeof(struct nvg_gpu_name));
        struct nvg_gpu_name *x=(void*)(uintptr_t)q->params;
        assert(!x->flags);memcpy(x->name,"fixture GPU",12);queries++;q->status=0;return 0;
    }
    if(q->cmd==NVG_FB_INFO_V2){
        assert(q->object==0x789a&&q->size==sizeof(struct nvg_fb_info));
        struct nvg_fb_info *x=(void*)(uintptr_t)q->params;
        if(x->count==3){assert(x->entries[0].index==0x1a&&x->entries[1].index==0x22&&x->entries[2].index==0x23);
            x->entries[0].data=0x3f;x->entries[1].data=6;x->entries[2].data=24;queries++;q->status=0;return 0;}
        if(x->count==7){static const uint32_t want[7]={0xb,0x19,0x1b,0x18,0xd,0x17,0x8};
            for(unsigned k=0;k<7;k++){assert(x->entries[k].index==want[k]&&!x->entries[k].data);x->entries[k].data=k+1;}
            queries++;q->status=0;return 0;}
        if(x->count==2){assert(x->entries[0].index==0x10&&x->entries[1].index==0x3b);   /* PC2: the guest's data words reach RM, which overwrites them */
            x->entries[0].data=0x4000;x->entries[1].data=0xffffffffu;queries++;q->status=0;return 0;}
        /* PC2: an index the RM does not know reaches it and it answers INVALID_ARGUMENT, as fbGetInfo does */
        if(x->count==1&&x->entries[0].index==0xffffffffu){queries++;q->status=0x1f;return 0;}
        assert(x->count==1&&x->entries[0].index==5);queries++;q->status=0;return 0;
    }
    if(q->cmd==NVG_ENGINE_LIST){
        assert(q->object==0x789a&&q->size==sizeof(struct nvg_engine_list));
        struct nvg_engine_list *x=(void*)(uintptr_t)q->params;
        x->count=2;x->ids[0]=NVG_ENGINE_GRAPHICS;x->ids[1]=0xd;queries++;   /* COPY4, as the 5050 lists */q->status=0;return 0;
    }
    if(q->cmd==NVG_CLASS_LIST){
        if(q->object!=0x6789){q->status=0x56;return 0;}   /* PC2: a device control on another object, RM's NOT_SUPPORTED */
        assert(q->object==0x6789&&q->size==sizeof(struct nvg_class_list));
        struct nvg_class_list *x=(void*)(uintptr_t)q->params;
        x->count=12;x->ids[0]=NVG_RM_SUBDEVICE;x->ids[1]=NVG_RM_TSG;x->ids[2]=NVG_RM_CTXSHARE;x->ids[3]=NVG_RM_GPFIFO;x->ids[4]=NVG_RM_COPY;x->ids[5]=NVG_RM_2D;x->ids[6]=NVG_RM_3D;x->ids[7]=NVG_RM_COMPUTE;x->ids[8]=0x9072u;x->ids[9]=0xcd40u;x->ids[10]=NVG_RM_NVDEC;x->ids[11]=NVG_RM_NVENC;queries++;q->status=0;return 0;
    }
    assert(q->object==q->client);
    if(q->cmd==NVG_GPU_PROBED_IDS){
        struct nvg_gpu_probed_ids *a=(void*)(uintptr_t)q->params;
        assert(q->size==sizeof(*a));
        memset(a->ids,0xff,sizeof(a->ids));memset(a->excluded,0xff,sizeof(a->excluded));a->ids[0]=0x100;
    }else if(q->cmd==NVG_GPU_ATTACHED_IDS){
        struct nvg_gpu_attached_ids *a=(void*)(uintptr_t)q->params;
        assert(q->size==sizeof(*a));memset(a->ids,0xff,sizeof(a->ids));
        if(attached_present)a->ids[0]=0x100;
    }else if(q->cmd==NVG_GPU_ID_INFO){
        struct nvg_gpu_info *a=(void*)(uintptr_t)q->params;
        assert(q->size==32&&a->gpu_id==0x100);
        a->numa=numa_node;
    }else if(q->cmd==NVG_GPU_DETACH_IDS){
        assert(q->size==128);
        struct nvg_gpu_attached_ids *a=(void*)(uintptr_t)q->params;
        assert(a->ids[0]==0x100&&a->ids[1]==UINT32_MAX);
    }else{
        assert(q->cmd==NVG_GPU_ATTACH_IDS&&q->size==132);
        struct nvg_gpu_attach_ids *a=(void*)(uintptr_t)q->params;
        assert(a->ids[0]==0x100&&a->ids[1]==UINT32_MAX);a->failed_id=UINT32_MAX;
    }
    q->status=0;return 0;
}
static unsigned os_event_calls,event_waits;static uint32_t event_count;
static int fake_os_event(void *p,uintptr_t c,uint32_t cmd,struct nvg_os_event *a){
    (void)p;
    assert((cmd==0xceu||cmd==0xcfu)&&a->client==0x1234&&a->device==0x6789&&a->fd==(uint32_t)c+100&&a->status==UINT32_MAX);
    if(cmd==0xceu)last_event_identity=a->fd;
    os_event_calls++;a->status=0;return 0;
}
/* Stand-in for selector 6: one RM event arrives during each bounded sleep. */
/* fake_event_reason 5 (CAPPED) or 7 (SPURIOUS): the bounded wait returns at
 * once with no count change, as reference-driver does when it cannot sleep. */
static unsigned fake_event_reason;
static int fake_event_wait(void *p,uintptr_t c,uint32_t seen,uint32_t us,uint64_t *out){
    (void)p;(void)c;assert(us<=100000);
    event_waits++;
    if(us&&fake_event_reason){*out=event_count|((uint64_t)fake_event_reason<<32);return 0;}
    if(us&&seen==event_count)event_count++;
    *out=event_count|((uint64_t)(us?3:1)<<32);return 0;
}
static int64_t fixture_now_us(void){struct timespec t;assert(!clock_gettime(CLOCK_MONOTONIC,&t));return (int64_t)t.tv_sec*1000000+t.tv_nsec/1000;}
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
    for(mode=0;mode<2;mode++){
        calls=closes=roots=freed=devices=devices_freed=subs=subs_freed=vas=vas_freed=queries=heap_allocs=heap_frees=xvas=xvas_freed=reserves=reserves_freed=reserve_bad=0;
        assert(!nvg_vfd_init_roots(&ops,NULL,NULL,card,dev,idx,reg,alloc,release));
        assert(!nvg_vfd_enable_root_discovery(discovery));
        assert(!nvg_vfd_enable_heap(heap));
        assert(!nvg_vfd_enable_worker_dma(worker_bind,worker_unbind));
        assert(!nvg_vfd_enable_va_dup(dup_va));
        assert(!nvg_vfd_enable_surface_share(surf_share));
        surf_grants=surf_dirties=surf_dups=0;
        dup_calls=dup_freed=extra_freed=extra_device_freed=export_calls=legacy_allocs=legacy_frees=display_allocs=display_frees=extra_sub_freed=info_v2_calls=0;
        int c=nvg_guest_open("/dev/nvidiactl",2,0),d=nvg_guest_open("/dev/nvidia0",2,0);
        assert(c>=3&&d>=3);
        struct nvg_rm_register x={.ctl_fd=c};
        assert(nvg_guest_ioctl_abi(d,NVG_IOCTL_REGISTER_FD,&x)==-1&&*e==22&&!calls);
        struct nvg_rm_card physical={0};assert(!nvg_guest_card(c,&physical,1));
        struct nvg_rm_alloc64 a={.cls=NVG_ROOT_LEGACY};
        assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&a)&&!a.status&&a.object==0x1234&&roots==1);
        assert(nvg_guest_ioctl_abi(d,NVG_IOCTL_REGISTER_FD,&x)==-1&&*e==22&&!calls);
        struct nvg_gpu_probed_ids ids={0};
        struct nvg_rm_control q={.client=a.object,.object=a.object,.cmd=NVG_GPU_PROBED_IDS,.params=(uintptr_t)&ids,.size=sizeof(ids)};
        assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status);
        struct nvg_gpu_attach_ids at={0};at.ids[0]=0x100;at.ids[1]=UINT32_MAX;
        q.cmd=NVG_GPU_ATTACH_IDS;q.params=(uintptr_t)&at;q.size=sizeof(at);
        assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status);
        struct {uint64_t pre;struct nvg_numa_info data;uint64_t post;} n={.pre=123,.post=456};
        memset(&n.data,0xa5,sizeof(n.data));n.data.count=64;
        struct nvg_numa_info old=n.data;
        assert(nvg_guest_ioctl_abi(d,NVG_IOCTL_NUMA_INFO,&n.data)==-1&&*e==22&&!memcmp(&old,&n.data,sizeof(old)));
        int alias=nvg_guest_dup(c,3,0);assert(alias>=3);
        x.ctl_fd=alias;
        assert(nvg_guest_ioctl_abi(d,NVG_IOCTL_REGISTER_FD,&x)==(mode?-1:0)&&calls==1&&x.ctl_fd==alias);
        if(mode)assert(*e==5);
        assert(nvg_guest_ioctl_abi(d,NVG_IOCTL_REGISTER_FD,&x)==-1&&*e==16&&calls==1);
        assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_NUMA_INFO,&n.data)==-1&&*e==25);
        assert(nvg_guest_ioctl_abi(d,NVG_IOCTL_NUMA_INFO,(struct nvg_numa_info*)NULL)==-1&&*e==14);
        assert(nvg_guest_ioctl_abi(d,NVG_IOCTL_NUMA_INFO,&n.data)==-1&&*e==(mode?22:95));
        assert(!memcmp(&old,&n.data,sizeof(old)));
        struct nvg_gpu_info info={.gpu_id=0x100};
        q.cmd=NVG_GPU_ID_INFO;q.params=(uintptr_t)&info;q.size=sizeof(info);
        numa_node=0;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status);
        assert(nvg_guest_ioctl_abi(d,NVG_IOCTL_NUMA_INFO,&n.data)==-1&&*e==(mode?22:95));
        assert(!memcmp(&old,&n.data,sizeof(old)));
        numa_node=-1;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status);
        if(mode){
            assert(nvg_guest_ioctl_abi(d,NVG_IOCTL_NUMA_INFO,&n.data)==-1&&*e==22);
            assert(!memcmp(&old,&n.data,sizeof(old)));
        }else{
            n.data.count=65;old=n.data;
            assert(nvg_guest_ioctl_abi(d,NVG_IOCTL_NUMA_INFO,&n.data)==-1&&*e==22&&!memcmp(&old,&n.data,sizeof(old)));
            n.data.count=64;
            assert(!nvg_guest_ioctl_abi(d,NVG_IOCTL_NUMA_INFO,&n.data));
            struct nvg_numa_info expected={.nid=-1};
            assert(!memcmp(&expected,&n.data,sizeof(expected))&&n.pre==123&&n.post==456);
            struct nvg_device_params dp={.device=0,.share=a.object,.flags=4};
            struct nvg_rm_alloc dc={.root=a.object,.parent=a.object,.object=0xfade0001,
                .cls=NVG_RM_DEVICE,.params=(uintptr_t)&dp,.size=sizeof(dp)};
            dp.flags=8;assert(!nvg_guest_root_alloc(c,&dc)&&dc.status==0x1f&&!devices);dc.status=0;
            dp.flags=4;
#ifdef __APPLE__
            struct nvg_rm_alloc64 da={.root=a.object,.parent=a.object,.object=dc.object,
                .cls=NVG_RM_DEVICE,.params=(uintptr_t)&dp};
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&da)&&!da.status&&da.object==dc.object);
#else
            assert(!nvg_guest_root_alloc(c,&dc)&&!dc.status&&dc.object==0xfade0001);
#endif
            assert(devices==1);
            struct nvg_subdevice_params sp={.subdevice=1};
            struct nvg_rm_alloc sc={.root=a.object,.parent=dc.object,.object=0xfade0002,
                .cls=NVG_RM_SUBDEVICE,.params=(uintptr_t)&sp,.size=sizeof(sp)};
            assert(nvg_guest_root_alloc(c,&sc)==-1&&*e==22&&!subs);
            sp.subdevice=0;
            sc.parent=0x6789;
            assert(nvg_guest_root_alloc(c,&sc)==-1&&*e==22&&!subs);
            sc.parent=dc.object;
#ifdef __APPLE__
            struct nvg_rm_alloc64 sa={.root=a.object,.parent=dc.object,.object=sc.object,
                .cls=NVG_RM_SUBDEVICE,.params=(uintptr_t)&sp};
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&sa)&&!sa.status&&sa.object==sc.object);
#else
            assert(!nvg_guest_root_alloc(c,&sc)&&!sc.status);
#endif
            assert(subs==1);
            struct nvg_arch_info arch={0};
            struct nvg_rm_control cq={.client=a.object,.object=sc.object,.cmd=NVG_ARCH_INFO,
                .params=(uintptr_t)&arch,.size=sizeof(arch)};
            cq.object=0x789a;
            assert(nvg_guest_gpu_info(c,&cq)==-1&&*e==22&&!queries);
            cq.object=sc.object;cq.size=15;
            assert(nvg_guest_gpu_info(c,&cq)==-1&&*e==95&&!queries);
            cq.size=sizeof(arch);
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&arch.architecture==0x190&&queries==1);
            struct nvg_gpu_name nm={0};
            cq.cmd=NVG_GPU_NAME;cq.params=(uintptr_t)&nm;cq.size=sizeof(nm);
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&!strcmp(nm.name,"fixture GPU"));
            struct nvg_fb_info fb={.count=1};fb.entries[0].index=0xffffffffu;
            cq.cmd=NVG_FB_INFO_V2;cq.params=(uintptr_t)&fb;cq.size=sizeof(fb);
            assert(!nvg_guest_gpu_info(c,&cq)&&cq.status==0x1f&&queries==3);queries=2;   /* PC2: the RM refuses it */
            fb.entries[0].index=5;
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&queries==3);
            fb.count=2;fb.entries[0].index=0x10;fb.entries[1].index=0x3b;fb.entries[0].data=0x77;
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&queries==4&&
                   fb.entries[0].data==0x4000&&fb.entries[1].data==0xffffffffu);
            {static const uint32_t want[7]={0xb,0x19,0x1b,0x18,0xd,0x17,0x8};
             fb.count=7;for(unsigned k=0;k<7;k++){fb.entries[k].index=want[k];fb.entries[k].data=0;}
             assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&queries==5&&fb.entries[6].data==7&&fb.entries[1].index==0x19);}
            fb.count=3;fb.entries[0].index=0x1a;fb.entries[1].index=0x22;fb.entries[2].index=0x23;
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&fb.entries[0].data==0x3f&&fb.entries[2].data==24);
            queries=3;
            struct nvg_engine_list el={0};
            cq.cmd=NVG_ENGINE_LIST;cq.params=(uintptr_t)&el;cq.size=sizeof(el);
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&el.count==2);
            struct nvg_class_list classes={0};
            cq.cmd=NVG_CLASS_LIST;cq.params=(uintptr_t)&classes;cq.size=sizeof(classes);
            assert(nvg_guest_gpu_info(c,&cq)==-1&&*e==22&&queries==4);
            cq.object=dc.object;
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&classes.count==12&&queries==5);
            const uint32_t cmds[]={0x00800280u,0x00800289u,0x20800142u,0x20800119u,0x20801801u,0x20801315u,0x20801352u};
            const uint32_t sizes[]={4,8,4,4,16,16,32};
            uint64_t payload[4];
            for(unsigned k=0;k<7;k++){
                memset(payload,0xff,sizeof(payload));
                cq.cmd=cmds[k];cq.size=sizes[k];cq.params=(uintptr_t)payload;
                cq.object=k<2?sc.object:dc.object;
                assert(!nvg_guest_gpu_info(c,&cq)&&cq.status==0x56&&queries==5+k);
                cq.object=k<2?dc.object:sc.object;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&queries==6+k);
            }
            assert(queries==12);
            {   /* GPU_ACQUIRE/RELEASE_COMPUTE_MODE_RESERVATION: paramless, own Subdevice only, RM status unchanged */
                unsigned before=queries;
                cq.cmd=0x20800145u;cq.size=0;cq.params=0;cq.object=sc.object;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&reservation_held&&queries==before+1);
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&cq.status==0x1f&&queries==before+2);
                cq.object=dc.object;assert(!nvg_guest_gpu_info(c,&cq)&&cq.status==0x56&&queries==before+2);
                cq.object=sc.object;cq.size=4;cq.params=(uintptr_t)payload;
                assert(nvg_guest_gpu_info(c,&cq)==-1&&*e==95&&queries==before+2);
                cq.size=0;assert(nvg_guest_gpu_info(c,&cq)==-1&&*e==95&&queries==before+2);
                cq.params=0;cq.cmd=0x20800146u;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&!reservation_held&&queries==before+3);
                queries=before;
            }
            {   /* BUS_GET_PCI_BAR_INFO: output only; RM's pad and entries past the count are not passed on */
                unsigned char bars[200];memset(bars,0xee,sizeof(bars));
                cq.cmd=0x20801803u;cq.size=sizeof(bars);cq.params=(uintptr_t)bars;cq.object=sc.object;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&queries==13);
                uint32_t n;uint64_t b0,b1;memcpy(&n,bars,4);memcpy(&b0,bars+16,8);memcpy(&b1,bars+40,8);
                assert(n==2&&b0==16u<<20&&b1==256u<<20&&bars[4]==0xcc);   /* PC2: RM's answer as it is */
                bar_info_bars=9;assert(!nvg_guest_gpu_info(c,&cq)&&queries==14);
                bar_info_bars=2;cq.size=192;assert(nvg_guest_gpu_info(c,&cq)==-1&&*e==95&&queries==14);
                unsigned char ce[136];memset(ce,0xee,sizeof(ce));uint64_t present=0;
                cq.cmd=0x20802a0au;cq.size=sizeof(ce);cq.params=(uintptr_t)ce;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&queries==15&&ce[0]==0x13);
                memcpy(&present,ce+128,8);assert(present==0x3ff);
                cq.size=128;assert(nvg_guest_gpu_info(c,&cq)==-1&&*e==95);
                unsigned char gsp[72];memset(gsp,0xee,sizeof(gsp));
                cq.cmd=0x20803601u;cq.size=sizeof(gsp);cq.params=(uintptr_t)gsp;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&gsp[0]==1&&gsp[4]==1&&!strcmp((char*)gsp+6,"620.70.06")&&gsp[71]==0x99);
                gsp_unterminated=1;assert(!nvg_guest_gpu_info(c,&cq));gsp_unterminated=0;   /* PC2: RM's bytes as they are */
                unsigned char sn[64];memset(sn,0xee,sizeof(sn));const unsigned q0=queries;
                cq.cmd=0x20800111u;cq.size=sizeof(sn);cq.params=(uintptr_t)sn;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&queries==q0+1&&!strcmp((char*)sn,"GB207")&&sn[63]==0x77);
                gsp_unterminated=1;memset(sn,0xee,sizeof(sn));assert(!nvg_guest_gpu_info(c,&cq)&&sn[0]=='x');gsp_unterminated=0;
                cq.size=63;assert(nvg_guest_gpu_info(c,&cq)==-1&&*e==95);
                {   /* cuc10: SKYLINE_INFO, FABRIC_PROBE_INFO and C2C_INFO, exact sizes only, RM's answer unchanged */
                    static const uint32_t cmds[3]={0x2080019fu,0x208001a3u,0x2080182bu},sizes[3]={688,320,28};
                    static unsigned char blk[688];
                    for(unsigned k=0;k<3;k++){
                        memset(blk,0xee,sizeof(blk));cq.cmd=cmds[k];cq.size=sizes[k];cq.params=(uintptr_t)blk;const unsigned qk=queries;
                        assert(!nvg_guest_gpu_info(c,&cq)&&!cq.status&&queries==qk+1&&blk[0]==0x2a&&blk[sizes[k]-1]==0x2b);
                        cq.size=sizes[k]-4;assert(nvg_guest_gpu_info(c,&cq)==-1&&*e==95);
                    }
                    cq.params=(uintptr_t)sn;
                }
                uint32_t rules=0xeeee;cq.cmd=0x20800131u;cq.size=4;cq.params=(uintptr_t)&rules;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&!rules);
                gsp_unterminated=1;rules=0xeeee;assert(!nvg_guest_gpu_info(c,&cq)&&rules==4);gsp_unterminated=0;   /* PC2: RM's answer as it is */
                {   /* a control RM 620.70.06 does not implement: RM's own status, nothing copied, success refused */
                    uint32_t so[83]={2,0x0c,0,0x25,0};
                    cq.cmd=0x20808159u;cq.size=sizeof(so);cq.params=(uintptr_t)so;
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&so[0]==2&&so[1]==0x0c&&so[2]==7&&so[3]==0x25&&so[4]==1&&so[60]==0x99);   /* PC2: RM's whole answer */
                    so[2]=so[4]=so[60]=0;gsp_unterminated=1;   /* RM's own failure status, its outputs copied as Linux does */
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&cq.status==0x1f);
                    so[2]=so[4]=so[60]=0;gsp_unterminated=2;assert(!nvg_guest_gpu_info(c,&cq)&&so[3]==0x26);so[3]=0x25;gsp_unterminated=0;   /* RM's answer as it is */
                    so[1]=0x0d;assert(!nvg_guest_gpu_info(c,&cq)&&cq.status==0x1f);so[1]=0x0c;
                    so[5]=1;assert(!nvg_guest_gpu_info(c,&cq)&&cq.status==0x1f);so[5]=0;
                    so[2]=3;assert(!nvg_guest_gpu_info(c,&cq)&&cq.status==0x1f);so[2]=0;
                    cq.size=331;assert(nvg_guest_gpu_info(c,&cq)==-1&&*e==95);
                    cq.size=332;cq.object=0xbeef0004;assert(nvg_guest_gpu_info(c,&cq)==-1&&*e==22);cq.object=sc.object;
                }
                {   /* the NVENC session object's controls: RM's status and answer as they are, other forms never reach RM */
                    unsigned char free_enc=0;uint32_t lic=0,cap[2]={1,0},perf[2]={0,1};
                    cq.cmd=0x20808165u;cq.size=1;cq.params=(uintptr_t)&free_enc;
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&cq)&&!cq.status&&free_enc==1);
                    free_enc=0;gsp_unterminated=1;assert(!nvg_guest_gpu_info(c,&cq)&&cq.status==0x1f);   /* PC2: outputs copied as Linux does */
                    free_enc=0;gsp_unterminated=2;assert(!nvg_guest_gpu_info(c,&cq)&&free_enc==2);free_enc=0;gsp_unterminated=0;
                    for(uint32_t k=0x20808163u;k<=0x20808164u;k++){
                        cq.cmd=k;cq.size=4;cq.params=(uintptr_t)&lic;
                        assert(!nvg_guest_gpu_info(c,&cq)&&!cq.status);
                        gsp_unterminated=1;assert(!nvg_guest_gpu_info(c,&cq)&&cq.status==0x1f);gsp_unterminated=0;   /* RM refuses the license: the ICD sees it */
                        lic=1;assert(!nvg_guest_gpu_info(c,&cq)&&cq.status==0x1f);lic=0;   /* 17-dic: any type reaches RM */
                    }
                    cq.cmd=0x2080016cu;cq.size=8;cq.params=(uintptr_t)cap;
                    assert(!nvg_guest_gpu_info(c,&cq)&&!cq.status&&cap[0]==1&&cap[1]==100);cap[1]=0;
                    gsp_unterminated=2;assert(!nvg_guest_gpu_info(c,&cq)&&cap[1]==101);cap[1]=0;gsp_unterminated=0;
                    cap[0]=3;assert(!nvg_guest_gpu_info(c,&cq)&&cq.status==0x1f);cap[0]=1;
                    cq.cmd=0x2080a006u;cq.params=(uintptr_t)perf;assert(!nvg_guest_gpu_info(c,&cq)&&!cq.status);
                    perf[1]=3;assert(!nvg_guest_gpu_info(c,&cq)&&cq.status==0x1f);perf[1]=2;
                    cq.object=0xbeef0004;assert(nvg_guest_gpu_info(c,&cq)==-1&&*e==22);cq.object=sc.object;
                }
                queries=12;
            }
            struct nvg_va_params vp={.flags=NVG_VA_RETRY_SYS,.base=NVG_VA_BASE};
            struct nvg_rm_alloc vc={.root=a.object,.parent=dc.object,.object=0xfade0003,
                .cls=NVG_RM_VASPACE,.params=(uintptr_t)&vp,.size=sizeof(vp)};
            vp.flags=16;assert(nvg_guest_root_alloc(c,&vc)==-1&&*e==95&&!vas);
            vp.flags=NVG_VA_RETRY_SYS;
#ifdef __APPLE__
            struct nvg_rm_alloc64 va64={.root=a.object,.parent=dc.object,.object=vc.object,
                .cls=NVG_RM_VASPACE,.params=(uintptr_t)&vp};
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&va64)&&!va64.status&&va64.object==vc.object);
#else
            assert(!nvg_guest_root_alloc(c,&vc)&&!vc.status);
#endif
            assert(vas==1&&vp.size==UINT64_C(0x10000000000));
            assert(nvg_guest_root_alloc(c,&vc)==-1&&*e==16&&vas==1);
            struct nvg_rm_free vf={.root=a.object,.parent=dc.object,.object=vc.object};
            assert(!nvg_guest_root_free(c,&vf)&&!vf.status&&vas_freed==1);
            assert(!nvg_guest_root_free(c,&vf)&&vf.status==0x57&&vas_freed==1);   /* freed already: RM's NV_ERR_OBJECT_NOT_FOUND */
            vp=(struct nvg_va_params){.flags=NVG_VA_RETRY_SYS,.base=4096};
            assert(nvg_guest_root_alloc(c,&vc)==-1&&*e==95&&vas==1);
            vp.base=0;
#ifdef __APPLE__
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&va64)&&!va64.status&&va64.object==vc.object);
#else
            assert(!nvg_guest_root_alloc(c,&vc)&&!vc.status);
#endif
            assert(vas==2&&vp.base==UINT64_C(0x100000)&&vp.size==UINT64_C(0x1fffffffff00000));
            unsigned uvm_va=0;   /* VA spaces the UVM case below allocates and frees */
            if(!mode){   /* the VA space nvidia-uvm owns: only while an initialized UVM connection is open here */
                const unsigned vas0=vas,freed0=vas_freed;
                assert(!nvg_guest_root_free(c,&vf)&&!vf.status&&vas_freed==freed0+1);
                vp=(struct nvg_va_params){.flags=NVG_VA_UVM_OWNED,.base=NVG_VA_UVM_BASE};
                assert(nvg_guest_root_alloc(c,&vc)==-1&&*e==95&&vas==vas0);
                assert(!nvg_uvm_set_ops(&uvm_fake,NULL));
                int u=nvg_guest_open("/dev/nvidia-uvm",0x80002,0);assert(u>=3);
                assert(nvg_guest_root_alloc(c,&vc)==-1&&*e==95&&vas==vas0);   /* open, not initialized */
                struct {uint64_t flags;uint32_t status,pad;} ui={0,0xff,0};
                assert(!nvg_guest_ioctl_abi(u,NVG_UVM_INITIALIZE,&ui)&&!ui.status&&nvg_uvm_any_initialized());
                vp=(struct nvg_va_params){.flags=NVG_VA_UVM_OWNED,.base=0x2000};
                assert(nvg_guest_root_alloc(c,&vc)==-1&&*e==95&&vas==vas0);   /* only base 0x1000 */
                vp=(struct nvg_va_params){.flags=NVG_VA_UVM_OWNED|NVG_VA_RETRY_SYS,.base=NVG_VA_UVM_BASE};
                assert(nvg_guest_root_alloc(c,&vc)==-1&&*e==95&&vas==vas0);   /* only 0x48 */
                vp=(struct nvg_va_params){.flags=NVG_VA_UVM_OWNED,.base=NVG_VA_UVM_BASE};
                assert(!nvg_guest_root_alloc(c,&vc)&&!vc.status&&vas==vas0+1&&vp.base==0x1000&&vp.size==UINT64_C(0x1fffffff000));
                uint32_t native=0;
                assert(!nvg_vfd_uvm_object(a.object,NVG_UVM_OBJ_VASPACE,vc.object,&native)&&native==0x89ab);
                assert(nvg_vfd_uvm_object(a.object,NVG_UVM_OBJ_VASPACE,0x89ab,&native)==22);   /* a native name */
                assert(nvg_vfd_uvm_object(a.object+77,NVG_UVM_OBJ_VASPACE,vc.object,&native)==22);
                assert(nvg_vfd_uvm_object(a.object,NVG_UVM_OBJ_CHANNEL,vc.object,&native)==22);
                {   /* libcuda's second VA space beside the nvidia-uvm one: flags 0, base 0x5000000 exactly */
                    struct nvg_va_params xp={.flags=NVG_VA_CUDA_FLAGS,.base=NVG_VA_CUDA_BASE};
                    struct nvg_rm_alloc xc={.root=a.object,.parent=dc.object,.object=0xfade0033,.cls=NVG_RM_VASPACE,
                        .params=(uintptr_t)&xp,.size=sizeof(xp)};
                    xp.base=0x6000000;assert(nvg_guest_root_alloc(c,&xc)==-1&&*e==16&&!xvas);
                    xp.base=NVG_VA_CUDA_BASE;xp.flags=NVG_VA_RETRY_SYS;assert(nvg_guest_root_alloc(c,&xc)==-1&&*e==16&&!xvas);
                    xp.flags=0;xp.big_page=1;assert(nvg_guest_root_alloc(c,&xc)==-1&&*e==16&&!xvas);
                    xp.big_page=0;xc.object=vc.object;assert(nvg_guest_root_alloc(c,&xc)==-1&&*e==22&&!xvas);   /* a used name */
                    xc.object=0xfade0033;
                    assert(!nvg_guest_root_alloc(c,&xc)&&!xc.status&&xvas==1&&xp.base==NVG_VA_CUDA_BASE&&xp.size==UINT64_C(0x1fffb000000));
                    assert(nvg_vfd_uvm_object(a.object,NVG_UVM_OBJ_VASPACE,xc.object,&native)==22);   /* not nvidia-uvm's */
                    struct nvg_rm_free xf={.root=a.object,.parent=dc.object,.object=xc.object};
                    assert(!nvg_guest_root_free(c,&xf)&&!xf.status&&xvas_freed==1);
                    assert(!nvg_guest_root_free(c,&xf)&&xf.status==0x57&&xvas_freed==1);   /* freed already: RM's NV_ERR_OBJECT_NOT_FOUND */
                    xp=(struct nvg_va_params){.flags=NVG_VA_CUDA_FLAGS,.base=NVG_VA_CUDA_BASE};
                    assert(!nvg_guest_root_alloc(c,&xc)&&!xc.status&&xvas==2);   /* left for the Device free below */
                    /* libcuda's reservation of [0x5000000, 4 GiB) in it, left for the Device free below too */
                    struct nvg_mem_alloc_params mp={.owner=a.object,.flags=NVG_CUDA_RESERVE_FLAGS,.size=NVG_CUDA_RESERVE_END-NVG_VA_CUDA_BASE,
                        .offset=NVG_VA_CUDA_BASE,.vaspace=xc.object};
                    struct nvg_rm_alloc mc={.root=a.object,.parent=dc.object,.object=0xfade0035,.cls=NVG_RM_VIRTUAL_MEMORY,
                        .params=(uintptr_t)&mp,.size=sizeof(mp)};
                    mp.flags|=1u<<30;assert(nvg_guest_root_alloc(c,&mc)==-1&&*e==95&&!reserves);mp.flags=NVG_CUDA_RESERVE_FLAGS;
                    mp.size-=0x1000;assert(nvg_guest_root_alloc(c,&mc)==-1&&*e==95&&!reserves);mp.size+=0x1000;
                    mp.vaspace=vc.object;assert(nvg_guest_root_alloc(c,&mc)==-1&&*e==95&&!reserves);mp.vaspace=xc.object;   /* not nvidia-uvm's */
                    mp.owner=0x777;assert(nvg_guest_root_alloc(c,&mc)==-1&&*e==95&&!reserves);mp.owner=a.object;
                    assert(!nvg_guest_root_alloc(c,&mc)&&!mc.status&&reserves==1&&mp.vaspace==xc.object&&mp.limit==NVG_CUDA_RESERVE_END-NVG_VA_CUDA_BASE-1);
                    struct nvg_rm_free xf2={.root=a.object,.parent=dc.object,.object=xc.object};
                    assert(nvg_guest_root_free(c,&xf2)==-1&&*e==16);   /* its reservation first */
                    struct nvg_rm_free rf={.root=a.object,.parent=dc.object,.object=mc.object};
                    assert(!nvg_guest_root_free(c,&rf)&&!rf.status&&reserves_freed==1);
                    mp=(struct nvg_mem_alloc_params){.owner=a.object,.flags=NVG_CUDA_RESERVE_FLAGS,.size=NVG_CUDA_RESERVE_END-NVG_VA_CUDA_BASE,
                        .offset=NVG_VA_CUDA_BASE,.vaspace=xc.object};
                    assert(!nvg_guest_root_alloc(c,&mc)&&!mc.status&&reserves==2);
                }
                /* UVM_REGISTER_GPU_VASPACE reaches nvidia-uvm with the RM's VA handle; the guest keeps its own */
                unsigned char rg[32]={0};uint32_t v=a.object;memcpy(rg+20,&v,4);v=vc.object;memcpy(rg+24,&v,4);memset(rg+28,0xff,4);
                unsigned before=uvm_calls;
                assert(!nvg_guest_ioctl_abi(u,NVG_UVM_REGISTER_GPU_VASPACE,rg)&&uvm_calls==before+1);
                memcpy(&v,rg+24,4);assert(uvm_seen_client==a.object&&uvm_seen_object==0x89ab&&v==vc.object&&!rg[28]);
                v=0xfade0099;memcpy(rg+24,&v,4);
                assert(nvg_guest_ioctl_abi(u,NVG_UVM_REGISTER_GPU_VASPACE,rg)==-1&&*e==22&&uvm_calls==before+1);
                /* UVM_REGISTER_GPU: the client checked, hSmcPartRef must be 0 */
                unsigned char gr[40]={0};v=a.object;memcpy(gr+28,&v,4);v=5;memcpy(gr+32,&v,4);
                assert(nvg_guest_ioctl_abi(u,NVG_UVM_REGISTER_GPU,gr)==-1&&*e==22&&uvm_calls==before+1);
                memset(gr+32,0,4);assert(!nvg_guest_ioctl_abi(u,NVG_UVM_REGISTER_GPU,gr)&&uvm_seen_client==a.object&&uvm_calls==before+2);
                memset(gr+28,0,4);   /* no MIG: 0/0, sent as the client that holds nvidia-uvm's VA space, 0 returned */
                assert(!nvg_guest_ioctl_abi(u,NVG_UVM_REGISTER_GPU,gr)&&uvm_seen_client==a.object&&uvm_calls==before+3);
                memcpy(&v,gr+28,4);assert(!v);
                v=5;memcpy(gr+32,&v,4);assert(nvg_guest_ioctl_abi(u,NVG_UVM_REGISTER_GPU,gr)==-1&&*e==22&&uvm_calls==before+3);
                memset(gr+32,0,4);v=0xc1d0ffff;memcpy(gr+28,&v,4);assert(nvg_guest_ioctl_abi(u,NVG_UVM_REGISTER_GPU,gr)==-1&&*e==22&&uvm_calls==before+3);
                {   /* what nvidia-uvm maps in that VA space (k1cuctx14: libcuda's GPFIFO is there): only what it said NV_OK for */
                    struct nvg_heap32 uh={.root=a.object,.parent=dc.object,.function=2};
                    uh.data.alloc.owner=0x474c0000u;uh.data.alloc.memory=2;uh.data.alloc.flags=0x400du;uh.data.alloc.attr=0x42000000u;uh.data.alloc.attr2=8;
                    uh.data.alloc.size=UINT64_C(0x4000000);
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&uh)&&!uh.status);
                    uint32_t mem=0;uint64_t off=0;
                    static unsigned char mx[9264];uint64_t q64;
                    #define MX(b,l,o) (memset(mx,0,sizeof mx),q64=(b),memcpy(mx,&q64,8),q64=(l),memcpy(mx+8,&q64,8),q64=(o),memcpy(mx+16,&q64,8),\
                        v=a.object,memcpy(mx+9252,&v,4),v=2,memcpy(mx+9256,&v,4))
                    MX(0x400000000,0x200000,0x1000);assert(!nvg_guest_ioctl_abi(u,NVG_UVM_MAP_EXTERNAL_ALLOCATION,mx));
                    assert(nvg_vfd_uvm_heap_at(a.object,0x400000100,0x2000,&mem,&off)==22);   /* no external range: not recorded */
                    unsigned char cr[24]={0};q64=0x400000000;memcpy(cr,&q64,8);q64=0x4000000;memcpy(cr+8,&q64,8);
                    assert(!nvg_guest_ioctl_abi(u,0x49,cr));
                    MX(0x400000000,0x200000,0x1000);assert(!nvg_guest_ioctl_abi(u,NVG_UVM_MAP_EXTERNAL_ALLOCATION,mx));
                    assert(!nvg_vfd_uvm_heap_at(a.object,0x400000100,0x2000,&mem,&off)&&mem==2&&off==0x1100);
                    assert(nvg_vfd_uvm_heap_at(a.object,0x4001ff000,0x2000,&mem,&off)==22);   /* past the mapping */
                    assert(nvg_vfd_uvm_heap_at(a.object,0x400200000,0x1000,&mem,&off)==22);
                    assert(nvg_vfd_uvm_heap_at(a.object+77,0x400000100,0x2000,&mem,&off)==22);   /* another client */
                    unsigned char um[40]={0};q64=0x400000000;memcpy(um,&q64,8);q64=0x200000;memcpy(um+8,&q64,8);
                    assert(!nvg_guest_ioctl_abi(u,0x42,um));   /* UVM_UNMAP_EXTERNAL */
                    assert(nvg_vfd_uvm_heap_at(a.object,0x400000100,0x2000,&mem,&off)==22);
                    MX(0x400000000,0x200000,0);assert(!nvg_guest_ioctl_abi(u,NVG_UVM_MAP_EXTERNAL_ALLOCATION,mx));
                    assert(!nvg_vfd_uvm_heap_at(a.object,0x400000000,0x2000,&mem,&off)&&mem==2&&!off);
                    unsigned char fr[16]={0};q64=0x400000000;memcpy(fr,&q64,8);
                    assert(!nvg_guest_ioctl_abi(u,0x22,fr));   /* UVM_FREE of the range drops what was in it */
                    assert(nvg_vfd_uvm_heap_at(a.object,0x400000000,0x2000,&mem,&off)==22);
                    assert(!nvg_guest_ioctl_abi(u,0x49,cr));
                    MX(0x400000000,0x200000,0);assert(!nvg_guest_ioctl_abi(u,NVG_UVM_MAP_EXTERNAL_ALLOCATION,mx));
                    assert(!nvg_vfd_uvm_heap_at(a.object,0x400000000,0x2000,&mem,&off));
                    struct nvg_rm_free uf={.root=a.object,.parent=dc.object,.object=2};
                    assert(!nvg_guest_root_free(c,&uf)&&!uf.status);   /* the heap gone: no record names it */
                    assert(nvg_vfd_uvm_heap_at(a.object,0x400000000,0x2000,&mem,&off)==22);
                    assert(!nvg_guest_ioctl_abi(u,0x22,fr));
                    #undef MX
                    puts("RM_UVM_EXTERNAL_RECORD_FIXTURE PASS: UVM external range and map recorded only inside a range, per client, unmap/free/heap free drop them");
                }
                assert(!nvg_guest_close(u)&&!nvg_uvm_any_initialized());
                assert(!nvg_guest_root_free(c,&vf)&&!vf.status&&vas_freed==freed0+2);
                assert(nvg_vfd_uvm_object(a.object,NVG_UVM_OBJ_VASPACE,vc.object,&native)==22);
                vp=(struct nvg_va_params){.flags=0};vp.flags=NVG_VA_RETRY_SYS;
#ifdef __APPLE__
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&va64)&&!va64.status&&va64.object==vc.object);
#else
                assert(!nvg_guest_root_alloc(c,&vc)&&!vc.status);
#endif
                assert(vas==vas0+2&&vp.base==UINT64_C(0x100000));uvm_va=2;
                puts("RM_UVM_VASPACE_FIXTURE PASS: IS_EXTERNALLY_OWNED|ENABLE_PAGE_FAULTING at 0x1000 only with an initialized UVM connection; VA, client and MIG handles translated or refused unsent; guest handle kept");
            }
            int export_fd=nvg_guest_open("/dev/nvidiactl",2,0);
            assert(export_fd>=3);
            struct nvg_attach_fd attach={0};
            assert(nvg_guest_ioctl_abi(export_fd,NVG_IOCTL_ATTACH_GPUS_FD,&attach)==-1&&*e==22&&calls==1);
            attach.ids[0]=0x101;
            assert(nvg_guest_ioctl_abi(export_fd,NVG_IOCTL_ATTACH_GPUS_FD,&attach)==-1&&*e==22&&calls==1);
            attach.ids[0]=0x100;attach.ids[1]=0x100;
            assert(nvg_guest_ioctl_abi(export_fd,NVG_IOCTL_ATTACH_GPUS_FD,&attach)==-1&&*e==22&&calls==1);
            attach.ids[1]=0;
            assert(nvg_guest_ioctl_abi(d,NVG_IOCTL_ATTACH_GPUS_FD,&attach)==-1&&*e==25&&calls==1);
            assert(!nvg_guest_ioctl_abi(export_fd,NVG_IOCTL_ATTACH_GPUS_FD,&attach)&&calls==2);
            int export_alias=nvg_guest_dup(export_fd,3,0);
            assert(export_alias>=3);
            assert(nvg_guest_ioctl_abi(export_alias,NVG_IOCTL_ATTACH_GPUS_FD,&attach)==-1&&*e==16&&calls==2);
            /* Keep the attached control alive for the real export fixture below. */
            struct nvg_gsync_ids gs={{0}};
            struct nvg_rm_control gsc={.client=a.object,.object=a.object,.cmd=NVG_GSYNC_ATTACHED_IDS,.params=(uintptr_t)&gs,.size=sizeof(gs)};
            gsc.size=12;assert(nvg_guest_gpu_info(c,&gsc)==-1&&*e==95);
            gsc.size=16;gsc.object=dc.object;assert(nvg_guest_gpu_info(c,&gsc)==-1&&*e==22);
            gsc.object=a.object;assert(!nvg_guest_gpu_info(c,&gsc)&&!gsc.status&&gs.ids[0]==UINT32_MAX&&gs.ids[3]==UINT32_MAX);
            struct nvg_cpu_info cpu={0};
            gsc.cmd=NVG_SYSTEM_CPU_INFO;gsc.params=(uintptr_t)&cpu;gsc.size=sizeof(cpu);
            assert(!nvg_guest_gpu_info(c,&gsc)&&!gsc.status&&cpu.logical==12&&cpu.physical==6&&cpu.cores==6);
            {   /* SYSTEM_GET_FEATURES (u32 out) and GET_P2P_CAPS_MATRIX for our GPU against itself only */
                uint32_t feat=0xeeee;struct nvg_rm_control fq={.client=a.object,.object=a.object,.cmd=NVG_SYSTEM_FEATURES,.params=(uintptr_t)&feat,.size=4};
                fq.size=8;assert(nvg_guest_gpu_info(c,&fq)==-1&&*e==95);fq.size=4;
                feat=0;assert(!nvg_guest_gpu_info(c,&fq)&&!fq.status&&feat==0x5);
                static uint32_t m[338];memset(m,0,sizeof(m));m[0]=1;m[1]=1;m[2]=0x100;m[10]=0x100;m[5]=0x77;
                fq.cmd=NVG_SYSTEM_P2P_CAPS_MATRIX;fq.params=(uintptr_t)m;fq.size=1352;
                assert(!nvg_guest_gpu_info(c,&fq)&&!fq.status&&m[18]==1&&m[18+64]==3&&!m[5]);   /* unused ids never reach RM */
                memset(m,0,sizeof(m));m[0]=1;m[2]=0x100;   /* grpBCount 0: B is A */
                assert(!nvg_guest_gpu_info(c,&fq)&&!fq.status&&m[18]==1&&!m[1]&&!m[10]);
                m[1]=1;m[10]=0x100;
                m[2]=0x200;assert(nvg_guest_gpu_info(c,&fq)==-1&&*e==22);m[2]=0x100;
                m[0]=2;assert(nvg_guest_gpu_info(c,&fq)==-1&&*e==22);m[0]=1;
                fq.size=1348;assert(nvg_guest_gpu_info(c,&fq)==-1&&*e==95);
            }
            {   /* SYNC_GPU_BOOST_GROUP_INFO: exact size, root only; a group naming another GPU is a fault */
                static struct nvg_sync_boost_info boost;memset(&boost,0x55,sizeof(boost));
                struct nvg_rm_control bq={.client=a.object,.object=a.object,.cmd=NVG_SYNC_BOOST_GROUP_INFO,.params=(uintptr_t)&boost,.size=sizeof(boost)};
                bq.size=2240;assert(nvg_guest_gpu_info(c,&bq)==-1&&*e==95);bq.size=sizeof(boost);
                bq.object=dc.object;assert(nvg_guest_gpu_info(c,&bq)==-1&&*e==22);bq.object=a.object;
                assert(!nvg_guest_gpu_info(c,&bq)&&!bq.status&&!boost.count&&!boost.groups[15].group&&!boost.groups[0].ids[31]);
                boost_foreign=1;memset(&boost,0x55,sizeof(boost));
                assert(nvg_guest_gpu_info(c,&bq)==-1&&*e==5&&boost.count==0x55555555u);
                boost_foreign=0;
                uint32_t memop=0x55;   /* GPU_GET_MEMOP_ENABLE: root only, 4 bytes, an undefined bit is a fault */
                struct nvg_rm_control mq={.client=a.object,.object=a.object,.cmd=NVG_GPU_MEMOP_ENABLE,.params=(uintptr_t)&memop,.size=8};
                assert(nvg_guest_gpu_info(c,&mq)==-1&&*e==95);mq.size=4;
                mq.object=dc.object;assert(nvg_guest_gpu_info(c,&mq)==-1&&*e==22);mq.object=a.object;
                assert(!nvg_guest_gpu_info(c,&mq)&&!mq.status&&memop==1);
                boost_foreign=1;memop=0x55;assert(nvg_guest_gpu_info(c,&mq)==-1&&*e==5&&memop==0x55);boost_foreign=0;
            }
            {   /* deprecated GET_BUILD_VERSION: V2 from RM, RM's own converter rules, no guest pointer forwarded */
                struct nvg_build_version bv={0};char d1[64],v1[64],t1[64];
                struct nvg_rm_control bq={.client=a.object,.object=a.object,.cmd=NVG_SYSTEM_BUILD_VERSION,.params=(uintptr_t)&bv,.size=sizeof(bv)};
                bq.size=32;assert(nvg_guest_gpu_info(c,&bq)==-1&&*e==95);bq.size=sizeof(bv);
                bq.object=dc.object;assert(nvg_guest_gpu_info(c,&bq)==-1&&*e==22);bq.object=a.object;
                assert(!nvg_guest_gpu_info(c,&bq)&&!bq.status&&bv.size_of_strings==35&&!bv.changelist);
                memset(d1,0x55,sizeof(d1));memset(v1,0x55,sizeof(v1));memset(t1,0x55,sizeof(t1));
                bv.driver_version=(uintptr_t)d1;bv.version=(uintptr_t)v1;bv.title=(uintptr_t)t1;bv.size_of_strings=34;
                assert(!nvg_guest_gpu_info(c,&bq)&&bq.status==0x3a&&d1[0]==0x55);
                bv.size_of_strings=64;
                assert(!nvg_guest_gpu_info(c,&bq)&&!bq.status&&!strcmp(d1,"620.70.06")&&(unsigned char)d1[10]==0x55&&
                       !strcmp(v1,"rel/gpu_drv/r620/fixture-620.70.06")&&!strcmp(t1,"fixture title")&&bv.changelist==7&&bv.official_changelist==9);
            }
            {   /* inherited share policy: only RM's own same-process DUP default */
                struct nvg_share_policy sp={.target=a.object,.access_mask=1,.type=4};
                struct nvg_rm_control sq={.client=a.object,.object=a.object,.cmd=NVG_CLIENT_INHERITED_SHARE,.params=(uintptr_t)&sp,.size=sizeof(sp)};
                sp.type=1;assert(nvg_guest_gpu_info(c,&sq)==-1&&*e==95);sp.type=4;
                sp.access_mask=3;assert(nvg_guest_gpu_info(c,&sq)==-1&&*e==95);sp.access_mask=1;
                sp.action=1;assert(nvg_guest_gpu_info(c,&sq)==-1&&*e==95);sp.action=2;assert(nvg_guest_gpu_info(c,&sq)==-1&&*e==95);sp.action=0;
                sp.access_mask=8;assert(nvg_guest_gpu_info(c,&sq)==-1&&*e==95);sp.access_mask=1;
                sp.target=a.object+1;assert(nvg_guest_gpu_info(c,&sq)==-1&&*e==95);sp.target=a.object;
                sq.object=dc.object;assert(nvg_guest_gpu_info(c,&sq)==-1&&*e==22);sq.object=a.object;
                assert(!nvg_guest_gpu_info(c,&sq)&&!sq.status);
                sp.access_mask=4;sp.action=4;assert(!nvg_guest_gpu_info(c,&sq)&&!sq.status);
            }
            {   /* NV_CONFIDENTIAL_COMPUTE query object directly under the owned root */
                uint32_t who=a.object+1;
                struct nvg_rm_alloc64 cc={.root=a.object,.parent=a.object,.object=0x5c000001,.cls=NVG_RM_CONF_COMPUTE,.params=(uintptr_t)&who};
                assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&cc)==-1&&*e==95);
                who=a.object;cc.size=8;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&cc)==-1&&*e==95);cc.size=0;
                cc.parent=dc.object;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&cc)==-1&&*e==22);cc.parent=a.object;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&cc)&&!cc.status);
                assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&cc)==-1&&*e==22);
                uint8_t caps[6];memset(caps,0x77,sizeof caps);uint8_t st=7;
                struct nvg_rm_control ccq={.client=a.object,.object=0x5c000002,.cmd=0xcb330101u,.params=(uintptr_t)caps,.size=6};
                assert(nvg_guest_gpu_info(c,&ccq)==-1&&*e==22);ccq.object=0x5c000001;
                ccq.size=8;assert(nvg_guest_gpu_info(c,&ccq)==-1&&*e==95);ccq.size=6;
                assert(!nvg_guest_gpu_info(c,&ccq)&&!ccq.status&&!caps[0]&&!caps[5]);
                ccq.cmd=0xcb330105u;ccq.size=1;assert(nvg_guest_gpu_info(c,&ccq)==-1&&*e==95);   /* SET is privileged: refused */
                ccq.cmd=0xcb330104u;ccq.params=(uintptr_t)&st;assert(!nvg_guest_gpu_info(c,&ccq)&&!ccq.status&&st==1);
                struct nvg_rm_free cf={.root=a.object,.parent=dc.object,.object=0x5c000001};
                assert(nvg_guest_root_free(c,&cf)==-1&&*e==22);
                cf.parent=a.object;assert(!nvg_guest_root_free(c,&cf)&&!cf.status);
            }
            puts("RM_WORKER_ROOT_PLATFORM_FIXTURE PASS: native GSYNC, CPU, build version, same-process share policy and confidential-compute query object, bounded root ownership");
            struct nvg_gpu_uuid uuid={.gpu_id=0x100,.flags=2};
            struct nvg_rm_control uq={.client=a.object,.object=a.object,.cmd=NVG_GPU_UUID_FROM_ID,.params=(uintptr_t)&uuid,.size=sizeof(uuid)};
            uuid.flags=1;assert(nvg_guest_gpu_info(c,&uq)==-1&&*e==95);
            uuid.flags=2;assert(!nvg_guest_gpu_info(c,&uq)&&!uq.status&&uuid.length==16&&uuid.uuid[0]==0x5a&&!uuid.uuid[16]);
            struct nvg_legacy_virtual lv={.vaspace=vc.object};
            struct nvg_rm_alloc64 la={.root=a.object,.parent=dc.object,.object=0xfade0004,.cls=NVG_RM_LEGACY_VIRTUAL,.params=(uintptr_t)&lv};
            lv.vaspace=0x89ab;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&la)==-1&&*e==95&&!legacy_allocs);
            lv.vaspace=vc.object;lv.limit=UINT64_C(0x200000000000000);
            assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&la)==-1&&*e==95&&!legacy_allocs);
            lv.limit=0;
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&la)&&!la.status&&legacy_allocs==1&&lv.limit==UINT64_C(0x1ffffffffffffff)&&lv.vaspace==vc.object);
            assert(nvg_guest_root_free(c,&vf)==-1&&*e==16);
            struct nvg_heap32 hv={.root=a.object,.parent=dc.object,.function=2,.vaspace=vc.object};
            hv.data.alloc.owner=a.object;hv.data.alloc.flags=0x80110;hv.data.alloc.size=65536;hv.data.alloc.alignment=65536;hv.data.alloc.offset=0x4000000;
            hv.vaspace=0xdead;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&hv)==-1&&*e==95);
            hv.vaspace=vc.object;hv.data.alloc.offset++;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&hv)==-1&&*e==95);
            hv.data.alloc.offset=0x4000000;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&hv)&&!hv.status&&hv.data.alloc.memory==0x9abe);
            struct nvg_rm_free hvf={.root=a.object,.parent=dc.object,.object=hv.data.alloc.memory};
            assert(!nvg_guest_root_free(c,&hvf)&&!hvf.status);
            for(unsigned k=0;k<2;k++){
                struct nvg_heap32 ph={.root=a.object,.parent=dc.object,.function=2};
                ph.data.alloc.owner=0x474c0000u;ph.data.alloc.memory=k+1;ph.data.alloc.flags=0x400d;ph.data.alloc.attr=0x42000000u;ph.data.alloc.attr2=8;ph.data.alloc.size=131072u<<k;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&ph)&&!ph.status&&ph.data.alloc.memory==k+1);
                assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&ph)==-1&&*e==22);
                struct nvg_heap32 vh={.root=a.object,.parent=dc.object,.function=2,.vaspace=vc.object};
                vh.data.alloc.owner=a.object;vh.data.alloc.flags=0xa0000;vh.data.alloc.attr=0x4a800000u;vh.data.alloc.attr2=9;vh.data.alloc.size=131072u<<k;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&vh)&&!vh.status&&vh.data.alloc.memory==0x9ac0+k);
            }
            worker_dma_binds=worker_dma_unbinds=0;
            struct nvg_dma_map dm={.root=a.object,.device=dc.object,.dma=0x9ac0,.memory=1,.length=131072,.flags=0x38};
            assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&dm)==-1&&*e==95&&!worker_dma_binds);
            dm.flags=0x30;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&dm)==-1&&*e==95&&!worker_dma_binds);
            dm.flags=0x130;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&dm)==-1&&*e==95&&!worker_dma_binds);
            dm.flags=24;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&dm)&&!dm.status&&dm.dma_offset==0x8000000&&worker_dma_binds==1);
            struct nvg_dma_unmap du={.root=a.object,.device=dc.object,.dma=0x9ac0,.memory=1,.dma_offset=dm.dma_offset};
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&du)&&!du.status&&worker_dma_unbinds==1);
            {   /* R10: a second bind into the same ordinary VA reaches RM; an overlap of ours stays EBUSY */
                struct nvg_dma_map b1={.root=a.object,.device=dc.object,.dma=0x9ac1,.memory=2,.length=0x10000,.flags=24};
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&b1)&&!b1.status&&b1.dma_offset==0x9000000&&r10_binds==1);
                struct nvg_dma_map b2=b1;b2.flags=0x8018;b2.dma_offset=0x9010000;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&b2)&&!b2.status&&b2.dma_offset==0x9010000&&r10_binds==2);
                struct nvg_dma_map b3=b2;b3.dma_offset=0x9000000;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&b3)==-1&&*e==16&&r10_binds==2);
                struct nvg_dma_unmap u2={.root=a.object,.device=dc.object,.dma=0x9ac1,.memory=2,.dma_offset=0x9010000,.size=0x10000};
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&u2)&&!u2.status&&r10_unbinds==1);
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&b2)&&!b2.status&&r10_binds==3);   /* left bound: freeing the VA unbinds both */
            }
            puts("RM_WORKER_MULTI_HEAP_DMA_FIXTURE PASS: native typed bind, exact ownership and unbind");
            for(unsigned k=0;k<2;k++){
                struct nvg_rm_free pf={.root=a.object,.parent=dc.object,.object=1+k},vf2={.root=a.object,.parent=dc.object,.object=0x9ac0+k};
                if(k==1){
                    /* RM frees a memory that is still mapped into a VA after unmapping those mappings itself (resserv
                     * 620.85.02 clientFreeResource_IMPL, _clientUnmapInterBackRefMappings); the ICD frees memory first
                     * when it tears down a lost device (WindowServer on reinicio30: 34 frees refused EBUSY). Memory 2 is
                     * the VA's first bind and a further one: both are unbound through RM, then it is freed. */
                    assert(r10_unbinds==1);
                    assert(!nvg_guest_root_free(c,&pf)&&!pf.status&&r10_unbinds==3);
                    assert(!nvg_guest_root_free(c,&pf)&&pf.status==0x57);   /* gone: NV_ERR_OBJECT_NOT_FOUND, as RM */
                    {   /* and the ICD's late unmap of one of those binds, by its offset alone: RM answers, not us */
                        struct nvg_dma_unmap late={.root=a.object,.device=dc.object,.dma=0x9ac1,.dma_offset=0x9010000};
                        const unsigned u0=untracked_unmaps;
                        assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&late)&&late.status==0x57&&untracked_unmaps==u0+1&&r10_unbinds==3);
                        late.memory=2;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&late)==-1&&*e==22&&untracked_unmaps==u0+1);   /* a named memory that is not bound there stays ours to refuse */
                    }
                    assert(!nvg_guest_root_free(c,&vf2)&&!vf2.status&&r10_unbinds==3);   /* the VA had nothing left to unbind */
                    puts("RM_WORKER_FREE_BOUND_MEMORY_FIXTURE PASS: a memory still bound into a VA is unbound through RM (first and further bind) and freed, as RM frees it");
                    continue;
                }
                assert(!nvg_guest_root_free(c,&vf2)&&!vf2.status);assert(!nvg_guest_root_free(c,&pf)&&!pf.status);
            }
            assert(r10_unbinds==3);
            for(unsigned k=0;k<6;k++){
                struct nvg_heap32 hp={.root=a.object,.parent=dc.object,.function=2};
                hp.data.alloc.owner=0x474c0000u;hp.data.alloc.memory=1;hp.data.alloc.flags=0x400d;
                /* k 3: the 13th K1's HOST_CACHED Shared pool, sysmem CACHED|NONCONTIGUOUS, 16 MiB */
                /* k 4, 5: final2's WC|NONCONTIGUOUS sysmem buffers, 16 and 96 MiB */
                hp.data.alloc.attr=k>=4?0x4a000000u:k==3?0x2a000000u:k==2?0xa2800000u:k?0x22800000u:0xa2000000u;hp.data.alloc.attr2=k==1||k>=3?4:8;
                hp.data.alloc.size=k==5?100663296:k>=3?16777216:k==2?16384:k?8448:131072;hp.data.alloc.range_end=UINT64_MAX;
                struct nvg_heap32 bad=hp;bad.data.alloc.range_end=UINT64_MAX-1;
                assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&bad)==-1);
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&hp)&&!hp.status);
                struct nvg_rm_free hf={.root=a.object,.parent=dc.object,.object=1};
                assert(!nvg_guest_root_free(c,&hf)&&!hf.status);
            }
            struct nvg_heap32 ih={.root=a.object,.parent=dc.object,.function=2,.vaspace=vc.object};
            ih.data.alloc.owner=a.object;ih.data.alloc.flags=0xa0000;ih.data.alloc.attr=0xaa800000u;
            ih.data.alloc.attr2=9;ih.data.alloc.size=131072;
            ih.data.alloc.range_begin=UINT64_C(0x4000000);ih.data.alloc.range_end=UINT64_C(0xdfffffffff);
            struct nvg_heap32 invalid_ih=ih;invalid_ih.data.alloc.range_end=UINT64_MAX;
            assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&invalid_ih)==-1&&*e==95);
            invalid_ih=ih;invalid_ih.vaspace=0x89ab;
            assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&invalid_ih)==-1&&*e==95);
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&ih)&&!ih.status&&ih.data.alloc.memory==0x9ac0&&ih.data.alloc.offset==0x8000000);
            {   /* 14th K1 (nvgmetal_args nocopy): the VA of a host pointer imported into HOST_CACHED memory, CACHED instead of
                 * WRITE_BACK with attr2 4, one 16 KiB page; the other attr2 4 coherencies stay refused */
                struct nvg_heap32 hc=ih;hc.data.alloc.memory=0;hc.data.alloc.offset=0;hc.data.alloc.attr=0x2a800000u;hc.data.alloc.attr2=4;hc.data.alloc.size=0x4000;
                struct nvg_heap32 hcbad=hc;hcbad.data.alloc.attr=0x4a800000u;   /* R12: RM decides (and refuses here) */
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&hcbad)&&hcbad.status==0x1f);
                hcbad=hc;hcbad.data.alloc.size=0x4800;
                assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&hcbad)==-1&&*e==95);
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&hc)&&!hc.status&&hc.data.alloc.memory==0x9ac8&&hc.data.alloc.offset==0xd000000);
                struct nvg_rm_free hcf={.root=a.object,.parent=dc.object,.object=hc.data.alloc.memory};
                assert(!nvg_guest_root_free(c,&hcf)&&!hcf.status);
                puts("RM_WORKER_HOSTPTR_CACHED_VA_FIXTURE PASS: 0xa0000 VA with attr 0x2a800000 attr2 4 (16 KiB), WRITE_COMBINE refused by RM and partial pages refused");
            }
            {   /* NVIDIA's GL: its image, the page size it asks of it, and the VA it reserves for an import */
                struct nvg_heap32 gi={.root=a.object,.parent=dc.object,.function=2};
                gi.data.alloc.owner=0x474c0463u;gi.data.alloc.memory=0x9acb;gi.data.alloc.flags=0xc000;gi.data.alloc.attr=0x22004u;
                gi.data.alloc.attr2=4;gi.data.alloc.size=0x4000;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&gi)&&!gi.status);
                struct nvg_heap32 gv=ih;gv.data.alloc.memory=0;gv.data.alloc.offset=0;gv.data.alloc.attr=0x1022004u;gv.data.alloc.attr2=4;gv.data.alloc.size=0x4000;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&gv)&&!gv.status&&gv.data.alloc.memory==0x9aca);
                uint64_t page=0;
                struct nvg_rm_control pc={.client=a.object,.object=0x9acb,.cmd=0x410118u,.params=(uintptr_t)&page,.size=8};
                assert(!nvg_guest_gpu_info(c,&pc)&&!pc.status&&page==0x10000);
                struct nvg_rm_control pb=pc;pb.object=gv.data.alloc.memory;   /* a VA is not memory */
                assert(!nvg_guest_gpu_info(c,&pb)&&pb.status==0x56);
                pb=pc;pb.object=0x7777;assert(nvg_guest_gpu_info(c,&pb)==-1&&*e==22);
                pb=pc;pb.size=4;assert(nvg_guest_gpu_info(c,&pb)==-1&&*e==95);
                {   /* the imported surface into that VA: exact length and no flags; unmapped by NVOS47 or with the memory */
                    const unsigned closes_before=closes;
                    int gt=nvg_guest_surface_token(77,0,0x4000);assert(gt>=3);
                    struct nvg_import_fd gm={.fd=gt,.type=1,.device=dc.object,.parent=dc.object,.object=0x7777};
                    struct nvg_rm_control giq={.client=a.object,.object=a.object,.cmd=NVG_IMPORT_OBJECT_FD,.params=(uintptr_t)&gm,.size=sizeof(gm)};
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&giq)&&!giq.status&&!nvg_guest_close(gt));
                    struct nvg_dma_map m={.root=a.object,.device=dc.object,.dma=gv.data.alloc.memory,.memory=0x7777,.length=0x4000};
                    struct nvg_dma_map mb=m;mb.length=0x2000;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&mb)&&mb.status==0x1f&&!gl_binds);
                    mb=m;mb.flags=0x10;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&mb)&&mb.status==0x1f&&!gl_binds);
                    mb=m;mb.memory=0x9acb;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&mb)&&mb.status==0x1f&&!gl_binds);   /* not imported: RM decides */
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&m)&&!m.status&&m.dma_offset==0xc000000&&gl_binds==1);
                    struct nvg_dma_unmap u={.root=a.object,.device=dc.object,.dma=m.dma,.memory=0x7777,.dma_offset=0xc000000};
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&u)&&!u.status&&gl_unbinds==1);
                    struct nvg_dma_map m2=m;m2.dma_offset=0;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&m2)&&!m2.status&&gl_binds==2);
                    struct nvg_heap32 ts={.root=a.object,.parent=dc.object,.function=2,.vaspace=vc.object};
                    ts.data.alloc.owner=0x474c0000u;ts.data.alloc.memory=0x9acc;ts.data.alloc.flags=0x408c100;ts.data.alloc.attr=0x1022004u;
                    ts.data.alloc.attr2=4;ts.data.alloc.size=0x10000;ts.data.alloc.alignment=65536;ts.data.alloc.width=ts.data.alloc.height=64;
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&ts)&&!ts.status);
                    struct nvg_dma_map t={.root=a.object,.device=dc.object,.dma=0x9acc,.memory=0x7777,.length=0x4000,.flags=8};
                    struct nvg_dma_map tb=t;tb.flags=0;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&tb)==-1&&*e==95);
                    tb=t;tb.length=0x2000;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&tb)==-1&&*e==95&&gl_binds==2);
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&t)&&!t.status&&t.dma_offset==0x16000000&&gl_binds==3);
                    struct nvg_heap32 bs=ts;bs.status=0;bs.data.alloc.memory=0x9acd;bs.data.alloc.flags=0x40ac10d;bs.data.alloc.attr=0x1002000u;
                    bs.data.alloc.offset=0;bs.data.alloc.width=bs.data.alloc.height=0;
                    bs.data.alloc.range_begin=0x4000000u;bs.data.alloc.range_end=UINT64_C(0xdfffffffff);
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&bs)&&!bs.status&&bs.data.alloc.offset==0x17000000);
                    struct nvg_dma_map bm={.root=a.object,.device=dc.object,.dma=0x9acd,.memory=0x7777,.length=0x4000,.flags=8};
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&bm)&&!bm.status&&bm.dma_offset==0x17000000&&gl_binds==4);
                    struct nvg_rm_free mf={.root=a.object,.parent=dc.object,.object=0x7777};
                    surf_dups=1;
                    assert(!nvg_guest_root_free(c,&mf)&&!mf.status&&gl_unbinds==4);   /* every mapping goes with the memory */
                    struct nvg_rm_free bf={.root=a.object,.parent=dc.object,.object=0x9acd};
                    assert(!nvg_guest_root_free(c,&bf)&&!bf.status&&gl_unbinds==4);
                    struct nvg_rm_free tf={.root=a.object,.parent=dc.object,.object=0x9acc};
                    assert(!nvg_guest_root_free(c,&tf)&&!tf.status&&gl_unbinds==4);
                    surf_grants=surf_dups=0;gl_binds=gl_unbinds=0;closes=closes_before;
                }
                {   struct nvg_heap32 gs={.root=a.object,.parent=dc.object,.function=2,.vaspace=vc.object};
                    gs.data.alloc.owner=0x474c0000u;gs.data.alloc.memory=0x9acc;gs.data.alloc.flags=0x408c100;gs.data.alloc.attr=0x1022004u;
                    gs.data.alloc.attr2=4;gs.data.alloc.size=0x10000;gs.data.alloc.alignment=65536;gs.data.alloc.width=gs.data.alloc.height=64;
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&gs)&&!gs.status&&gs.data.alloc.offset==0x16000000);
                    struct nvg_rm_free sf={.root=a.object,.parent=dc.object,.object=0x9acc};
                    assert(!nvg_guest_root_free(c,&sf)&&!sf.status);
                }
                struct nvg_rm_free gvf={.root=a.object,.parent=dc.object,.object=gv.data.alloc.memory};
                assert(!nvg_guest_root_free(c,&gvf)&&!gvf.status);
                struct nvg_rm_free gif={.root=a.object,.parent=dc.object,.object=0x9acb};
                assert(!nvg_guest_root_free(c,&gif)&&!gif.status);
                puts("RM_WORKER_GL_FIXTURE PASS: GL image, its page size (own memory only), the VA of an import and the surface mapped into it");
            }
            struct nvg_heap32 iph={.root=a.object,.parent=dc.object,.function=2};
            iph.data.alloc.owner=0x474c0000u;iph.data.alloc.memory=1;iph.data.alloc.flags=0x400d;
            iph.data.alloc.attr=0xa2000000u;iph.data.alloc.attr2=8;iph.data.alloc.size=131072;
            iph.data.alloc.range_end=UINT64_MAX;
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&iph)&&!iph.status);
            {
                struct nvg_heap32 sys4=iph;sys4.data.alloc.memory=2;sys4.data.alloc.attr2=4;sys4.data.alloc.size=1048576;
                struct nvg_heap32 bad4=sys4;bad4.data.alloc.attr2=5;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&bad4)&&bad4.status==0x1f);   /* R8: RM decides, and refuses */
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&sys4)&&!sys4.status);
                struct nvg_rm_free sys4f={.root=a.object,.parent=dc.object,.object=2};
                assert(!nvg_guest_root_free(c,&sys4f)&&!sys4f.status);
                struct nvg_heap32 small4=sys4;small4.data.alloc.attr=0xa2800000u;small4.data.alloc.size=16384;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&small4)&&!small4.status);
                assert(!nvg_guest_root_free(c,&sys4f)&&!sys4f.status);
                struct nvg_heap32 al64=sys4;al64.data.alloc.flags=0xc10d;al64.data.alloc.size=65536;al64.data.alloc.alignment=65536;
                struct nvg_heap32 al64bad=al64;al64bad.data.alloc.size=65536+4096;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&al64bad)&&al64bad.status==0x1f);   /* R8: RM decides */
                al64bad=al64;al64bad.data.alloc.alignment=4096;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&al64bad)&&al64bad.status==0x1f);
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&al64)&&!al64.status);
                assert(!nvg_guest_root_free(c,&sys4f)&&!sys4f.status);
                {   /* R8: any other owned physical allocation with a provided handle goes to RM, and is mapped and freed like the rest */
                    struct nvg_heap32 g=sys4;g.data.alloc.memory=0x8e8e;g.data.alloc.flags=0x4105;g.data.alloc.attr=0x1a800000u;g.data.alloc.attr2=0x10;
                    g.data.alloc.size=0x30000;g.data.alloc.alignment=0x10000;g.data.alloc.range_end=0;
                    struct nvg_heap32 gv=g;gv.data.alloc.flags|=0x80000u;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&gv)==-1);   /* VIRTUAL: not physical */
                    gv=g;gv.data.alloc.offset=0x1000;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&gv)==-1);   /* fixed offset */
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&g)&&!g.status);
                    struct nvg_rm_free gf={.root=a.object,.parent=dc.object,.object=0x8e8e};
                    assert(!nvg_guest_root_free(c,&gf)&&!gf.status);
                    puts("RM_WORKER_GENERIC_HEAP_FIXTURE PASS: unlisted physical allocation to RM as asked, VIRTUAL/fixed offset kept out, free");
                }
                puts("RM_WORKER_ICD_ALIGNED_64K_FIXTURE PASS: map-not-required 0xc10d 64KiB-aligned profile, size and alignment refusal");
                puts("RM_WORKER_ICD_SYSMEM_ATTR2_FIXTURE PASS: 0xa2000000/0xa2800000 attr2 4 profiles (1MiB, 16KiB), attr2 5 refused, owned free");
            }
            struct nvg_dma_map idm={.root=a.object,.device=dc.object,.dma=ih.data.alloc.memory,.memory=1,.length=131072,.flags=24};
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&idm)&&!idm.status&&idm.dma_offset==0x8000000&&worker_dma_binds==2);
            struct nvg_rm_free ihf={.root=a.object,.parent=dc.object,.object=ih.data.alloc.memory};
            struct nvg_rm_free ipf={.root=a.object,.parent=dc.object,.object=1};
            struct nvg_dma_unmap idu={.root=a.object,.device=dc.object,.dma=ih.data.alloc.memory,.memory=2,.dma_offset=idm.dma_offset};
            assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&idu)==-1&&*e==22);
            idu.memory=0;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&idu)&&!idu.status&&worker_dma_unbinds==2);
            assert(!nvg_guest_root_free(c,&ihf)&&!ihf.status&&worker_dma_unbinds==2);
            assert(!nvg_guest_root_free(c,&ipf)&&!ipf.status);
            {
                struct nvg_heap32 v5=ih;v5.data.alloc.memory=0;v5.data.alloc.offset=0;v5.data.alloc.attr2=5;v5.data.alloc.size=1048576;
                struct nvg_heap32 v5bad=v5;v5bad.data.alloc.attr2=6;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&v5bad)&&v5bad.status==0x1f);   /* R12: RM decides */
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&v5)&&!v5.status&&v5.data.alloc.memory==0x9ac3);
                struct nvg_rm_free v5f={.root=a.object,.parent=dc.object,.object=0x9ac3};
                assert(!nvg_guest_root_free(c,&v5f)&&!v5f.status);
                struct nvg_heap32 sp={.root=a.object,.parent=dc.object,.function=2,.vaspace=vc.object};
                sp.data.alloc.owner=0x474c0000u;sp.data.alloc.memory=0x9ac4;sp.data.alloc.flags=0x40ac10d;sp.data.alloc.attr=0x9000000u;
                sp.data.alloc.attr2=4;sp.data.alloc.size=0x2000000;sp.data.alloc.alignment=65536;
                sp.data.alloc.range_begin=UINT64_C(0x4000000);sp.data.alloc.range_end=UINT64_C(0xdfffffffff);
                struct nvg_heap32 spbad=sp;spbad.data.alloc.alignment=4096;
                assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&spbad)==-1);
                spbad=sp;spbad.data.alloc.size=NVG_WORKER_SPARSE_VA_MAX+65536;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&spbad)==-1);
                spbad=sp;spbad.vaspace=0x89ab;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&spbad)==-1&&*e==95);
                spbad=sp;spbad.data.alloc.memory=dc.object;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&spbad)==-1&&*e==22);
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&sp)&&!sp.status&&sp.data.alloc.memory==0x9ac4&&sp.data.alloc.offset==0x10000000);
                sp.data.alloc.offset=0;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&sp)==-1&&*e==22);
                struct nvg_heap32 spp=iph;spp.data.alloc.memory=2;spp.data.alloc.size=262144;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&spp)&&!spp.status);
                struct nvg_dma_map spm={.root=a.object,.device=dc.object,.dma=0x9ac4,.memory=2,.length=131072,.flags=24};
                assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&spm)==-1&&*e==95);
                struct nvg_dma_unmap su={.root=a.object,.device=dc.object,.dma=0x9ac4,.dma_offset=0x10010000,.size=0x20000};
                /* off the 64 KiB grid, the ICD's depth form (0x800 in, 64 KiB) and a tail past the reservation:
                 * RM takes all three over this reservation's own mappings (none here), so they reach it */
                struct nvg_dma_unmap subad=su;subad.dma_offset=0x10008000;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&subad)&&!subad.status&&sparse_ranges==1);
                subad=su;subad.dma_offset=0x10000800;subad.size=0x10000;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&subad)&&!subad.status&&sparse_ranges==2);
                subad=su;subad.dma_offset=0x10000000+0x2000000-0x10000;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&subad)&&!subad.status&&sparse_ranges==3);
                /* still refused before RM: a start outside the reservation, an overflowing end, memory or flags */
                subad=su;subad.dma_offset=0x0fff0000;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&subad)==-1&&*e==95);
                subad=su;subad.dma_offset=0x10000000+0x2000000;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&subad)==-1&&*e==95);
                subad=su;subad.size=UINT64_MAX;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&subad)==-1&&*e==95);
                subad=su;subad.flags=1;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&subad)==-1&&*e==95);
                subad=su;subad.memory=2;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&subad)==-1&&*e==95&&!sparse_unmaps&&sparse_ranges==3);
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&su)&&!su.status&&sparse_unmaps==1);
                struct nvg_heap32 fv=ih;fv.data.alloc.memory=0;fv.data.alloc.offset=0;fv.data.alloc.flags=0xa0100;fv.data.alloc.attr2=5;
                fv.data.alloc.size=65536;fv.data.alloc.alignment=65536;
                struct nvg_heap32 fvbad=fv;fvbad.data.alloc.alignment=512;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&fvbad)&&fvbad.status==0x1f);   /* R12: RM decides */
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&fv)&&!fv.status&&fv.data.alloc.memory==0x9ac5);
                struct nvg_rm_free fvf={.root=a.object,.parent=dc.object,.object=0x9ac5};
                assert(!nvg_guest_root_free(c,&fvf)&&!fvf.status);
                struct nvg_dma_map sm={.root=a.object,.device=dc.object,.dma=0x9ac4,.memory=2,.length=0x10000,.flags=8};
                struct nvg_dma_map smbad=sm;smbad.flags=0x28;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&smbad)==-1&&*e==95);
                smbad=sm;smbad.length=0x8000;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&smbad)==-1&&*e==95);
                smbad=sm;smbad.dma_offset=0x10000000;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&smbad)==-1&&*e==95&&!sparse_binds);
                /* NVOS46 page size 4KB (1) and BOTH (3) cannot be described at the
                 * reservation's 64 KiB granularity: refused before RM. */
                smbad=sm;smbad.flags=0x108;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&smbad)==-1&&*e==95&&!sparse_binds);
                smbad=sm;smbad.flags=0x308;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&smbad)==-1&&*e==95&&!sparse_binds);
                /* RM answers success with an offset off the 64 KiB grid: the
                 * returned range is unmapped natively, the call fails with EIO
                 * and the root stays usable for the next valid bind. */
                sparse_misalign=1;smbad=sm;
                assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&smbad)==-1&&*e==5&&sparse_binds==1&&sparse_rollbacks==1);
                sparse_misalign=0;sparse_binds=0;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&sm)&&!sm.status&&sm.dma_offset==0x10000000&&sparse_binds==1);
                /* with the bind in place: the ICD's depth form, a range that cuts the bind at 0x10000000 in two stays refused (EBUSY) */
                {struct nvg_dma_unmap cut={.root=a.object,.device=dc.object,.dma=0x9ac4,.dma_offset=0x10000800,.size=0x10000};
                 assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&cut)==-1&&*e==16&&sparse_ranges==3);}
                struct nvg_dma_map sf=sm;sf.flags=0x8008;sf.dma_offset=0x10000000;
                assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&sf)==-1&&*e==16);
                sf.dma_offset=0x10000000+0x2000000;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&sf)==-1&&*e==95);
                sf.dma_offset=0x10020000;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&sf)&&!sf.status&&sf.dma_offset==0x10020000&&sparse_binds==2);
                struct nvg_dma_unmap inv={.root=a.object,.device=dc.object,.dma=0x9ac4,.dma_offset=0x10010000,.size=0x20000};
                /* a no-memory range holding the whole bind at 0x10020000: that bind is unbound with its memory,
                 * then the range is invalidated as an unbound range (the ICD's teardown form) */
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&inv)&&!inv.status&&sparse_unmaps==2&&sparse_unbinds==1);
                struct nvg_dma_unmap sbu={.root=a.object,.device=dc.object,.dma=0x9ac4,.dma_offset=0x10000000,.memory=3};
                assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&sbu)==-1&&*e==95);
                sbu.memory=0;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&sbu)&&!sbu.status&&sparse_unbinds==2);
                {
                    /* 14th K1 (nvgmetal_render depth-*@128/@256, nvgmetal_caps msaa-4/8): an image placed inside a shared
                     * VkDeviceMemory block is bound with NVOS46 offset = its place in the block; refusing it left the
                     * image's VA unbacked (depth read 0, writes dropped). Physical memory 2 is 256 KiB here. */
                    struct nvg_dma_map po=sm;po.offset=0x10000;po.dma_offset=0;po.status=0;
                    struct nvg_dma_map pobad=po;pobad.offset=0x18000;
                    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&pobad)==-1&&*e==95);           /* off the 64 KiB grid */
                    pobad=po;pobad.offset=0x40000;
                    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&pobad)==-1&&*e==95);           /* at the end of the memory */
                    pobad=po;pobad.offset=0x30000;pobad.length=0x20000;
                    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&pobad)==-1&&*e==95);           /* runs past the end */
                    pobad=po;pobad.offset=UINT64_C(0xffffffffffff0000);
                    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&pobad)==-1&&*e==95&&sparse_binds==2); /* overflow */
                    /* the depth@128 form: offset 0x10000, 64 KiB, RM-chosen address; then the msaa-8 form at a fixed address */
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&po)&&!po.status&&po.dma_offset==0x10000000&&sparse_binds==3);
                    struct nvg_dma_map p8=po;p8.offset=0x20000;p8.length=0x20000;p8.flags=0x8008;p8.dma_offset=0x10020000;
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&p8)&&!p8.status&&p8.dma_offset==0x10020000&&sparse_binds==4);
                    struct nvg_dma_unmap pu={.root=a.object,.device=dc.object,.dma=0x9ac4,.dma_offset=0x10000000};
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&pu)&&!pu.status&&sparse_unbinds==3);
                    pu.dma_offset=0x10020000;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&pu)&&!pu.status&&sparse_unbinds==4);
                    puts("RM_WORKER_ICD_SPARSE_PHYS_OFFSET_FIXTURE PASS: a 64 KiB-granular range of the physical memory (depth@128 and msaa-8 forms) binds and unbinds; off-grid, at or past the end, overflow refused");
                    {
                        /* The memory freed while still bound into the reservation (the ICD's teardown of a lost device,
                         * WindowServer on reinicio30: "reason=sparse", EBUSY, 34 times). RM unmaps a freed memory's
                         * mappings itself (resserv clientFreeResource_IMPL): both binds are unbound through RM in their
                         * single-unmap form, then the memory is freed; the reservation stays. The ICD's late unmap of
                         * a bind by its offset alone is then RM's to answer. */
                        struct nvg_dma_map again=po;again.status=0;again.dma_offset=0;
                        assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&again)&&!again.status&&again.dma_offset==0x10000000&&sparse_binds==5);
                        again=p8;again.status=0;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_MAP,&again)&&!again.status&&again.dma_offset==0x10020000&&sparse_binds==6);
                        struct nvg_rm_free bound={.root=a.object,.parent=dc.object,.object=2};
                        const unsigned u0=untracked_unmaps;
                        assert(!nvg_guest_root_free(c,&bound)&&!bound.status&&sparse_unbinds==6);
                        assert(!nvg_guest_root_free(c,&bound)&&bound.status==0x57);
                        pu.dma_offset=0x10000000;pu.status=0;
                        assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DMA_UNMAP,&pu)&&pu.status==0x57&&untracked_unmaps==u0+1&&sparse_unbinds==6);
                        assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&spp)&&!spp.status);   /* allocated again for what follows */
                        sparse_unbinds=4;sparse_binds=4;
                        puts("RM_WORKER_FREE_SPARSE_BOUND_MEMORY_FIXTURE PASS: a memory still bound into a sparse reservation is unbound through RM and freed, as RM frees it; the late offset-only unmap is RM's to answer");
                    }
                }
                puts("RM_WORKER_ICD_SPARSE_BIND_FIXTURE PASS: whole owned memory into sparse reservation, RM/fixed offsets in range, overlap and flag refusal, 4KB/BOTH page size refused, misaligned RM reply rolled back with root still usable, pinned memory, exact unbind, ranged teardown unmap of whole binds");
                puts("RM_WORKER_ICD_ALIGNED_VA_FIXTURE PASS: 64KiB-aligned 0xaa800000/attr2 5 VA in owned range, 512-byte variant refused");
                puts("RM_WORKER_ICD_SPARSE_UNMAP_FIXTURE PASS: no-memory range over the reservation's own mappings as RM takes it (off-grid, the ICD's depth form, tail past the end), start outside, overflow, flags, memory and a cut bind refused");
                struct nvg_rm_free spf={.root=a.object,.parent=dc.object,.object=0x9ac4},sppf={.root=a.object,.parent=dc.object,.object=2};
                assert(!nvg_guest_root_free(c,&spf)&&!spf.status&&sparse_unbinds==4&&!nvg_guest_root_free(c,&sppf)&&!sppf.status);
                struct nvg_heap32 sp2=sp;sp2.data.alloc.memory=0x9ac6;sp2.data.alloc.offset=0;sp2.data.alloc.attr=0x1000000u;sp2.data.alloc.size=0x20000;
                struct nvg_heap32 sp2bad=sp2;sp2bad.data.alloc.attr=0x11000000u;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&sp2bad)&&sp2bad.status==0x1f);
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&sp2)&&!sp2.status&&sp2.data.alloc.offset==0x12000000);
                struct nvg_rm_free sp2f={.root=a.object,.parent=dc.object,.object=0x9ac6};
                assert(!nvg_guest_root_free(c,&sp2f)&&!sp2f.status);
                puts("RM_WORKER_ICD_SPARSE_VA_FIXTURE PASS: provided-name 32MiB sparse VA in owned range, alignment/size/VASPACE/name refusal, DMA bind refused, free");
                /* Sparse residency color images (sparse probe, 2026-12-04): TEXTURE with the surface extent,
                 * single-sample and 4x; virtual-coverage samples, an over-limit extent, a lone width, the
                 * extent on an untyped reservation and samples on DEPTH are refused before RM. */
                {
                    struct nvg_heap32 tx=sp;tx.data.alloc.memory=0x9ac7;tx.data.alloc.offset=0;tx.data.alloc.type=2;tx.data.alloc.attr=0x9020004u;
                    tx.data.alloc.size=0x400000;tx.data.alloc.width=1024;tx.data.alloc.height=1024;
                    struct nvg_heap32 txbad=tx;txbad.data.alloc.attr=0x9020074u;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&txbad)&&txbad.status==0x1f);
                    txbad=tx;txbad.data.alloc.attr=0x9020064u;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&txbad)&&txbad.status==0x1f);
                    txbad=tx;txbad.data.alloc.width=40000;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&txbad)==-1&&*e==95);
                    txbad=tx;txbad.data.alloc.height=0;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&txbad)==-1&&*e==95);
                    txbad=tx;txbad.data.alloc.type=0;txbad.data.alloc.attr=0x9000000u;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&txbad)==-1&&*e==95);
                    txbad=tx;txbad.data.alloc.type=1;txbad.data.alloc.attr=0x1160074u;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&txbad)&&txbad.status==0x1f);
                    txbad=tx;txbad.data.alloc.type=1;txbad.data.alloc.attr=0x1160044u;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&txbad)&&txbad.status==0x1f);
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&tx)&&!tx.status&&tx.data.alloc.offset==0x14000000);
                    struct nvg_rm_free txf={.root=a.object,.parent=dc.object,.object=0x9ac7};
                    assert(!nvg_guest_root_free(c,&txf)&&!txf.status);
                    struct nvg_heap32 txc=tx;txc.data.alloc.offset=0;txc.data.alloc.attr=0x9021004u;   /* COMPR_REQUIRED: RTX 20 to 40 */
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&txc)&&!txc.status);assert(!nvg_guest_root_free(c,&txf)&&!txf.status);
                    struct nvg_heap32 tx4=tx;tx4.data.alloc.offset=0;tx4.data.alloc.attr=0x9020034u;
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&tx4)&&!tx4.status&&tx4.data.alloc.offset==0x14000000);
                    assert(!nvg_guest_root_free(c,&txf)&&!txf.status);
                    /* K1 24H241 (2026-12-10): a color image the ICD places in system memory (0xa2020004); 4 samples, compression,
                     * huge pages or uncached system memory stay refused */
                    struct nvg_heap32 txs=tx;txs.data.alloc.offset=0;txs.data.alloc.attr=0xa2020004u;
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&txs)&&!txs.status&&txs.data.alloc.offset==0x14000000);
                    assert(!nvg_guest_root_free(c,&txf)&&!txf.status);
                    /* the 8.4 MiB copy-route image of 16:03, without extent: RM's 2 MiB rounding is accepted, the root stays usable */
                    struct nvg_heap32 txr=tx;txr.data.alloc.offset=0;txr.data.alloc.attr=0xa2020004u;txr.data.alloc.size=0x870000;
                    txr.data.alloc.width=0;txr.data.alloc.height=0;
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&txr)&&!txr.status&&txr.data.alloc.size==0xa00000&&txr.data.alloc.offset==0x14000000);
                    assert(!nvg_guest_root_free(c,&txf)&&!txf.status);
                    struct nvg_heap32 txs2=tx;txs2.data.alloc.offset=0;txs2.data.alloc.attr=0xa2020004u;
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&txs2)&&!txs2.status);
                    assert(!nvg_guest_root_free(c,&txf)&&!txf.status);
                    const uint32_t sysbad[]={0xa2020034u,0xa2022004u,0xa3820004u,0x02020004u,0xa6020004u};
                    for(unsigned k=0;k<sizeof sysbad/sizeof *sysbad;k++){
                        txbad=tx;txbad.data.alloc.offset=0;txbad.data.alloc.attr=sysbad[k];
                        assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&txbad)&&txbad.status==0x1f);
                    }
                    txbad=tx;txbad.data.alloc.offset=0;txbad.data.alloc.type=1;txbad.data.alloc.attr=0xa2160004u;
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&txbad)&&txbad.status==0x1f);
                    /* 14th K1 (nvgmetal_caps msaa-2/4/8): the multisample depth attachment, DEPTH 2, 4 and 8 samples, 64 KiB */
                    for(unsigned k=0;k<3;k++){
                        struct nvg_heap32 dm=tx;dm.data.alloc.offset=0;dm.data.alloc.type=1;dm.data.alloc.attr=k==0?0x1160014u:k==1?0x1160024u:0x1160054u;
                        dm.data.alloc.size=0x10000;dm.data.alloc.width=64;dm.data.alloc.height=64;
                        assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&dm)&&!dm.status&&dm.data.alloc.offset==0x15000000);
                        assert(!nvg_guest_root_free(c,&txf)&&!txf.status);
                    }
                    puts("RM_WORKER_ICD_SPARSE_TEXTURE_VA_FIXTURE PASS: typed TEXTURE sparse VA with surface extent, 1 and 4 samples; multisample DEPTH 2/4/8; a system-memory color image (0xa2020004); virtual/6-sample, over-limit or lone extent and untyped extent refused; free");
                }
                puts("RM_WORKER_ICD_VIRTUAL_ATTR2_FIXTURE PASS: owned-range 1MiB attr 0xaa800000/attr2 5 reservation and free");
            }
            for(unsigned k=0;k<3;k++){
                struct nvg_heap32 local={.root=a.object,.parent=dc.object,.function=2};
                local.data.alloc.owner=0x474c0000u;local.data.alloc.memory=3;
                /* k 2: libcuda's interop context, the same VIDMEM family with MAP_NOT_REQUIRED (480 KiB observed) */
                local.data.alloc.flags=k==2?0x1c00d:0x1400d;local.data.alloc.attr2=4;
                local.data.alloc.size=k==2?0x78000:k?512:524288;local.data.alloc.range_end=UINT64_MAX;
                if(k==2){struct nvg_heap32 cached=local;cached.data.alloc.attr=0x800000u;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&cached)&&cached.status==0x1f);}   /* R8: RM decides */
                struct nvg_heap32 bad=local;bad.data.alloc.range_end=UINT64_MAX-1;
                assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&bad)==-1);
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&local)&&!local.status);
                if(!k){
                    struct nvg_heap32 virtual={.root=a.object,.parent=dc.object,.function=2,.vaspace=vc.object};
                    virtual.data.alloc.owner=a.object;virtual.data.alloc.flags=0xa0100;
                    virtual.data.alloc.attr=0x11000000u;virtual.data.alloc.attr2=5;
                    virtual.data.alloc.size=524288;virtual.data.alloc.alignment=512;
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&virtual)&&!virtual.status&&virtual.data.alloc.memory==0x9ac2);
                    struct nvg_rm_free freeva={.root=a.object,.parent=dc.object,.object=0x9ac2};
                    assert(!nvg_guest_root_free(c,&freeva)&&!freeva.status);
                    /* libcuda: ALIGNMENT_FORCE at 512 bytes for a sysmem VA in the owned range; other alignments refused */
                    struct nvg_heap32 cv={.root=a.object,.parent=dc.object,.function=2,.vaspace=vc.object};
                    cv.data.alloc.owner=a.object;cv.data.alloc.flags=0xa0100;cv.data.alloc.attr=0x2a800000u;cv.data.alloc.attr2=9;
                    cv.data.alloc.size=65536;cv.data.alloc.alignment=256;cv.data.alloc.range_begin=0x4000000;cv.data.alloc.range_end=0xdfffffffffu;
                    assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&cv)==-1);
                    cv.data.alloc.alignment=768;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&cv)==-1);
                    cv.data.alloc.alignment=512;
                    assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&cv)&&!cv.status&&cv.data.alloc.memory==0x9ac7);
                    struct nvg_rm_free freecv={.root=a.object,.parent=dc.object,.object=0x9ac7};
                    assert(!nvg_guest_root_free(c,&freecv)&&!freecv.status);
                }
                struct nvg_rm_free freeph={.root=a.object,.parent=dc.object,.object=3};
                assert(!nvg_guest_root_free(c,&freeph)&&!freeph.status);
            }
            puts("RM_WORKER_ICD_LOCAL_ARENA_FIXTURE PASS: full-range sentinel, 512KiB and 512-byte fallback, virtual alignment and ordered free");
            uint32_t boost[2]={2,2};
            struct nvg_rm_control boostq={.client=a.object,.object=sc.object,.cmd=0x2080200au,.params=(uintptr_t)boost,.size=8};
            boost[1]=UINT32_MAX;assert(nvg_guest_gpu_info(c,&boostq)==-1&&*e==95);
            boost[1]=2;boostq.object=0x789a;assert(nvg_guest_gpu_info(c,&boostq)==-1&&*e==22);
            boostq.object=sc.object;assert(!nvg_guest_gpu_info(c,&boostq)&&!boostq.status);
            setenv("NVG_CUDA_PERF_BOOST","0",1);
            boost[0]=0x12;boost[1]=UINT32_MAX;assert(nvg_guest_gpu_info(c,&boostq)==-1&&*e==95&&!cuda_boosts);   /* CUDA boost turned off */
            unsetenv("NVG_CUDA_PERF_BOOST");                                              /* on by default */
            assert(!nvg_guest_gpu_info(c,&boostq)&&!boostq.status&&cuda_boosts==1);
            boost[1]=3600;assert(nvg_guest_gpu_info(c,&boostq)==-1&&*e==95);          /* only the until-cleared form libcuda sends */
            boost[0]=0x32;boost[1]=UINT32_MAX;assert(nvg_guest_gpu_info(c,&boostq)==-1&&*e==95);   /* no ASYNC/PRIORITY/other bits */
            boost[0]=2;assert(nvg_guest_gpu_info(c,&boostq)==-1&&*e==95);             /* the ICD form stays two seconds */
            boost[0]=0x10;boost[1]=5;assert(nvg_guest_gpu_info(c,&boostq)==-1&&*e==95);   /* a CLEAR carries no duration */
            boostq.object=0x789a;boost[1]=0;assert(nvg_guest_gpu_info(c,&boostq)==-1&&*e==22);   /* foreign subdevice */
            boostq.object=sc.object;assert(!nvg_guest_gpu_info(c,&boostq)&&!boostq.status&&boost_clears==1);
            boost[0]=0x12;boost[1]=UINT32_MAX;assert(!nvg_guest_gpu_info(c,&boostq)&&!boostq.status&&cuda_boosts==2);   /* held until the subdevice goes */
            boost[0]=2;boost[1]=2;
            puts("RM_WORKER_ICD_VIRTUAL_ARENA_FIXTURE PASS: exact range, owned VA, native reservation, DMA bind and ordered free");
            struct nvg_rm_control wd={.client=a.object,.object=sc.object,.cmd=0x2080220bu};
            assert(!nvg_guest_gpu_info(c,&wd)&&!wd.status);
            wd.cmd=0x2080220cu;assert(!nvg_guest_gpu_info(c,&wd)&&!wd.status);
            wd.cmd=0x20802210u;assert(!nvg_guest_gpu_info(c,&wd)&&!wd.status);   /* soft disable */
            wd.cmd=0x2080220au;assert(nvg_guest_gpu_info(c,&wd)==-1&&*e==95);     /* never a hard disable */
            wd.cmd=0x2080220cu;assert(!nvg_guest_gpu_info(c,&wd)&&!wd.status);
            wd.object=dc.object;assert(!nvg_guest_gpu_info(c,&wd)&&wd.status==0x56);
            uint32_t ctxprop[3]={26,0xaaaa,0xbbbb};
            struct nvg_rm_control ctxq={.client=a.object,.object=dc.object,.cmd=0x801707u,.params=(uintptr_t)ctxprop,.size=12};
            assert(nvg_guest_gpu_info(c,&ctxq)==-1&&*e==95&&ctxprop[1]==0xaaaa);
            ctxprop[0]=8;ctxq.object=sc.object;assert(nvg_guest_gpu_info(c,&ctxq)==-1&&*e==22);
            ctxq.object=dc.object;ctxq.size=8;assert(nvg_guest_gpu_info(c,&ctxq)==-1&&*e==95);
            ctxq.size=12;assert(!nvg_guest_gpu_info(c,&ctxq)&&!ctxq.status&&ctxprop[0]==8&&ctxprop[1]==4096&&ctxprop[2]==0x50000);
            puts("RM_WORKER_CONTEXT_PROPERTIES_FIXTURE PASS: native context size/alignment, selector bounds and device ownership");
            uint32_t video[3]={0,0,0};
            struct nvg_rm_control vq={.client=a.object,.object=dc.object,.cmd=0x801c02u,.params=(uintptr_t)video,.size=12};
            assert(!nvg_guest_gpu_info(c,&vq)&&!vq.status&&(video[0]&255)==0x52);
            uint8_t enc[8]={0xaa,0,0,0,0,0,0,0xbb};
            struct nvg_count_pointer enc_caps={.count=6,.pointer=(uintptr_t)(enc+1)};
            vq.cmd=0x801b01u;vq.params=(uintptr_t)&enc_caps;vq.size=sizeof(enc_caps);
            assert(!nvg_guest_gpu_info(c,&vq)&&!vq.status&&enc[0]==0xaa&&enc[1]==0x52&&enc[7]==0xbb);
            enc_caps.count=7;assert(nvg_guest_gpu_info(c,&vq)==-1&&*e==95);
            puts("RM_WORKER_VIDEO_WATCHDOG_FIXTURE PASS: native decoder and encoder caps, bounded nested copy, watchdog pair");
            puts("RM_WORKER_PERF_BOOST_FIXTURE PASS: two seconds, owned subdevice, indefinite and foreign refusal; gated CUDA until-clear boost, CLEAR, and CLEAR before subdevice free");
            puts("RM_WORKER_ICD_HEAP_FIXTURE PASS: exact 128KiB/8448-byte/16KiB profiles, full range sentinel and free");
            {
                struct nvg_heap32 large={.root=a.object,.parent=dc.object,.function=2};
                large.data.alloc.owner=0x474c0000u;large.data.alloc.memory=2;
                large.data.alloc.flags=0x400du;large.data.alloc.attr=0x42000000u;large.data.alloc.attr2=8;
                large.data.alloc.size=NVG_WORKER_HEAP_MAX+65536;
                assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&large)==-1&&*e==95);
                large.data.alloc.size=UINT64_C(0x4000000);
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&large)&&!large.status&&large.data.alloc.size==UINT64_C(0x4000000));
                assert(nvg_worker_map_profile(large.data.alloc.size,0x8000)&&!nvg_worker_map_profile(NVG_WORKER_HEAP_MAX+4096,0));
                struct nvg_rm_free large_f={.root=a.object,.parent=dc.object,.object=2};
                assert(!nvg_guest_root_free(c,&large_f)&&!large_f.status);
                puts("RM_WORKER_LARGE_HEAP_FIXTURE PASS: 64 MiB native callback and hard ceiling refusal");
            }
            {   /* NV01_MEMORY_LOCAL_USER by RM_ALLOC64: the same allocation as NVOS32 ALLOC_SIZE, through the heap checks */
                struct {uint32_t owner,type,flags,width,height;int32_t pitch;uint32_t attr,attr2,format,compr,zcull,pad;
                    uint64_t range_lo,range_hi,size,alignment,offset,limit,address;uint32_t ctag,vaspace,internal,tag;int32_t numa;uint32_t pad2;} mp;
                _Static_assert(sizeof(mp)==128,"NV_MEMORY_ALLOCATION_PARAMS");
                #define MP_RESET() (memset(&mp,0,sizeof mp),mp.owner=0x474c0000u,mp.flags=0xd,mp.attr2=4,mp.size=0x200000)
                struct nvg_rm_alloc64 ma={.root=a.object,.parent=dc.object,.object=0x5c0c,.cls=0x40,.params=(uintptr_t)&mp};
                MP_RESET();mp.pitch=64;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)==-1&&*e==95);       /* ALLOC_SIZE has no pitch */
                MP_RESET();mp.tag=1;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)==-1&&*e==95);
                MP_RESET();mp.internal=1;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)==-1&&*e==95);
                MP_RESET();mp.attr=0x2000000u;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)==-1&&*e==95);   /* PCI: class 0x3e */
                MP_RESET();mp.flags|=0x80000u;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)==-1&&*e==95);   /* VIRTUAL: 0x3e */
                MP_RESET();mp.range_hi=0x1000000;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)==-1&&*e==95);   /* range without USE_BEGIN_END */
                MP_RESET();mp.attr2=8;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)&&ma.status==0x1f&&!memlocal_allocs);ma.status=0;   /* R8: RM decides */
                MP_RESET();ma.size=64;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)==-1&&*e==95);ma.size=0;
                ma.flags=1;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)==-1&&*e==95);ma.flags=0;
                ma.parent=sc.object;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)==-1&&!memlocal_allocs);ma.parent=dc.object;   /* not the device */
                assert(!memlocal_allocs);
                ma.size=128;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)&&!ma.status&&memlocal_allocs==1);
                assert(mp.offset==0x30000000&&mp.attr==0x800000u&&mp.limit==0x1fffff&&mp.size==0x200000&&mp.flags==0xd);   /* RM's outputs back */
                MP_RESET();assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)==-1&&memlocal_allocs==1);   /* the name is taken */
                struct nvg_rm_free mf={.root=a.object,.parent=dc.object,.object=0x5c0c};
                assert(!nvg_guest_root_free(c,&mf)&&!mf.status&&memlocal_frees==1);
                assert(!nvg_guest_root_free(c,&mf)&&mf.status==0x57&&memlocal_frees==1);
                /* libcuda's own form (k1cuctx3): client-owned 2 MiB VIDMEM, 2 MiB aligned, map not required */
                #define MP_CUDA() (memset(&mp,0,sizeof mp),mp.owner=a.object,mp.flags=0x1c101,mp.attr=0x18000000u,mp.size=0x200000,mp.alignment=0x200000)
                ma.object=0x5c0d;ma.size=0;
                MP_CUDA();mp.owner=0x474c0000u;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==1);}ma.status=0;   /* R8: RM decides */   /* not its own client */
                MP_CUDA();mp.size=0x100000;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==1);}ma.status=0;   /* R8: RM decides */    /* not whole 2 MiB */
                MP_CUDA();mp.alignment=0x10000;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==1);}ma.status=0;   /* R8: RM decides */
                MP_CUDA();mp.attr2=4;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==1);}ma.status=0;   /* R8: RM decides */
                MP_CUDA();mp.flags=0x1c100;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==1);}ma.status=0;   /* R8: RM decides */
                MP_CUDA();assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)&&!ma.status&&memlocal_allocs==2&&mp.offset==0x40000000&&mp.attr==0x19000000u);
                mf.object=0x5c0d;assert(!nvg_guest_root_free(c,&mf)&&!mf.status&&memlocal_frees==2);
                /* NV01_MEMORY_SYSTEM (0x3e): the same ALLOC_SIZE with LOCATION other than VIDMEM, through the same heap profiles */
                ma.cls=0x3e;ma.object=2;
                MP_RESET();assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)==-1&&*e==95);   /* VIDMEM is 0x40's */
                MP_RESET();mp.attr=0x42000000u;mp.attr2=8;mp.size=0x4000000;mp.flags|=0x80000u;
                assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)==-1&&*e==95);   /* VIRTUAL is 0x50a0 */
                MP_RESET();mp.attr=0x42000000u;mp.attr2=9;mp.size=0x4000000;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)&&ma.status==0x1f);ma.status=0;   /* R8: RM decides */
                MP_RESET();mp.attr=0x42000000u;mp.attr2=8;mp.size=0x4000000;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)&&!ma.status&&mp.size==0x4000000);   /* the ICD's PCI heap profile */
                struct nvg_rm_free sf2={.root=a.object,.parent=dc.object,.object=2};
                assert(!nvg_guest_root_free(c,&sf2)&&!sf2.status);
                /* libcuda's own form (k1cuctx9): client-owned 41 MiB WRITE_COMBINE noncontiguous PCI, map not required */
                #define MP_SYS() (memset(&mp,0,sizeof mp),mp.owner=a.object,mp.flags=0xc001,mp.attr=0x5a000000u,mp.size=0x2900000)
                ma.object=0x5c0e;
                const unsigned ms=memlocal_allocs,fs=memlocal_frees;
                MP_SYS();mp.owner=0x474c0000u;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms);}ma.status=0;   /* not its own client */
                MP_SYS();mp.size=0x2900800;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms);}ma.status=0;    /* not whole pages */
                MP_SYS();mp.attr=0x1a000000u;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms);}ma.status=0;   /* not write-combined */
                MP_SYS();mp.alignment=0x200000;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms);}ma.status=0;
                MP_SYS();mp.attr2=4;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms);}ma.status=0;
                MP_SYS();mp.attr=0x58000000u;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms);}ma.status=0;   /* VIDMEM: 0x40's */
                MP_SYS();assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)&&!ma.status&&memlocal_allocs==ms+1&&mp.limit==0x28fffff);
                struct nvg_rm_free sf3={.root=a.object,.parent=dc.object,.object=0x5c0e};
                assert(!nvg_guest_root_free(c,&sf3)&&!sf3.status&&memlocal_frees==fs+1);
                /* and its notifier page (k1cuctx12): NOTIFIER, CACHED, owned by the Device; RM gets the Device's native handle */
                #define MP_NOT() (memset(&mp,0,sizeof mp),mp.owner=dc.object,mp.type=13,mp.flags=0xc001,mp.attr=0x3a000000u,mp.size=0x1000)
                ma.object=0x5c0f;
                MP_NOT();mp.owner=a.object;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms+1);}ma.status=0;   /* not its Device */
                MP_NOT();mp.type=0;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms+1);}ma.status=0;
                MP_NOT();mp.type=7;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms+1);}ma.status=0;
                MP_NOT();mp.size=0x1800;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms+1);}ma.status=0;
                MP_NOT();mp.size=0x20000;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms+1);}ma.status=0;
                MP_NOT();mp.attr=0x5a000000u;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms+1);}ma.status=0;   /* WC is the other profile */
                MP_NOT();assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)&&!ma.status&&memlocal_allocs==ms+2&&mp.limit==0xfff);
                struct nvg_rm_free nf4={.root=a.object,.parent=dc.object,.object=0x5c0f};
                assert(!nvg_guest_root_free(c,&nf4)&&!nf4.status&&memlocal_frees==fs+2);
                /* and its 2 MiB CACHED sysmem (cuc1): client-owned, type 0, attr2 GPU_CACHEABLE_YES */
                #define MP_CSY() (memset(&mp,0,sizeof mp),mp.owner=a.object,mp.flags=0xc001,mp.attr=0x3a000000u,mp.attr2=4,mp.size=0x200000)
                ma.object=0x5c10;
                MP_CSY();mp.owner=dc.object;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms+2);}ma.status=0;   /* not its own client */
                MP_CSY();mp.attr2=2;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms+2);}ma.status=0;   /* GPU_CACHEABLE_NO */
                MP_CSY();mp.attr2=8;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms+2);}ma.status=0;
                MP_CSY();mp.type=7;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms+2);}ma.status=0;
                MP_CSY();mp.size=0x200800;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms+2);}ma.status=0;
                MP_CSY();mp.alignment=0x200000;ma.status=0;{int r_=nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma);assert((r_==-1||ma.status==0x1f)&&memlocal_allocs==ms+2);}ma.status=0;
                MP_CSY();assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ma)&&!ma.status&&memlocal_allocs==ms+3&&mp.limit==0x1fffff);
                struct nvg_rm_free cf5={.root=a.object,.parent=dc.object,.object=0x5c10};
                assert(!nvg_guest_root_free(c,&cf5)&&!cf5.status&&memlocal_frees==fs+3);
                #undef MP_CSY
                #undef MP_NOT
                #undef MP_SYS
                ma.cls=0x40;
                #undef MP_CUDA
                #undef MP_RESET
                puts("RM_WORKER_MEMORY_LOCAL_USER_FIXTURE PASS: class 0x40 and 0x3e (by LOCATION, as RM) as RM's ALLOC_SIZE, libcuda's 2 MiB client-owned VIDMEM, 41 MiB WC sysmem, 2 MiB cached sysmem and Device-owned notifier page, uncarried fields, PCI/VIRTUAL, size, owner and profile refusal, outputs and free");
            }
            struct nvg_tsg_params tp={.vaspace=vc.object,.engine=1};
            struct nvg_rm_alloc64 ta={.root=a.object,.parent=dc.object,.object=0xcef80000,.cls=NVG_RM_TSG,.params=(uintptr_t)&tp};
            tp.vaspace=0x89ab;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ta)==-1&&*e==95&&!tsg_allocs);
            tp.vaspace=0;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ta)==-1&&*e==95&&!tsg_allocs);   /* no VA: only on a MULTIPLE_VASPACES device */
            tp.vaspace=vc.object;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ta)&&!ta.status&&tsg_allocs==1);
            assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ta)==-1&&*e==22&&tsg_allocs==1);
            struct nvg_rm_free tf={.root=a.object,.parent=dc.object,.object=ta.object};
            struct nvg_ctxshare_params ctx_params={.vaspace=vc.object};
            struct nvg_rm_alloc64 ca={.root=a.object,.parent=ta.object,.object=0xcef90000,.cls=NVG_RM_CTXSHARE,.params=(uintptr_t)&ctx_params};
            ctx_params.vaspace=0x89ab;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ca)==-1&&*e==95);
            ctx_params.vaspace=vc.object;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ca)&&!ca.status);
            assert(nvg_guest_root_free(c,&tf)==-1&&*e==16&&!tsg_frees);
            struct nvg_rm_free cf={.root=a.object,.parent=ta.object,.object=ca.object};
            assert(!nvg_guest_root_free(c,&cf)&&!cf.status);
            assert(!nvg_guest_root_free(c,&tf)&&!tf.status&&tsg_frees==1);
            {   /* a copy-engine TSG (cuc5): only a copy engine the GPU listed, sent to RM as asked */
                tp.engine=0xe;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ta)==-1&&*e==95&&tsg_allocs==1);   /* not listed */
                tp.engine=0x5;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ta)==-1&&*e==95&&tsg_allocs==1);   /* not a copy engine */
                tp.engine=0xd;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ta)&&!ta.status&&tsg_allocs==2);
                assert(!nvg_guest_root_free(c,&tf)&&!tf.status&&tsg_frees==2);
                tp.engine=1;
            }
            if(xvas>xvas_freed){   /* R4: TSG and subcontext on libcuda's second VA space (0xfade0033), RM checks it */
                unsigned t0=tsg_allocs,f0=tsg_frees;
                tp.vaspace=0xfade0033;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ta)&&!ta.status&&tsg_allocs==t0+1);
                ctx_params=(struct nvg_ctxshare_params){.vaspace=0xfade0033};
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ca)&&!ca.status);
                struct nvg_rm_free xf2={.root=a.object,.parent=dc.object,.object=0xfade0033};
                assert(nvg_guest_root_free(c,&xf2)==-1&&*e==16);   /* still used by them */
                assert(!nvg_guest_root_free(c,&cf)&&!cf.status);
                assert(!nvg_guest_root_free(c,&tf)&&!tf.status&&tsg_frees==f0+1);
                tp.vaspace=vc.object;
                puts("RM_WORKER_SECOND_VA_TSG_FIXTURE PASS: TSG and subcontext on the second VA as its native handle, VA kept until they go");
            }
            puts("RM_WORKER_ICD_CTXSHARE_FIXTURE PASS: TSG and VA ownership, native context creation, child-first free");
            puts("RM_WORKER_ICD_TSG_FIXTURE PASS: owned class and VA translation, duplicate refusal and free");
            puts("RM_WORKER_MULTI_HEAP_FIXTURE PASS: two physical and two virtual allocations coexist, collision refused and owned free");
            puts("RM_WORKER_VIRTUAL_HEAP_FIXTURE PASS: exact fixed GPU VA reservation, owned VASPACE, alignment and native free");
            struct nvg_rm_free lf={.root=a.object,.parent=dc.object,.object=la.object};
            assert(!nvg_guest_root_free(c,&lf)&&!lf.status&&legacy_frees==1);
            puts("RM_WORKER_UUID_LEGACY_VIRTUAL_FIXTURE PASS: typed UUID and 24-byte virtual memory with native VA translation");
            struct nvg_rm_alloc64 b={.cls=NVG_ROOT_LEGACY};
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&b)&&!b.status&&b.object==0x1235);
            struct nvg_gpu_probed_ids b_ids={0};
            struct nvg_rm_control bq={.client=b.object,.object=b.object,.cmd=NVG_GPU_PROBED_IDS,.params=(uintptr_t)&b_ids,.size=sizeof(b_ids)};
            assert(!nvg_guest_gpu_info(c,&bq)&&!bq.status);
            /* Actual ICD creates the shared root without a separate attach. */
            struct nvg_gpu_info b_info={.gpu_id=0x100};
            bq.cmd=NVG_GPU_ID_INFO;bq.params=(uintptr_t)&b_info;bq.size=sizeof(b_info);
            assert(!nvg_guest_gpu_info(c,&bq)&&!bq.status);
            struct nvg_gpu_uuid shared_uuid={.gpu_id=0x100,.flags=2};
            struct nvg_rm_control shared_uq={.client=b.object,.object=b.object,.cmd=NVG_GPU_UUID_FROM_ID,.params=(uintptr_t)&shared_uuid,.size=sizeof(shared_uuid)};
            assert(nvg_guest_gpu_info(c,&shared_uq)==-1&&*e==22&&!shared_uuid.length);
            struct nvg_device_params b_dp={.share=a.object,.flags=4};
            struct nvg_rm_alloc b_dev={.root=b.object,.parent=b.object,.object=0xbeef0003,
                .cls=NVG_RM_DEVICE,.params=(uintptr_t)&b_dp,.size=sizeof(b_dp)};
            b_dp.share=b.object;assert(nvg_guest_root_alloc(c,&b_dev)==-1&&*e==22);
            b_dp.share=0xdead;assert(nvg_guest_root_alloc(c,&b_dev)==-1&&*e==22);
            b_dp.share=a.object;assert(!nvg_guest_root_alloc(c,&b_dev)&&!b_dev.status);
            puts("RM_WORKER_SHARED_DEVICE_FIXTURE PASS: identical native device handles in distinct RM clients");
            shared_uuid.gpu_id=0x101;assert(nvg_guest_gpu_info(c,&shared_uq)==-1&&*e==22&&!shared_uuid.length);
            shared_uuid.gpu_id=0x100;shared_uuid.flags=1;assert(nvg_guest_gpu_info(c,&shared_uq)==-1&&*e==95&&!shared_uuid.length);
            shared_uuid.flags=2;
            assert(!nvg_guest_gpu_info(c,&shared_uq)&&!shared_uq.status&&shared_uuid.length==16&&shared_uuid.uuid[0]==0x5a&&!shared_uuid.uuid[16]);
            puts("RM_WORKER_SHARED_UUID_FIXTURE PASS: native UUID on owned shared device without own attach, foreign GPU and flag refusal");
            struct nvg_subdevice_params bs={0};
            struct nvg_rm_alloc b_sub={.root=b.object,.parent=b_dev.object,.object=0xbeef0004,
                .cls=NVG_RM_SUBDEVICE,.params=(uintptr_t)&bs,.size=sizeof(bs)};
            b_sub.object=b_dev.object;assert(nvg_guest_root_alloc(c,&b_sub)==-1&&*e==22);
            b_sub.object=0xbeef0004;assert(!nvg_guest_root_alloc(c,&b_sub)&&!b_sub.status);
            struct nvg_gpu_info_v2 gi={.count=2};
            gi.entries[0].index=0x2c;gi.entries[1].index=0x3d;gi.entries[0].data=0xdead;
            struct nvg_rm_control gq={.client=b.object,.object=b_sub.object,.cmd=NVG_GPU_INFO_V2,
                .params=(uintptr_t)&gi,.size=sizeof(gi)};
            gi.entries[1].index=73;assert(!nvg_guest_gpu_info(c,&gq)&&gq.status==0x1f&&info_v2_calls==1);info_v2_calls=0;
            gi.entries[1].index=0x3d;
            assert(!nvg_guest_gpu_info(c,&gq)&&!gq.status&&info_v2_calls==1&&gi.entries[0].data==0x120&&gi.entries[1].index==(0x3du|0x80000000u));   /* PC2: RM's answer as it is */
            {   /* GPU_GET_GID_INFO: index 0, binary SHA-1 UUID of the owned subdevice; the guest's buffer is not sent */
                struct nvg_gid_info gid={.index=1,.flags=NVG_GID_FLAGS_BINARY,.length=7};memset(gid.data,0xee,sizeof(gid.data));
                struct nvg_rm_control gc={.client=b.object,.object=b_sub.object,.cmd=NVG_GPU_GID_INFO,.params=(uintptr_t)&gid,.size=sizeof(gid)};
                {unsigned n0=rm_r11_calls;assert(!nvg_guest_gpu_info(c,&gc)&&gc.status==0x1f&&rm_r11_calls==n0+1);}gid.index=0;
                gid.flags=0x8;assert(!nvg_guest_gpu_info(c,&gc)&&gc.status==0x1f);gid.flags=NVG_GID_FLAGS_BINARY;
                gc.size=264;assert(nvg_guest_gpu_info(c,&gc)==-1&&*e==95);gc.size=sizeof(gid);
                gc.object=b_dev.object;assert(!nvg_guest_gpu_info(c,&gc)&&gc.status==0x56);gc.object=b_sub.object;
                {   struct nvg_gpu_atomics at={.cap_type=2};memset(at.op,0xee,sizeof(at.op));
                    struct nvg_rm_control ac={.client=b.object,.object=b_sub.object,.cmd=NVG_BUS_GPU_ATOMICS,.params=(uintptr_t)&at,.size=sizeof(at)};
                    assert(!nvg_guest_gpu_info(c,&ac)&&ac.status==0x1f);at.cap_type=0;at.dbdf=0x100;
                    assert(!nvg_guest_gpu_info(c,&ac)&&ac.status==0x1f);at.dbdf=0;
                    assert(!nvg_guest_gpu_info(c,&ac)&&!ac.status&&at.op[0].supported==1&&at.op[0].pad[1]==0x77&&at.op[0].attributes==0x19);   /* PC2: RM's answer as it is */
                }
                assert(!nvg_guest_gpu_info(c,&gc)&&!gc.status&&gid.length==16&&gid.data[0]==0x5a&&gid.data[15]==0x5a&&gid.data[16]==0xee);
            }
            struct nvg_rm_alloc64 display={.root=b.object,.parent=b_dev.object,.object=0xbeef0005,
                .cls=NVG_RM_DISPLAY_COMMON};
            display.object=b_sub.object;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&display)==-1&&*e==22&&!display_allocs);
            display.object=0xbeef0005;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&display)&&!display.status&&display_allocs==1);
            assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&display)==-1&&*e==16);
            puts("RM_WORKER_CLIENT_SCOPED_FIXTURE PASS: repeated device/subdevice handles, GPU info array, display object");
            struct nvg_va_caps implicit_va={0};
            struct nvg_rm_control implicit_q={.client=b.object,.object=b_dev.object,.cmd=NVG_DMA_VA_CAPS,.params=(uintptr_t)&implicit_va,.size=sizeof(implicit_va)};
            assert(!nvg_guest_gpu_info(c,&implicit_q)&&!implicit_q.status&&implicit_va.va_bits==57&&!implicit_va.vaspace);
            struct nvg_rm_alloc64 bin={.root=b.object,.parent=b_sub.object,.object=0xbeef2081,.cls=NVG_RM_BINAPI};
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&bin)&&!bin.status);
            {   /* X5: NV2081 control too short for a handle goes to RM on the translated BINAPI object */
                uint8_t bv[4]={0x5a,0,0,0};
                struct nvg_rm_control bq={.client=b.object,.object=bin.object,.cmd=0x20810107u,.params=(uintptr_t)bv,.size=2};
                assert(!nvg_guest_gpu_info(c,&bq)&&!bq.status&&bv[1]==0x77);
                static uint8_t big[1376];big[0]=0x11;big[1375]=0x22;
                struct nvg_rm_control bb={.client=b.object,.object=bin.object,.cmd=0x20810108u,.params=(uintptr_t)big,.size=1376};
                assert(!nvg_guest_gpu_info(c,&bb)&&bb.status==0x1f&&big[4]==0);   /* RM decides; a failed status copies nothing back */
                bb.size=(2u<<20)+1;assert(nvg_guest_gpu_info(c,&bb)==-1&&*e==22);  /* over RM's own parameter limit */
                bq.size=2;bq.object=b_sub.object;assert(nvg_guest_gpu_info(c,&bq)==-1&&*e==22);   /* not a BINAPI object */
                puts("RM_WORKER_BINAPI_CONTROL_FIXTURE PASS: NV2081 controls of any size forwarded to RM on the native BINAPI object, RM's status returned, size limit and object refusal");
            }
            struct nvg_rm_free bf={.root=b.object,.parent=b_sub.object,.object=bin.object};
            assert(!nvg_guest_root_free(c,&bf)&&!bf.status);
            /* cuInit's form: NV2081_ALLOC_PARAMETERS present with paramsSize 0 (RM copies 4 bytes); reserved must be 0 */
            struct nvg_binapi_params binp={.reserved=1};
            struct nvg_rm_alloc64 bin2={.root=b.object,.parent=b_sub.object,.object=0xbeef2082,.cls=NVG_RM_BINAPI,.params=(uintptr_t)&binp};
            assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&bin2)==-1&&*e==95);
            binp.reserved=0;
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&bin2)&&!bin2.status);
            struct nvg_rm_free bf2={.root=b.object,.parent=b_sub.object,.object=bin2.object};
            assert(!nvg_guest_root_free(c,&bf2)&&!bf2.status);
            struct nvg_engine_partners ep={.engine=1,.cls=0xca6f};
            struct nvg_rm_control engine_query={.client=b.object,.object=b_sub.object,.cmd=NVG_ENGINE_PARTNERS,.params=(uintptr_t)&ep,.size=sizeof(ep)};
            assert(!nvg_guest_gpu_info(c,&engine_query)&&!engine_query.status&&ep.count==1&&ep.ids[0]==2);
            struct nvg_ce_caps_v2 cp2={.engine=2};engine_query.cmd=NVG_CE_CAPS_V2;engine_query.params=(uintptr_t)&cp2;engine_query.size=sizeof(cp2);
            assert(!nvg_guest_gpu_info(c,&engine_query)&&!engine_query.status&&cp2.caps[0]==0x34);
            struct nvg_ce_pce_mask cm={.engine=2};engine_query.cmd=NVG_CE_PCE_MASK;engine_query.params=(uintptr_t)&cm;engine_query.size=sizeof(cm);
            assert(!nvg_guest_gpu_info(c,&engine_query)&&!engine_query.status&&cm.mask==3);
            uint8_t persist=0;engine_query.cmd=NVG_VIDMEM_PERSISTENCE;engine_query.params=(uintptr_t)&persist;engine_query.size=1;
            assert(!nvg_guest_gpu_info(c,&engine_query)&&!engine_query.status&&persist==1);
            struct nvg_count_pointer el_old={0};
            struct nvg_rm_control el_query={.client=b.object,.object=b_sub.object,.cmd=NVG_ENGINE_LIST_LEGACY,.params=(uintptr_t)&el_old,.size=sizeof(el_old)};
            assert(!nvg_guest_gpu_info(c,&el_query)&&!el_query.status&&el_old.count==2);
            uint32_t el_guard[4]={0xdead,0,0,0xbeef};
            el_old.pointer=(uintptr_t)&el_guard[1];
            assert(!nvg_guest_gpu_info(c,&el_query)&&!el_query.status&&el_guard[1]==NVG_ENGINE_GRAPHICS&&el_guard[2]==0xd&&el_guard[0]==0xdead&&el_guard[3]==0xbeef);
            el_old.count=0;assert(nvg_guest_gpu_info(c,&el_query)==-1&&*e==95);
            puts("RM_WORKER_LEGACY_ENGINE_FIXTURE PASS: V2 native query, bounded nested output and count");
            puts("RM_WORKER_INIT_ENGINE_FIXTURE PASS: BINAPI allocation/free, engine partners, CE caps and mask, VRAM persistence");
            puts("RM_WORKER_IMPLICIT_VA_CAPS_FIXTURE PASS: native default VA query before explicit duplicate");
            struct nvg_dup55 duplicate={.client=b.object,.parent=b_dev.object,.object=0xbeef0300,
                .source_client=a.object,.source_object=vc.object,.flags=1};
            assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DUP_OBJECT,&duplicate)==-1&&*e==95&&!dup_calls);
            duplicate.flags=0;duplicate.source_object=0x89ab;
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DUP_OBJECT,&duplicate)&&duplicate.status==0x57&&!dup_calls);   /* RM's own name is no guest handle: not found, nothing reaches RM */
            duplicate.status=0;duplicate.source_object=vc.object;
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DUP_OBJECT,&duplicate)&&!duplicate.status&&dup_calls==1);
            assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DUP_OBJECT,&duplicate)==-1&&*e==16&&dup_calls==1);
            {struct nvg_dup55 gone=duplicate;gone.object=0x7777001u;gone.source_object=0x7777002u;gone.status=0;   /* a source nobody has: RM's status, not errno */
             assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DUP_OBJECT,&gone)&&gone.status==0x57&&dup_calls==1);}
            {   /* CUDA IPC import: a source client of another process goes to RM, whose status the guest sees */
                struct nvg_dup55 foreign={.client=b.object,.parent=0xdead,.object=0xbeef0400,.source_client=0x7e57c11eu,.source_object=0x5c000080};
                assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DUP_OBJECT,&foreign)==-1&&*e==22&&!foreign_dups);   /* not under its device */
                foreign.parent=b_dev.object;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DUP_OBJECT,&foreign)&&foreign.status==0x1b&&foreign_dups==1);   /* RM's refusal, nothing tracked */
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_DUP_OBJECT,&foreign)&&!foreign.status&&foreign_dups==2);
                assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DUP_OBJECT,&foreign)==-1&&*e==22&&foreign_dups==2);   /* the name is taken now */
                puts("RM_WORKER_FOREIGN_DUP_FIXTURE PASS: another process's shared memory, destination checked, RM status passed, tracked once");
            }
            struct nvg_dma_caps cap={.count=7};
            struct nvg_rm_control cc={.client=b.object,.object=b_dev.object,.cmd=NVG_DMA_CAPS,.params=(uintptr_t)&cap,.size=sizeof(cap)};
            assert(nvg_guest_gpu_info(c,&cc)==-1&&*e==95);
            cap.count=8;assert(!nvg_guest_gpu_info(c,&cc)&&!cc.status&&cap.caps[0]==0x14);
            {   /* HOST_GET_CAPS_V2: 3 inline bytes on the owned device only; the guest's bytes are not sent */
                uint8_t ht[4]={0x77,0x77,0x77,0x99};
                struct nvg_rm_control hc={.client=b.object,.object=b_dev.object,.cmd=NVG_HOST_CAPS_V2,.params=(uintptr_t)ht,.size=4};
                assert(nvg_guest_gpu_info(c,&hc)==-1&&*e==95);hc.size=3;
                hc.object=0xdead;assert(nvg_guest_gpu_info(c,&hc)==-1&&*e==22);hc.object=b_dev.object;
                assert(!nvg_guest_gpu_info(c,&hc)&&!hc.status&&ht[0]==0x21&&!ht[1]&&ht[2]==0x04&&ht[3]==0x99);
                uint8_t ft[3]={0x77,0x77,0x77};   /* FB_GET_CAPS_V2 called directly: the same inline form */
                struct nvg_rm_control fc={.client=b.object,.object=b_dev.object,.cmd=NVG_FB_CAPS_V2,.params=(uintptr_t)ft,.size=3};
                assert(!nvg_guest_gpu_info(c,&fc)&&!fc.status&&ft[0]==0x31&&!ft[1]&&!ft[2]);
            }
            struct nvg_va_caps vac={.vaspace=0xdead};
            cc.cmd=NVG_DMA_VA_CAPS;cc.params=(uintptr_t)&vac;cc.size=sizeof(vac);
            assert(nvg_guest_gpu_info(c,&cc)==-1&&*e==22);
            vac.vaspace=duplicate.object;assert(!nvg_guest_gpu_info(c,&cc)&&!cc.status&&vac.va_bits==57&&vac.vaspace==duplicate.object);
            unsigned char bytes[25];memset(bytes,0xa5,sizeof(bytes));
            struct nvg_count_pointer cp={.count=3,.pointer=(uintptr_t)(bytes+1)};
            cc.params=(uintptr_t)&cp;cc.size=sizeof(cp);cc.cmd=NVG_FB_CAPS_LEGACY;
            assert(!nvg_guest_gpu_info(c,&cc)&&!cc.status&&bytes[1]==0x31&&bytes[0]==0xa5&&bytes[4]==0xa5);
            cp.count=2;cc.cmd=NVG_FIFO_CAPS_LEGACY;
            assert(!nvg_guest_gpu_info(c,&cc)&&!cc.status&&bytes[1]==0x31&&cp.pointer==(uintptr_t)(bytes+1));
            cp.count=23;cc.cmd=NVG_GR_CAPS_LEGACY;
            assert(!nvg_guest_gpu_info(c,&cc)&&!cc.status&&bytes[1]==0x42&&bytes[24]==0xa5);
            struct nvg_info_pair gp[2]={{12,UINT32_MAX},{63,UINT32_MAX}};
            cp.count=2;cp.pointer=(uintptr_t)gp;cc.cmd=NVG_GR_INFO_LEGACY;
            assert(nvg_guest_gpu_info(c,&cc)==-1&&*e==95);
            gp[1].index=34;assert(!nvg_guest_gpu_info(c,&cc)&&!cc.status&&gp[0].data==0x120&&gp[1].data==24);
            puts("RM_WORKER_DEVICE_CAPS_FIXTURE PASS: six controls, VA ownership, bounded nested tables and canaries");
            struct nvg_bus_info_v2 bi={.count=2};
            bi.entries[0].index=3;bi.entries[1].index=0x20;bi.entries[0].data=0xdead;
            struct nvg_rm_control xc={.client=b.object,.object=b_sub.object,.cmd=NVG_BUS_INFO_V2,.params=(uintptr_t)&bi,.size=sizeof(bi)};
            assert(nvg_guest_gpu_info(c,&xc)==-1&&*e==95&&bi.entries[0].data==0xdead);
            bi.entries[1].index=0x33;assert(!nvg_guest_gpu_info(c,&xc)&&!xc.status&&bi.entries[0].data==7);
            struct nvg_info_pair fb2[2]={{8,0},{0x44,0}};
            cp.count=2;cp.pointer=(uintptr_t)fb2;xc.cmd=NVG_FB_INFO_LEGACY;xc.params=(uintptr_t)&cp;xc.size=sizeof(cp);
            assert(!nvg_guest_gpu_info(c,&xc)&&!xc.status&&fb2[0].data==8192&&fb2[1].data==1024);
            struct nvg_sub_gr_info sgr={.count=2,.pointer=(uintptr_t)gp};
            xc.cmd=NVG_SUB_GR_INFO;xc.params=(uintptr_t)&sgr;xc.size=sizeof(sgr);
            sgr.route.flags=2;assert(nvg_guest_gpu_info(c,&xc)==-1&&*e==95);
            sgr.route.flags=0;assert(!nvg_guest_gpu_info(c,&xc)&&!xc.status&&gp[0].data==0x120);
            struct nvg_ecc_status ecc={0};ecc.units[0]=123;
            xc.cmd=NVG_ECC_STATUS;xc.params=(uintptr_t)&ecc;xc.size=sizeof(ecc);
            assert(!nvg_guest_gpu_info(c,&xc)&&xc.status==0x56&&ecc.units[0]==123);
            struct nvg_sm_order sm={0};xc.cmd=NVG_GLOBAL_SM_ORDER;xc.params=(uintptr_t)&sm;xc.size=sizeof(sm);
            assert(!nvg_guest_gpu_info(c,&xc)&&!xc.status&&sm.num_sm==24&&sm.num_tpc==12);
            struct nvg_gpc_mask gpc={.mask=0x77,.pad=0x88};xc.cmd=NVG_GR_GPC_MASK;xc.params=(uintptr_t)&gpc;xc.size=sizeof(gpc);
            gpc.route.flags=1;assert(nvg_guest_gpu_info(c,&xc)==-1&&*e==95);gpc.route.flags=0;
            assert(!nvg_guest_gpu_info(c,&xc)&&!xc.status&&gpc.mask==0x3&&!gpc.pad);
            struct nvg_tpc_mask tpc={.gpc=32,.mask=0x55};xc.cmd=NVG_GR_TPC_MASK;xc.params=(uintptr_t)&tpc;xc.size=sizeof(tpc);
            assert(nvg_guest_gpu_info(c,&xc)==-1&&*e==95);tpc.gpc=1;
            tpc.route.route=5;assert(nvg_guest_gpu_info(c,&xc)==-1&&*e==95);tpc.route.route=0;
            assert(!nvg_guest_gpu_info(c,&xc)&&!xc.status&&tpc.gpc==1&&tpc.mask==0xf);
            struct nvg_gr_caps_v2 grc;memset(&grc,0x33,sizeof(grc));grc.route=(struct nvg_gr_route){0};grc.populated=1;
            xc.cmd=NVG_SUB_GR_CAPS_V2;xc.params=(uintptr_t)&grc;xc.size=sizeof(grc);
            assert(nvg_guest_gpu_info(c,&xc)==-1&&*e==95);grc.populated=0;   /* a populated table would be returned as is */
            struct nvg_lce_shim shim={.engine=0x13,.shim=9,.local=9};xc.cmd=NVG_CE_LCE_SHIM_INFO;xc.params=(uintptr_t)&shim;xc.size=sizeof(shim);
            assert(nvg_guest_gpu_info(c,&xc)==-1&&*e==95);shim.engine=0x34;
            assert(!nvg_guest_gpu_info(c,&xc)&&!xc.status&&shim.engine==0x34&&shim.shim==1&&shim.local==2);
            struct nvg_sm_issue_rate sr;memset(&sr,0x44,sizeof(sr));xc.cmd=NVG_GR_SM_ISSUE_RATE;xc.params=(uintptr_t)&sr;xc.size=sizeof(sr);
            assert(nvg_guest_gpu_info(c,&xc)==-1&&*e==95);sr.route=(struct nvg_gr_route){0};
            assert(!nvg_guest_gpu_info(c,&xc)&&!xc.status&&sr.rate[2]==3&&!sr.rate[0]&&!sr.pad[0]);
            sm_rate_value=7;assert(nvg_guest_gpu_info(c,&xc)==-1&&*e==5);sm_rate_value=3;
            {   static struct nvg_gr_fs_info fs;memset(&fs,0x66,sizeof(fs));fs.count=3;
                fs.q[0].type=1;fs.q[1].type=3;fs.q[1].data[0]=2;fs.q[2].type=7;
                xc.cmd=NVG_GRMGR_FS_INFO;xc.params=(uintptr_t)&fs;xc.size=sizeof(fs);
                assert(!nvg_guest_gpu_info(c,&xc)&&xc.status==0x1f);fs.q[2].type=11;   /* other query types: RM decides */
                fs.q[1].data[0]=32;assert(!nvg_guest_gpu_info(c,&xc)&&xc.status==0x1f);fs.q[1].data[0]=2;
                assert(!nvg_guest_gpu_info(c,&xc)&&!xc.status&&fs.q[0].data[0]==4&&fs.q[1].data[0]==2&&fs.q[1].data[1]==0xf&&
                       !fs.q[1].data[2]&&fs.q[2].data[0]==1&&fs.q[2].status==0x56&&!fs.q[0].reserved[0]&&!fs.q[5].data[0]&&!fs.reserved[0]);
            }
            xc.cmd=NVG_SUB_GR_CAPS_V2;xc.params=(uintptr_t)&grc;xc.size=sizeof(grc);
            assert(!nvg_guest_gpu_info(c,&xc)&&!xc.status&&grc.caps[0]==0x42&&grc.caps[1]==0&&grc.caps[22]==7&&grc.populated==1&&!grc.pad2[3]);
            uint32_t zcull[10]={0};xc.cmd=NVG_ZCULL_INFO;xc.params=(uintptr_t)zcull;xc.size=sizeof(zcull);
            assert(!nvg_guest_gpu_info(c,&xc)&&!xc.status&&zcull[0]==32);
            uint8_t dcaps[2]={0};xc.cmd=NVG_DISPLAY_CAPS;xc.params=(uintptr_t)dcaps;xc.size=sizeof(dcaps);
            assert(nvg_guest_gpu_info(c,&xc)==-1&&*e==22);
            xc.object=display.object;assert(!nvg_guest_gpu_info(c,&xc)&&!xc.status&&dcaps[0]==3);
            uint64_t timer=0;xc.object=b_sub.object;xc.cmd=NVG_TIMER_TIME;xc.params=(uintptr_t)&timer;xc.size=8;
            assert(!nvg_guest_gpu_info(c,&xc)&&!xc.status&&timer==123456);
            subres_allocs=subres_frees=0;
            struct nvg_usermode_params um={.bar1=1,.priv=1};
            struct nvg_rm_alloc64 ua={.root=b.object,.parent=b_sub.object,.object=0xbeef1000,.cls=NVG_RM_HOPPER_USERMODE,.params=(uintptr_t)&um};
            assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ua)==-1&&*e==95&&!subres_allocs);
            um.priv=0;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ua)&&!ua.status);
            struct nvg_addr_space as={.object=ua.object};
            struct nvg_rm_control aq={.client=b.object,.object=b.object,.cmd=NVG_ADDR_SPACE_TYPE,.params=(uintptr_t)&as,.size=sizeof(as)};
            as.object=0xbee01000u;assert(nvg_guest_gpu_info(c,&aq)==-1&&*e==22);
            as.object=ua.object;assert(!nvg_guest_gpu_info(c,&aq)&&!aq.status&&as.object==ua.object&&as.type==3);
            as.type=0;as.map_flags=0x100002u;assert(!nvg_guest_gpu_info(c,&aq)&&!aq.status&&as.type==3);   /* 17-dic: every flag reaches RM, which reads only MAPPING */
            as.map_flags=0x80002u;assert(!nvg_guest_gpu_info(c,&aq)&&!aq.status&&as.type==3&&as.map_flags==0x80002u);as.map_flags=0;
            as.type=0;as.map_flags=0xc0000u;assert(!nvg_guest_gpu_info(c,&aq)&&!aq.status&&as.type==3&&as.map_flags==0xc0000u);   /* libcuda: MAP_FIXED|RESERVE_ON_UNMAP */
            as.type=0;as.map_flags=0x10000u;assert(!nvg_guest_gpu_info(c,&aq)&&!aq.status&&as.type==3);   /* MAPPING REFLECTED: RM answers */
            as.type=0;as.map_flags=0x20000u;assert(!nvg_guest_gpu_info(c,&aq)&&!aq.status&&as.type==3);   /* FIFO_MAPPING */
            as.type=0;as.map_flags=0x100u;assert(!nvg_guest_gpu_info(c,&aq)&&!aq.status&&as.type==3);as.map_flags=0;   /* SKIP_SIZE_CHECK: maps nothing */
            ua.object=0xbeef1001;assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ua)&&!ua.status);
            struct nvg_rusd_params ru={.mask=4};
            ua.object=0xbeef1002;ua.cls=NVG_RM_RUSD;ua.params=(uintptr_t)&ru;
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ua)&&!ua.status);
            ua.object=0xbeef1003;ua.cls=NVG_RM_ZBC;ua.params=0;
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ua)&&!ua.status&&subres_allocs==4);
            struct nvg_zbc_table_size zrange={.start=UINT32_MAX,.end=UINT32_MAX,.type=1};
            struct nvg_rm_control zquery={.client=b.object,.object=ua.object,.cmd=NVG_ZBC_TABLE_SIZE,.params=(uintptr_t)&zrange,.size=sizeof(zrange)};
            assert(!nvg_guest_gpu_info(c,&zquery)&&!zquery.status&&zrange.start==1&&zrange.end==15);
            zrange.type=4;assert(!nvg_guest_gpu_info(c,&zquery)&&zquery.status==0x1f);
            zrange.type=2;zquery.object=0xbeef1000;assert(!nvg_guest_gpu_info(c,&zquery)&&zquery.status==0x56);
            struct nvg_zbc_entry ze={.type=1,.index=3,.value={0xffffffff}};
            zquery.object=ua.object;zquery.cmd=NVG_ZBC_TABLE_ENTRY;zquery.params=(uintptr_t)&ze;zquery.size=sizeof(ze);
            ze.index=16;assert(!nvg_guest_gpu_info(c,&zquery)&&zquery.status==0x1f&&ze.value[0]==0xffffffff);
            ze.index=3;assert(!nvg_guest_gpu_info(c,&zquery)&&!zquery.status&&ze.valid==1&&ze.value[0]==0x12345678);
            zquery.object=0xbeef1000;assert(!nvg_guest_gpu_info(c,&zquery)&&zquery.status==0x56);
            zquery.object=ua.object;
            for(unsigned kind=1;kind<=3;kind++){
                zrange.type=kind;zquery.cmd=NVG_ZBC_TABLE_SIZE;zquery.params=(uintptr_t)&zrange;zquery.size=sizeof(zrange);
                assert(!nvg_guest_gpu_info(c,&zquery)&&!zquery.status);
                uint32_t clear[10]={0};
                clear[kind==1?8:1]=1;
                zquery.cmd=kind==1?0x90960101u:kind==2?0x90960102u:0x90960105u;
                zquery.params=(uintptr_t)clear;zquery.size=kind==1?40:12;
                clear[kind==1?9:2]=1;assert(!nvg_guest_gpu_info(c,&zquery)&&zquery.status==0x1f);
                clear[kind==1?9:2]=0;assert(!nvg_guest_gpu_info(c,&zquery)&&!zquery.status);
            }
            puts("RM_WORKER_ZBC_SET_FIXTURE PASS: color, depth, stencil registration and verification flag refusal");
            puts("RM_WORKER_ZBC_ENTRY_FIXTURE PASS: typed native read, known range, foreign object refusal");
            puts("RM_WORKER_ZBC_RANGE_FIXTURE PASS: owned class, range query and invalid type/object refusal");
            ua.object=0xbeef1004;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&ua)==-1&&*e==28);
            struct nvg_rm_free uf={.root=b.object,.parent=b_sub.object,.object=0xbeef1001};
            assert(!nvg_guest_root_free(c,&uf)&&!uf.status&&subres_frees==1);
            struct nvg_linux_map_mem mm={.root=b.object,.device=b_sub.object,.memory=0xbeef1000,.length=4095};
            struct nvg_linux_map_mem mm_old=mm;
            assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_MAP_MEMORY_FD,&mm)==-1&&*e==95&&!memcmp(&mm,&mm_old,sizeof(mm)));
            puts("RM_WORKER_SUBRESOURCE_FIXTURE PASS: two usermode, RUSD, ZBC, native address query, ownership and capacity");
            puts("RM_WORKER_EXTENDED_CAPS_FIXTURE PASS: eight reviewed controls, clear-index refusal, nested copy and native status");
            struct nvg_rm_free b_free={.root=b.object,.parent=b.object,.object=b_dev.object};
            assert(!nvg_guest_root_free(c,&b_free)&&!b_free.status&&dup_freed==1&&extra_device_freed==1&&display_frees==1&&extra_sub_freed==1&&subres_frees==4);
            shared_uuid.length=0;
            assert(nvg_guest_gpu_info(c,&shared_uq)==-1&&*e==22&&!shared_uuid.length);
            b_free.parent=0;b_free.object=b.object;
            assert(!nvg_guest_root_free(c,&b_free)&&!b_free.status&&extra_freed==1);
            struct nvg_heap32 hp={.root=a.object,.parent=dc.object,.function=2};
            hp.data.alloc.owner=a.object;hp.data.alloc.flags=0x8000;hp.data.alloc.attr=0xa000000;hp.data.alloc.size=8192;
            assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&hp)==-1&&*e==95&&!heap_allocs);
            hp.data.alloc.size=4096;
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&hp)&&!hp.status&&hp.data.alloc.memory==0x9abc&&heap_allocs==1);
            struct nvg_export_fd ex={.type=1,.device=dc.object,.parent=dc.object,.object=0x9abc,.fd=export_fd};
            struct nvg_rm_control eq={.client=a.object,.object=a.object,.cmd=NVG_EXPORT_OBJECT_FD,.params=(uintptr_t)&ex,.size=sizeof(ex)};
            ex.flags=1;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&eq)==-1&&*e==95&&!export_calls);
            ex.flags=0;ex.object=0x89ab;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&eq)==-1&&*e==22&&!export_calls);
            ex.object=0x9abc;ex.fd=d;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&eq)==-1&&*e==25&&!export_calls);
            ex.fd=c;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&eq)==-1&&*e==22&&!export_calls);
            ex.fd=export_alias;struct nvg_export_fd before_ex=ex;
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&eq)&&eq.status==0x57&&export_calls==1);
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&eq)&&!eq.status&&export_calls==2);
            assert(!memcmp(&ex,&before_ex,sizeof(ex)));
            ex.fd=export_fd;
            assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&eq)==-1&&*e==16&&export_calls==2);
            assert(!nvg_guest_close(export_fd)&&!closes);
            struct nvg_heap32 hf={.root=a.object,.parent=dc.object,.function=3};
            hf.data.release.owner=a.object;hf.data.release.memory=0x9abc;hf.data.release.flags=1;
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&hf)&&!hf.status&&heap_frees==1);
            assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_HEAP32,&hf)==-1&&*e==22&&heap_frees==1);
            assert(!nvg_guest_close(export_alias)&&closes==2&&order[0]==23&&order[1]==17);
            calls=1;closes=0;
            {   /* IMPORT_OBJECT_FROM_FD: a surface token is granted and dupped once; anything else is refused before RM */
                int t1=nvg_guest_surface_token(77,0,0x7e9000),t2=nvg_guest_surface_token(78,0,0x7e9000);
                assert(t1>=3&&t2>=3&&nvg_guest_surface_token(0,0,1)==-1&&*e==22);
                struct nvg_import_fd im={.fd=t1,.type=1,.device=dc.object,.parent=dc.object,.object=0x7777};
                struct nvg_rm_control iq={.client=a.object,.object=a.object,.cmd=NVG_IMPORT_OBJECT_FD,.params=(uintptr_t)&im,.size=sizeof(im)};
                im.type=2;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&iq)==-1&&*e==95&&!surf_grants);
                im.type=1;im.fd=d;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&iq)==-1&&*e==25&&!surf_grants);
                im.fd=t1;im.parent=0;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&iq)==-1&&*e==22&&!surf_grants);
                im.parent=dc.object;im.object=0x9abe;
                im.object=0x7777;struct nvg_import_fd before_im=im;
                assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&iq)&&!iq.status&&surf_grants==1&&surf_dups==1);
                assert(!memcmp(&im,&before_im,sizeof(im)));
                /* one import per token, and the name is now taken */
                assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&iq)==-1&&*e==16&&surf_grants==1);
                im.fd=t2;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&iq)==-1&&*e==22&&surf_grants==1);
                im.object=0x7778;assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&iq)==-1&&*e==22&&surf_grants==2&&surf_dups==1);
                /* an export from a token holds nothing to export: refused as any non-export */
                uint32_t st=UINT32_MAX;assert(!nvg_guest_surface_dirty(77,0,0,&st)&&!st&&surf_dirties==1);
                /* a reader's refresh: the grant again on the same root, no token and no dup; a refusal carries no block */
                uint32_t blk=UINT32_MAX;st=UINT32_MAX;
                assert(!nvg_guest_surface_refresh(77,0,0x7e9000,&st,&blk)&&!st&&blk==9&&surf_grants==3&&surf_dups==1);
                assert(!nvg_guest_surface_refresh(78,0,0x7e9000,&st,&blk)&&st==0x80000003u&&!blk&&surf_grants==4);
                assert(nvg_guest_surface_refresh(77,0,0,&st,&blk)==-1&&*e==22&&surf_grants==4);
                assert(!nvg_guest_close(t1)&&!nvg_guest_close(t2));
                puts("RM_WORKER_SURFACE_IMPORT_FIXTURE PASS: token, SURF_VRAM grant, translated dup, one import per token, kernel refusal, SURF_DIRTY, refresh");
            }
            calls=1;closes=0;
            puts("RM_WORKER_ATTACH_FD_FIXTURE PASS: native device pin, exact GPU, alias lifetime, final close");
            puts("RM_WORKER_EXPORT_FD_FIXTURE PASS: translated index, native status, alias ownership, original handle free before destination close");
            assert(!nvg_guest_root_free(c,&vf)&&!vf.status&&vas_freed==2+uvm_va);
            assert(nvg_guest_root_alloc(c,&sc)==-1&&*e==16&&subs==1);
            assert(nvg_guest_root_alloc(c,&dc)==-1&&*e==16&&devices==1);
            struct nvg_rm_free df={.root=a.object,.parent=a.object,.object=0x6789};
            assert(!nvg_guest_root_free(c,&df)&&df.status==0x57&&!devices_freed&&!subs_freed);
            /* Recreate VA, then exercise actual ICD parent-only free. */
            vp=(struct nvg_va_params){.flags=NVG_VA_RETRY_SYS,.base=0};
            assert(!nvg_guest_root_alloc(c,&vc)&&!vc.status&&vas==3+uvm_va);
            df.object=dc.object;
            assert(!nvg_guest_root_free(c,&df)&&!df.status&&df.object==dc.object&&devices_freed==1&&subs_freed==1&&vas_freed==3+uvm_va&&xvas_freed==xvas&&reserves_freed==reserves);
            assert(boost_clears==2);   /* the CUDA boost still held was CLEARed before its subdevice was freed */
            struct nvg_rm_free sf={.root=a.object,.parent=dc.object,.object=sc.object};
            assert(!nvg_guest_root_free(c,&sf)&&sf.status==0x57&&subs_freed==1);
            assert(!nvg_guest_root_free(c,&vf)&&vf.status==0x57&&vas_freed==3+uvm_va);
            assert(!nvg_guest_root_free(c,&df)&&df.status==0x57&&devices_freed==1);
            unsigned char raw_heap[184]={0},before[184]={0};
            assert(nvg_guest_ioctl_abi(c,UINT64_C(0xc0b8464a),raw_heap)==-1&&*e==95&&!memcmp(raw_heap,before,sizeof(raw_heap)));
            struct nvg_dup55 dup={0};assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_DUP_OBJECT,&dup)==-1&&*e==22);
            assert(nvg_guest_ioctl_abi(c,UINT64_C(0xc0b8464a),(void*)NULL)==-1&&*e==14);
            q.cmd=NVG_GPU_DETACH_IDS;q.params=(uintptr_t)&at.ids;q.size=128;
            assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status);
            assert(nvg_guest_ioctl_abi(d,NVG_IOCTL_NUMA_INFO,&n.data)==-1&&*e==95);
        }
        struct nvg_rm_alloc child={.root=a.object,.parent=a.object,.cls=NVG_RM_DEVICE};
        assert(nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC,&child)==-1&&*e==95&&roots==(mode?1:2));
        assert(!nvg_guest_close(alias)&&!closes);
        assert(!nvg_guest_worker_close_rm()&&freed==1&&closes==2&&order[0]==23&&order[1]==17);
        assert(nvg_guest_empty()&&!nvg_vfd_shutdown());
    }
    {   /* F5: the app frees its client with the device still there (libcuda, every context): children first, as RM */
        calls=closes=roots=freed=devices=devices_freed=subs=subs_freed=0;mode=0;numa_node=-1;
        assert(!nvg_vfd_init_roots(&ops,NULL,NULL,card,dev,idx,reg,alloc,release));
        assert(!nvg_vfd_enable_root_discovery(discovery));
        int c=nvg_guest_open("/dev/nvidiactl",2,0),d=nvg_guest_open("/dev/nvidia0",2,0);assert(c>=3&&d>=3);
        struct nvg_rm_card physical={0};assert(!nvg_guest_card(c,&physical,1));
        struct nvg_rm_alloc64 a={.cls=NVG_ROOT_LEGACY};
        assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_ALLOC64,&a)&&!a.status&&roots==1);
        struct nvg_gpu_probed_ids ids={0};
        struct nvg_rm_control q={.client=a.object,.object=a.object,.cmd=NVG_GPU_PROBED_IDS,.params=(uintptr_t)&ids,.size=sizeof(ids)};
        assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status);
        struct nvg_gpu_attach_ids at={0};at.ids[0]=0x100;at.ids[1]=UINT32_MAX;
        q.cmd=NVG_GPU_ATTACH_IDS;q.params=(uintptr_t)&at;q.size=sizeof(at);
        assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status);
        struct nvg_rm_register x={.ctl_fd=c};assert(!nvg_guest_ioctl_abi(d,NVG_IOCTL_REGISTER_FD,&x));
        struct nvg_gpu_info info={.gpu_id=0x100};
        q.cmd=NVG_GPU_ID_INFO;q.params=(uintptr_t)&info;q.size=sizeof(info);
        assert(!nvg_guest_ioctl_abi(c,NVG_IOCTL_RM_CONTROL,&q)&&!q.status);
        struct nvg_device_params dp={.device=0,.share=a.object,.flags=4};
        struct nvg_rm_alloc dc={.root=a.object,.parent=a.object,.object=0xfade0001,.cls=NVG_RM_DEVICE,.params=(uintptr_t)&dp,.size=sizeof(dp)};
        assert(!nvg_guest_root_alloc(c,&dc)&&!dc.status&&devices==1);
        struct nvg_subdevice_params sp={0};
        struct nvg_rm_alloc sc={.root=a.object,.parent=dc.object,.object=0xfade0002,.cls=NVG_RM_SUBDEVICE,.params=(uintptr_t)&sp,.size=sizeof(sp)};
        assert(!nvg_guest_root_alloc(c,&sc)&&!sc.status&&subs==1);
        struct nvg_rm_free rf={.root=a.object,.object=a.object};
        /* a refused child: an error, the client stays whole and a second free finishes it */
        refuse_sub_once=1;
        assert(nvg_guest_root_free(c,&rf)==-1&&*e==5&&!subs_freed&&!devices_freed&&!freed);
        assert(!nvg_guest_root_free(c,&rf)&&!rf.status&&subs_freed==1&&devices_freed==1&&freed==1);
        assert(!nvg_guest_close(d)&&!nvg_guest_close(c));
        assert(nvg_guest_empty()&&!nvg_vfd_shutdown());
        puts("RM_WORKER_CLIENT_TREE_FREE_FIXTURE PASS: client freed with its device, children first, refusal and retry");
    }
    /* Independent control with no GPU_ATTACH_IDS call, exactly the
     * ordering of the third ICD control in physical stage 110. */
    mode=0;calls=closes=roots=freed=devices=devices_freed=0;
    assert(!nvg_vfd_init_roots(&ops,NULL,NULL,card,dev,idx,reg,alloc,release));
    assert(!nvg_vfd_enable_root_discovery(discovery));
    assert(!nvg_vfd_enable_legacy_local(legacy_local));
    assert(!nvg_vfd_enable_system_memory(sysmem_alloc));
    assert(!nvg_vfd_enable_os_descriptor(osdesc_alloc));
    assert(!nvg_vfd_enable_heap(heap));
    assert(!nvg_vfd_enable_persistent_map(fixture_map_start,fixture_map_update,fixture_map_end));
    assert(!nvg_vfd_enable_worker_dma(worker_bind,worker_unbind));
    assert(!nvg_vfd_enable_os_events(fake_os_event,fake_event_wait));
    int oc=nvg_guest_open("/dev/nvidiactl",2,0),od=nvg_guest_open("/dev/nvidia0",2,0);
    assert(oc>=3&&od>=3);
    struct nvg_rm_card pc={0};assert(!nvg_guest_card(oc,&pc,1));
    struct nvg_rm_alloc64 oroot={.cls=NVG_ROOT_LEGACY};
    assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&oroot)&&!oroot.status);
    struct nvg_gpu_attached_ids seen={0};
    struct nvg_gpu_info oi={.gpu_id=0x100};
    struct nvg_rm_control oq={.client=oroot.object,.object=oroot.object,.cmd=NVG_GPU_ATTACHED_IDS,
        .params=(uintptr_t)&seen,.size=sizeof(seen)};
    struct nvg_rm_register ox={.ctl_fd=oc};
    attached_present=0;
    assert(!nvg_guest_gpu_info(oc,&oq)&&!oq.status&&seen.ids[0]==UINT32_MAX);
    oq.cmd=NVG_GPU_ID_INFO;oq.params=(uintptr_t)&oi;oq.size=sizeof(oi);
    assert(!nvg_guest_gpu_info(oc,&oq)&&!oq.status);
    assert(nvg_guest_ioctl_abi(od,NVG_IOCTL_REGISTER_FD,&ox)==-1&&*e==22&&!calls);
    attached_present=1;oq.cmd=NVG_GPU_ATTACHED_IDS;oq.params=(uintptr_t)&seen;oq.size=sizeof(seen);
    assert(!nvg_guest_gpu_info(oc,&oq)&&!oq.status&&seen.ids[0]==0x100);
    assert(nvg_guest_ioctl_abi(od,NVG_IOCTL_REGISTER_FD,&ox)==-1&&*e==22&&!calls);
    oq.cmd=NVG_GPU_ID_INFO;oq.params=(uintptr_t)&oi;oq.size=sizeof(oi);
    assert(!nvg_guest_gpu_info(oc,&oq)&&!oq.status);
    assert(!nvg_guest_ioctl_abi(od,NVG_IOCTL_REGISTER_FD,&ox)&&calls==1);
    struct nvg_numa_info on={0};
    assert(!nvg_guest_ioctl_abi(od,NVG_IOCTL_NUMA_INFO,&on)&&on.nid==-1);
    oq.cmd=NVG_GPU_DETACH_IDS;oq.params=(uintptr_t)&seen;oq.size=sizeof(seen);
    assert(!nvg_guest_gpu_info(oc,&oq)&&!oq.status);   /* no attach of its own (NVIDIA's NVML at exit): RM decides */
    struct nvg_device_params odp={.share=oroot.object,.flags=NVG_DEVICE_ADVANCED_FLAGS,.va_size=NVG_DEVICE_ADVANCED_VA};
    struct nvg_rm_alloc oda={.root=oroot.object,.parent=oroot.object,.object=0xfade0001,
        .cls=NVG_RM_DEVICE,.params=(uintptr_t)&odp,.size=sizeof(odp)};
    odp.va_size=4096;assert(!nvg_guest_root_alloc(oc,&oda)&&oda.status==0x1f&&!devices);
    /* profiles RM refuses go to RM and come back with its status; a target client stays ours to refuse */
    odp.va_size=NVG_DEVICE_ADVANCED_VA;odp.va_mode=NVG_DEVICE_VAMODE_MULTIPLE;assert(!nvg_guest_root_alloc(oc,&oda)&&oda.status==0x1f&&!devices);
    odp.flags=0;odp.va_size=0;odp.va_mode=1;assert(!nvg_guest_root_alloc(oc,&oda)&&oda.status==0x1f&&!devices);
    odp.flags=4;odp.va_mode=NVG_DEVICE_VAMODE_MULTIPLE;assert(!nvg_guest_root_alloc(oc,&oda)&&oda.status==0x1f&&!devices);
    odp.target_client=0x5555;assert(nvg_guest_root_alloc(oc,&oda)==-1&&*e==95&&!devices);odp.target_client=0;oda.status=0;
    odp.flags=NVG_DEVICE_ADVANCED_FLAGS;odp.va_mode=0;
    odp.va_size=NVG_DEVICE_ADVANCED_VA;assert(!nvg_guest_root_alloc(oc,&oda)&&!oda.status&&devices==1);
    puts("RM_WORKER_ADVANCED_DEVICE_FIXTURE PASS: exact 1 TiB self-share profile");
    struct nvg_linux_alloc_mem rm={.root=oroot.object,.parent=oda.object,.object=0xbeef0026,
        .cls=NVG_RM_REGISTER_MEMORY,.flags=0x10000,.fd=-1};
    regmem_allocs=regmem_frees=0;
    assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_ALLOC_MEMORY_FD,&rm)==-1&&*e==25&&!regmem_allocs);
    rm.limit=4096;assert(nvg_guest_ioctl_abi(od,NVG_IOCTL_ALLOC_MEMORY_FD,&rm)==-1&&*e==95&&!regmem_allocs);
    rm.limit=0;rm.parent=0x6789;assert(nvg_guest_ioctl_abi(od,NVG_IOCTL_ALLOC_MEMORY_FD,&rm)==-1&&*e==22&&!regmem_allocs);
    rm.parent=oda.object;assert(!nvg_guest_ioctl_abi(od,NVG_IOCTL_ALLOC_MEMORY_FD,&rm)&&!rm.status&&rm.limit==UINT64_C(0xffffffff)&&!rm.memory&&regmem_allocs==1);
    struct nvg_addr_space ra={.object=rm.object};
    struct nvg_rm_control rq={.client=oroot.object,.object=oroot.object,.cmd=NVG_ADDR_SPACE_TYPE,.params=(uintptr_t)&ra,.size=sizeof(ra)};
    assert(!nvg_guest_gpu_info(oc,&rq)&&!rq.status&&ra.object==rm.object&&ra.type==3);
    struct nvg_rm_free rf={.root=oroot.object,.parent=oda.object,.object=rm.object};
    assert(!nvg_guest_root_free(oc,&rf)&&!rf.status&&regmem_frees==1);
    rm.limit=0;assert(!nvg_guest_ioctl_abi(od,NVG_IOCTL_ALLOC_MEMORY_FD,&rm)&&!rm.status&&regmem_allocs==2);
    struct nvg_linux_alloc_mem fm={.root=oroot.object,.parent=oda.object,.object=0xbeef0013,
        .cls=NVG_RM_LEGACY_LOCAL_USER,.flags=0x10000,.limit=UINT64_C(0xffffffff),.fd=-1};
    fb_allocs=fb_frees=0;fb_refuse=1;
    fm.fd=od;assert(nvg_guest_ioctl_abi(od,NVG_IOCTL_ALLOC_MEMORY_FD,&fm)==-1&&*e==95&&!fb_allocs);
    fm.fd=-1;assert(!nvg_guest_ioctl_abi(od,NVG_IOCTL_ALLOC_MEMORY_FD,&fm)&&fm.status==0x56&&fb_allocs==1&&fm.limit==UINT64_C(0xffffffff));
    fb_refuse=0;assert(!nvg_guest_ioctl_abi(od,NVG_IOCTL_ALLOC_MEMORY_FD,&fm)&&!fm.status&&fm.limit==UINT64_C(0x1dfffffff)&&fb_allocs==2);
    fm.limit=UINT64_C(0xffffffff);assert(nvg_guest_ioctl_abi(od,NVG_IOCTL_ALLOC_MEMORY_FD,&fm)==-1&&*e==16&&fb_allocs==2);
    puts("RM_WORKER_LEGACY_FB_FIXTURE PASS: native device callback, unmodified native refusal, legacy heap limit, no mapping and terminal free");
    puts("RM_WORKER_REGISTER_MEMORY_FIXTURE PASS: registered device route, exact NVOS02 profile, native alloc/free, address query and terminal ownership");
    subres_allocs=subres_frees=0;
    struct nvg_subdevice_params osub={0};
    struct nvg_rm_alloc osa={.root=oroot.object,.parent=oda.object,.object=0xbeef0004,.cls=NVG_RM_SUBDEVICE,.params=(uintptr_t)&osub,.size=sizeof(osub)};
    assert(!nvg_guest_root_alloc(oc,&osa)&&!osa.status);
    {   /* NVOS02 NV01_MEMORY_SYSTEM_OS_DESCRIPTOR: libcuda's 2 MiB of its own pages (cuc15), on the control connection */
        struct nvg_linux_alloc_mem om={.root=oroot.object,.parent=0x6789,.object=0x7171,.cls=0x71,.flags=0x40001010u,.memory=0x7f0000200000ull,.limit=0x1fffff,.fd=-1};
        assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_ALLOC_MEMORY_FD,&om)==-1&&*e==22&&!osdesc_allocs);   /* not this root's Device */
        om.parent=oda.object;
        assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_ALLOC_MEMORY_FD,&om)&&om.status==0x57&&osdesc_allocs==1&&om.memory==0x7f0000200000ull);   /* RM's refusal is RM's */
        assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_ALLOC_MEMORY_FD,&om)&&!om.status&&osdesc_allocs==2&&om.memory==0x7f0000200000ull&&om.limit==0x1fffff&&om.fd==-1);
        assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_ALLOC_MEMORY_FD,&om)==-1&&*e==22&&osdesc_allocs==2);   /* handle taken */
        struct nvg_rm_free ofr={.root=oroot.object,.parent=oda.object,.object=0x7171};
        assert(!nvg_guest_root_free(oc,&ofr)&&!ofr.status);
        puts("RM_OS_DESCRIPTOR_FIXTURE PASS: NVOS02 0x71 to RM with the process's address, Device translated, RM's status returned, tracked and freed");
    }
    {   /* X4: NVOS02 NV01_MEMORY_SYSTEM, 4 KiB WC, MAPPING_DEFAULT, with a map_fd (every Metal process, K1 15-dic) */
        unsigned starts=map_starts,cpu_ends=map_cpu_ends,rm_ends=map_rm_ends,closes0=closes;
        int sfd=nvg_guest_open("/dev/nvidiactl",2,0);assert(sfd>=3);
        struct nvg_linux_alloc_mem sm={.root=oroot.object,.parent=oda.object,.object=0x3e3e,.cls=0x3e,.flags=0x2010,.limit=0xfff,.fd=sfd};
        assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_ALLOC_MEMORY_FD,&sm)==-1&&*e==25&&!sysmem_allocs);          /* device connection only */
        sm.flags=0x2210;assert(nvg_guest_ioctl_abi(od,NVG_IOCTL_ALLOC_MEMORY_FD,&sm)==-1&&*e==95&&!sysmem_allocs);   /* VIDMEM: not this class */
        sm.flags=0x12010;assert(nvg_guest_ioctl_abi(od,NVG_IOCTL_ALLOC_MEMORY_FD,&sm)==-1&&*e==95&&!sysmem_allocs);  /* ALLOC_NONE */
        sm.flags=0x2010;sm.parent=0x6789;assert(nvg_guest_ioctl_abi(od,NVG_IOCTL_ALLOC_MEMORY_FD,&sm)==-1&&*e==22&&!sysmem_allocs);
        sm.parent=oda.object;sysmem_refuse=1;
        assert(!nvg_guest_ioctl_abi(od,NVG_IOCTL_ALLOC_MEMORY_FD,&sm)&&sm.status==0x56&&!sm.memory&&sysmem_allocs==1&&map_starts==starts);
        sysmem_refuse=0;
        assert(!nvg_guest_ioctl_abi(od,NVG_IOCTL_ALLOC_MEMORY_FD,&sm)&&!sm.status&&sm.memory==NVG_WORKER_MAP_OFFSET&&sm.limit==0xfff&&
               sm.flags==0x2010&&sm.fd==sfd&&sysmem_allocs==2&&map_starts==starts+1);
        uint64_t sa=0;assert(!nvg_guest_map_claim(sfd,4096,3,1,(int64_t)sm.memory,&sa)&&sa==(uintptr_t)sysmem_fixture);
        struct nvg_linux_alloc_mem dup=sm;dup.flags=0x1010;
        assert(nvg_guest_ioctl_abi(od,NVG_IOCTL_ALLOC_MEMORY_FD,&dup)==-1&&*e==22&&sysmem_allocs==2);   /* handle taken */
        struct nvg_rm_free sfr={.root=oroot.object,.parent=oda.object,.object=0x3e3e};
        assert(!nvg_guest_root_free(oc,&sfr)&&!sfr.status);
        /* NO_MAP: allocation only, no mapping, no fd needed */
        struct nvg_linux_alloc_mem sn={.root=oroot.object,.parent=oda.object,.object=0x3e3e,.cls=0x3e,.flags=0x40001010,.limit=0xfff,.fd=-1};
        assert(!nvg_guest_ioctl_abi(od,NVG_IOCTL_ALLOC_MEMORY_FD,&sn)&&!sn.status&&!sn.memory&&sysmem_allocs==3&&map_starts==starts+1);
        sfr.status=0;assert(!nvg_guest_root_free(oc,&sfr)&&!sfr.status);
        assert(!nvg_guest_close(sfd)&&map_cpu_ends==cpu_ends+1&&map_rm_ends==rm_ends+1);
        map_starts=starts;map_cpu_ends=cpu_ends;map_rm_ends=rm_ends;closes=closes0;   /* the later fixtures count from here */
        puts("RM_WORKER_SYSTEM_MEMORY_FIXTURE PASS: NVOS02 0x3e as RM's shim (native alloc NO_MAP + NVOS33 into map_fd), PCI/ALLOC/parent/handle refusal, native refusal, NO_MAP, free");
    }
    {   /* R2/R3: what has no adapter goes to RM on RM's names */
        uint32_t w[3]={0x99,0,0};
        struct nvg_rm_control gq={.client=oroot.object,.object=osa.object,.cmd=0x20800abcu,.params=(uintptr_t)w,.size=12};
        assert(!nvg_guest_gpu_info(oc,&gq)&&!gq.status&&w[1]==0x42&&generic_controls==1);
        gq.object=0x7e7e7e;assert(nvg_guest_gpu_info(oc,&gq)==-1&&*e==22&&generic_controls==1);   /* not an object of ours */
        gq.object=osa.object;gq.cmd=0x3d99u;assert(nvg_guest_gpu_info(oc,&gq)==-1&&*e==95);   /* NV0000 OS_UNIX (0x3dxx): carries fds */
        gq.cmd=0x2080220au;assert(nvg_guest_gpu_info(oc,&gq)==-1&&*e==95);                        /* watchdog hard disable */
        {   /* the two OS_UNIX controls without a descriptor go to RM; GET_LIMITS naming a cgroup fd does not */
            uint32_t impl=7;int32_t lim[4]={5,0,0,0};
            struct nvg_rm_control mq={.client=oroot.object,.object=oroot.object,.cmd=0x3d0fu,.params=(uintptr_t)&impl,.size=4};
            assert(!nvg_guest_gpu_info(oc,&mq)&&!mq.status&&memacct_controls==1);
            mq.cmd=0x3d0eu;mq.params=(uintptr_t)lim;mq.size=sizeof lim;
            assert(nvg_guest_gpu_info(oc,&mq)==-1&&*e==95&&memacct_controls==1);
            lim[0]=-1;assert(!nvg_guest_gpu_info(oc,&mq)&&mq.status==0x56&&memacct_controls==2);
        }
        uint32_t tp[2]={0x11,0};
        struct nvg_rm_alloc64 ga={.root=oroot.object,.parent=osa.object,.object=0xfade0004,.cls=0x4,.params=(uintptr_t)tp,.size=8};
        ga.size=0;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ga)==-1&&!generic_allocs);ga.size=8;   /* size unknown here */
        ga.parent=0x7e7e7e;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ga)==-1&&*e==22&&!generic_allocs);ga.parent=osa.object;
        assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ga)&&!ga.status&&tp[1]==0x22&&generic_allocs==1);
        assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ga)==-1&&*e==22&&generic_allocs==1);   /* name taken */
        {   /* GT200_DEBUGGER with paramsSize 0, as libcuda sends it (cuc16): handles translated in, the guest's kept */
            uint32_t dp[3]={0,oroot.object,ga.object};
            struct nvg_rm_alloc64 gd={.root=oroot.object,.parent=osa.object,.object=0xfade83de,.cls=0x83de,.params=(uintptr_t)dp};
            dp[2]=0x7e7e7e;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&gd)==-1&&*e==22&&!debugger_allocs);dp[2]=ga.object;
            dp[1]=0x4321;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&gd)==-1&&*e==22&&!debugger_allocs);dp[1]=oroot.object;
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&gd)&&!gd.status&&debugger_allocs==1&&dp[1]==oroot.object&&dp[2]==ga.object);
            struct nvg_rm_free df2={.root=oroot.object,.parent=osa.object,.object=0xfade83de};
            assert(!nvg_guest_root_free(oc,&df2)&&!df2.status);
            puts("RM_DEBUGGER_FIXTURE PASS: GT200_DEBUGGER with paramsSize 0 allocated by RM with its names for the debuggee, guest names kept, freed");
        }
        struct nvg_rm_alloc64 gm={.root=oroot.object,.parent=osa.object,.object=0xfade0071,.cls=0x71,.params=(uintptr_t)tp,.size=8};
        assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&gm)==-1&&*e==95&&generic_allocs==1);   /* memory classes need an adapter */
        w[0]=0x99;gq.cmd=0x00040101u;gq.object=ga.object;assert(!nvg_guest_gpu_info(oc,&gq)&&!gq.status&&generic_controls==2);   /* a control on it */
        struct nvg_rm_free gf={.root=oroot.object,.parent=oda.object,.object=ga.object};
        assert(!nvg_guest_root_free(oc,&gf)&&!gf.status&&generic_frees==1);   /* RM's free does not read the parent named */
        assert(nvg_guest_gpu_info(oc,&gq)==-1&&*e==22);
        puts("RM_WORKER_GENERIC_FIXTURE PASS: control and class with no adapter to RM on RM's names, fd/watchdog/memory classes kept, parent/name checks, free");
    }
    {   /* the RTX 4060's ICD (tester, 1-ene): 0xc361 without parameters, its address space, the 64 KiB doorbell. And the
         * number of every other generation */
        const uint32_t um[]={0xc361,0xc461,0xc561,0xc661,0xc761};unsigned starts=map_starts,cpu=map_cpu_ends,rmend=map_rm_ends,upd=map_updates,cl=closes;const unsigned sa=subres_allocs,sf=subres_frees;
        for(unsigned k=0;k<sizeof um/sizeof um[0];k++){
            subres_allocs=0;struct nvg_usermode_params op={0};
            struct nvg_rm_alloc64 a={.root=oroot.object,.parent=osa.object,.object=0xbeefc360,.cls=um[k],.params=um[k]>=0xc661?(uintptr_t)&op:0};
            if(um[k]<0xc661){a.params=(uintptr_t)&op;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&a)==-1&&*e==95);a.params=0;}
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&a)&&!a.status);
            struct nvg_addr_space as={.object=a.object};
            struct nvg_rm_control aq={.client=oroot.object,.object=oroot.object,.cmd=NVG_ADDR_SPACE_TYPE,.params=(uintptr_t)&as,.size=sizeof as};
            assert(!nvg_guest_gpu_info(oc,&aq)&&!aq.status&&as.object==a.object&&as.type==3);
            int f=nvg_guest_open("/dev/nvidia0",2,0);assert(f>=3);
            struct nvg_linux_map_mem m={.root=oroot.object,.device=osa.object,.memory=a.object,.length=65536,.fd=f};
            map_starts=0;
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&m)&&!m.status&&map_starts==1);
            uint64_t at=0;assert(!nvg_guest_map_claim(f,65536,3,1,m.linear,&at)&&at);
            assert(!nvg_guest_close(f)&&!nvg_guest_map_munmap(at,65536));
            struct nvg_linux_unmap_mem u={.root=oroot.object,.device=osa.object,.memory=a.object,.linear=at};
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_UNMAP_MEMORY,&u)&&!u.status);
            struct nvg_rm_free fr={.root=oroot.object,.parent=osa.object,.object=a.object};
            assert(!nvg_guest_root_free(oc,&fr)&&!fr.status);
        }
        map_starts=starts;map_cpu_ends=cpu;map_rm_ends=rmend;map_updates=upd;closes=cl;subres_allocs=sa;subres_frees=sf;
        puts("RM_USERMODE_GENERATIONS_FIXTURE PASS: 0xc361 0xc461 0xc561 0xc661 0xc761: alloc, address space, doorbell map, free");
    }
    struct nvg_usermode_params mup={.bar1=1};
    struct nvg_rm_alloc64 ma={.root=oroot.object,.parent=osa.object,.object=0xbeefc360,.cls=NVG_RM_HOPPER_USERMODE,.params=(uintptr_t)&mup};
    assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ma)&&!ma.status);
    int mapfd=nvg_guest_open("/dev/nvidia0",2,0);assert(mapfd>=3);
    struct nvg_linux_map_mem mm={.root=oroot.object,.device=osa.object,.memory=ma.object,.length=65536,.fd=mapfd};
    mm.length=4096;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&mm)==-1&&*e==95&&!map_starts);
    mm.length=65536;mm.fd=od;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&mm)==-1&&*e==16&&!map_starts);
    assert(nvg_map_reply_flags_valid(0)&&nvg_map_reply_flags_valid(0x8000)&&nvg_map_reply_flags_valid(0x10000));
    assert(!nvg_map_reply_flags_valid(0x18000)&&!nvg_map_reply_flags_valid(0x100)&&!nvg_map_reply_flags_valid(0x40000));
    mm.fd=mapfd;map_fail_clean=1;
    struct nvg_linux_map_mem unchanged=mm;
    assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&mm)==-1&&*e==5&&!memcmp(&unchanged,&mm,sizeof(mm))&&!map_starts);
    map_fail_clean=0;
    assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&mm)&&!mm.status&&mm.linear==NVG_WORKER_MAP_OFFSET&&mm.flags==0x10000&&map_starts==1);
    puts("RM_WORKER_MAP_OUTPUT_FLAGS_FIXTURE PASS: native IN/OUT mapping mode and recoverable rollback");
    uint64_t address=0;
    assert(nvg_guest_map_claim(mapfd,65536,7,1,mm.linear,&address)==-1&&*e==95&&!address);
    assert(nvg_guest_map_claim(mapfd,65536,2,1,mm.linear,&address)==-1&&*e==95&&!address);   /* write-only needs the CUDA request */
    assert(!nvg_guest_map_claim(mapfd,65536,3,1,mm.linear,&address)&&address==(uintptr_t)map_fixture);
    assert(nvg_guest_map_claim(mapfd,65536,3,1,mm.linear,&address)==-1&&*e==16);
    assert(!nvg_guest_close(mapfd)&&!closes);
    struct nvg_linux_update_map mu={.root=oroot.object,.device=osa.object,.memory=ma.object,.old_address=mm.linear,.new_address=address+4096};
    assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_UPDATE_MAPPING,&mu)==-1&&*e==22&&!map_updates);
    mu.new_address=address;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_UPDATE_MAPPING,&mu)&&!mu.status&&map_updates==1);
    /* The ICD opens a fresh device after closing the first mapping fd.
     * The integer is recycled, but the pinned object identity must not be. */
    struct nvg_usermode_params mup2={.bar1=0,.priv=0};
    struct nvg_rm_alloc64 ma2={.root=oroot.object,.parent=osa.object,.object=0xbeefc660,.cls=NVG_RM_HOPPER_USERMODE,.params=(uintptr_t)&mup2};
    assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ma2)&&!ma2.status);
    int mapfd2=nvg_guest_open("/dev/nvidia0",2,0);assert(mapfd2==mapfd);
    /* libcuda's form: ACCESS=WRITE_ONLY|RESERVE_ON_UNMAP; RM gets the reviewed flags 0, the guest its own bits back */
    struct nvg_linux_map_mem mm2={.root=oroot.object,.device=osa.object,.memory=ma2.object,.length=4096,.fd=mapfd2,.flags=NVG_MAP_USERMODE_CUDA_FLAGS};
    assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&mm2)==-1&&*e==95&&map_starts==1);mm2.length=65536;
    mm2.flags=0x80001u;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&mm2)==-1&&*e==95&&map_starts==1);
    mm2.flags=NVG_MAP_USERMODE_CUDA_FLAGS;
    assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&mm2)&&!mm2.status&&map_starts==2&&mm2.flags==(0x10000u|NVG_MAP_USERMODE_CUDA_FLAGS));
    uint64_t address2=0;
    assert(!nvg_guest_map_claim(mapfd2,65536,2,1,0,&address2)&&address2==(uintptr_t)map_fixture2&&address2!=address);
    struct nvg_linux_update_map mu2={.root=oroot.object,.device=osa.object,.memory=ma2.object,.old_address=mm2.linear,.new_address=address};
    assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_UPDATE_MAPPING,&mu2)==-1&&*e==22&&map_updates==1);
    mu2.new_address=address2;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_UPDATE_MAPPING,&mu2)&&!mu2.status&&map_updates==2);
    assert(!nvg_guest_close(mapfd2)&&!closes);
    assert(nvg_guest_map_munmap(address,4096)==22&&!map_cpu_ends);
    assert(!nvg_guest_map_munmap(address,65536)&&map_cpu_ends==1&&!map_rm_ends);
    struct nvg_linux_unmap_mem mn={.root=oroot.object,.device=osa.object,.memory=ma.object,.linear=address};
    mn.flags=2;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_UNMAP_MEMORY,&mn)==-1&&*e==95&&!map_rm_ends);mn.flags=0;   /* access bits only as mapped */
    assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_UNMAP_MEMORY,&mn)&&!mn.status&&map_rm_ends==1&&closes==1);
    puts("RM_WORKER_PERSISTENT_USERMODE_FIXTURE PASS: native callbacks, exact range, opaque offset, fd close pin, update and two-phase release");
    struct nvg_rusd_params rp={.mask=2};
    struct nvg_rm_alloc64 rr={.root=oroot.object,.parent=osa.object,.object=0xbeef00de,.cls=NVG_RM_RUSD,.params=(uintptr_t)&rp};
    assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&rr)&&!rr.status);
    int rf_fd=nvg_guest_open("/dev/nvidiactl",2,0);assert(rf_fd>=3);
    struct nvg_linux_map_mem rm3={.root=oroot.object,.device=osa.object,.memory=rr.object,.length=NVG_WORKER_RUSD_BYTES,.flags=1,.fd=oc};
    assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&rm3)==-1&&*e==25&&map_starts==2);
    rm3.fd=rf_fd;rm3.flags=NVG_MAP_RUSD_CUDA_FLAGS;rm3.length=4096;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&rm3)==-1&&*e==95&&map_starts==2);
    rm3.length=NVG_WORKER_RUSD_BYTES;   /* libcuda's READ_ONLY|RESERVE_ON_UNMAP: RM gets flags 1 */
    assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&rm3)&&!rm3.status&&rm3.flags==(0x10001u|NVG_MAP_RUSD_CUDA_FLAGS)&&map_starts==3);
    struct nvg_rm_alloc sink_root={.cls=NVG_ROOT_CLIENT};
    assert(nvg_guest_root_alloc(rf_fd,&sink_root)==-1&&*e==16);
    uint64_t rusd_address=0;
    assert(nvg_guest_map_claim(rf_fd,4096,3,1,0,&rusd_address)==-1&&*e==95&&!rusd_address);
    assert(!nvg_guest_map_claim(rf_fd,4096,1,1,0,&rusd_address)&&rusd_address==(uintptr_t)map_rusd);
    assert(!nvg_guest_close(rf_fd)&&closes==1);
    {
        int ef=nvg_guest_open("/dev/nvidia0",2,0);assert(ef>=3);
        struct nvg_os_event ev={.client=oroot.object,.device=oda.object,.fd=(uint32_t)od};
        assert(nvg_guest_ioctl_abi(ef,NVG_IOCTL_ALLOC_OS_EVENT,&ev)==-1&&*e==22&&!os_event_calls);
        ev.fd=(uint32_t)ef;ev.client=0xdead;assert(nvg_guest_ioctl_abi(ef,NVG_IOCTL_ALLOC_OS_EVENT,&ev)==-1&&*e==22);
        ev.client=oroot.object;ev.device=0xdead;assert(nvg_guest_ioctl_abi(ef,NVG_IOCTL_ALLOC_OS_EVENT,&ev)==-1&&*e==22);
        ev.device=oda.object;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_ALLOC_OS_EVENT,&ev)==-1&&*e==25&&!os_event_calls);
        struct nvg_pollfd pf={.fd=ef,.events=3};
        assert(nvg_guest_poll(&pf,1,0)==-1&&*e==95);
        assert(!nvg_guest_ioctl_abi(ef,NVG_IOCTL_ALLOC_OS_EVENT,&ev)&&!ev.status&&ev.fd==(uint32_t)ef&&os_event_calls==1);
        assert(nvg_guest_ioctl_abi(ef,NVG_IOCTL_ALLOC_OS_EVENT,&ev)==-1&&*e==16&&os_event_calls==1);
        {
            /* NV01_EVENT_OS_EVENT under the subdevice, data = the event file. */
            struct nvg_rm_event_params ep={.client=oroot.object,.resource=osa.object,.cls=0x79,.index=0x10000005u,.data=(uint64_t)ef};
            struct nvg_rm_alloc64 ea={.root=oroot.object,.parent=osa.object,.object=0xbeef0404,.cls=0x79,.params=(uintptr_t)&ep};
            ep.data=(uint64_t)oc;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ea)==-1&&*e==25);
            ep.data=(uint64_t)od;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ea)==-1&&*e==22);
            ep.data=(uint64_t)ef;ep.index=0x80000005u;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ea)==-1&&*e==95);
            ep.index=0x10000005u;ep.resource=oda.object;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ea)==-1&&*e==95);
            ep.resource=0xdead;ea.parent=0xdead;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ea)==-1&&*e==22);
            ep.resource=ea.parent=osa.object;ea.size=16;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ea)==-1&&*e==95);
            ea.size=0;assert(nvg_guest_ioctl_abi(ef,NVG_IOCTL_RM_ALLOC64,&ea)==-1&&*e==25&&!rm_event_allocs);
            ea.cls=NVG_RM_EVENT;ep.cls=NVG_RM_EVENT;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ea)==-1&&*e==95);   /* hClass must be OS_EVENT */
            ep.cls=0x79;   /* NV01_EVENT carrying an OS event, as the ICD's semaphore events */
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ea)&&!ea.status&&rm_event_allocs==1);
            assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ea)==-1&&*e==22&&rm_event_allocs==1);
            {
                /* SET_NOTIFICATION only for an index an owned subdevice event names. */
                struct nvg_event_set_notification sn={.event=6,.action=2};
                struct nvg_rm_control sq={.client=oroot.object,.object=osa.object,.cmd=NVG_EVENT_SET_NOTIFICATION,.params=(uintptr_t)&sn,.size=sizeof(sn)};
                assert(nvg_guest_gpu_info(oc,&sq)==-1&&*e==22&&!set_notifications);
                sn.event=5;sn.action=3;assert(nvg_guest_gpu_info(oc,&sq)==-1&&*e==95);
                sn.action=2;sn.info32=1;assert(nvg_guest_gpu_info(oc,&sq)==-1&&*e==95);
                sn.info32=0;sq.object=oda.object;assert(nvg_guest_gpu_info(oc,&sq)==-1&&*e==22);
                sq.object=osa.object;assert(!nvg_guest_gpu_info(oc,&sq)&&!sq.status&&set_notifications==1);
            }
            struct nvg_os_event busy=ev;busy.status=0;
            assert(nvg_guest_ioctl_abi(ef,NVG_IOCTL_FREE_OS_EVENT,&busy)==-1&&*e==16&&os_event_calls==1);
            struct nvg_rm_free ef1={.root=oroot.object,.parent=oda.object,.object=0xbeef0404};
            assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_FREE,&ef1)==-1&&*e==22&&!rm_event_frees);
            ef1.parent=osa.object;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_FREE,&ef1)&&!ef1.status&&rm_event_frees==1);
        }
        assert(nvg_guest_poll(&pf,1,0)==0&&!pf.revents);
        unsigned before=event_waits;
        assert(nvg_guest_poll(&pf,1,50)==1&&pf.revents==3&&event_waits>before);
        assert(nvg_guest_poll(&pf,1,0)==0&&!pf.revents);
        pf.events=4;assert(nvg_guest_poll(&pf,1,0)==0&&!pf.revents);
        /* CAPPED/SPURIOUS back-off: a 20 ms poll sleeps in ms-scale pauses
         * (not a 50 us spin), honours its deadline and reports no readiness. */
        for(unsigned reason=5;reason<=7;reason+=2){
            pf.events=3;fake_event_reason=reason;unsigned w0=event_waits;int64_t t0=fixture_now_us();
            assert(nvg_guest_poll(&pf,1,20)==0&&!pf.revents);
            int64_t dt=fixture_now_us()-t0;unsigned waits=event_waits-w0;
            assert(dt>=20000&&dt<200000&&waits>=2&&waits<=30);
            printf("RM_EVENT_BACKOFF reason=%u waits=%u elapsed_us=%lld\n",reason,waits,(long long)dt);
        }
        fake_event_reason=0;
        int pp[2];assert(!nvg_guest_pipe2(pp,0));
        struct nvg_pollfd mixed[2]={{.fd=ef,.events=3},{.fd=pp[0],.events=1}};
        assert(nvg_guest_poll(mixed,2,0)==0&&!mixed[0].revents&&!mixed[1].revents);
        char byte='x';assert(nvg_guest_write(pp[1],&byte,1)==1);
        event_count++;
        assert(nvg_guest_poll(mixed,2,0)==2&&mixed[0].revents==3&&mixed[1].revents==1);
        assert(nvg_guest_poll(mixed,2,0)==1&&!mixed[0].revents&&mixed[1].revents==1);
        int alias=nvg_guest_dup(ef,3,0);assert(alias>=3);
        struct nvg_pollfd repeated[3]={{.fd=ef,.events=1},{.fd=alias,.events=2},{.fd=ef,.events=3}};
        event_count++;
        assert(nvg_guest_poll(repeated,3,0)==3&&repeated[0].revents==1&&repeated[1].revents==2&&repeated[2].revents==3);
        assert(nvg_guest_poll(repeated,3,0)==0);
        event_count++;
        struct nvg_pollfd invalid_set[2]={{.fd=ef,.events=1},{.fd=od,.events=1}};
        assert(nvg_guest_poll(invalid_set,2,0)==-1&&*e==95);
        assert(nvg_guest_poll(repeated,3,0)==3);
        assert(!nvg_guest_close(alias));
        assert(!nvg_guest_close(pp[0])&&!nvg_guest_close(pp[1]));
        struct nvg_os_event fe=ev;fe.status=0;fe.client=0xdead;
        assert(nvg_guest_ioctl_abi(ef,NVG_IOCTL_FREE_OS_EVENT,&fe)==-1&&*e==22&&os_event_calls==1);
        fe.client=oroot.object;assert(!nvg_guest_ioctl_abi(ef,NVG_IOCTL_FREE_OS_EVENT,&fe)&&!fe.status&&os_event_calls==2);
        pf.events=3;assert(nvg_guest_poll(&pf,1,0)==-1&&*e==95);
        assert(nvg_guest_ioctl_abi(ef,NVG_IOCTL_FREE_OS_EVENT,&fe)==-1&&*e==22);
        assert(!nvg_guest_close(ef));
        {   /* libcuda names its subdevice as hDevice (Linux RM ignores it); the native call still names the device */
            int sf=nvg_guest_open("/dev/nvidia0",2,0);assert(sf>=3);
            unsigned calls0=os_event_calls;
            struct nvg_os_event sv={.client=oroot.object,.device=osa.object,.fd=(uint32_t)sf};
            assert(!nvg_guest_ioctl_abi(sf,NVG_IOCTL_ALLOC_OS_EVENT,&sv)&&!sv.status&&os_event_calls==calls0+1);
            struct nvg_os_event sfree=sv;sfree.status=0;sfree.device=oda.object;
            assert(nvg_guest_ioctl_abi(sf,NVG_IOCTL_FREE_OS_EVENT,&sfree)==-1&&*e==22&&os_event_calls==calls0+1);
            sfree.device=osa.object;assert(!nvg_guest_ioctl_abi(sf,NVG_IOCTL_FREE_OS_EVENT,&sfree)&&!sfree.status&&os_event_calls==calls0+2);
            assert(!nvg_guest_close(sf));
        }
        /* Linux order: open, REGISTER_FD to the owning control, then ALLOC. */
        int rf=nvg_guest_open("/dev/nvidia0",2,0);assert(rf>=3);
        struct nvg_rm_register rx={.ctl_fd=oc};
        int rr_rc=nvg_guest_ioctl_abi(rf,NVG_IOCTL_REGISTER_FD,&rx);
        printf("RM_WORKER_OS_EVENT_REGISTERED register_rc=%d\n",rr_rc);
        assert(!rr_rc);{
            struct nvg_os_event rv={.client=oroot.object,.device=oda.object,.fd=(uint32_t)rf};
            unsigned calls0=os_event_calls;
            assert(!nvg_guest_ioctl_abi(rf,NVG_IOCTL_ALLOC_OS_EVENT,&rv)&&!rv.status&&os_event_calls==calls0+1);
            struct nvg_pollfd rpf={.fd=rf,.events=3};assert(nvg_guest_poll(&rpf,1,0)==0);
            /* The RM event object pins the file past its last guest close. */
            /* Observed ICD form: on the registered event file itself, source
             * resource zero, all three permitted flags. */
            struct nvg_rm_event_params ep={.client=oroot.object,.resource=0,.cls=0x79,.index=0x3800000cu,.data=(uint64_t)rf};
            struct nvg_rm_alloc64 ea={.root=oroot.object,.parent=osa.object,.object=0xbeef0405,.cls=0x79,.params=(uintptr_t)&ep,.size=24};
            assert(!nvg_guest_ioctl_abi(rf,NVG_IOCTL_RM_ALLOC64,&ea)&&!ea.status&&rm_event_allocs==2);
            unsigned closes0=closes;
            assert(!nvg_guest_close(rf)&&closes==closes0);
            struct nvg_rm_free ef2={.root=oroot.object,.parent=osa.object,.object=0xbeef0405};
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_FREE,&ef2)&&!ef2.status&&rm_event_frees==2&&closes==closes0+1);
        }
        puts("RM_WORKER_OS_EVENT_FIXTURE PASS: self-named event file (unregistered or registered to the owning control), typed NV01_EVENT_OS_EVENT with file identity and pin, owned client/device, reference-driver identity, single registration, dataless kernel-count readiness, mixed host/RM poll, aliases and failure atomicity, ms-scale bounded CAPPED/SPURIOUS back-off");
    }
    /* Prepare the real worker hierarchy for a multi-channel fixture. */
    struct nvg_class_list channel_classes={0};
    struct nvg_engine_list channel_engines={0};
    struct nvg_rm_control channel_query={.client=oroot.object,.object=oda.object,.cmd=NVG_CLASS_LIST,.params=(uintptr_t)&channel_classes,.size=sizeof(channel_classes)};
    assert(!nvg_guest_gpu_info(oc,&channel_query)&&!channel_query.status);
    channel_query.object=osa.object;channel_query.cmd=NVG_ENGINE_LIST;channel_query.params=(uintptr_t)&channel_engines;channel_query.size=sizeof(channel_engines);
    assert(!nvg_guest_gpu_info(oc,&channel_query)&&!channel_query.status);
    struct nvg_va_params channel_vp={.flags=NVG_VA_RETRY_SYS,.base=0};
    struct nvg_rm_alloc channel_va={.root=oroot.object,.parent=oda.object,.object=0xfade1003,.cls=NVG_RM_VASPACE,.params=(uintptr_t)&channel_vp,.size=sizeof(channel_vp)};
    assert(!nvg_guest_root_alloc(oc,&channel_va)&&!channel_va.status);
    struct nvg_legacy_virtual channel_lv={.vaspace=channel_va.object};
    struct nvg_rm_alloc64 channel_la={.root=oroot.object,.parent=oda.object,.object=0xfade1004,.cls=NVG_RM_LEGACY_VIRTUAL,.params=(uintptr_t)&channel_lv};
    assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&channel_la)&&!channel_la.status);
    assert(channel_vp.base&&channel_vp.size&&channel_lv.limit==channel_vp.base+channel_vp.size-1);
    for(unsigned k=0;k<3;k++){
        struct nvg_heap32 hp={.root=oroot.object,.parent=oda.object,.function=2};
        hp.data.alloc.owner=0x474c0000u;hp.data.alloc.memory=k==2?2:1;hp.data.alloc.flags=0x400d;
        hp.data.alloc.attr=k==1?0x22800000u:0xa2000000u;hp.data.alloc.attr2=k==1?4:8;
        hp.data.alloc.size=k==1?8448:k==2?262144:131072;hp.data.alloc.range_end=UINT64_MAX;
        assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_HEAP32,&hp)&&!hp.status);
        int mf=nvg_guest_open("/dev/nvidiactl",2,0);assert(mf>=3);
        struct nvg_linux_map_mem hm={.root=oroot.object,.device=osa.object,.memory=hp.data.alloc.memory,.length=hp.data.alloc.size,.flags=k==1?0x8000:0,.fd=mf};
        struct nvg_linux_map_mem wrong=hm;wrong.memory=0xdead;
        assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&wrong)==-1&&*e==22);
        if(k==2){   /* R7: a 4 KiB-aligned window of the heap, as NVOS33 offset/length; the heap maps whole again after */
            int wf=nvg_guest_open("/dev/nvidiactl",2,0);assert(wf>=3);
            struct nvg_linux_map_mem w=hm;w.fd=wf;unsigned before=map_starts;
            w.offset=0x10;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&w)==-1&&*e==95);
            w.offset=0x40000;w.length=0x10000;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&w)==-1&&*e==95);
            w.offset=0x30000;w.length=0x20000;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&w)==-1&&*e==95&&map_starts==before);
            w.offset=0x10000;w.length=0x10000;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&w)&&!w.status&&map_starts==before+1);
            {   /* NVOS32 function 27 (an import of host pages by their address) is refused over a mapping of the facade
                 * while its CPU side lives, and no longer once the guest's munmap has ended it: the record keeps the
                 * address until RM's unmap, but the range is free by then and can hold the app's own pages
                 * (WindowServer on reinicio30, 25-dic: NVG_OSDESC_REFUSED reason=facade_mapping) */
                uint64_t wa=0;assert(!nvg_guest_map_claim(wf,0x10000,3,1,0,&wa)&&wa==(uintptr_t)heap_map_fixture);
                struct nvg_heap32 od={.root=oroot.object,.parent=oda.object,.function=NVG_HEAP32_ALLOC_OS_DESCRIPTOR};
                od.data.osdesc=(struct nvg_heap_osdesc){.memory=0x7171,.flags=0x4000,.descriptor=wa,.limit=0xfff};
                const struct nvg_heap32 od0=od;
                assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_HEAP32,&od)==-1&&*e==22&&!osdesc27);
                const unsigned ce=map_cpu_ends,re=map_rm_ends;
                assert(!nvg_guest_map_munmap(wa,0x10000)&&map_cpu_ends==ce+1&&map_rm_ends==re);
                od=od0;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_HEAP32,&od)&&!od.status&&osdesc27==1&&od.data.osdesc.memory==0x7171);
                od=od0;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_HEAP32,&od)==-1&&*e==22&&osdesc27==1);   /* handle taken */
                struct nvg_rm_free of27={.root=oroot.object,.parent=oda.object,.object=0x7171};
                assert(!nvg_guest_root_free(oc,&of27)&&!of27.status);
                puts("RM_OS_DESCRIPTOR_HEAP32_FIXTURE PASS: function 27 refused over a live mapping of the facade, accepted once its CPU side ended, tracked and freed");
            }
            struct nvg_linux_unmap_mem wu={.root=w.root,.device=w.device,.memory=w.memory,.linear=NVG_WORKER_MAP_OFFSET};
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_UNMAP_MEMORY,&wu)&&!wu.status);
            assert(!nvg_guest_close(wf));
            puts("RM_WORKER_MAP_WINDOW_FIXTURE PASS: aligned offset window to RM, unaligned/outside refused, whole map after unmap");
        }
        assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&hm)&&!hm.status);
        uint64_t mapped=0;
        assert(nvg_guest_map_claim(mf,hm.length,7,1,0,&mapped)==-1&&*e==95);
        assert(!nvg_guest_map_claim(mf,hm.length,3,1,0,&mapped)&&mapped==(uintptr_t)heap_map_fixture);
        if(k==0){
            struct nvg_heap32 ring_va={.root=oroot.object,.parent=oda.object,.function=2,.vaspace=channel_va.object};
            ring_va.data.alloc.owner=oroot.object;ring_va.data.alloc.flags=0xa0000;ring_va.data.alloc.attr=0x4a800000u;
            ring_va.data.alloc.attr2=9;ring_va.data.alloc.size=131072;
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_HEAP32,&ring_va)&&!ring_va.status);
            struct nvg_dma_map ring_dma={.root=oroot.object,.device=oda.object,.dma=ring_va.data.alloc.memory,.memory=1,.length=131072,.flags=24};
            ring_dma.flags=0x230;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_MAP,&ring_dma)==-1&&*e==95);
            ring_dma.flags=0x118;ring_dma.flags2=3;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_MAP,&ring_dma)==-1&&*e==95);
            ring_dma.flags2=2;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_MAP,&ring_dma)&&!ring_dma.status);
            struct nvg_dma_unmap ring_rebind={.root=oroot.object,.device=oda.object,.dma=ring_dma.dma,.memory=ring_dma.memory,.dma_offset=ring_dma.dma_offset};
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_UNMAP,&ring_rebind)&&!ring_rebind.status);
            ring_dma.dma_offset=0;ring_dma.flags=0x130;ring_dma.flags2=0;
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_MAP,&ring_dma)&&!ring_dma.status&&ring_dma.dma_offset==0x8000000);
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_UNMAP,&ring_rebind)&&!ring_rebind.status);
            ring_dma.dma_offset=0;ring_dma.flags=0x30;
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_MAP,&ring_dma)&&!ring_dma.status&&ring_dma.dma_offset==0x8000000);
            puts("RM_WORKER_ICD_KERNEL_DMA_FIXTURE PASS: native kernel-map bit, owned CPU map and default/explicit 4KiB page policy");
            struct nvg_tsg_params group_p={.vaspace=channel_va.object,.engine=1};
            struct nvg_rm_alloc64 group_a={.root=oroot.object,.parent=oda.object,.object=0xfade1100,.cls=NVG_RM_TSG,.params=(uintptr_t)&group_p};
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&group_a)&&!group_a.status);
            struct nvg_ctxshare_params context_p={.vaspace=channel_va.object};
            struct nvg_rm_alloc64 context_a={.root=oroot.object,.parent=group_a.object,.object=0xfade1101,.cls=NVG_RM_CTXSHARE,.params=(uintptr_t)&context_p};
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&context_a)&&!context_a.status);
            {
                /* A second subcontext in the same TSG, as the ICD asks for it:
                 * SPECIFIED id 1. Ids past 63, ids without SPECIFIED and unknown
                 * flags are refused. */
                struct nvg_ctxshare_params c2p={.vaspace=channel_va.object,.flags=2,.subctx=64};
                struct nvg_rm_alloc64 c2={.root=oroot.object,.parent=group_a.object,.object=0xfade1111,.cls=NVG_RM_CTXSHARE,.params=(uintptr_t)&c2p};
                assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&c2)==-1&&*e==95);
                c2p.flags=1;c2p.subctx=1;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&c2)==-1&&*e==95);
                c2p.flags=3;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&c2)==-1&&*e==95);
                c2p.flags=2;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&c2)&&!c2.status);
                c2.object=context_a.object;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&c2)==-1&&*e==22);
                struct nvg_rm_free c2f={.root=oroot.object,.parent=group_a.object,.object=0xfade1111};
                assert(!nvg_guest_root_free(oc,&c2f)&&!c2f.status);
            }
            struct {uint32_t memory,max_memory;uint64_t flags;} sem_p={.memory=1};
            struct nvg_rm_alloc64 sem_a={.root=oroot.object,.parent=osa.object,.object=0xfade1102,.cls=0xda,.params=(uintptr_t)&sem_p};
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&sem_a)&&!sem_a.status);
            /* NV_MEMORY_MAPPER on the owned semaphore surface and heap status word. */
            uint32_t mapper_p[6]={0xfade1102,64,1,0,0x100,0};
            struct nvg_rm_alloc64 mapper_a={.root=oroot.object,.parent=osa.object,.object=0xfade1120,.cls=0xfe,.params=(uintptr_t)mapper_p};
            mapper_p[4]=0x102;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&mapper_a)==-1&&*e==95);
            mapper_p[4]=0x100;mapper_p[1]=0;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&mapper_a)==-1&&*e==95);
            mapper_p[1]=65537;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&mapper_a)==-1&&*e==95);
            mapper_p[1]=8192;mapper_p[0]=0xdead;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&mapper_a)==-1&&*e==22);
            mapper_p[0]=0xfade1102;mapper_p[4]=0x40000;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&mapper_a)==-1&&*e==22);
            mapper_p[4]=0x100;mapper_a.parent=oda.object;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&mapper_a)==-1&&*e==22&&!mapper_allocs);
            mapper_a.parent=osa.object;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&mapper_a)&&!mapper_a.status&&mapper_allocs==1);
            {
                /* NVIDIA's GL creates more than four mappers per client (six in one context): RM sets no
                 * number, so the table grows (17-dic: 64 mappers all reach RM) and each frees on its own. */
                struct nvg_rm_alloc64 more[64];
                for(unsigned i=0;i<64;i++){more[i]=mapper_a;more[i].object=0xfade1140+i;more[i].status=0;
                    assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&more[i])&&!more[i].status&&mapper_allocs==2+i);}
                for(unsigned i=0;i<64;i++){struct nvg_rm_free f={.root=oroot.object,.parent=osa.object,.object=0xfade1140+i};
                    assert(!nvg_guest_root_free(oc,&f)&&!f.status&&mapper_frees==1+i);}
                mapper_frees=0;
            }
            {
                /* vkQueueBindSparse through NV00FE_CTRL_CMD_SUBMIT_OPERATIONS (sparse probe, window 2):
                 * owned reservation and physical memory, 64 KiB pages at nonzero physical offsets, union
                 * padding scrubbed, every operation checked before RM, RM status and processed count
                 * returned unchanged. */
                struct nvg_heap32 msp={.root=oroot.object,.parent=oda.object,.function=2,.vaspace=channel_va.object};
                msp.data.alloc.owner=0x474c0000u;msp.data.alloc.memory=0x9ac4;msp.data.alloc.flags=0x40ac10d;msp.data.alloc.attr=0x9000000u;
                msp.data.alloc.attr2=4;msp.data.alloc.size=0x2000000;msp.data.alloc.alignment=65536;
                msp.data.alloc.range_begin=UINT64_C(0x4000000);msp.data.alloc.range_end=UINT64_C(0xdfffffffff);
                assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_HEAP32,&msp)&&!msp.status&&msp.data.alloc.offset==0x10000000);
                struct nvg_rm_control sub={.client=oroot.object,.object=0xfade1120,.cmd=0xfe0101,.params=(uintptr_t)mapper_buf,.size=sizeof(mapper_buf)};
                #define MSUB_REFUSED(err) do{mop_count(n);unsigned before=mapper_submits;assert(nvg_guest_gpu_info(oc,&sub)==-1&&*e==(err)&&mapper_submits==before);}while(0)
                uint32_t n=4;mop_clear();
                mop_put(0,3,0,1,0,0,0,0,0);
                mop_put(1,1,0x9ac4,0x10000,1,0x10000,0x10000,0x80000,6);   /* PAGE_KIND_OVERRIDE: RM checks the kind */
                mop_put(2,1,0x9ac4,0x1ff0000,1,0,0x10000,8,0);
                mop_put(3,4,0,2,0,0,0,0,0);
                mop_count(n);
                assert(!nvg_guest_gpu_info(oc,&sub)&&!sub.status&&mapper_submits==1&&mop_processed()==4);
                mop_put(1,1,0x9ac4,0x10000,1,0x20000,0x10000,0,0);MSUB_REFUSED(95);            /* past the physical allocation */
                mop_put(1,1,0x9ac4,0x18000,1,0x10000,0x10000,0,0);MSUB_REFUSED(95);            /* off the 64 KiB grid */
                mop_put(1,1,0x9ac4,0x2000000,1,0,0x10000,0,0);MSUB_REFUSED(95);               /* past the reservation */
                mop_put(1,1,1,0x10000,1,0,0x10000,0,0);MSUB_REFUSED(22);                      /* not a sparse reservation */
                mop_put(1,1,0x9ac4,0x10000,0x9ac4,0,0x10000,0,0);MSUB_REFUSED(22);            /* reservation as physical */
                mop_put(1,1,0x9ac4,0x10000,0xdead,0,0x10000,0,0);MSUB_REFUSED(22);            /* not owned */
                mop_put(1,1,0x9ac4,0x10000,1,0,0x10000,0x108,0);MSUB_REFUSED(95);             /* 4 KiB page size */
                mop_put(1,0,0,0,0,0,0,0,0);MSUB_REFUSED(95);                                   /* NOP */
                mop_put(1,5,0,0,0,0,0,0,0);MSUB_REFUSED(95);                                   /* unknown type */
                mop_put(1,2,0x9ac4,0x10000,0,0,0x10000,1,0);MSUB_REFUSED(95);                 /* NVOS47 flags */
                n=4097;MSUB_REFUSED(95);n=4;
                mop_put(1,2,0x9ac4,0x10000,0,0,0x10000,0,0);
                sub.object=0xdead;MSUB_REFUSED(22);sub.object=0xfade1120;
                sub.size=229384;MSUB_REFUSED(95);sub.size=sizeof(mapper_buf);
                mop_count(n);assert(!nvg_guest_gpu_info(oc,&sub)&&!sub.status&&mapper_submits==2&&mop_processed()==4);
                mapper_status=0x55;mop_count(n);
                assert(!nvg_guest_gpu_info(oc,&sub)&&sub.status==0x55&&mapper_submits==3&&mop_processed()==1);
                mapper_status=0;
                #undef MSUB_REFUSED
                struct nvg_rm_free mspf={.root=oroot.object,.parent=oda.object,.object=0x9ac4};
                assert(!nvg_guest_root_free(oc,&mspf)&&!mspf.status);
                puts("RM_WORKER_MEMORY_MAPPER_SUBMIT_FIXTURE PASS: sparse binds through NV00FE submit, nonzero physical offsets, padding scrubbed, ownership/grid/range/flags/kind/type refusal before RM, RM status and processed count preserved");
            }
            struct nvg_context_dma notifier_p={.flags=NVG_NOTIFIER_FLAGS,.memory=1,.limit=4095};
            struct nvg_rm_alloc64 notifier_a={.root=oroot.object,.parent=oda.object,.object=0xfade1103,.cls=NVG_RM_CONTEXT_DMA,.params=(uintptr_t)&notifier_p};
            notifier_p.limit=131072;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&notifier_a)==-1&&*e==22&&!notifier_allocs);
            notifier_p.limit=4095;
            struct nvg_context_dma39 old_notifier={.root=oroot.object,.object=notifier_a.object,.cls=NVG_RM_CONTEXT_DMA,.flags=NVG_NOTIFIER_FLAGS,.memory=1,.limit=4095};
            old_notifier.selector=1;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_CONTEXT_DMA39,&old_notifier)==-1&&*e==95&&!notifier_allocs);
            old_notifier.selector=0;old_notifier.memory=0xdead;
            assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_CONTEXT_DMA39,&old_notifier)==-1&&*e==22&&!notifier_allocs);
            old_notifier.memory=1;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_CONTEXT_DMA39,&old_notifier)&&!old_notifier.status&&notifier_allocs==1);
            puts("RM_WORKER_CONTEXT_DMA39_FIXTURE PASS: Linux client-parent translation, foreign memory and selector refusal");
            {   /* libcuda's copy TSG (COPY4, own VA) with a channel that names no subcontext and engine 0 (cuc6) */
                struct nvg_tsg_params cp={.vaspace=channel_va.object,.engine=0xd};
                struct nvg_rm_alloc64 ct={.root=oroot.object,.parent=oda.object,.object=0xfade1180,.cls=NVG_RM_TSG,.params=(uintptr_t)&cp};
                assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ct)&&!ct.status);
                struct nvg_channel_params bp={.flags=0x100 /* a flag the RTX 5050 never asked: RM judges it */,.fifo_offset=0x8000000,.fifo_entries=512,.handle_vaspace=channel_va.object,.userd={1},.error=1};
                struct nvg_rm_alloc64 bc={.root=oroot.object,.parent=group_a.object,.object=0xfade1181,.cls=NVG_RM_GPFIFO,.params=(uintptr_t)&bp};
                assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&bc)==-1&&*e==22);   /* a GRAPHICS TSG still needs its subcontext */
                bc.parent=ct.object;bp.engine=0xe;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&bc)==-1&&*e==95);bp.engine=0;   /* unlisted engine */
                assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&bc)&&!bc.status&&bp.cid==9);
                uint32_t ce_p[2]={0,9};   /* {version 0, instance}: RM says which exist, in the status as on Linux */
                struct nvg_rm_alloc64 ce={.root=oroot.object,.parent=bc.object,.object=0xfade1182,.cls=NVG_RM_COPY,.params=(uintptr_t)ce_p};
                assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ce)&&ce.status==0x22);
                ce_p[1]=4;ce.status=0;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&ce)&&!ce.status);
                struct nvg_rm_free cef={.root=oroot.object,.parent=bc.object,.object=ce.object};
                assert(!nvg_guest_root_free(oc,&cef)&&!cef.status);
                struct nvg_rm_free bf={.root=oroot.object,.parent=ct.object,.object=bc.object};
                assert(!nvg_guest_root_free(oc,&bf)&&!bf.status);
                struct nvg_rm_free tf2={.root=oroot.object,.parent=oda.object,.object=ct.object};
                assert(!nvg_guest_root_free(oc,&tf2)&&!tf2.status);
                puts("RM_WORKER_CUDA_COPY_TSG_FIXTURE PASS: copy-engine TSG with own VA, bare channel inherits COPY4, its copy object by instance, GRAPHICS TSG still needs a subcontext");
            }
            for(unsigned n=0;n<2;n++){
                struct nvg_channel_params channel_p={ .fifo_offset=0x8000000,.fifo_entries=512,.flags=n?NVG_CHANNEL_DELAY_SCHEDULE:0,
                    .context=n?0:context_a.object,.handle_vaspace=channel_va.object,.userd={1},.engine=1,.error=n?notifier_a.object:1};
                struct nvg_rm_alloc64 channel_a={.root=oroot.object,.parent=n?oda.object:group_a.object,.object=0xfade1200+n,.cls=NVG_RM_GPFIFO,.params=(uintptr_t)&channel_p};
                channel_p.flags|=0x20;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&channel_a)==-1&&*e==95);
                channel_p.flags=n?NVG_CHANNEL_DELAY_SCHEDULE:0;channel_p.fifo_offset=0x4000000;
                assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&channel_a)==-1&&*e==22);
                channel_p.fifo_offset=0x8000000;
                channel_p.buffer=0xdead;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&channel_a)==-1&&*e==95);   /* not this root's memory */
                channel_p.buffer=0;
                channel_a.cls=NVG_RM_GPFIFO_A;   /* GPFIFO_A only when this root's class list names it (this one does not) */
                assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&channel_a)==-1&&*e==22&&!channel_a.status);
                channel_a.cls=NVG_RM_GPFIFO;
                assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&channel_a)&&!channel_a.status&&channel_p.cid==7&&channel_p.error==(n?notifier_a.object:1u));
                {   /* an engine object before BIND: on a TSG channel (n 0) as RM allows, never on a Device channel (n 1) */
                    struct nvg_rm_alloc64 early={.root=oroot.object,.parent=channel_a.object,.object=0xfade12f0,.cls=NVG_RM_COMPUTE};
                    if(n){
                        assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&early)==-1&&*e==22);
                    }
                    else{
                        const unsigned ea=engine_allocs,ef=engine_frees;
                        assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&early)&&!early.status&&engine_allocs==ea+1);
                        struct nvg_rm_free ef1={.root=oroot.object,.parent=channel_a.object,.object=early.object};
                        assert(!nvg_guest_root_free(oc,&ef1)&&!ef1.status&&engine_frees==ef+1);
                        /* libcuda's form: version 0, flags 0, stack bytes in size/caps, sent and returned as they are */
                        uint32_t lp[4]={0,0,0xbd932a20u,0x7ff7};struct nvg_rm_alloc64 lc={.root=oroot.object,.parent=channel_a.object,.object=0xfade12f1,.cls=NVG_RM_COMPUTE,.params=(uintptr_t)lp};
                        /* any other version or flags are RM's to judge too, and come back as RM leaves them */
                        for(unsigned v=0;v<2;v++){
                            lp[v]=v?4:1;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&lc)&&!lc.status&&lp[v]==(v?4u:1u)&&lp[2]==0xbd932a20u);lp[v]=0;
                            struct nvg_rm_free lf={.root=oroot.object,.parent=channel_a.object,.object=lc.object};assert(!nvg_guest_root_free(oc,&lf)&&!lf.status);
                        }
                        assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&lc)&&!lc.status&&!lp[0]&&!lp[1]&&lp[2]==0xbd932a20u&&lp[3]==0x7ff7);
                        struct nvg_rm_free ef2={.root=oroot.object,.parent=channel_a.object,.object=lc.object};
                        assert(!nvg_guest_root_free(oc,&ef2)&&!ef2.status);
                        /* and its copy object: {version 0, engineType 0}, RM takes the GR channel's partner CE */
                        uint32_t cp[2]={0,0};struct nvg_rm_alloc64 cc={.root=oroot.object,.parent=channel_a.object,.object=0xfade12f2,.cls=NVG_RM_COPY,.params=(uintptr_t)cp};
                        cp[1]=9;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&cc)&&cc.status==0x22);
                        /* {0, 1} is the RTX 4060's (libcuda, 1-ene-2027): refused here, no CUDA context, and Minecraft died in Smooth Motion */
                        for(uint32_t inst=0;inst<2;inst++){
                            cp[1]=inst;cc.status=0;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&cc)&&!cc.status&&!cp[0]&&cp[1]==inst);
                            struct nvg_rm_free ef3={.root=oroot.object,.parent=channel_a.object,.object=cc.object};
                            assert(!nvg_guest_root_free(oc,&ef3)&&!ef3.status);
                        }
                        engine_allocs=ea;engine_frees=ef;   /* the counts below are the bound channel's */
                    }
                }
                {   /* X7: FIFO_DISABLE_CHANNELS of this root's own channel, as RM's handles */
                    uint32_t fd_[134]={0};fd_[0]=1;fd_[1]=1;fd_[6]=oroot.object;fd_[70]=channel_a.object;
                    struct nvg_rm_control dq={.client=oroot.object,.object=osa.object,.cmd=0x2080110bu,.params=(uintptr_t)fd_,.size=536};
                    assert(!nvg_guest_gpu_info(oc,&dq)&&!dq.status&&fd_[70]==channel_a.object);
                    fd_[70]=0xdead;assert(nvg_guest_gpu_info(oc,&dq)==-1&&*e==22);fd_[70]=channel_a.object;   /* not a channel of ours */
                    fd_[4]=1;assert(nvg_guest_gpu_info(oc,&dq)==-1&&*e==95);fd_[4]=0;                        /* kernel event pointer */
                    puts("RM_WORKER_FIFO_DISABLE_FIXTURE PASS: own channels by RM's names, foreign channel and event pointer refusal");
                }
                {   /* NV0080_CTRL_CMD_FIFO_GET_CHANNELLIST: the ChID of this root's channel; an unknown handle goes as 0 */
                    uint32_t lh[2]={channel_a.object,0xdead},lc[2]={0,0};
                    struct {uint32_t count,pad;uint64_t handles,list;} gl={2,0,(uintptr_t)lh,(uintptr_t)lc};
                    struct nvg_rm_control lq={.client=oroot.object,.object=oda.object,.cmd=0x80170du,.params=(uintptr_t)&gl,.size=24};
                    lq.object=osa.object;assert(nvg_guest_gpu_info(oc,&lq)==-1&&*e==22);lq.object=oda.object;   /* a Device control */
                    gl.count=0;lq.status=0;assert(!nvg_guest_gpu_info(oc,&lq)&&lq.status==0x1f);lq.status=0;gl.count=2;   /* RM: INVALID_ARGUMENT */
                    gl.list=(uintptr_t)&gl;assert(nvg_guest_gpu_info(oc,&lq)==-1&&*e==22);gl.list=(uintptr_t)lc;   /* over its own params */
                    assert(!nvg_guest_gpu_info(oc,&lq)&&!lq.status&&lc[0]==0x20+n&&lc[1]==0xffffffffu&&lh[0]==channel_a.object&&lh[1]==0xdead);
                }
                if(n){struct nvg_rm_free blocked_notifier={.root=oroot.object,.parent=oda.object,.object=notifier_a.object};
                    assert(nvg_guest_root_free(oc,&blocked_notifier)==-1&&*e==16&&!notifier_frees);}
                struct nvg_channel_control_word w={1};
                struct nvg_rm_control cq={.client=oroot.object,.object=channel_a.object,.cmd=NVG_CHANNEL_TOKEN,.params=(uintptr_t)&w,.size=4};
                {   /* GR_GET_CTX_BUFFER_SIZE on the subdevice for an owned channel, bound or not (k1cuctx21) */
                    struct {uint32_t channel,pad;uint64_t size;} gb={channel_a.object,0x55,0x77};
                    struct nvg_rm_control gq={.client=oroot.object,.object=osa.object,.cmd=NVG_GR_CTX_BUFFER_SIZE,.params=(uintptr_t)&gb,.size=16};
                    const unsigned before=ctxbuf_sizes;
                    gq.size=8;assert(nvg_guest_gpu_info(oc,&gq)==-1&&*e==95);gq.size=16;
                    gq.object=oda.object;assert(nvg_guest_gpu_info(oc,&gq)==-1&&*e==22);gq.object=osa.object;   /* a subdevice control */
                    gb.channel=0xdead;assert(nvg_guest_gpu_info(oc,&gq)==-1&&*e==22);gb.channel=channel_a.object;
                    gb.channel=group_a.object;assert(nvg_guest_gpu_info(oc,&gq)==-1&&*e==22);gb.channel=channel_a.object;   /* a channel, not its TSG */
                    assert(ctxbuf_sizes==before);
                    assert(!nvg_guest_gpu_info(oc,&gq)&&!gq.status&&ctxbuf_sizes==before+1&&gb.channel==channel_a.object&&gb.pad==0x55&&gb.size==0x2a3000u+n);
                }
                {   /* before BIND: a TSG channel's token and notifier index go to RM (k1cuctx20), a Device channel's do not */
                    w.value=0;
                    assert(!nvg_guest_gpu_info(oc,&cq)&&!cq.status&&w.value==0xaabb);   /* 17-dic: RM answers for a Device channel too */
                    cq.cmd=NVG_CHANNEL_TOKEN_INDEX;w.value=1;
                    if(n){w.value=2;assert(!nvg_guest_gpu_info(oc,&cq)&&!cq.status);}
                    else{
                        w.value=0;cq.status=0;assert(!nvg_guest_gpu_info(oc,&cq)&&cq.status==0x1f);         /* the RC error slot: RM refuses */
                        w.value=8192;cq.status=0;assert(!nvg_guest_gpu_info(oc,&cq)&&cq.status==0x1f);      /* past the error memory */
                        w.value=1;assert(!nvg_guest_gpu_info(oc,&cq)&&!cq.status);
                    }
                    cq.cmd=NVG_CHANNEL_BIND;w.value=1;
                }
                assert(!nvg_guest_gpu_info(oc,&cq)&&!cq.status);
                struct nvg_channel_schedule sch={.enable=1};cq.cmd=NVG_CHANNEL_SCHEDULE;cq.params=(uintptr_t)&sch;cq.size=3;
                assert(!nvg_guest_gpu_info(oc,&cq)&&!cq.status);
                cq.cmd=NVG_CHANNEL_TOKEN_INDEX;cq.params=(uintptr_t)&w;cq.size=4;
                w.value=0;cq.status=0;assert(!nvg_guest_gpu_info(oc,&cq)&&cq.status==0x1f);
                w.value=n?256:8192;cq.status=0;assert(!nvg_guest_gpu_info(oc,&cq)&&cq.status==0x1f);
                w.value=n?2:1;assert(!nvg_guest_gpu_info(oc,&cq)&&!cq.status);
                cq.cmd=NVG_CHANNEL_TOKEN;w.value=0;
                assert(!nvg_guest_gpu_info(oc,&cq)&&!cq.status&&w.value==0xaabb);
                if(!n){
                    /* the channel's TSG scheduled as a whole (cuc4): only the owned group, 0/1, no skip bits */
                    struct nvg_channel_schedule ts={.enable=1};
                    struct nvg_rm_control tq={.client=oroot.object,.object=group_a.object,.cmd=NVG_TSG_SCHEDULE,.params=(uintptr_t)&ts,.size=3};
                    tq.size=4;assert(nvg_guest_gpu_info(oc,&tq)==-1&&*e==95);tq.size=3;
                    ts.skip_submit=1;assert(nvg_guest_gpu_info(oc,&tq)==-1&&*e==95);ts.skip_submit=0;
                    ts.skip_enable=1;assert(nvg_guest_gpu_info(oc,&tq)==-1&&*e==95);ts.skip_enable=0;
                    ts.enable=2;assert(nvg_guest_gpu_info(oc,&tq)==-1&&*e==95);ts.enable=1;
                    tq.object=channel_a.object;assert(nvg_guest_gpu_info(oc,&tq)==-1&&*e==22);tq.object=group_a.object;   /* a channel, not a TSG */
                    assert(!tsg_schedules);
                    assert(!nvg_guest_gpu_info(oc,&tq)&&!tq.status&&tsg_schedules==1&&ts.enable==1);
                    ts.enable=0;assert(!nvg_guest_gpu_info(oc,&tq)&&!tq.status&&tsg_schedules==2);
                                        uint32_t sem_bind[10]={channel_a.object,2,12,13};   /* 13: no public notifier */
                    struct nvg_rm_control sbq={.client=oroot.object,.object=sem_a.object,.cmd=0xda0002,.params=(uintptr_t)sem_bind,.size=40};
                    assert(!nvg_guest_gpu_info(oc,&sbq)&&sbq.status==0x1f&&!sem_binds);sbq.status=0;
                    sem_bind[3]=35;
                    assert(!nvg_guest_gpu_info(oc,&sbq)&&!sbq.status&&sem_binds==1);
                    struct nvg_zcull_bind zb={.client=oroot.object,.channel=channel_a.object,.va=0x8000000,.mode=3};
                    struct nvg_rm_control zq={.client=oroot.object,.object=osa.object,.cmd=NVG_GR_ZCULL_BIND,.params=(uintptr_t)&zb,.size=24};
                    assert(nvg_guest_gpu_info(oc,&zq)==-1&&*e==95);
                    zb.mode=2;assert(nvg_guest_gpu_info(oc,&zq)==-1&&*e==95&&!zcull_binds);
                    uint32_t zprop[3]={8,0,0};
                    struct nvg_rm_control zpq={.client=oroot.object,.object=oda.object,.cmd=0x801707u,.params=(uintptr_t)zprop,.size=12};
                    assert(!nvg_guest_gpu_info(oc,&zpq)&&!zpq.status&&zprop[2]==0x20000);
                    zb.client=0xdead;assert(nvg_guest_gpu_info(oc,&zq)==-1&&*e==22);
                    zb.client=oroot.object;zq.object=oda.object;assert(nvg_guest_gpu_info(oc,&zq)==-1&&*e==22);
                    zq.object=osa.object;zb.va=0x8001000;assert(nvg_guest_gpu_info(oc,&zq)==-1&&*e==95);
                    zb.va=0x8000000;zb.mode=1;assert(nvg_guest_gpu_info(oc,&zq)==-1&&*e==95);
                    zb.mode=2;zb.channel=0xdead;assert(nvg_guest_gpu_info(oc,&zq)==-1&&*e==22);
                    zq.size=20;zb.channel=channel_a.object;assert(nvg_guest_gpu_info(oc,&zq)==-1&&*e==95&&!zcull_binds);
                    zq.size=24;assert(!nvg_guest_gpu_info(oc,&zq)&&!zq.status&&zcull_binds==1);
                    assert(nvg_guest_gpu_info(oc,&zq)==-1&&*e==16&&zcull_binds==1);
                    struct nvg_dma_unmap zu={.root=oroot.object,.device=oda.object,.dma=ring_dma.dma,.dma_offset=ring_dma.dma_offset};
                    assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_UNMAP,&zu)==-1&&*e==16);
                    struct nvg_zcull_bind zt={.client=oroot.object,.channel=group_a.object,.mode=1};
                    struct nvg_rm_control ztq={.client=oroot.object,.object=osa.object,.cmd=NVG_GR_ZCULL_BIND,.params=(uintptr_t)&zt,.size=24};
                    assert(!nvg_guest_gpu_info(oc,&ztq)&&!ztq.status&&zcull_binds==2);
                    uint32_t promo=3;
                    struct nvg_rm_control lq={.client=oroot.object,.object=channel_a.object,.cmd=NVG_GR_LG_SECTOR_PROMOTION,.params=(uintptr_t)&promo,.size=4};
                    assert(!nvg_guest_gpu_info(oc,&lq)&&lq.status==0x1f&&!lg_promotions);lq.status=0;   /* RM refuses the enum */
                    promo=2;lq.size=8;assert(nvg_guest_gpu_info(oc,&lq)==-1&&*e==95);
                    lq.size=4;lq.object=osa.object;assert(nvg_guest_gpu_info(oc,&lq)==-1&&*e==22);
                    lq.object=channel_a.object;assert(!nvg_guest_gpu_info(oc,&lq)&&!lq.status&&lg_promotions==1&&promo==2);
                    struct nvg_gr_preemption_mode pm={.flags=3,.channel=channel_a.object,.gfxp=1,.cilp=2,.route=1};
                    struct nvg_rm_control pq={.client=oroot.object,.object=osa.object,.cmd=NVG_GR_PREEMPTION_MODE,.params=(uintptr_t)&pm,.size=32};
                    assert(nvg_guest_gpu_info(oc,&pq)==-1&&*e==95&&!preempt_modes);
                    pm.route=0;pm.flags=4;assert(nvg_guest_gpu_info(oc,&pq)==-1&&*e==95);
                    pm.flags=3;pm.cilp=3;assert(nvg_guest_gpu_info(oc,&pq)==-1&&*e==95);
                    pm.cilp=2;pm.channel=0xdead;assert(nvg_guest_gpu_info(oc,&pq)==-1&&*e==22);
                    pm.channel=channel_a.object;pq.object=oda.object;assert(nvg_guest_gpu_info(oc,&pq)==-1&&*e==22&&!preempt_modes);
                    pq.object=osa.object;assert(!nvg_guest_gpu_info(oc,&pq)&&!pq.status&&preempt_modes==1&&pm.channel==channel_a.object);
                    pm.channel=group_a.object;assert(!nvg_guest_gpu_info(oc,&pq)&&!pq.status&&preempt_modes==2);
                    puts("RM_WORKER_GR_CTX_BUFFER_SIZE_FIXTURE PASS: owned channel translation (TSG and Device, before bind), subdevice ownership, exact size, RM's size copied out alone");
                    puts("RM_WORKER_ICD_PREEMPTION_MODE_FIXTURE PASS: owned channel/TSG translation, flag/mode enums, default GR route and subdevice ownership");
                    puts("RM_WORKER_ICD_LG_PROMOTION_FIXTURE PASS: owned channel translation, enum bound, exact size and input-only word");
                    puts("RM_WORKER_ICD_ZCULL_BIND_FIXTURE PASS: owned channel/TSG translation, exact native ZCULL size/alignment mapping, mode and client refusal, single bind and pinned buffer");
                    struct nvg_rm_free blocked={.root=oroot.object,.parent=oda.object,.object=1};
                    assert(nvg_guest_root_free(oc,&blocked)==-1&&*e==16);
                    const uint32_t classes[]={NVG_RM_COPY,NVG_RM_2D,NVG_RM_3D,NVG_RM_COMPUTE,0x9072u,0xcd40u,NVG_RM_NVDEC,NVG_RM_NVENC};
                    for(unsigned j=0;j<sizeof(classes)/sizeof(classes[0]);j++){
                        struct nvg_rm_alloc64 eng={.root=oroot.object,.parent=channel_a.object,.object=0xfade1300+j,.cls=classes[j]};
                        uint32_t gr_params[4]={2,0,16,0};if(classes[j]==NVG_RM_3D)eng.params=(uintptr_t)gr_params;
                        uint32_t bsp_params[3]={NVG_BSP_PARAMS_BYTES,0,8};if(NVG_RM_VIDEO_CLASS(classes[j])){bsp_params[2]=8;eng.params=(uintptr_t)bsp_params;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&eng)&&eng.status==0x22);eng.status=0;bsp_params[2]=0;}   /* instance 8 does not exist: RM says so */
                        uint32_t display_params[3]={32,0,0};if(classes[j]==0x9072u){eng.params=(uintptr_t)display_params;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&eng)==-1&&*e==95);display_params[0]=1;}
                        assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&eng)&&!eng.status);
                        if(classes[j]==NVG_RM_3D)assert(gr_params[3]==0x12);
                        struct nvg_class_engine ce={.object=eng.object};
                        struct nvg_rm_control eq={.client=oroot.object,.object=channel_a.object,.cmd=NVG_CHANNEL_CLASS_ENGINE,.params=(uintptr_t)&ce,.size=16};
                        assert(!nvg_guest_gpu_info(oc,&eq)&&!eq.status&&ce.object==eng.object&&ce.class_id==classes[j]);
                    }
                    {
                        /* NVOS46 of the compute object into the legacy virtual
                         * object: 4 KiB, default flags, RM offset; once. */
                        struct nvg_dma_map em={.root=oroot.object,.device=oda.object,.dma=channel_la.object,.memory=0xfade1302,.length=0x1000};
                        assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_MAP,&em)==-1&&*e==22&&!engine_maps);   /* 3D object */
                        em.memory=0xfade1303;em.length=0x2000;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_MAP,&em)==-1&&*e==95);
                        em.length=0x1000;em.flags=0x10;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_MAP,&em)==-1&&*e==95);
                        em.flags=0;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_MAP,&em)&&!em.status&&em.dma_offset==0x7f000000&&engine_maps==1);
                        em.dma_offset=0;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_MAP,&em)==-1&&*e==16&&engine_maps==1);
                        struct nvg_rm_free lf={.root=oroot.object,.parent=oda.object,.object=channel_la.object};
                        assert(nvg_guest_root_free(oc,&lf)==-1&&*e==16);
                        struct nvg_dma_unmap eu={.root=oroot.object,.device=oda.object,.dma=channel_la.object,.memory=0xfade1303,.dma_offset=0x7f001000};
                        assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_UNMAP,&eu)==-1&&*e==22);
                        {   /* by offset alone, where nothing of ours starts (WindowServer on reinicio30: dma_offset
                             * 0x12037f000, memory 0, size 0, refused EINVAL): RM answers NV_ERR_OBJECT_NOT_FOUND */
                            struct nvg_dma_unmap late={.root=oroot.object,.device=oda.object,.dma=channel_la.object,.dma_offset=0x7f001000};
                            const unsigned u0=untracked_unmaps;
                            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_UNMAP,&late)&&late.status==0x57&&untracked_unmaps==u0+1&&!engine_unmaps);
                            late.flags=1;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_UNMAP,&late)==-1&&*e==22&&untracked_unmaps==u0+1);
                            puts("RM_WORKER_DMA_UNMAP_UNTRACKED_FIXTURE PASS: an offset-only unmap where no mapping of ours starts goes to RM as asked and RM's status comes back");
                        }
                        eu.dma_offset=0x7f000000;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_UNMAP,&eu)&&!eu.status&&engine_unmaps==1);
                        /* Mapped again and left for the channel's teardown. */
                        assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_DMA_MAP,&em)&&!em.status&&engine_maps==2);
                    }
                    {
                        /* Per-head vblank event on the display SW object; the
                         * channel's teardown frees it and releases the file. */
                        int vf=nvg_guest_open("/dev/nvidia0",2,0);assert(vf>=3);
                        struct nvg_os_event vev={.client=oroot.object,.device=oda.object,.fd=(uint32_t)vf};
                        assert(!nvg_guest_ioctl_abi(vf,NVG_IOCTL_ALLOC_OS_EVENT,&vev)&&!vev.status);
                        struct nvg_rm_event_params vp={.client=oroot.object,.cls=0x79,.index=9,.data=(uint64_t)vf};
                        struct nvg_rm_alloc64 va={.root=oroot.object,.parent=0xfade1305,.object=0xbeef0400,.cls=0x79,.params=(uintptr_t)&vp};
                        assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&va)&&va.status==0x57&&event_other_parent);   /* another engine object: sent under RM's name, RM answers (libcuda's compute object, cuc18) */
                        va.parent=0x7e7e7e7e;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&va)==-1&&*e==22);   /* not an object of this root */
                        va.parent=0xfade1304;unsigned allocs0=rm_event_allocs,frees0=rm_event_frees;
                        assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&va)&&!va.status&&rm_event_allocs==allocs0+1);
                        unsigned closes0=closes;assert(!nvg_guest_close(vf)&&closes==closes0);
                        vblank_frees_before=frees0;vblank_closes_before=closes0;
                    }
                }
                struct nvg_rm_free chf={.root=oroot.object,.parent=osa.object,.object=channel_a.object};
                assert(nvg_guest_root_free(oc,&chf)==-1&&*e==22);
                if(n){chf.parent=oda.object;assert(!nvg_guest_root_free(oc,&chf)&&!chf.status);}
                else{   /* libcuda's teardown (k1cuctx21): the TSG channel goes with its context share, as RM frees a dependant */
                    const unsigned cf0=channel_frees,ef0=engine_frees;
                    struct nvg_rm_free ccf={.root=oroot.object,.parent=group_a.object,.object=context_a.object};
                    assert(!nvg_guest_root_free(oc,&ccf)&&!ccf.status&&channel_frees==cf0+1&&engine_frees>=ef0);
                    chf.parent=group_a.object;assert(!nvg_guest_root_free(oc,&chf)&&chf.status==0x57);   /* already gone */
                }
            }
            assert(channel_allocs==2&&channel_frees==2&&engine_allocs==8&&engine_frees==8&&channel_schedules==3&&sem_unbinds==1);   /* the cascaded channel is freed with no unschedule, as RM frees a dependant */
            assert(rm_event_frees==vblank_frees_before+1&&closes==vblank_closes_before+1&&engine_unmaps==2);
            assert(!notifier_frees); /* backing heap free retires orphan notifier */
            puts("RM_WORKER_ICD_NOTIFIER_FIXTURE PASS: owned range, native error Context DMA and lifetime, typed GR capability copyback");
            struct nvg_rm_free sf={.root=oroot.object,.parent=osa.object,.object=sem_a.object};
            assert(nvg_guest_root_free(oc,&sf)==-1&&*e==16&&!sem_frees);   /* pinned by the memory mapper */
            struct nvg_rm_free mf={.root=oroot.object,.parent=osa.object,.object=0xfade1120};
            assert(!nvg_guest_root_free(oc,&mf)&&!mf.status&&mapper_frees==1);
            puts("RM_WORKER_MEMORY_MAPPER_FIXTURE PASS: owned semaphore surface and heap status word, queue and alignment bounds, pins and free");
            assert(!nvg_guest_root_free(oc,&sf)&&!sf.status&&sem_frees==1);
            struct nvg_rm_free cf={.root=oroot.object,.parent=group_a.object,.object=context_a.object};
            assert(!nvg_guest_root_free(oc,&cf)&&cf.status==0x57);   /* freed with the TSG channel's cascade above */
            struct nvg_rm_free gf={.root=oroot.object,.parent=oda.object,.object=group_a.object};
            assert(!nvg_guest_root_free(oc,&gf)&&!gf.status);
            struct nvg_rm_free rvf={.root=oroot.object,.parent=oda.object,.object=ring_va.data.alloc.memory};
            assert(!nvg_guest_root_free(oc,&rvf)&&!rvf.status);
            puts("RM_WORKER_ICD_CHANNEL_FIXTURE PASS: channel list ChIDs, default and delayed scheduling, two native parents, owned ring, six channel descendant classes, semaphore binding and reverse free");
        }
        assert(!nvg_guest_close(mf));
        assert(!nvg_guest_map_munmap(mapped,hm.length));
        struct nvg_rm_free hf={.root=oroot.object,.parent=oda.object,.object=hp.data.alloc.memory};
        assert(!nvg_guest_root_free(oc,&hf)&&!hf.status&&notifier_frees==1);
        /* The ICD's later NVOS00 for that Context DMA gets the RM status of
         * the free already performed, once; foreign parents and a second
         * free stay refused, and no extra native free is sent. */
        if(!k){
            struct nvg_rm_free nf={.root=oroot.object,.parent=osa.object,.object=0xfade1103};
            assert(!nvg_guest_root_free(oc,&nf)&&nf.status==0x57);
            nf.parent=oda.object;nf.status=UINT32_MAX;assert(!nvg_guest_root_free(oc,&nf)&&!nf.status&&notifier_frees==1);
            nf.status=0;assert(!nvg_guest_root_free(oc,&nf)&&nf.status==0x57&&notifier_frees==1);
        }
        puts("RM_WORKER_ORPHAN_NOTIFIER_FIXTURE PASS: backing memory free retires unused native notifier after channels and other dependents; deferred NVOS00 acknowledged once with the RM status");
    }
    struct nvg_heap32 lp={.root=oroot.object,.parent=oda.object,.function=2};
    lp.data.alloc.owner=0x474c0000u;lp.data.alloc.memory=3;lp.data.alloc.flags=0x1400d;
    lp.data.alloc.attr2=4;lp.data.alloc.size=524288;lp.data.alloc.range_end=UINT64_MAX;
    assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_HEAP32,&lp)&&!lp.status);
    int lf=nvg_guest_open("/dev/nvidiactl",2,0);assert(lf>=3);
    struct nvg_linux_map_mem lm={.root=oroot.object,.device=osa.object,.memory=3,.length=524288,.flags=0x8000,.fd=lf};
    assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&lm)&&!lm.status);
    uint64_t local_address=0;
    assert(!nvg_guest_map_claim(lf,524288,3,1,0,&local_address)&&local_address==(uintptr_t)heap_map_fixture);
    struct nvg_linux_update_map lu={.root=oroot.object,.device=osa.object,.memory=3,.old_address=lm.linear,.new_address=local_address};
    assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_UPDATE_MAPPING,&lu)&&!lu.status&&map_updates==3);
    assert(!nvg_guest_close(lf));
    assert(!nvg_guest_map_munmap(local_address,524288));
    struct nvg_rm_free local_free={.root=oroot.object,.parent=oda.object,.object=3};
    assert(!nvg_guest_root_free(oc,&local_free)&&!local_free.status);
    {   /* libcuda's 2 MiB VIDMEM (class 0x40, its own client) and its CPU view (k1cuctx7): NVOS33 MAP_FIXED|RESERVE_ON_UNMAP,
         * then mmap(p, MAP_SHARED|MAP_FIXED) into a range it reserved itself */
        struct {uint32_t owner,type,flags,width,height;int32_t pitch;uint32_t attr,attr2,format,compr,zcull,pad;
            uint64_t range_lo,range_hi,size,alignment,offset,limit,address;uint32_t ctag,vaspace,internal,tag;int32_t numa;uint32_t pad2;} vp;
        memset(&vp,0,sizeof vp);vp.owner=oroot.object;vp.flags=0x1c101;vp.attr=0x18000000u;vp.size=0x200000;vp.alignment=0x200000;
        struct nvg_rm_alloc64 va64={.root=oroot.object,.parent=oda.object,.object=0x5c0d,.cls=0x40,.params=(uintptr_t)&vp};
        const unsigned m0=memlocal_allocs,f0=memlocal_frees;
        assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&va64)&&!va64.status&&memlocal_allocs==m0+1);
    {   /* libcuda's CPU view of it (k1cuctx7): NVOS33 MAP_FIXED|RESERVE_ON_UNMAP, then mmap(p, MAP_SHARED|MAP_FIXED) into
         * a range it reserved itself. The counters of the later fixtures are kept as they were. */
        const unsigned s0=map_starts,u0=map_updates,c0=map_cpu_ends,r0=map_rm_ends;
        int vf=nvg_guest_open("/dev/nvidiactl",2,0);assert(vf>=3);
        struct nvg_linux_map_mem vm={.root=oroot.object,.device=osa.object,.memory=0x5c0d,.length=0x200000,.flags=0,.fd=vf};
        assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&vm)==-1&&*e==95&&map_starts==s0);   /* this heap maps only as asked */
        vm.flags=0x8000;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&vm)==-1&&*e==95&&map_starts==s0);
        vm.flags=0x40000;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&vm)==-1&&*e==95&&map_starts==s0);   /* MAP_FIXED alone */
        vm.flags=0xc0000;vm.length=0x100000;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&vm)==-1&&*e==95&&map_starts==s0);
        vm.length=0x200000;
        assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&vm)&&!vm.status&&vm.linear==NVG_WORKER_MAP_OFFSET&&
               vm.flags==(0x10000u|0xc0000u)&&map_starts==s0+1);
        uint64_t plain=0;assert(nvg_guest_map_claim(vf,0x200000,3,1,0,&plain)==-1&&*e==95&&!plain);   /* never at the host address */
        void *res=mmap(NULL,0x400000,PROT_NONE,MAP_PRIVATE|MAP_ANON,-1,0);assert(res!=MAP_FAILED);
        uint64_t fx=(uintptr_t)res+0x200000;
        assert(nvg_guest_map_claim_fixed(vf,0x200000,1,fx,0)==-1&&*e==95);
        assert(nvg_guest_map_claim_fixed(vf,0x200000,3,fx+16,0)==-1&&*e==95);
        assert(nvg_guest_map_claim_fixed(vf,0x100000,3,fx,0)==-1&&*e==95);
#ifdef __APPLE__
        assert(!nvg_guest_map_claim_fixed(vf,0x200000,3,fx,0));
        cuda_vid_fixture[5]=0x5a;assert(((volatile unsigned char *)(uintptr_t)fx)[5]==0x5a);   /* the same pages */
        ((volatile unsigned char *)(uintptr_t)fx)[0x1ffff0]=0xa5;assert(cuda_vid_fixture[0x1ffff0]==0xa5);
        assert(nvg_guest_map_claim_fixed(vf,0x200000,3,fx,0)==-1&&*e==16);
        struct nvg_linux_update_map vu={.root=oroot.object,.device=osa.object,.memory=0x5c0d,.old_address=NVG_WORKER_MAP_OFFSET,
            .new_address=(uintptr_t)cuda_vid_fixture};
        assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_UPDATE_MAPPING,&vu)==-1&&*e==22&&map_updates==u0);   /* the guest's address, not the host's */
        vu.new_address=fx;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_UPDATE_MAPPING,&vu)&&!vu.status&&map_updates==u0+1);
        assert(nvg_guest_map_munmap(fx,4096)==22&&map_cpu_ends==c0);
        assert(!nvg_guest_map_munmap(fx,0x200000)&&map_cpu_ends==c0+1&&map_rm_ends==r0);
        assert(cuda_vid_fixture[5]==0x5a);   /* the host mapping is untouched by the guest's munmap */
        {   /* the range is the guest's again, inaccessible (RESERVE_ON_UNMAP), never a hole */
            mach_vm_address_t ra=fx;mach_vm_size_t rs=0;vm_region_basic_info_data_64_t bi;mach_msg_type_number_t bc=VM_REGION_BASIC_INFO_COUNT_64;mach_port_t on=MACH_PORT_NULL;
            assert(mach_vm_region(mach_task_self(),&ra,&rs,VM_REGION_BASIC_INFO_64,(vm_region_info_t)&bi,&bc,&on)==KERN_SUCCESS&&ra==fx&&bi.protection==VM_PROT_NONE);
        }
        assert(nvg_guest_map_claim_fixed(vf,0x200000,3,fx,0)==-1&&*e==16);   /* the CPU side is over */
        struct nvg_linux_unmap_mem vn={.root=oroot.object,.device=osa.object,.memory=0x5c0d,.linear=(uintptr_t)cuda_vid_fixture};
        assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_UNMAP_MEMORY,&vn)==-1&&*e==22&&map_rm_ends==r0);
        vn.linear=fx;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_UNMAP_MEMORY,&vn)&&!vn.status&&map_rm_ends==r0+1);
        /* again, and this time the guest unmaps its whole reservation with the view inside */
        vm.linear=0;vm.status=0;vm.flags=0;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&vm)==-1&&*e==95);   /* still MAP_FIXED only */
        vm.flags=0xc0000;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&vm)&&!vm.status&&map_starts==s0+2);
        assert(!nvg_guest_map_claim_fixed(vf,0x200000,3,fx,0));
        assert(nvg_guest_map_munmap((uintptr_t)res,0x400000)==2&&map_cpu_ends==c0+2&&map_rm_ends==r0+1);   /* then the host munmap */
        assert(!munmap(res,0x400000));
        vn.status=0;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_UNMAP_MEMORY,&vn)&&!vn.status&&map_rm_ends==r0+2);
#else
        assert(nvg_guest_map_claim_fixed(vf,0x200000,3,fx,0)==-1&&*e==12);   /* no alias outside Darwin */
        struct nvg_linux_unmap_mem vn={.root=oroot.object,.device=osa.object,.memory=0x5c0d,.linear=NVG_WORKER_MAP_OFFSET};
        assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_UNMAP_MEMORY,&vn)&&!vn.status);
        assert(!munmap(res,0x400000));
#endif
        assert(!nvg_guest_close(vf));
        map_starts=s0;map_updates=u0;map_cpu_ends=c0;map_rm_ends=r0;   /* the later fixtures count from here */
        puts("RM_WORKER_CUDA_FIXED_MAP_FIXTURE PASS: MAP_FIXED-only VIDMEM, native flags 0, no host-address claim, alias at the guest's own range, update with its address, munmap back to a reservation, enclosing munmap, RM unmap");
    }
        struct nvg_rm_free vf_free={.root=oroot.object,.parent=oda.object,.object=0x5c0d};
        assert(!nvg_guest_root_free(oc,&vf_free)&&!vf_free.status&&memlocal_frees==f0+1);
    }
    {   /* libcuda's 41 MiB WC sysmem (class 0x3e) and its CPU view (k1cuctx10): the same MAP_FIXED request */
        struct {uint32_t owner,type,flags,width,height;int32_t pitch;uint32_t attr,attr2,format,compr,zcull,pad;
            uint64_t range_lo,range_hi,size,alignment,offset,limit,address;uint32_t ctag,vaspace,internal,tag;int32_t numa;uint32_t pad2;} sp3;
        memset(&sp3,0,sizeof sp3);sp3.owner=oroot.object;sp3.flags=0xc001;sp3.attr=0x5a000000u;sp3.size=0x2900000;
        struct nvg_rm_alloc64 sa64={.root=oroot.object,.parent=oda.object,.object=0x5c0e,.cls=0x3e,.params=(uintptr_t)&sp3};
        assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&sa64)&&!sa64.status);
        const unsigned s0=map_starts,c0=map_cpu_ends,r0=map_rm_ends;
        int sf=nvg_guest_open("/dev/nvidiactl",2,0);assert(sf>=3);
        /* libcuda names the Device (k1cuctx11): sysmem is not per-GPU; the Subdevice stays valid too (RM takes either) */
        struct nvg_linux_map_mem sm={.root=oroot.object,.device=oda.object,.memory=0x5c0e,.length=0x2900000,.flags=0,.fd=sf};
        assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&sm)==-1&&*e==95&&map_starts==s0);   /* only as asked */
        sm.flags=0xc0000;sm.device=oroot.object;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&sm)==-1&&*e==22&&map_starts==s0);
        sm.device=oda.object;
        assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&sm)&&!sm.status&&sm.flags==(0x10000u|0xc0000u)&&map_starts==s0+1);
        uint64_t plain=0;assert(nvg_guest_map_claim(sf,0x2900000,3,1,0,&plain)==-1&&*e==95&&!plain);
        void *res=mmap(NULL,0x4000000,PROT_NONE,MAP_PRIVATE|MAP_ANON,-1,0);assert(res!=MAP_FAILED);
        uint64_t fx=(uintptr_t)res+0x1000000;(void)fx;   /* Darwin-only uses */
#ifdef __APPLE__
        assert(!nvg_guest_map_claim_fixed(sf,0x2900000,3,fx,0));
        cuda_sys_fixture[0x28ffff0]=0x3c;assert(((volatile unsigned char *)(uintptr_t)fx)[0x28ffff0]==0x3c);
        ((volatile unsigned char *)(uintptr_t)fx)[7]=0xc3;assert(cuda_sys_fixture[7]==0xc3);
        assert(nvg_guest_map_munmap((uintptr_t)res,0x4000000)==2&&map_cpu_ends==c0+1&&map_rm_ends==r0);
#endif
        assert(!munmap(res,0x4000000));
        struct nvg_linux_unmap_mem sn={.root=oroot.object,.device=osa.object,.memory=0x5c0e,.linear=NVG_WORKER_MAP_OFFSET};
        assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_UNMAP_MEMORY,&sn)==-1&&*e==22&&map_rm_ends==r0);   /* the parent it was mapped with */
        sn.device=oda.object;
#ifdef __APPLE__
        sn.linear=fx;
#endif
        assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_UNMAP_MEMORY,&sn)&&!sn.status&&map_rm_ends==r0+1);
        assert(!nvg_guest_close(sf));
        map_starts=s0;map_cpu_ends=c0;map_rm_ends=r0;   /* the later fixtures count from here */
        struct nvg_rm_free sfree={.root=oroot.object,.parent=oda.object,.object=0x5c0e};
        assert(!nvg_guest_root_free(oc,&sfree)&&!sfree.status);
        /* the 2 MiB cached sysmem (cuc3): MAP_FIXED|RESERVE_ON_UNMAP|MAPPING_DIRECT, RM gets MAPPING_DIRECT alone. The first
         * words are the RTX 5050's; the others (4 KiB or big pages, aligned) stand for what another card may be asked */
        const uint32_t words[][3]={{0x3a000000u,4,0},{0x3a800000u,4,0},{0xbb000000u,8,65536}};
        for(unsigned w=0;w<3;w++){
            memset(&sp3,0,sizeof sp3);sp3.owner=oroot.object;sp3.flags=0xc001;sp3.attr=words[w][0];sp3.attr2=words[w][1];sp3.alignment=words[w][2];sp3.size=0x200000;
            sa64.object=0x5c10;sa64.status=0;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&sa64)&&!sa64.status);
            int cf=nvg_guest_open("/dev/nvidiactl",2,0);assert(cf>=3);
            struct nvg_linux_map_mem cm={.root=oroot.object,.device=oda.object,.memory=0x5c10,.length=0x200000,.flags=0x8000,.fd=cf};
            assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&cm)==-1&&*e==95&&map_starts==s0);   /* MAP_FIXED only */
            cm.flags=0x48000;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&cm)==-1&&*e==95&&map_starts==s0);
            cm.flags=0xd0000;assert(nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&cm)==-1&&*e==95&&map_starts==s0);   /* REFLECTED */
            cm.flags=0xc8000;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&cm)&&!cm.status&&cm.flags==(0x8000u|0xc8000u)&&map_starts==s0+1);
            uint64_t cp=0;assert(nvg_guest_map_claim(cf,0x200000,3,1,0,&cp)==-1&&*e==95&&!cp);   /* only at the guest's fixed address */
            struct nvg_linux_unmap_mem cn={.root=oroot.object,.device=oda.object,.memory=0x5c10,.linear=NVG_WORKER_MAP_OFFSET};
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_UNMAP_MEMORY,&cn)&&!cn.status&&map_rm_ends==r0+1);
            assert(!nvg_guest_close(cf));
            map_starts=s0;map_cpu_ends=c0;map_rm_ends=r0;
            struct nvg_rm_free cfree={.root=oroot.object,.parent=oda.object,.object=0x5c10};
            assert(!nvg_guest_root_free(oc,&cfree)&&!cfree.status);
        }
        {   /* the notifier page, mapped by MAP_FIXED with the Device too */
            memset(&sp3,0,sizeof sp3);sp3.owner=oda.object;sp3.type=13;sp3.flags=0xc001;sp3.attr=0x3a800000u;sp3.attr2=4;sp3.size=0x1000;   /* the 5050 asks 0x3a000000, 0 */
            sa64.object=0x5c0f;assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_RM_ALLOC64,&sa64)&&!sa64.status);
            const unsigned n0=map_starts,nc=map_cpu_ends,nr=map_rm_ends;
            int nf=nvg_guest_open("/dev/nvidiactl",2,0);assert(nf>=3);
            struct nvg_linux_map_mem nm={.root=oroot.object,.device=oda.object,.memory=0x5c0f,.length=0x1000,.flags=0xc0000,.fd=nf};
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_MAP_MEMORY_FD,&nm)&&!nm.status&&map_starts==n0+1);
            void *nres=mmap(NULL,0x10000,PROT_NONE,MAP_PRIVATE|MAP_ANON,-1,0);assert(nres!=MAP_FAILED);
            uint64_t nx=(uintptr_t)nres+0x4000;(void)nx;
#ifdef __APPLE__
            assert(!nvg_guest_map_claim_fixed(nf,0x1000,3,nx,0));
            cuda_notifier_fixture[9]=0x99;assert(((volatile unsigned char *)(uintptr_t)nx)[9]==0x99);
            assert(!nvg_guest_map_munmap(nx,0x1000)&&map_cpu_ends==nc+1);
#endif
            assert(!munmap(nres,0x10000));
            struct nvg_linux_unmap_mem nn={.root=oroot.object,.device=oda.object,.memory=0x5c0f,.linear=NVG_WORKER_MAP_OFFSET};
#ifdef __APPLE__
            nn.linear=nx;
#endif
            assert(!nvg_guest_ioctl_abi(oc,NVG_IOCTL_UNMAP_MEMORY,&nn)&&!nn.status&&map_rm_ends==nr+1);
            assert(!nvg_guest_close(nf));
            map_starts=n0;map_cpu_ends=nc;map_rm_ends=nr;
            struct nvg_rm_free nfree={.root=oroot.object,.parent=oda.object,.object=0x5c0f};
            assert(!nvg_guest_root_free(oc,&nfree)&&!nfree.status);
        }
        puts("RM_WORKER_CUDA_FIXED_SYSMEM_MAP_FIXTURE PASS: 41 MiB WC sysmem and the notifier page by the Device, MAP_FIXED only, alias in the guest's range, enclosing munmap, RM unmap and free");
    }
    puts("RM_WORKER_ICD_LOCAL_MAP_FIXTURE PASS: 512KiB arena, native mapping, update and two-phase release");
    puts("RM_WORKER_ICD_HEAP_MAP_FIXTURE PASS: control sink, exact owned allocation, claim and two-phase release");
    assert(!nvg_guest_worker_close_rm()&&devices_freed==1&&freed==1&&closes==20&&   /* 19: the six MAP_FIXED fixtures' own sink fds, +1 the R7 window */
           regmem_frees==2&&fb_frees==1&&subres_frees==3&&map_cpu_ends==8&&map_rm_ends==8);
    puts("RM_WORKER_RUSD_MAPPING_FIXTURE PASS: exact read-only RUSD bytes, rounded guest page, separate control sink and terminal release");
    puts("RM_WORKER_DUAL_USERMODE_FIXTURE PASS: concurrent BAR1 and BAR0 USERMODE objects, recycled guest fd, distinct addresses, cross-address refusal and terminal release");
    assert(nvg_guest_empty()&&!nvg_vfd_shutdown());
    puts("RM_WORKER_OBSERVED_ATTACH_FIXTURE PASS: global attached GPU plus fresh identity, native registration, no synthetic attach or detach");
    puts("RM_WORKER_REGISTER_FIXTURE PASS: attached owned control, alias translation, bounded device allocation, terminal cleanup on success and uncertain failure");
    puts("RM_WORKER_DEVICE_FIXTURE PASS: exact flag4, real handle mapping, duplicate and foreign free refusal");
    puts("RM_WORKER_SUBDEVICE_FIXTURE PASS: verified instance, native parent mapping, duplicate and parent lifetime checks");
    puts("RM_WORKER_VASPACE_FIXTURE PASS: explicit and RM-default base, real parent mapping, output range, unknown base and duplicate refusal");
    puts("RM_WORKER_QUERY_FIXTURE PASS: five read-only schemas, real handle translation, wrong handle and size refusal");
    puts("RM_WORKER_REFERENCE_QUERY_FIXTURE PASS: seven reviewed output-only controls, native handles and zeroed input");
    puts("RM_WORKER_VASPACE_DUP_FIXTURE PASS: owned cross-client alias, foreign handle and flags refusal, independent native free");
    puts("RM_WORKER_HEAP_FIXTURE PASS: exact PCI allocation profile, native handle, typed free, duplicate refusal, NVOS55 diagnostic");
    puts("RM_NUMA_NAMESPACE_FIXTURE PASS: registered device, verified no-node, invalid capacity, detached/ambiguous refusal, zero memory and canaries");
}
