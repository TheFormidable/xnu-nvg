// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_pat_decode (kernel/xnu/include/nvxnu_pat.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_pat.h"



static struct nvxnu_pat_verdict v;
static void D(uint64_t p,int ok){memset(&v,0xaa,sizeof v);nvxnu_pat_decode(p,ok,&v);}
static uint64_t P(unsigned a6,unsigned a2){return ((uint64_t)a6<<48)|((uint64_t)a2<<16);}
int main(void){
 D(NVXNU_PAT_STOCK,0);assert(v.wc==-1&&v.pa6==0&&v.pa2==0&&!strcmp(v.table,"not read")&&strstr(v.words,"could not be read"));
 D(2,1);assert(v.wc==-1&&v.pa6==0&&v.pa2==0&&!strcmp(v.table,"unrecognised")&&strstr(v.words,"not decoded"));
 D(NVXNU_PAT_STOCK,1);assert(v.wc==1&&v.pa6==1&&v.pa2==7&&!strcmp(v.table,"macOS's own")&&!strcmp(v.words,"write-combined mappings are write-combined"));
 D(NVXNU_PAT_FIX_A,1);assert(v.wc==0&&v.pa6==7&&v.pa2==7&&!strcmp(v.table,"AMD fix-PAT (default)")&&strstr(v.words,"uncached-minus"));
 D(NVXNU_PAT_FIX_B,1);assert(v.wc==2&&v.pa6==6&&v.pa2==6&&!strcmp(v.table,"AMD fix-PAT (all write-back)")&&strstr(v.words,"MTRRs decide"));
 D(NVXNU_PAT_RESET,1);assert(v.wc==0&&v.pa6==7&&!strcmp(v.table,"the power-on table, entry 6 never set"));
 D(P(0,4),1);assert(v.wc==0&&v.pa6==0&&v.pa2==4&&!strcmp(v.table,"unrecognised")&&strstr(v.words,"are uncached:"));
 D(P(4,0),1);assert(v.wc==0&&v.pa6==4&&strstr(v.words,"write-through"));
 D(P(5,0),1);assert(v.wc==0&&v.pa6==5&&strstr(v.words,"write-through"));
 return 0;}
