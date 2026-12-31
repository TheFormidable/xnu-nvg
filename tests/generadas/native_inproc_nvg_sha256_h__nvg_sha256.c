// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_sha256 (native/inproc/nvg_sha256.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/inproc/nvg_sha256.h"

int main(void){
 static unsigned char m[4096]; for(int i=0;i<4096;i++) m[i]=i*31+(i>>5);
 for(int n=0;n<=300;n++){ unsigned char a[33],b[32]; a[32]=0x5a; nvg_sha256(m+1,n,a); CC_SHA256(m+1,n,b); assert(!memcmp(a,b,32)&&a[32]==0x5a);}
 unsigned char a[32],b[32]; nvg_sha256(m,4096,a); CC_SHA256(m,4096,b); assert(!memcmp(a,b,32));
 return 0;}
