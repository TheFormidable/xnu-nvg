// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de __attribute__ (native/inproc/nvg_sha256.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/inproc/nvg_sha256.h"

int main(void){
 if(!nvg_sha256_has_ni()) return 0;
 static unsigned char m[256]; uint32_t seed=1; for(int i=0;i<256;i++){seed=seed*1103515245+12345; m[i]=seed>>16;}
 for(int blocks=0;blocks<=4;blocks++){
  uint32_t h[8]={0x6a09e667,0xbb67ae85,0x3c6ef372,0xa54ff53a,0x510e527f,0x9b05688c,0x1f83d9ab,0x5be0cd19};
  CC_SHA256_CTX c; CC_SHA256_Init(&c); CC_SHA256_Update(&c,m,64*blocks);
  nvg_sha256_blocks(h,m,blocks);
  for(int i=0;i<8;i++) assert(h[i]==c.hash[i]);
 }
 return 0;}
