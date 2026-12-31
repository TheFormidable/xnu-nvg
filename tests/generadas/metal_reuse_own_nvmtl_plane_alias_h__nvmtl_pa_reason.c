// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_pa_reason (metal/reuse-own/nvmtl_plane_alias.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_plane_alias.h"

#include <assert.h>
#include <string.h>
int main(void){
 const char *t[]={"eligible","not exactly two planes","a plane index above 1","a plane without width, height, row or element size","a plane whose elements cover more than one pixel","a plane row shorter than its width","a plane row that is not a multiple of 32 bytes","a plane offset or length of 4 GB or more","a plane that ends past the allocation","planes that share bytes","the texture's pixel size is not the plane's","the texture is not the plane's size"};
 for(int i=0;i<12;i++) assert(!strcmp(nvmtl_pa_reason(i),t[i]));
 assert(NVMTL_PA_N==12);
 assert(!strcmp(nvmtl_pa_reason(12),"an unknown reason")); assert(!strcmp(nvmtl_pa_reason(-1),"an unknown reason"));
 return 0;}
