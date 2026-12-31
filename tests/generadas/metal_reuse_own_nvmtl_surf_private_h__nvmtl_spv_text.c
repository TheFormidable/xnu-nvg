// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_spv_text (metal/reuse-own/nvmtl_surf_private.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_surf_private.h"

#include <assert.h>
#include <string.h>
int main(void){
 const char *k[]={"surface sharing is off","larger than the surface","multiple of 32","no descriptor","import of the family VRAM failed","buffer over the imported","linear image over","no storage view","not a colour attachment","no tiled image","refused to mark it newest"};
 assert(NVMTL_SPV_COUNT==11);
 for(int i=0;i<11;i++) assert(strstr(nvmtl_spv_text(i),k[i]));
 assert(!strcmp(nvmtl_spv_text(11),"unknown")); assert(!strcmp(nvmtl_spv_text(-1),"unknown"));
 return 0;}
