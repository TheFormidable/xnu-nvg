// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_px_convert (kernel/accel/kext/nvga_fam_pixconv.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_pixconv.c"

#include <string.h>
#define W 3
#define H 3
#define SP 40
#define DP 20
static uint8_t s[SP*H], d[DP*H];
int main(void){
 uint32_t f[3]={NVGA_FOURCC_BGRA,NVGA_FOURCC_L10R,NVGA_FOURCC_RGHA};
 for(int i=0;i<(int)sizeof s;i++) s[i]=(uint8_t)(i*7+3);
 for(int y=0;y<H;y++) for(int x=0;x<W;x++){ uint16_t h[4]={(uint16_t)(0x3000+x*200+y*333),(uint16_t)(0x3400+x*77+y*11),(uint16_t)(0x3800+x*5+y*99),0}; if(y<3) memcpy(s+y*SP+8*x,h,8);} 
 struct nvga_px_source src={s,0,W,H,SP}; struct nvga_px_scanout so={d,W,H,DP,0};
 for(int k=0;k<3;k++) for(int bits=0;bits<2;bits++){
   src.fourcc=f[k]; so.bits30=bits; memset(d,0x5a,sizeof d);
   assert(nvga_px_convert(&src,&so)==NVGA_IOR_SUCCESS);
   for(int y=0;y<H;y++){ for(int x=0;x<W;x++){ uint32_t v; memcpy(&v,d+y*DP+4*x,4);
       assert(v==nvga_px_pixel(f[k],s+y*SP+nvga_px_bpp(f[k])*x,bits)); }
     for(int j=4*W;j<DP;j++) assert(d[y*DP+j]==0x5a); }
 }
 src.fourcc=f[0]; so.bits30=0;
 assert(nvga_px_convert(0,&so)==NVGA_IOR_BAD_ARGUMENT);
 assert(nvga_px_convert(&src,0)==NVGA_IOR_BAD_ARGUMENT);
#define BAD(stmt) { struct nvga_px_source a=src; struct nvga_px_scanout b=so; stmt; assert(nvga_px_convert(&a,&b)==NVGA_IOR_BAD_ARGUMENT); }
 BAD(a.base=0) BAD(b.kva=0) BAD((a.width=0,b.width=0)) BAD((a.height=0,b.height=0)) BAD(b.width=W+1) BAD(b.height=H+1)
 BAD(a.pitch=4*W-1) BAD(b.pitch=4*W-1) BAD((a.fourcc=NVGA_FOURCC_RGHA,a.pitch=8*W-1))
 { struct nvga_px_source a=src; struct nvga_px_scanout b=so; a.pitch=4*W; b.pitch=4*W; assert(nvga_px_convert(&a,&b)==NVGA_IOR_SUCCESS); }
 src.fourcc=1; assert(nvga_px_convert(&src,&so)==NVGA_IOR_UNSUPPORTED);
 return 0;}
