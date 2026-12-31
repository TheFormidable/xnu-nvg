// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_idle_wanted (metal/reuse-own/nvmtl_idle_wait.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_idle_wait.h"

int main(void){ int a,b; nvmtl_idle_waitq q=NVMTL_IDLE_WAITQ_INIT;
 assert(!nvmtl_idle_wanted(&q,&a));
 for(int i=0;i<NVMTL_IDLE_WATCH;i++){ q.watch[i]=&a; assert(nvmtl_idle_wanted(&q,&a)==1); assert(!nvmtl_idle_wanted(&q,&b)); q.watch[i]=0; }
 q.unlisted=1; assert(nvmtl_idle_wanted(&q,&b)==1); q.unlisted=-1; assert(!nvmtl_idle_wanted(&q,&b)); return 0; }
