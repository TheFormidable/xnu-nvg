// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ro_memo_add (kernel/accel/kext/nvga_ro_memo.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_ro_memo.h"

int main(void){ struct { struct nvga_ro_memo m; uint64_t g[4]; } w={0}; struct nvga_ro_memo *m=&w.m;
 assert(nvga_ro_memo_add(m,100,10)==1 && m->e[0].cookie==100 && m->e[0].at==10);
 assert(nvga_ro_memo_add(m,100,20)==0 && m->e[0].at==20 && !m->e[1].cookie);
 assert(nvga_ro_memo_add(m,101,5)==1 && m->e[1].cookie==101 && m->e[1].at==5);
 for(unsigned i=2;i<NVGA_RO_MEMO_SLOTS;i++) assert(nvga_ro_memo_add(m,100+i,1000+i)==1 && m->e[i].cookie==100+i);
 /* full: the oldest goes */
 assert(nvga_ro_memo_add(m,500,2000)==1 && m->e[1].cookie==500 && m->e[1].at==2000);
 assert(nvga_ro_memo_add(m,501,2001)==1 && m->e[0].cookie==501);
 assert(!w.g[0] && !w.g[1]);
 /* a free slot wins over an older used one */
 m->e[40].cookie=0; m->e[50].at=0; assert(nvga_ro_memo_add(m,600,3000)==1 && m->e[40].cookie==600 && m->e[50].cookie==150);
 assert(nvga_ro_memo_add(m,163,9)==0);
 return 0;}
