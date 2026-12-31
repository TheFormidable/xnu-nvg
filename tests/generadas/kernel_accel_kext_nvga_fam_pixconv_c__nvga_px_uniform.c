// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_px_uniform (kernel/accel/kext/nvga_fam_pixconv.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_pixconv.c"

#include <stdlib.h>
#define W 32
#define H 32
#define P (W*4+16)
int main(void){ uint8_t *b=calloc(H,P);
 assert(nvga_px_uniform(b,P,W,H)==1);
 assert(nvga_px_uniform(0,P,W,H)==0); assert(nvga_px_uniform(b,P,0,H)==0); assert(nvga_px_uniform(b,P,W,0)==0);
 assert(nvga_px_uniform(b,4*W-1,W,H)==0); assert(nvga_px_uniform(b,4*W,W,H)==1);
 /* each sample point matters; alpha does not */
 for(int i=0;i<8;i++) for(int j=0;j<8;j++){ int y=H*(2*i+1)/16, x=W*(2*j+1)/16; uint8_t *p=b+y*P+4*x;
   p[2]=1; assert(nvga_px_uniform(b,P,W,H)==0); p[2]=0; p[3]=9; assert(nvga_px_uniform(b,P,W,H)==1); p[3]=0; }
 /* non-sample points are ignored */
 b[0]=1; assert(nvga_px_uniform(b,P,W,H)==1);
 free(b);
 uint8_t *c=malloc(4); c[0]=c[1]=c[2]=c[3]=5; assert(nvga_px_uniform(c,4,1,1)==1); free(c); return 0;}
