// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_uvm_open (native/uvm_fd.c), escrita por Claude */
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
    uint32_t t=0,u=0;
    assert(nvg_uvm_open(2,&t)==19);
    used=0;setup();
    assert(nvg_uvm_open(2,NULL)==22);assert(nvg_uvm_open(0,&t)==22);assert(nvg_uvm_open(1,&t)==22);assert(nvg_uvm_open(3,&t)==22);
    assert(nvg_uvm_open(2|0x400,&t)==22);assert(n_open==0&&!used);
    rc_open=13;assert(nvg_uvm_open(2,&t)==13&&n_bind==0&&n_close==0&&!connections[0].live&&t==0);rc_open=0;
    rc_bind=5;assert(nvg_uvm_open(2,&t)==5&&n_close==1&&!connections[0].live&&t==0);rc_bind=0;
    assert(nvg_uvm_open(2|0x80000|0x8000,&t)==0&&t&&bfd==0x10000&&connections[0].live&&connections[0].tokens==1);
    assert(used&&nvg_uvm_set_ops(&O,0)==16);
    assert(nvg_uvm_open(2,&u)==0&&u!=t&&bfd==0x10001);
    uint64_t a,b;assert(!nvg_uvm_serial(t,&a)&&!nvg_uvm_serial(u,&b));assert(a&&b&&a!=b&&nvg_uvm_serial_live(a)&&nvg_uvm_serial_live(b));
    for(int i=2;i<16;i++)assert(nvg_uvm_open(2,&u)==0);
    int n=n_open;assert(nvg_uvm_open(2,&u)==24&&n_open==n);
    assert(nvg_uvm_close(t)==0);assert(nvg_uvm_open(2,&u)==0&&bfd==0x10000);
    for(int i=16;i<64;i++)assert(nvg_uvm_dup(u,&t)==0);
    assert(nvg_uvm_close(u)==0);connections[0].live=0;
    assert(nvg_uvm_dup(t,&u)==0);assert(nvg_uvm_open(2,&u)==24);
    return 0;
}
