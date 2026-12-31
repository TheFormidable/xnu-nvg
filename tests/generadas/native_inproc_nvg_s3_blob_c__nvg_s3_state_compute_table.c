// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_s3_state_compute_table (native/inproc/nvg_s3_blob.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/inproc/nvg_s3_blob.c"

#include <assert.h>
int main(void){uint8_t s[NVG_S3_STATE_SIZE],base[NVG_S3_STATE_SIZE];
 for(int rt=0;rt<2;rt++)for(uint32_t tg=0;tg<=4096;tg+=4096){
  nvg_s3_state_compute(base,3,4,5);memset(s,0xAA,sizeof s);nvg_s3_state_compute_table(s,3,4,5,tg,rt);
  wr32(base+0x34,0);wr32(base+0x50,0x100);if(rt){wr32(base+0x30,1);wr32(base+0x64,2);wr32(base+0x68,3);wr32(base+0x2dc,5);}
  wr32(base+0x44,tg);if(tg){wr32(base+0x54,0x1000000);wr32(base+0x58,0x100);}
  assert(!memcmp(s,base,sizeof s));}
 return 0;}
