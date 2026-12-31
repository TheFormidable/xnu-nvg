// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de uvm_mmap_kind (native/uvm_fd.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/uvm_fd.c"

static int n_open,n_bind,n_close,n_call,n_mmap,n_fault,rc_open,rc_bind,rc_call,rc_mmap,rc_fault,bfd,busy_seen;
static long r_call,r_mmap;static uintptr_t closed;static uint64_t g_arg,g_off;static uint32_t g_cmd,g_prot;
static int f_open(void*c,uintptr_t*k){assert(c==&n_open);if(rc_open)return rc_open;*k=100+n_open++;return 0;}
static int f_bind(void*c,uintptr_t k,int fd){(void)c;(void)k;n_bind++;bfd=fd;return rc_bind;}
static void f_close(void*c,uintptr_t k){assert(c==&n_open);n_close++;closed=k;}
static uint32_t cur;static int self_close;
static int f_call(void*c,uintptr_t k,uint32_t cmd,uint64_t a,long*r){(void)c;(void)k;n_call++;g_cmd=cmd;g_arg=a;
    if(self_close){assert(nvg_uvm_close(cur)==0);assert(n_close==0);}*r=r_call;return rc_call;}
static int f_mmap(void*c,uintptr_t k,uint64_t a,uint64_t l,uint32_t p,uint64_t o,long*r){(void)c;(void)k;(void)a;(void)l;n_mmap++;g_prot=p;g_off=o;
    if(self_close){assert(nvg_uvm_close(cur)==0);assert(n_close==0);}*r=r_mmap;return rc_mmap;}
static int f_fault(void*c,uintptr_t k,uint64_t a,int w,long*r){(void)c;(void)k;(void)a;(void)w;n_fault++;*r=0;return rc_fault;}
static struct nvg_uvm_ops O={f_open,f_bind,f_call,f_close,f_mmap,NULL,f_fault};
static void setup(void){assert(nvg_uvm_set_ops(&O,&n_open)==0);}
int main(void){
    setup();uint32_t a;
    assert(uvm_mmap_kind(1,0x10000,4096,3,0,0)==9);
    assert(nvg_uvm_open(2,&a)==0);
    assert(uvm_mmap_kind(a,0x10000,0,3,0,0)==22);assert(uvm_mmap_kind(a,0x10001,4096,3,0,0)==22);
    assert(uvm_mmap_kind(a,0x10000,4097,3,0,0)==22);assert(uvm_mmap_kind(a,~0ull-4095,8192,3,0,0)==22);
    assert(n_mmap==0);
    O.mmap=NULL;assert(uvm_mmap_kind(a,0x10000,4096,3,0,0)==19);O.mmap=f_mmap;
    O.fault=NULL;assert(uvm_mmap_kind(a,0x10000,4096,3,0,1)==19);assert(uvm_mmap_kind(a,0x80000,4096,3,0,0)==0);O.fault=f_fault;
    assert(uvm_mmap_kind(a,0x10000,8192,3,0x10000,0)==0&&g_prot==3&&g_off==0x10000&&mappings[1].live==1&&!atomic_load(&fault_end[1]));
    assert(uvm_mmap_kind(a,0x11000,4096,3,0,0)==16);assert(uvm_mmap_kind(a,0xf000,8192,3,0,0)==16);
    assert(uvm_mmap_kind(a,0xf000,4096,3,0,0)==0);assert(uvm_mmap_kind(a,0x12000,4096,3,0,1)==0);
    assert(mappings[3].faulting&&atomic_load(&fault_base[3])==0x12000&&atomic_load(&fault_end[3])==0x13000);
    r_mmap=-12;assert(uvm_mmap_kind(a,0x20000,4096,3,0,0)==12);assert(!mappings[4].live&&!mappings[4].length);
    r_mmap=1;assert(uvm_mmap_kind(a,0x20000,4096,3,0,0)==5);
    rc_mmap=13;r_mmap=-12;assert(uvm_mmap_kind(a,0x20000,4096,3,0,0)==13);rc_mmap=0;r_mmap=0;
    assert(connections[0].busy==0);
    for(int i=4;i<64;i++)assert(uvm_mmap_kind(a,0x100000+i*4096ull,4096,3,0,0)==0);
    assert(uvm_mmap_kind(a,0x900000,4096,3,0,0)==12);
    memset(mappings,0,sizeof mappings);
    cur=a;self_close=1;assert(uvm_mmap_kind(a,0x20000,4096,3,0,0)==0);assert(n_close==1&&!mappings[0].live);
    return 0;
}
