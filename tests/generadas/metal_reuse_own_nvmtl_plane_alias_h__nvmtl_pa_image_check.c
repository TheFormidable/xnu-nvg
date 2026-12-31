// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_pa_image_check (metal/reuse-own/nvmtl_plane_alias.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_plane_alias.h"

#include <assert.h>
int main(void){
 uint8_t d[100],g=1,w=2;
 nvmtl_pa_plane p={100,32,10,5,2,1,1};
 nvmtl_pa_plane_image(&p,9,d);
 assert(nvmtl_pa_image_check(d,&p,9,&g,&w)==-1); assert(g==1&&w==2);
 int pos[]={0,19,20,47,99};
 for(int k=0;k<5;k++){ int i=pos[k]; uint8_t e=d[i]; d[i]^=0xff;
  g=w=0; assert(nvmtl_pa_image_check(d,&p,9,&g,&w)==i); assert(g==d[i]&&w==e);
  assert(nvmtl_pa_image_check(d,&p,9,0,0)==i); d[i]=e; }
 d[5]^=1; d[50]^=1; assert(nvmtl_pa_image_check(d,&p,9,0,0)==5);
 p.h=0; assert(nvmtl_pa_image_check(d,&p,9,0,0)==-1);
 return 0;}
