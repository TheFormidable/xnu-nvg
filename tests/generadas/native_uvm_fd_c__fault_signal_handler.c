// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de fault_signal_handler (native/uvm_fd.c), escrita por Claude */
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
#include <signal.h>
#include <errno.h>
static int n1,n3,lastw;static void h1(int s){assert(s==SIGSEGV||s==SIGBUS);n1++;errno=1;}
static void h3(int s,siginfo_t*i,void*u){(void)s;(void)u;assert(i||1);n3++;}
static int f_w(void*c,uintptr_t k,uint64_t a,int w,long*r){(void)c;(void)k;assert(a==0x10010);lastw=w;n_fault++;errno=99;*r=0;return rc_fault;}
int main(void){
    O.fault=f_w;setup();uint32_t a;assert(nvg_uvm_open(2,&a)==0&&uvm_mmap_kind(a,0x10000,4096,3,0,1)==0);
    memset(fault_old,0,sizeof fault_old);fault_old[0].sa_handler=h1;fault_old[1].sa_flags=SA_SIGINFO;fault_old[1].sa_sigaction=h3;
    siginfo_t si;memset(&si,0,sizeof si);si.si_addr=(void*)0x10010;
    errno=42;fault_signal_handler(SIGSEGV,&si,NULL);assert(n_fault==1&&lastw==1&&n1==0&&n3==0&&errno==42);
    rc_fault=5;fault_signal_handler(SIGSEGV,&si,NULL);assert(n_fault==2&&n1==1&&n3==0);
    fault_signal_handler(SIGBUS,&si,NULL);assert(n3==1&&n1==1);
    si.si_addr=(void*)0x999000;errno=42;fault_signal_handler(SIGSEGV,&si,NULL);assert(n1==2&&n_fault==3);
    fault_signal_handler(SIGSEGV,NULL,NULL);assert(n1==3&&n_fault==3);
    fault_old[1].sa_sigaction=NULL;fault_old[1].sa_flags=0;fault_old[1].sa_handler=h1;fault_signal_handler(SIGBUS,&si,NULL);assert(n1==4);
    signal(SIGSEGV,h1);struct sigaction now;
    fault_old[0].sa_handler=SIG_IGN;fault_signal_handler(SIGSEGV,&si,NULL);assert(!sigaction(SIGSEGV,NULL,&now)&&now.sa_handler==h1&&n1==4);
    fault_old[0].sa_handler=SIG_DFL;fault_signal_handler(SIGSEGV,&si,NULL);assert(!sigaction(SIGSEGV,NULL,&now)&&now.sa_handler==SIG_DFL);
    return 0;
}
