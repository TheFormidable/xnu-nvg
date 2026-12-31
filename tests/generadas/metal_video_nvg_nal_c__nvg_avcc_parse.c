// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_avcc_parse (metal/video/nvg_nal.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_nal.c"

#include <assert.h>
#include <stdlib.h>
static int run(const uint8_t*x,size_t n,nvg_ps_list*o){uint8_t*c=malloc(n?n:1);memcpy(c,x,n);int r=nvg_avcc_parse(c,n,o);free(c);return r;}
int main(void){static nvg_ps_list o;
 uint8_t x[]={1,0,0,0,0xFF,0xE2, 0,2,'a','b', 0,1,'c', 1, 0,3,'d','e','f'};
 assert(nvg_avcc_parse(x,sizeof x,&o)==0);assert(o.count==3&&o.nal_len_size==4);
 assert(o.nals[0].data==x+8&&o.nals[0].size==2&&o.nals[1].data==x+12&&o.nals[1].size==1&&o.nals[2].data==x+16&&o.nals[2].size==3);
 for(size_t n=0;n<sizeof x;n++)assert(run(x,n,&o)==-1);
 uint8_t y[]={1,0,0,0,0xFC,0,0};assert(run(y,7,&o)==0&&o.nal_len_size==1&&o.count==0);
 assert(run(y,6,&o)==-1);y[0]=2;assert(run(y,7,&o)==-1);
 uint8_t p[]={1,0,0,0,1,0,1,0,0};assert(run(p,9,&o)==0&&o.nal_len_size==2&&o.count==1&&o.nals[0].size==0);
 uint8_t z[]={1,0,0,0,0,0xE1,0,9,1,1};assert(run(z,sizeof z,&o)==-1);
 uint8_t q[]={1,0,0,0,0,0xE0,1,0,9,1};assert(run(q,sizeof q,&o)==-1);
 /* 31 sps + 40 pps exceeds 64 */
 static uint8_t m[512];size_t i=0;m[i++]=1;i=5;m[i++]=31;for(int k=0;k<31;k++){i+=2;}m[i++]=33;i+=66;assert(run(m,i,&o)==0&&o.count==64);
 m[5+1+62]=34;i+=2;assert(run(m,i,&o)==-1);
 static uint8_t big[600];memcpy(big,(uint8_t[]){1,0,0,0,0,0xE1,1,2},8);assert(run(big,8+258,&o)==-1||o.nals[0].size==258);
 assert(run(big,8+258+1,&o)==0&&o.nals[0].size==258);
 static uint8_t bp[600];memcpy(bp,(uint8_t[]){1,0,0,0,0,0xE0,1,1,2},9);assert(run(bp,9+258,&o)==0&&o.nals[0].size==258);
 return 0;}
