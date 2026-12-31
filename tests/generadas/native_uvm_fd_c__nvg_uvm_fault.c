// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_uvm_fault (native/uvm_fd.c), escrita por Claude */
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
    uint32_t t;nvg_uvm_set_ops(&mo,0);assert(nvg_uvm_open(2,&t)==0);
    assert(nvg_uvm_fault(0x10000,0)==-1);
    assert(!nvg_uvm_mmap(t,0x50000,0x1000,3,0));assert(nvg_uvm_fault(0x50000,0)==-1);
    assert(!nvg_uvm_mmap_faulting(t,0x10000,0x2000,3,0));
    assert(nvg_uvm_fault(0xffff,0)==-1);assert(nvg_uvm_fault(0x12000,0)==-1);assert(n_f==0);
    assert(nvg_uvm_fault(0x10000,1)==0&&n_f==1&&fa==0x10000&&fw==1&&ck==100);
    assert(nvg_uvm_fault(0x11fff,0)==0&&fw==0&&connections[0].busy==0);
    tr_ret=-14;assert(nvg_uvm_fault(0x10000,0)==14);
    tr_ret=3;assert(nvg_uvm_fault(0x10000,0)==5);
    tr_ret=-1;tr_rc=7;assert(nvg_uvm_fault(0x10000,0)==7);
    tr_ret=0;tr_rc=0;ops=&bare;assert(nvg_uvm_fault(0x10000,0)==-1);ops=&mo;
    mappings[1].live=2;assert(nvg_uvm_fault(0x10000,0)==-1);
    assert(pthread_mutex_trylock(&lock)==0);
    return 0;}
