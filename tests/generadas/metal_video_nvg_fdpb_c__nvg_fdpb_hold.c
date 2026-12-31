// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_fdpb_hold (metal/video/nvg_fdpb.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_fdpb.c"

#include <assert.h>
int main(void){nvg_fdpb f;nvg_fdpb_init(&f,4);nvg_fdpb g=f;
 assert(nvg_fdpb_hold(&f,-1,1)==-1);assert(nvg_fdpb_hold(&f,4,1)==-1);assert(!memcmp(&f,&g,sizeof f));
 assert(nvg_fdpb_hold(&f,0,1)==0&&f.held[0]==1);assert(nvg_fdpb_hold(&f,3,2)==0&&f.held[3]==2);
 assert(nvg_fdpb_hold(&f,3,-1)==0&&f.held[3]==1);assert(nvg_fdpb_hold(&f,3,-1)==0&&f.held[3]==0);
 assert(nvg_fdpb_hold(&f,3,-1)==-1&&f.held[3]==0);assert(nvg_fdpb_hold(&f,0,-5)==-1&&f.held[0]==0);return 0;}
