// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_supports_bc (metal/core/nvg_rules.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_rules.c"

#include <sys/mman.h>
#include <unistd.h>
int main(void){
 assert(nvg_supports_bc()==1);
 long pg=sysconf(_SC_PAGESIZE); uintptr_t a=(uintptr_t)nvg_format_rows&~(uintptr_t)(pg-1), e=(uintptr_t)nvg_format_rows+sizeof nvg_format_rows;
 assert(!mprotect((void*)a,e-a,PROT_READ|PROT_WRITE));
 struct nvg_format*r=(struct nvg_format*)(uintptr_t)nvg_format_rows; size_t first=0,n=nvg_format_count(); while(r[first].cls!=NVG_FMT_BC)first++;
 struct nvg_format s=r[first];
 uint32_t bits[4]={NVG_VK_SAMPLED,NVG_VK_FILTER_LINEAR,NVG_VK_TRANSFER_SRC,NVG_VK_TRANSFER_DST};
 for(int i=0;i<4;i++){r[first].vk_features=s.vk_features&~bits[i];assert(nvg_supports_bc()==0);}
 r[first]=s; r[first].vk=0; assert(nvg_supports_bc()==0); r[first]=s;
 r[first].vk_features=NVG_VK_SAMPLED|NVG_VK_FILTER_LINEAR|NVG_VK_TRANSFER_SRC|NVG_VK_TRANSFER_DST; assert(nvg_supports_bc()==1);
 for(size_t i=0;i<n;i++)if(r[i].cls==NVG_FMT_BC)r[i].cls=NVG_FMT_PLAIN; assert(nvg_supports_bc()==0);
 return 0;}
