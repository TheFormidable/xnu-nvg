// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_uvm_xlat (native/uvm_fd.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/uvm_fd.c"

static int n_open,n_bind,n_close,n_mm,n_un,n_f,open_rc,bind_rc,tr_rc,bound;static long tr_ret;
static uint64_t ua[16],ul[16],fa;static uintptr_t ck;static int fw;static uint32_t mprot;
static int m_open(void*c,uintptr_t*k){*k=100+n_open++;return open_rc;}
static int m_bind(void*c,uintptr_t k,int fd){n_bind++;bound=fd;return bind_rc;}
static int m_call(void*c,uintptr_t k,uint32_t cmd,uint64_t a,long*r){*r=tr_ret;return tr_rc;}
static void m_close(void*c,uintptr_t k){n_close++;}
static int m_mmap(void*c,uintptr_t k,uint64_t a,uint64_t l,uint32_t p,uint64_t o,long*r){n_mm++;mprot=p;*r=tr_ret;return tr_rc;}
static int m_un(void*c,uintptr_t k,uint64_t a,uint64_t l,long*r){ua[n_un]=a;ul[n_un]=l;n_un++;ck=k;*r=tr_ret;return tr_rc;}
static int m_fault(void*c,uintptr_t k,uint64_t a,int w,long*r){n_f++;fa=a;fw=w;ck=k;*r=tr_ret;return tr_rc;}
static const struct nvg_uvm_ops mo={m_open,m_bind,m_call,m_close,m_mmap,m_un,m_fault};
static const struct nvg_uvm_ops bare={m_open,m_bind,m_call,m_close,0,0,0};
static void t(uint32_t c,uint32_t sz,int fd,int cl,int ob,int z,int st,int k){struct nvg_uvm_xlat x;memset(&x,0x55,sizeof x);
 assert(nvg_uvm_xlat(c,&x)==0);assert(x.size==sz&&x.fd==fd&&x.client==cl&&x.object==ob&&x.zero==z&&x.status==st&&x.object_kind==k);}
int main(void){
    t(NVG_UVM_INITIALIZE,16,-1,-1,-1,-1,8,0);t(25,32,-1,20,24,-1,28,1);t(26,20,-1,-1,-1,-1,16,0);t(27,56,-1,20,24,-1,48,2);
    t(28,12,-1,0,4,-1,8,2);t(33,9264,-1,9252,9256,-1,9260,3);t(37,40,-1,28,-1,32,36,0);t(75,8,0,-1,-1,-1,4,0);
    t(56,56,44,-1,-1,-1,48,0);t(76,56,44,-1,-1,-1,48,0);t(78,56,-1,44,48,-1,52,3);
    struct nvg_uvm_xlat x;memset(&x,0x55,sizeof x);assert(nvg_uvm_xlat(12345,&x)==-1&&x.size==0&&x.status==-1&&x.fd==-1);
    return 0;}
