// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de kept_drop (metal/core/nvg_exec.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_exec.c"

static uint64_t H; static uint32_t T; static int C; static void rel(void*c,uint32_t t,uint64_t h){ assert(c==&C); H=h;T=t;C++; }
int main(void){ struct nvg_allocator a; memset(&a,0,sizeof a); a.release=rel; a.ctx=&C;
 for(int i=0;i<4;i++){a.kept[i].handle=10+i;a.kept[i].size=100+i;a.kept[i].type=i;} a.nkept=4; a.kept_bytes=406;
 kept_drop(&a,1); assert(C==1&&H==11&&T==1&&a.nkept==3&&a.kept_bytes==305&&a.kept[0].handle==10&&a.kept[1].handle==12&&a.kept[2].handle==13&&a.kept[2].size==103);
 kept_drop(&a,2); assert(H==13&&a.nkept==2&&a.kept_bytes==202&&a.kept[1].handle==12);
 kept_drop(&a,0); assert(H==10&&a.nkept==1&&a.kept[0].handle==12&&a.kept_bytes==102); }
