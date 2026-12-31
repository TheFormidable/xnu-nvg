// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_ps_slot (kernel/accel/kext/nvga_ps_slot.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_ps_slot.h"

int main(void){ uint32_t st[4]={1,1,1,1}; uint64_t sq[4]={5,6,7,8}; int stale=9;
 assert(nvga_ps_slot(st,sq,4,0,2,&stale)==4 && stale==0);
 st[1]=2; st[3]=2; assert(nvga_ps_slot(st,sq,4,0,2,&stale)==1 && stale==1);
 sq[3]=1; assert(nvga_ps_slot(st,sq,4,0,2,&stale)==3 && stale==1);
 sq[3]=6; assert(nvga_ps_slot(st,sq,4,0,2,&stale)==1);
 st[2]=0; stale=1; assert(nvga_ps_slot(st,sq,4,0,2,&stale)==2 && stale==0);
 st[0]=0; assert(nvga_ps_slot(st,sq,4,0,2,&stale)==0 && !stale);
 assert(nvga_ps_slot(st,sq,0,0,2,&stale)==0 && !stale);
 { uint32_t s2[2]={2,1}; uint64_t q2[2]={3,1}; assert(nvga_ps_slot(s2,q2,2,0,2,&stale)==0 && stale==1); }
 return 0;}
