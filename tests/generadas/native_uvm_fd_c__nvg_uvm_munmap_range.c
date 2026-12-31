// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_uvm_munmap_range (native/uvm_fd.c), escrita por Claude */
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
int main(void){
    uint32_t t;uint64_t rb[8],rl[8];int r=5;nvg_uvm_set_ops(&mo,0);assert(nvg_uvm_open(2,&t)==0);
    assert(nvg_uvm_munmap_range(0x1000,0,rb,rl,&r)==-1&&r==0);
    assert(nvg_uvm_munmap_range(~0ull-10,100,rb,rl,&r)==-1);
    assert(nvg_uvm_munmap_range(0x1000,0x1000,rb,rl,&r)==-1);
    assert(!nvg_uvm_mmap(t,0x30000,0x2000,3,0));assert(!nvg_uvm_mmap(t,0x20000,0x1000,3,0));
    assert(nvg_uvm_munmap_range(0x31000,0x1000,rb,rl,&r)==22&&r==0);
    assert(nvg_uvm_munmap_range(0x30000,0x1000,rb,rl,&r)==22);
    assert(nvg_uvm_munmap_range(0x32000,0x1000,rb,rl,&r)==-1);
    assert(nvg_uvm_munmap_range(0x1f000,0x1000,rb,rl,&r)==-1);
    assert(n_un==0);
    assert(nvg_uvm_munmap_range(0x10000,0x30000,rb,rl,&r)==0);
    assert(r==3&&rb[0]==0x10000&&rl[0]==0x10000&&rb[1]==0x21000&&rl[1]==0xf000&&rb[2]==0x32000&&rl[2]==0xe000);
    assert(n_un==2&&ua[0]==0x20000&&ul[0]==0x1000&&ua[1]==0x30000&&ul[1]==0x2000&&ck==100);
    assert(!mappings[0].live&&!mappings[1].live);
    assert(!nvg_uvm_mmap(t,0x20000,0x1000,3,0));assert(nvg_uvm_munmap_range(0x20000,0x1000,rb,rl,&r)==0&&r==0);
    assert(!nvg_uvm_mmap(t,0x20000,0x1000,3,0));tr_ret=-12;assert(nvg_uvm_munmap_range(0x20000,0x1000,rb,rl,&r)==12&&!mappings[0].live);
    tr_ret=0;assert(!nvg_uvm_mmap(t,0x20000,0x1000,3,0));tr_rc=5;assert(nvg_uvm_munmap_range(0x20000,0x1000,rb,rl,&r)==5);tr_rc=0;
    for(int i=0;i<9;i++)assert(!nvg_uvm_mmap(t,0x100000+i*0x2000ull,0x1000,3,0));
    assert(nvg_uvm_munmap_range(0x100000,0x12000,rb,rl,&r)==22&&r==8&&rb[7]==0x10f000);
    assert(!mappings[8].live);
    assert(!nvg_uvm_mmap(t,0x20000,0x1000,3,0));ops=&bare;assert(nvg_uvm_munmap_range(0x20000,0x1000,rb,rl,&r)==19);
    assert(pthread_mutex_trylock(&lock)==0);
    return 0;}
