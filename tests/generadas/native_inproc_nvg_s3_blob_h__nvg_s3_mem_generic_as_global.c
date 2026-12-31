// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_s3_mem_generic_as_global (native/inproc/nvg_s3_blob.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/inproc/nvg_s3_blob.h"

int main(void){
 for(int g=0;g<3;g++)for(int s=0;s<3;s++)for(int gl=0;gl<2;gl++)for(int gs=0;gs<2;gs++){
  struct nvg_s3_mem m; memset(&m,0,sizeof m); m.generic=g; m.generic_store=s; m.global_load=gl; m.global_store=gs;
  struct nvg_s3_mem w=m; if(g){w.global_load=1; if(s)w.global_store=1; w.generic=0;}
  nvg_s3_mem_generic_as_global(&m); assert(!memcmp(&m,&w,sizeof m));}
 return 0;}
