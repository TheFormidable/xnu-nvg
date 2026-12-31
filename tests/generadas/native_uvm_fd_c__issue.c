// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de issue (native/uvm_fd.c), escrita por Claude */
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
    assert(issue(3,2)==1);assert(tokens[3].id==1&&tokens[3].connection==2&&connections[2].tokens==1);
    assert(issue(4,2)==2&&connections[2].tokens==2&&next_id==3);
    next_id=0xFFFFFFFFu;assert(issue(5,1)==0xFFFFFFFFu);assert(next_id==1);
    assert(issue(6,1)==1&&next_id==2&&connections[1].tokens==2);
    return 0;}
