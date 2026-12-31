// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_fsguard_register (native/fs_guard.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/fs_guard.c"

int main(void){ assert(nvg_fsguard_register(0,1)==EINVAL); assert(nvg_fsguard_register(1,0)==EINVAL); assert(nvg_fsguard_register(UINTPTR_MAX-3,10)==EINVAL);
 assert(nrange==0&&!installed&&canary==0);
 assert(nvg_fsguard_register(0x1000,16)==0); assert(nrange==1&&range[0].lo==0x1000&&range[0].hi==0x1010&&installed); uint64_t c=canary; assert(c&&!(c&0xff));
 struct sigaction sa; sigaction(SIGSEGV,0,&sa); assert(sa.sa_sigaction==on_fault&&(sa.sa_flags&SA_SIGINFO)&&(sa.sa_flags&SA_NODEFER));
 assert(nvg_fsguard_register(0x1000,16)==0&&nrange==1); assert(nvg_fsguard_register(0x1000,32)==0&&nrange==2); assert(nvg_fsguard_register(0x2000,16)==0&&nrange==3&&canary==c);
 for(int i=3;i<MAXRANGE;i++) assert(!nvg_fsguard_register(0x10000+i*64,8)); assert(nrange==MAXRANGE);
 assert(nvg_fsguard_register(0x90000,8)==ENOSPC&&nrange==MAXRANGE); assert(nvg_fsguard_register(0x2000,16)==0);
 assert(!pthread_mutex_trylock(&lock)); return 0; }
