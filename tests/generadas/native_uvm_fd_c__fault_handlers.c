// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de fault_handlers (native/uvm_fd.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/uvm_fd.c"

#include <signal.h>
#include <mach/mach.h>
static void h1(int s){(void)s;}
static void poke(int i,int v){
    uintptr_t pg=(uintptr_t)&fault_signal[i]&~4095ull;
    assert(vm_protect(mach_task_self(),pg,4096,0,VM_PROT_ALL|VM_PROT_COPY)==KERN_SUCCESS);
    *(volatile int*)&fault_signal[i]=v;
}
static void(*cur(int s))(int){struct sigaction a;assert(!sigaction(s,NULL,&a));return a.sa_handler;}
int main(void){
    signal(SIGSEGV,h1);signal(SIGBUS,SIG_IGN);struct sigaction s,b;
    poke(1,SIGKILL);assert(fault_handlers()==12&&!fault_installed);assert(cur(SIGSEGV)==h1&&cur(SIGBUS)==SIG_IGN);
    poke(1,SIGBUS);poke(0,SIGKILL);assert(fault_handlers()==12&&!fault_installed);assert(cur(SIGBUS)==SIG_IGN);
    poke(0,SIGSEGV);
    assert(fault_handlers()==0&&fault_installed==1);
    assert(!sigaction(SIGSEGV,NULL,&s)&&!sigaction(SIGBUS,NULL,&b));
    assert(s.sa_sigaction==fault_signal_handler&&b.sa_sigaction==fault_signal_handler);
    assert((s.sa_flags&SA_SIGINFO)&&(s.sa_flags&SA_NODEFER)&&(b.sa_flags&SA_SIGINFO)&&(b.sa_flags&SA_NODEFER));
    assert(fault_old[0].sa_handler==h1&&fault_old[1].sa_handler==SIG_IGN);
    assert(fault_handlers()==0&&fault_old[0].sa_handler==h1);
    return 0;
}
