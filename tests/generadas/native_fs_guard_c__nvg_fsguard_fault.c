// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_fsguard_fault (native/fs_guard.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/fs_guard.c"

static uint8_t code[64]={0x64,0x48,0x8b,0x04,0x25,0x28,0,0,0};
static struct __darwin_mcontext64 m; static ucontext_t u;
static void ini(const uint8_t *ip){ memset(&m,0,sizeof m); uint64_t *r=(uint64_t*)&m.__ss; for(int i=0;i<21;i++) r[i]=0x100+i; m.__ss.__rip=(uintptr_t)ip; u.uc_mcontext=&m; }
int main(void){ uintptr_t c=(uintptr_t)code; ini(code); assert(nvg_fsguard_fault(0x28,&u)==-1);
 assert(!nvg_fsguard_register(c,10)); uint64_t k=nvg_fsguard_canary();
 struct __darwin_mcontext64 before=m;
 assert(nvg_fsguard_fault(0x27,&u)==-1&&!memcmp(&m,&before,sizeof m)); assert(nvg_fsguard_fault(0x28,0)==-1);
 assert(nvg_fsguard_fault(0x28,&u)==0); assert(m.__ss.__rax==k&&m.__ss.__rip==c+9); before.__ss.__rax=k; before.__ss.__rip=c+9; assert(!memcmp(&m.__ss,&before.__ss,sizeof m.__ss)); assert(nvg_fsguard_served()==1);
 ini(code+1); assert(nvg_fsguard_fault(0x28,&u)==-1); ini(code-1); assert(nvg_fsguard_fault(0x28,&u)==-1); ini(code+10); assert(nvg_fsguard_fault(0x28,&u)==-1);
 memcpy(code+32,code,10); ini(code+32); assert(nvg_fsguard_fault(0x28,&u)==-1); assert(!nvg_fsguard_register(c+32,9)); assert(nvg_fsguard_fault(0x28,&u)==-1);
 assert(!nvg_fsguard_register(c+32,20)); assert(nvg_fsguard_fault(0x28,&u)==0&&m.__ss.__rip==c+41);
 code[2]=0x89; ini(code); assert(nvg_fsguard_fault(0x28,&u)==-1&&m.__ss.__rip==c); assert(nvg_fsguard_served()==2); return 0; }
