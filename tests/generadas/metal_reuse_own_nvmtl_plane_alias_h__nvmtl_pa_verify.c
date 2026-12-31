// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_pa_verify (metal/reuse-own/nvmtl_plane_alias.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_plane_alias.h"

#include <assert.h>
#include <string.h>
static uint8_t b[600];
static nvmtl_pa_surface s={600,2,{{20,32,10,4,2,1,1},{200,64,30,3,1,1,1}}};
static const uint32_t gp[2]={5,6};
static void build(void){ nvmtl_pa_fill(b,0,600,7); nvmtl_pa_plane_fill(b,&s.p[0],5); nvmtl_pa_plane_fill(b,&s.p[1],6); }
static int pad(int i){ if(i>=20&&i<148) return (i-20)%32>=20; if(i>=200&&i<392) return (i-200)%64>=30; return 0; }
int main(void){
 uint8_t g=1,w=2; build();
 assert(nvmtl_pa_verify(b,&s,gp,7,&g,&w)==-1); assert(g==1&&w==2);
 for(int i=0;i<600;i++){ build(); uint8_t e=b[i]; b[i]^=0xff; g=w=0;
  int64_t r=nvmtl_pa_verify(b,&s,gp,7,&g,&w);
  if(pad(i)) assert(r==-1); else { assert(r==i); assert(g==b[i]&&w==e); assert(nvmtl_pa_verify(b,&s,gp,7,0,0)==i); } }
 return 0;}
