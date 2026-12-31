// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_md5_block (metal/video/gpu/nvg_md5.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/gpu/nvg_md5.h"

#include <stdio.h>
#include <stdlib.h>
#include <assert.h>
static void hx(const void *d,size_t n,char o[33]){nvg_md5 m;nvg_md5_init(&m);nvg_md5_add(&m,d,n);nvg_md5_hex(&m,o);}
static void vectors(void){char o[33];
 hx("",0,o);assert(!strcmp(o,"d41d8cd98f00b204e9800998ecf8427e"));
 hx("abc",3,o);assert(!strcmp(o,"900150983cd24fb0d6963f7d28e17f72"));
 const char *s="12345678901234567890123456789012345678901234567890123456789012345678901234567890";
 hx(s,80,o);assert(!strcmp(o,"57edf4a22be3c955ac49da2e2107b67a"));}
static void splits(void){unsigned char d[300];for(int i=0;i<300;i++)d[i]=(unsigned char)(i*7+1);char a[33],b[33];
 size_t lens[]={1,55,56,63,64,65,128,200,300};
 for(int l=0;l<9;l++){size_t n=lens[l];hx(d,n,a);
  size_t cuts[]={0,1,10,63,64,65,100};
  for(int c=0;c<7;c++){size_t k=cuts[c]<n?cuts[c]:n;nvg_md5 m;nvg_md5_init(&m);nvg_md5_add(&m,d,k);
   size_t k2=(n-k)/2;nvg_md5_add(&m,d+k,k2);assert(m.len==k+k2);nvg_md5_add(&m,d+k+k2,n-k-k2);nvg_md5_hex(&m,b);assert(!strcmp(a,b));}
  nvg_md5 m;nvg_md5_init(&m);for(size_t i=0;i<n;i++)nvg_md5_add(&m,d+i,1);nvg_md5_hex(&m,b);assert(!strcmp(a,b));}}
int main(void){vectors();splits();return 0;}
