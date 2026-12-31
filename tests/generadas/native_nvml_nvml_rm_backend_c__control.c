// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de control (native/nvml/nvml_rm_backend.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/nvml/nvml_rm_backend.c"

#include <stdarg.h>
static int ge=5,opens,closes,frees,failop=-1,failkind,nopen,openfail=-1,allocs;static int ncards=1;static uint32_t cardvalid[32];
static uint32_t cardgpu=0x100,probedgpu=0x100;static struct nvg_rm_control lastq;static int lastfd;static unsigned long lastreq;
static int qrc,qst,failcmd,failcls;
static int *eloc(void){return &ge;}
static int fopen_(const char *p,int f,unsigned m){(void)f;(void)m;(void)p;int n=nopen++;if(n==openfail)return -1;opens++;return 10+n;}
static int fclose_(int fd){(void)fd;closes++;return 0;}
static int fioctl(int fd,unsigned long req,...){
    va_list ap;va_start(ap,req);void *p=va_arg(ap,void*);va_end(ap);lastfd=fd;lastreq=req;
    if(req==(unsigned long)NVG_CARD_REQUEST(32)){
        struct nvg_rm_card *c=p;if(failkind==1)return -1;
        for(int i=0;i<ncards;i++){c[i].valid=cardvalid[i]?cardvalid[i]:1;c[i].gpu_id=cardgpu+i;c[i].minor_number=i;}
        return 0;
    }
    if(req==(unsigned long)NVG_IOCTL_RM_ALLOC64){
        struct nvg_rm_alloc64 *a=p;allocs++;if((int)a->cls==failcls)return -1;
        if(a->cls==NVG_ROOT_CLIENT)a->object=0xc1d;return 0;
    }
    if(req==(unsigned long)NVG_IOCTL_RM_CONTROL){
        struct nvg_rm_control *q=p;lastq=*q;void *d=(void*)(uintptr_t)q->params;
        if((int)q->cmd==failcmd){q->status=0x57;return 0;}
        if(q->cmd==NVG_GPU_PROBED_IDS){struct nvg_gpu_probed_ids *i=d;for(int k=0;k<32;k++)i->ids[k]=NVG_GPU_INVALID_ID;for(int k=0;k<ncards;k++)i->ids[k]=probedgpu+k;}
        if(q->cmd==NVG_FB_INFO_V2){struct nvg_fb_info *f=d;f->entries[0].data=8192;f->entries[1].data=1000;}
        q->status=qst;return qrc;
    }
    if(req==(unsigned long)NVG_IOCTL_RM_FREE)frees++;
    return 0;
}
static const struct nvg_nvml_host H={NVG_NVML_HOST_ABI,fopen_,fioctl,fclose_,eloc};
static void rst(void){ge=5;opens=closes=frees=failop=failkind=nopen=allocs=0;openfail=-1;ncards=1;memset(cardvalid,0,sizeof cardvalid);cardgpu=probedgpu=0x100;qrc=qst=failcmd=failcls=0;}
int main(void){
    uint32_t x=0;unsigned st=99;
    assert(control(&H,7,1,2,3,&x,4,&st)==0&&st==0);
    assert(lastfd==7&&lastreq==(unsigned long)NVG_IOCTL_RM_CONTROL);
    assert(lastq.client==1&&lastq.object==2&&lastq.cmd==3&&lastq.size==4&&lastq.params==(uintptr_t)&x);
    qst=0x22;assert(control(&H,7,1,2,3,&x,4,&st)==1&&st==0x22);
    qrc=-1;assert(control(&H,7,1,2,3,&x,4,&st)==-1&&st==0x22);
    qst=0;assert(control(&H,7,1,2,3,&x,4,&st)==-1&&st==0);
    return 0;
}
