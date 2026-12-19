/* Host test of kernel/k1/k1rm.h (audit PC7) against a fake RMT adapter: handles, RM status, transport. */
#include <stdint.h>
#include <stdio.h>
#include <assert.h>
#include "nvtypes.h"
#include "nvos.h"
#include "nv-ioctl.h"
#include "nv_escape.h"
#include "rmt_abi.h"
#define K1RM_HANDLE_BASE 0xcaf90001u
#include "k1rm.h"
static uint32_t last_e; static NvU32 next_status;
static int fake_rm(void *f, uintptr_t c, uint32_t e, void *arg, size_t size){(void)f;(void)c;(void)size;last_e=e;
 if(e==NV_ESC_RM_ALLOC){NVOS64_PARAMETERS*p=arg;p->status=next_status;if(!p->hObjectNew)p->hObjectNew=0xc1d00001;}
 if(e==NV_ESC_RM_CONTROL){NVOS54_PARAMETERS*p=arg;p->status=next_status;}
 if(e==NV_ESC_RM_FREE){NVOS00_PARAMETERS*p=arg;p->status=next_status;}
 return e==0xff?5:0;}
int main(void){static struct rmt_adapter ad; ad.rm=fake_rm; A=&ad;
 NvHandle cl=0; assert(rm_alloc(0,0,0,&cl,NV01_ROOT_CLIENT_CLASS,0,0)==0 && cl==0xc1d00001);
 NvHandle o=0; assert(rm_alloc(0,cl,cl,&o,0x80,0,0)==0 && o==0xcaf90001u);
 next_status=0x1f; NvHandle o2=0; assert(rm_alloc(0,cl,cl,&o2,0x80,0,0)==-0x1f && o2==0);
 NvU32 st=9; assert(rm_ctrl_status(0,cl,o,1,0,0,&st)==0 && st==0x1f && last_e==NV_ESC_RM_CONTROL);
 assert(rm_free(0,cl,cl,o)==-0x1f); next_status=0; assert(rm_free(0,cl,cl,o)==0);
 puts("K1RM PASS checks=6"); return 0;}
