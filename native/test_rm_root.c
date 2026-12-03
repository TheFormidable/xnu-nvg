#include "guest_fd.h"
#include "vfd.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>
static unsigned allocs,frees,closes,mode;
int *nvg_errno_location(void);
static int op(void *p,uintptr_t *c){(void)p;*c=17;return 0;}
static int caps(void *p,uintptr_t c,uint64_t *v){(void)p;(void)c;*v=7;return 0;}
static void cl(void *p,uintptr_t c){(void)p;assert(c==17);closes++;}
static int alloc(void *p,uintptr_t c,struct nvg_rm_alloc *v){
    (void)p;assert(c==17&&v->cls==0x41&&!v->root&&!v->parent&&!v->object&&!v->params&&!v->size);
    allocs++;
    if(mode==1){v->status=0x1f;return 0;}
    if(mode==2)return 5;
    v->status=0;v->object=0x12345678;return 0;
}
static int release(void *p,uintptr_t c,struct nvg_rm_free *v){
    (void)p;assert(c==17&&v->root==0x12345678&&v->object==v->root&&!v->parent);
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
}
