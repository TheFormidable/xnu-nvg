// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de read_card (native/nvml/nvml_rm_backend.c), escrita por Claude */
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
static struct nvg_nvml_device_facts f;
static int go(struct memory_now*m){struct nvg_rm_card c={0};c.gpu_id=0x700;c.minor_number=7;c.pci.vendor_id=0x10de;c.pci.device_id=0x2d05;c.pci.domain=1;c.pci.bus=2;c.pci.slot=3;c.pci.function=4;return read_card(&H,&c,&f,m);}
static void clean(int nf){assert(nfree==nf);assert(closes==opens-(failopen>=0));}
int main(void){
    int U=NVG_NVML_ERROR_UNKNOWN;
    reset();assert(go(0)==0);
    assert(f.size==sizeof f&&f.gpu_id==0x700&&f.pci_vendor==0x10de&&f.pci_device==0x2d05&&f.pci_domain==1&&f.pci_bus==2&&f.pci_slot==3&&f.pci_function==4);
    assert(!f.name_status&&!strcmp(f.name,"RTX T")&&!f.pci_status&&f.pci_device_id==0x2d0510de&&f.pci_subsystem_id==0x12345678);
    assert(!f.compute_status&&f.compute_mode==3&&!f.driver_status&&!strcmp(f.driver,"620.70")&&!f.arch_status&&f.rm_arch==0x1b0&&f.rm_impl==7&&f.rm_revision==0xa1&&!f.uuid_status&&!strcmp(f.uuid,"GPU-abc"));
    clean(3);assert(opens==2);
    assert(freed[0][0]==0xc1&&freed[0][1]==H_DEVICE&&freed[0][2]==H_SUBDEVICE&&freed[1][1]==0xc1&&freed[1][2]==H_DEVICE&&freed[2][1]==0xc1&&freed[2][2]==0xc1);
    reset();listpos=5;assert(go(0)==0);
    reset();listpos=NVG_GPU_IDS_MAX-1;assert(go(0)==0);
    reset();listed=0;assert(go(0)==U);clean(1);
    reset();listed=2;assert(go(0)==U);clean(1);
    reset();failopen=0;assert(go(0)==NVG_NVML_ERROR_DRIVER_NOT_LOADED&&!nio&&!closes);
    reset();failopen=1;assert(go(0)==U);clean(1);
    /* cada paso obligatorio que falla (rc o status) */
    int nf[]={0,0,1,1,1,1,1,2};
    for(int mode=0;mode<2;mode++)for(int k=0;k<8;k++){
        if(mode==1&&(k==0||k==4))continue;
        reset();failat=k;failmode=mode;assert(go(0)==U);clean(nf[k]);}
    /* datos opcionales que fallan: la tarjeta sigue */
    for(int mode=0;mode<2;mode++)for(int k=8;k<14;k++){
        reset();failat=k;failmode=mode;assert(go(0)==0);clean(3);
        int s[]={f.name_status,f.pci_status,f.compute_status,f.driver_status,f.arch_status,f.uuid_status};
        for(int j=0;j<6;j++)assert(s[j]==(j==k-8?U:0));}
    reset();badname=1;assert(!go(0)&&f.name_status==U&&!f.name[0]);
    reset();rules=4;assert(!go(0)&&f.compute_status==U&&f.compute_mode==0);
    reset();rules=0;assert(!go(0)&&f.compute_status==0&&f.compute_mode==0);
    reset();emptydrv=1;assert(!go(0)&&f.driver_status==U);
    reset();emptydrv=2;assert(!go(0)&&f.driver_status==U&&!f.driver[0]);
    for(int g=1;g<3;g++){reset();gidkind=g;assert(!go(0)&&f.uuid_status==U&&!f.uuid[0]);}
    reset();gidkind=NVG_NVML_UUID_BYTES-1;assert(!go(0)&&!f.uuid_status&&strlen(f.uuid)==NVG_NVML_UUID_BYTES-1);
    reset();gidkind=NVG_NVML_UUID_BYTES;assert(!go(0)&&f.uuid_status==U);
    struct memory_now m={0,0,U};reset();assert(!go(&m));clean(3);assert(m.status==0&&m.total==8000000ull<<10&&m.free_bytes==5000000ull<<10&&nio==12);
    m.status=U;m.total=1;reset();failat=8;assert(!go(&m));clean(3);assert(m.status==U&&m.total==1);
    return 0;}
