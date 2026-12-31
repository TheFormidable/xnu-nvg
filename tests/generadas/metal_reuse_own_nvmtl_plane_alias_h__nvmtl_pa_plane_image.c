// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_pa_plane_image (metal/reuse-own/nvmtl_plane_alias.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_plane_alias.h"

#include <assert.h>
#include <string.h>
int main(void){
 uint8_t d[120]; memset(d,0x5a,sizeof d);
 nvmtl_pa_plane p={100,32,10,5,2,1,1};
 nvmtl_pa_plane_image(&p,9,d);
 for(int y=0;y<5;y++) for(int x=0;x<20;x++) assert(d[y*20+x]==nvmtl_pa_pat(9,100+y*32+x));
 for(int i=100;i<120;i++) assert(d[i]==0x5a);
 return 0;}
