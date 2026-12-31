// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de release_connection (native/uvm_fd.c), escrita por Claude */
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
    setup();uint32_t a,b;assert(nvg_uvm_open(2,&a)==0&&nvg_uvm_open(2,&b)==0);
    uint64_t sa;assert(nvg_uvm_serial(a,&sa)==0);
    nvg_uvm_note_initialized(a);nvg_uvm_note_initialized(b);
    assert(nvg_uvm_mmap(a,0x10000,4096,3,0x10000)==0);
    assert(nvg_uvm_mmap_faulting(b,0x20000,4096,3,0x20000)==0);
    assert(nvg_uvm_mmap_faulting(a,0x30000,4096,3,0x30000)==0);
    connections[0].busy=1;connections[0].tokens=0;release_connection(0);assert(n_close==0&&connections[0].live);
    connections[0].busy=0;connections[0].tokens=1;release_connection(0);assert(n_close==0&&connections[0].live);
    connections[0].tokens=0;release_connection(0);
    assert(n_close==1&&closed==100&&!connections[0].live&&!connections[0].serial);
    assert(!nvg_uvm_serial_live(sa));assert(atomic_load(&initialized_count)==1);
    assert(!mappings[0].live&&mappings[1].live==1&&!mappings[2].live);
    assert(!atomic_load(&fault_end[2])&&atomic_load(&fault_end[1])==0x21000);
    release_connection(0);assert(n_close==1&&atomic_load(&initialized_count)==1);
    connections[1].tokens=0;release_connection(1);assert(atomic_load(&initialized_count)==0&&n_close==2);
    connections[2].tokens=0;release_connection(2);assert(n_close==2&&atomic_load(&initialized_count)==0);
    return 0;
}
