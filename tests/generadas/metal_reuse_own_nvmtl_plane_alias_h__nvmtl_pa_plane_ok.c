// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_pa_plane_ok (metal/reuse-own/nvmtl_plane_alias.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_plane_alias.h"

#include <assert.h>
#define V(x,al,e) do{nvmtl_pa_plane p={64,128,32,10,4,1,1}; x; assert(nvmtl_pa_plane_ok(&p,al)==(e));}while(0)
int main(void){
 V((void)0,1344,NVMTL_PA_OK); V((void)0,1343,NVMTL_PA_OUTSIDE);
 V(p.w=0,9999,NVMTL_PA_EMPTY); V(p.h=0,9999,NVMTL_PA_EMPTY); V(p.row=0,9999,NVMTL_PA_EMPTY); V(p.bpe=0,9999,NVMTL_PA_EMPTY);
 V(p.ew=2,9999,NVMTL_PA_BLOCK); V(p.eh=2,9999,NVMTL_PA_BLOCK);
 V(p.w=33,9999,NVMTL_PA_ROW); V(p.w=0x40000001u,9999,NVMTL_PA_ROW); V(p.w=31,9999,0);
 V((p.row=144),9999,NVMTL_PA_PITCH);
 V(p.off=0x100000000ull,1ull<<40,NVMTL_PA_LARGE); V(p.off=0xffffffffull,1ull<<40,0);
 V((p.row=0x10000,p.h=0x10000),1ull<<40,NVMTL_PA_LARGE); V((p.row=0x10000,p.h=0xffff),1ull<<40,0);
 V(p.off=2000,1999,NVMTL_PA_OUTSIDE); V(p.off=UINT64_MAX,1999,NVMTL_PA_LARGE);
 V(p.off=0,1280,0);
 return 0;}
