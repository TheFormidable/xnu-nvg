// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_nvml_rm_backend (native/nvml/nvml_rm_backend.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/nvml/nvml_rm_backend.c"


#include <stdarg.h>
#include <stdbool.h>
#undef NDEBUG
static int Err=5,nio,failat=-1,failmode,opens,closes,failopen=-1,nfree,listed=1,listpos,badname,rules=3,emptydrv,gidkind,ncards=1;
static uint32_t freed[8][3],cls_seen[8];static int ncls;
static int*eloc(void){return &Err;}
static int mopen(const char*p,int fl,unsigned m){assert(fl==(LINUX_O_RDWR|LINUX_O_CLOEXEC)&&m==0);int k=opens++;if(k==failopen)return -1;
    if(!strcmp(p,"/dev/nvidiactl"))return 10;assert(!strcmp(p,"/dev/nvidia7"));return 11;}
static int mclose(int fd){assert(fd==10||fd==11);closes++;return 0;}
static int mioctl(int fd,unsigned long req,...){
    va_list ap;va_start(ap,req);void*a=va_arg(ap,void*);va_end(ap);
    int k=nio++,bad=k==failat;
    if(req==NVG_IOCTL_RM_FREE){struct nvg_rm_free*f=a;assert(fd==10);freed[nfree][0]=f->root;freed[nfree][1]=f->parent;freed[nfree][2]=f->object;nfree++;return 0;}
    if(bad&&failmode==0)return -1;
    if(req==NVG_CARD_REQUEST(CARDS)){struct nvg_rm_card*c=a;for(int i=0;i<ncards;i++){c[i].valid=1;c[i].gpu_id=0x700+i;c[i].minor_number=7;}return 0;}
    if(req==NVG_IOCTL_REGISTER_FD){assert(fd==11&&((struct nvg_rm_register*)a)->ctl_fd==10);return 0;}
    assert(fd==10);
    if(req==NVG_IOCTL_RM_ALLOC64){struct nvg_rm_alloc64*x=a;cls_seen[ncls++%8]=x->cls;if(bad){x->status=0x33;return 0;}
        if(x->cls==NVG_ROOT_CLIENT){assert(!x->root&&!x->parent&&!x->object&&!x->params);x->object=0xc1;}
        else if(x->cls==NVG_RM_DEVICE){struct nvg_device_params*d=(void*)(uintptr_t)x->params;assert(x->root==0xc1&&x->parent==0xc1&&x->object==H_DEVICE&&d->device==3&&d->share==0xc1&&d->va_mode==NVG_DEVICE_VAMODE_MULTIPLE);}
        else{struct nvg_subdevice_params*s=(void*)(uintptr_t)x->params;assert(x->cls==NVG_RM_SUBDEVICE&&x->root==0xc1&&x->parent==H_DEVICE&&x->object==H_SUBDEVICE&&s->subdevice==4);}
        return 0;}
    assert(req==NVG_IOCTL_RM_CONTROL);struct nvg_rm_control*q=a;void*p=(void*)(uintptr_t)q->params;assert(q->client==0xc1&&q->size);
    if(bad){q->status=0x44;return 0;}
    if(q->cmd==NVG_GPU_PROBED_IDS){struct nvg_gpu_probed_ids*g=p;assert(q->object==0xc1);for(unsigned i=0;i<NVG_GPU_IDS_MAX;i++)g->ids[i]=NVG_GPU_INVALID_ID;
        for(int i=0;i<listpos;i++)g->ids[i]=1+i;if(listed==1){for(int i=0;i<ncards;i++)g->ids[listpos+i]=0x700+i;}
        else if(listed==2)g->ids[listpos+1]=0x700;}
    else if(q->cmd==NVG_GPU_ATTACH_IDS){struct nvg_gpu_attach_ids*g=p;assert(g->ids[0]>=0x700&&g->failed_id==NVG_GPU_INVALID_ID);for(unsigned i=1;i<NVG_GPU_IDS_MAX;i++)assert(g->ids[i]==NVG_GPU_INVALID_ID);}
    else if(q->cmd==NVG_GPU_ID_INFO){struct nvg_gpu_info*g=p;assert(g->gpu_id>=0x700);g->device=3;g->subdevice=4;}
    else if(q->cmd==NVG_FB_INFO_V2){struct nvg_fb_info*g=p;assert(q->object==H_SUBDEVICE&&g->count==2&&g->entries[0].index==8&&g->entries[1].index==0x16);g->entries[0].data=8000000;g->entries[1].data=5000000;}
    else if(q->cmd==NVG_GPU_NAME){struct nvg_gpu_name*g=p;if(badname)memset(g->name,'n',sizeof g->name);else strcpy((char*)g->name,"RTX T");}
    else if(q->cmd==0x20801801u){struct bus_pci_info*g=p;g->device_id=0x2d0510de;g->subsystem_id=0x12345678;}
    else if(q->cmd==0x20800131u){*(uint32_t*)p=rules;}
    else if(q->cmd==0x13eu){struct build_version*g=p;assert(q->object==0xc1);if(emptydrv==0)strcpy(g->driver,"620.70");else if(emptydrv==2)memset(g->driver,'d',255);}
    else if(q->cmd==NVG_ARCH_INFO){struct nvg_arch_info*g=p;g->architecture=0x1b0;g->implementation=7;g->revision=0xa1;}
    else if(q->cmd==NVG_GPU_GID_INFO){struct nvg_gid_info*g=p;assert(g->flags==NVG_GID_FLAGS_ASCII);
        if(gidkind==0)strcpy((char*)g->data,"GPU-abc");else if(gidkind==1)strcpy((char*)g->data,"MIG-abc");else if(gidkind==2)memset(g->data,'G',sizeof g->data);
        else{memset(g->data,'x',gidkind);memcpy(g->data,"GPU-",4);((char*)g->data)[gidkind]=0;}}
    else assert(0);
    return 0;}
static struct nvg_nvml_host H={NVG_NVML_HOST_ABI,mopen,mioctl,mclose,eloc};
static void reset(void){nio=opens=closes=nfree=ncls=0;failat=failopen=-1;failmode=0;listed=1;listpos=badname=emptydrv=gidkind=0;rules=3;ncards=1;}
int main(void){
    struct nvg_nvml_backend b;memset(&b,0,sizeof b);struct nvg_nvml_host h=H;
    assert(nvg_nvml_rm_backend(0,&b)==22&&nvg_nvml_rm_backend(&h,0)==22);
    h.abi=NVG_NVML_HOST_ABI+1;assert(nvg_nvml_rm_backend(&h,&b)==22);
    h=H;h.open=0;assert(nvg_nvml_rm_backend(&h,&b)==22);h=H;h.ioctl=0;assert(nvg_nvml_rm_backend(&h,&b)==22);
    h=H;h.close=0;assert(nvg_nvml_rm_backend(&h,&b)==22);h=H;h.errno_location=0;assert(nvg_nvml_rm_backend(&h,&b)==22);
    assert(!b.abi);h=H;assert(nvg_nvml_rm_backend(&h,&b)==0);
    assert(b.abi==NVG_NVML_BACKEND_ABI&&!strcmp(b.name,"rm-guest-abi")&&b.enumerate&&b.memory&&!b.release);
    memset(&h,0,sizeof h);
    struct nvg_nvml_device_facts d[2];unsigned n=9;reset();ncards=1;assert(b.enumerate(b.ctx,d,2,&n)==0&&n==1&&d[0].gpu_id==0x700);
    uint64_t t=0,fr=0;reset();assert(b.memory(b.ctx,0x700,&t,&fr)==0&&t==8000000ull<<10&&fr==5000000ull<<10);
    reset();assert(b.memory(b.ctx,0x999,&t,&fr)==NVG_NVML_ERROR_GPU_IS_LOST);
    return 0;}
