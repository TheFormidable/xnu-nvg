// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de on_fault (native/fs_guard.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/fs_guard.c"

#include <assert.h>
#include <string.h>
#include <errno.h>
static int ni,nh,gs;static siginfo_t *gi;static void *gu;
static void act(int s,siginfo_t*i,void*u){ni++;gs=s;gi=i;gu=u;errno=99;}
static void han(int s){nh++;gs=s;}
int main(void){siginfo_t info;memset(&info,0,sizeof info);info.si_addr=(void*)0x1000;int u;
 old_action.sa_flags=SA_SIGINFO;old_action.sa_sigaction=act;
 errno=5;on_fault(SIGSEGV,&info,&u);assert(ni==1&&nh==0&&gs==SIGSEGV&&gi==&info&&gu==&u);
 on_fault(SIGBUS,NULL,&u);assert(ni==2&&gs==SIGBUS);
 old_action.sa_flags=0;old_action.sa_handler=han;on_fault(SIGBUS,&info,&u);assert(nh==1&&ni==2&&gs==SIGBUS);
 struct sigaction cur,mine;memset(&mine,0,sizeof mine);mine.sa_handler=han;sigemptyset(&mine.sa_mask);
 assert(!sigaction(SIGUSR1,&mine,NULL));
 old_action.sa_handler=SIG_IGN;errno=7;on_fault(SIGUSR1,&info,&u);assert(errno==7&&nh==1);
 sigaction(SIGUSR1,NULL,&cur);assert(cur.sa_handler==han);
 old_action.sa_flags=SA_SIGINFO;old_action.sa_sigaction=NULL;old_action.sa_handler=SIG_DFL;
 on_fault(SIGUSR1,&info,&u);sigaction(SIGUSR1,NULL,&cur);assert(cur.sa_handler==SIG_DFL&&nh==1);
 /* guard access handled: nothing else runs */
 static struct __darwin_mcontext64 m;ucontext_t uc;memset(&uc,0,sizeof uc);uc.uc_mcontext=(void*)&m;
 static uint8_t code[16]={0x64,0x48,0x8b,0x04,0x25,0x28,0,0,0,0};
 range[0].lo=(uintptr_t)code;range[0].hi=(uintptr_t)code+16;atomic_store(&nrange,1);m.__ss.__rip=(uintptr_t)code;canary=0x1234500;
 old_action.sa_flags=0;old_action.sa_handler=han;info.si_addr=(void*)0x28;errno=11;on_fault(SIGSEGV,&info,&uc);
 assert(errno==11&&nh==1&&m.__ss.__rax==0x1234500&&m.__ss.__rip==(uintptr_t)code+9);return 0;}
