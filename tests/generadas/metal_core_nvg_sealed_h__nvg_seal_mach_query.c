// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_seal_mach_query (metal/core/nvg_sealed.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_sealed.h"

#include <assert.h>
#include <sys/mman.h>
#include <unistd.h>
#include <string.h>
int main(void){
 size_t pg=(size_t)getpagesize(), n=4*pg;
 char *m=mmap(0,n,PROT_READ|PROT_WRITE,MAP_ANON|MAP_PRIVATE,-1,0); assert(m!=MAP_FAILED);
 assert(!mprotect(m+pg,2*pg,PROT_READ));
 m[0]=1;
 struct nvg_seal_region r; memset(&r,0x7f,sizeof r);
 assert(nvg_seal_mach_query(0,(uint64_t)(uintptr_t)(m+pg+5),&r)==0);
 assert(r.start==(uint64_t)(uintptr_t)(m+pg)); assert(r.size==2*pg);
 assert(r.protection==VM_PROT_READ); assert(r.external_pager==0);
 assert(r.share_mode>=1 && r.share_mode<=7);
 assert(nvg_seal_mach_query(0,(uint64_t)(uintptr_t)m,&r)==0);
 assert(r.start<=(uint64_t)(uintptr_t)m && r.protection==3);
 assert(nvg_seal_mach_query(0,UINT64_MAX-0x10000,&r)==1);
 return 0;}
