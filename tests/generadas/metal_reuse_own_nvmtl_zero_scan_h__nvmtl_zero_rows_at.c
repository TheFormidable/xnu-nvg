// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_zero_rows_at (metal/reuse-own/nvmtl_zero_scan.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_zero_scan.h"

#include <sys/mman.h>
static void run(size_t row,uint32_t h){ size_t n=row*h, pg=(n+4095)/4096*4096;
 unsigned char *m=mmap(0,pg+8192,PROT_NONE,MAP_PRIVATE|MAP_ANON,-1,0); mprotect(m+4096,pg,PROT_READ|PROT_WRITE);
 unsigned char *ends[2]={m+4096, m+4096+pg-n};
 for(int v=0;v<2;v++){ unsigned char *p=ends[v]; int st=9; memset(m+4096,0,pg); assert(nvmtl_zero_rows_at(p,row,h,&st)==1); assert(st==2 || (h<=2&&st==2)); assert(nvmtl_zero_rows_at(p,row,h,0)==1);
  size_t e=n<4096?n:4096, t=n-e<4096?n-e:4096;
  for(size_t i=0;i<n;i+=(i<4100||i+4200>n)?1:61){ p[i]=1; int want=(i<e||i>=n-t)?0:2;
   if(want&&h>2) for(int k=0;k<16;k++) if(i/row==1+(size_t)(h-2)*k/16) want=1;
   st=9; assert(nvmtl_zero_rows_at(p,row,h,&st)==0); assert(st==want); assert(!nvmtl_zero_rows_at(p,row,h,0)); p[i]=0; } } }
int main(void){ int st=9; assert(nvmtl_zero_rows_at(0,0,5,&st)==1&&st==0); st=9; assert(nvmtl_zero_rows_at(0,5,0,&st)==1&&st==0);
 st=9; assert(nvmtl_zero_rows_at(0,SIZE_MAX/2+1,2,&st)==0&&st==0);
 static unsigned char big[16384]; big[8192+4096]=1; st=9; assert(!nvmtl_zero_rows_at(big+8192,SIZE_MAX,1,&st)&&st==2); run(100,200); run(1000,13); run(3,1); run(5000,2); run(5000,3); run(6000,40); run(257,100); return 0; }
