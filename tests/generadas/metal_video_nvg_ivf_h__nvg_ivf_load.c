// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_ivf_load (metal/video/nvg_ivf.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_ivf.h"

static unsigned char b[20000]; static size_t len;
static void wr(size_t n){ FILE *f=fopen("t.ivf","wb"); fwrite(b,1,n,f); fclose(f); }
static void hdr(void){ memset(b,0,sizeof b); memcpy(b,"DKIF",4); b[6]=32; memcpy(b+8,"AV01",4); b[12]=0x80; b[13]=7; b[14]=0x38; b[15]=4; len=32; }
static void fr(size_t sz,uint64_t pts){ for(int i=0;i<4;i++) b[len+i]=sz>>(8*i); for(int i=0;i<8;i++) b[len+4+i]=pts>>(8*i); for(size_t i=0;i<sz;i++) b[len+12+i]=(unsigned char)(i+sz); len+=12+sz; }
int main(void){ nvg_ivf v; assert(nvg_ivf_load(&v,"no/existe")==-1);
 hdr(); wr(31); assert(nvg_ivf_load(&v,"t.ivf")==-1);
 wr(32); assert(nvg_ivf_load(&v,"t.ivf")==0); assert(v.n==32&&v.nfr==0&&v.w==1920&&v.h==1080&&!strcmp(v.fourcc,"AV01")); nvg_ivf_free(&v);
 b[0]='X'; wr(32); assert(nvg_ivf_load(&v,"t.ivf")==-1); free(v.buf);
 hdr(); fr(3,0x0102030405060708ull); fr(0,5); fr(300,6); fr(0x1234,7); wr(len); assert(!nvg_ivf_load(&v,"t.ivf")); assert(v.nfr==4&&v.n==len);
 assert(v.fr[0].n==3&&v.fr[0].pts==0x0102030405060708ull&&v.fr[0].d==v.buf+44); assert(v.fr[1].n==0&&v.fr[1].pts==5); assert(v.fr[2].n==300&&v.fr[3].n==0x1234&&v.fr[3].pts==7);
 assert(!memcmp(v.fr[2].d,b+32+15+12+12,300)); nvg_ivf_free(&v);
 wr(len-1); assert(nvg_ivf_load(&v,"t.ivf")==-1); nvg_ivf_free(&v);
 wr(len+11); assert(!nvg_ivf_load(&v,"t.ivf")&&v.nfr==4); nvg_ivf_free(&v);
 hdr(); for(int i=0;i<200;i++) fr(1,i); wr(len); assert(!nvg_ivf_load(&v,"t.ivf")&&v.nfr==200); for(int i=0;i<200;i++) assert(v.fr[i].pts==(uint64_t)i); nvg_ivf_free(&v);
 hdr(); b[len+2]=1; wr(len+12); assert(nvg_ivf_load(&v,"t.ivf")==-1); nvg_ivf_free(&v);
 hdr(); b[len+3]=1; wr(len+12); assert(nvg_ivf_load(&v,"t.ivf")==-1); nvg_ivf_free(&v);
 hdr(); b[6]=40; len=40; fr(2,1); b[13]=1; b[12]=2; wr(len); assert(!nvg_ivf_load(&v,"t.ivf")&&v.nfr==1&&v.w==258&&v.fr[0].n==2); nvg_ivf_free(&v); return 0; }
