// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_hvcc_parse (metal/video/nvg_nal.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_nal.c"

#include <assert.h>
#include <stdlib.h>
static int run(const uint8_t*x,size_t n,nvg_ps_list*o){uint8_t*c=malloc(n?n:1);memcpy(c,x,n);int r=nvg_hvcc_parse(c,n,o);free(c);return r;}
int main(void){static nvg_ps_list o;
 static uint8_t x[64];x[0]=1;x[21]=0xFF;x[22]=2;
 uint8_t a[]={32,0,2, 0,2,'a','b', 0,1,'c', 33,0,1, 0,3,'d','e','f'};memcpy(x+23,a,sizeof a);size_t n=23+sizeof a;
 assert(nvg_hvcc_parse(x,n,&o)==0&&o.count==3&&o.nal_len_size==4);
 assert(o.nals[0].data==x+28&&o.nals[0].size==2&&o.nals[1].data==x+32&&o.nals[1].size==1&&o.nals[2].data==x+38&&o.nals[2].size==3);
 for(size_t k=0;k<n;k++)assert(run(x,k,&o)==-1);
 x[22]=0;x[21]=0xFC;assert(run(x,23,&o)==0&&o.count==0&&o.nal_len_size==1);assert(run(x,22,&o)==-1);
 x[21]=1;assert(run(x,23,&o)==0&&o.nal_len_size==2);x[0]=0;assert(run(x,23,&o)==-1);x[0]=1;
 x[22]=1;assert(run(x,23,&o)==-1);x[23]=0;x[24]=0;x[25]=0;assert(run(x,26,&o)==0);
 static uint8_t m[1000];m[0]=1;m[22]=1;m[24]=0;m[25]=64;assert(run(m,26+128,&o)==0&&o.count==64);
 m[25]=65;assert(run(m,26+130,&o)==-1);
 m[24]=1;m[25]=0;assert(run(m,26+512,&o)==-1);
 m[24]=0;m[25]=1;m[26]=1;m[27]=2;assert(run(m,28+258,&o)==0&&o.nals[0].size==258);
 return 0;}
