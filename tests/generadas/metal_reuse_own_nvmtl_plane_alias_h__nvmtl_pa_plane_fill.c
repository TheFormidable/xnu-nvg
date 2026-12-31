// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_pa_plane_fill (metal/reuse-own/nvmtl_plane_alias.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_plane_alias.h"

#include <assert.h>
#include <string.h>
int main(void){
 uint8_t b[400]; memset(b,0x5a,sizeof b);
 nvmtl_pa_plane p={16,32,10,5,2,1,1};
 nvmtl_pa_plane_fill(b,&p,3);
 for(int i=0;i<400;i++){ int in=i>=16&&(i-16)/32<5&&(i-16)%32<20; assert(b[i]==(in?nvmtl_pa_pat(3,i):0x5a)); }
 memset(b,0x5a,sizeof b); p.h=0; nvmtl_pa_plane_fill(b,&p,3); for(int i=0;i<400;i++) assert(b[i]==0x5a);
 return 0;}
