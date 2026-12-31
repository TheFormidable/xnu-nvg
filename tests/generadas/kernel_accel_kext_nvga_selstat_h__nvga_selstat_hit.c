// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_selstat_hit (kernel/accel/kext/nvga_selstat.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_selstat.h"

#include <string.h>
static struct nvga_selstat t;
static struct nvga_selstat_rec *f(uint64_t k){ for(unsigned i=0;i<NVGA_SELSTAT_SLOTS;i++) if(t.rec[i].key==k) return &t.rec[i]; return 0;}
int main(void){
 nvga_selstat_hit(&t,2,5,"proc",0); nvga_selstat_hit(&t,2,5,"proc",0xe1);
 struct nvga_selstat_rec *r=f(nvga_selstat_key(2,5,"proc"));
 assert(r && r->calls==2 && r->ready==1 && !strcmp(r->name,"proc") && t.total==2 && !t.dropped);
 assert(r->rc_code[0]==0xe1 && r->rc_n[0]==1 && !r->rc_code[1] && !r->rc_other);
 /* start position */
 uint64_t key=r->key; uint32_t h=(uint32_t)(key^(key>>29)^(key>>47))*2654435761u;
 assert(r==&t.rec[h&255]);
 /* long name truncated */
 char ln[64]; memset(ln,'x',63); ln[63]=0; nvga_selstat_hit(&t,1,1,ln,0);
 r=f(nvga_selstat_key(1,1,ln)); assert(r && strlen(r->name)==NVGA_SELSTAT_NAME-1 && r->calls==1);
 /* occupied slot: probe to the next, wrapping */
 memset(&t,0,sizeof t); key=nvga_selstat_key(2,5,"proc"); h=(uint32_t)(key^(key>>29)^(key>>47))*2654435761u;
 t.rec[h&255].key=1;
 nvga_selstat_hit(&t,2,5,"proc",0); assert(t.rec[(h+1)&255].key==key && t.rec[(h+1)&255].calls==1 && !t.rec[h&255].calls);
 memset(&t,0,sizeof t); for(int i=0;i<256;i++) t.rec[i].key=1;
 nvga_selstat_hit(&t,2,5,"proc",3); assert(t.dropped==1 && t.total==1);
 for(int i=0;i<256;i++) assert(!t.rec[i].calls);
 /* only one free, last probed */
 t.rec[(h+255)&255].key=0; nvga_selstat_hit(&t,2,5,"proc",0); assert(t.rec[(h+255)&255].calls==1 && t.dropped==1);
 /* every selector gets its own record */
 memset(&t,0,sizeof t); for(int i=0;i<256;i++) nvga_selstat_hit(&t,3,i,"p",0);
 assert(!t.dropped); for(int i=0;i<256;i++) assert(f(nvga_selstat_key(3,i,"p"))->calls==1);
 return 0;}
