// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de ctx_put (native/fs_guard.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/fs_guard.c"

#include <assert.h>
int main(void){
 ucontext_t u;static struct __darwin_mcontext64 m;memset(&u,0,sizeof u);u.uc_mcontext=(void*)&m;
 uint64_t *r[18]={&m.__ss.__rax,&m.__ss.__rcx,&m.__ss.__rdx,&m.__ss.__rbx,&m.__ss.__rsp,&m.__ss.__rbp,&m.__ss.__rsi,&m.__ss.__rdi,
  &m.__ss.__r8,&m.__ss.__r9,&m.__ss.__r10,&m.__ss.__r11,&m.__ss.__r12,&m.__ss.__r13,&m.__ss.__r14,&m.__ss.__r15,&m.__ss.__rip,&m.__ss.__rflags};
 for(int i=0;i<18;i++)*r[i]=1000+i;
 uint64_t g[16],ip=0,fl=0;ctx_get(&u,g,&ip,&fl);
 for(int i=0;i<16;i++)assert(g[i]==1000u+i);assert(ip==1016&&fl==1017);
 for(int i=0;i<16;i++)g[i]=2000+i;ctx_put(&u,g,3000,3001);
 for(int i=0;i<16;i++)assert(*r[i]==(i==4?1004u:2000u+i));assert(*r[16]==3000&&*r[17]==3001);return 0;}
