// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_fdpb_map (metal/video/nvg_fdpb.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_fdpb.c"

#include <assert.h>
int main(void){nvg_fdpb f;nvg_fdpb_init(&f,4);
 nvg_fdpb_map(&f,0,1);assert(f.map[0]==1&&f.refs[1]==1);
 nvg_fdpb_map(&f,7,1);assert(f.map[7]==1&&f.refs[1]==2);
 nvg_fdpb_map(&f,0,2);assert(f.map[0]==2&&f.refs[1]==1&&f.refs[2]==1);
 nvg_fdpb_map(&f,0,-1);assert(f.map[0]==-1&&f.refs[2]==0);
 nvg_fdpb_map(&f,7,4);assert(f.map[7]==-1&&f.refs[1]==0&&f.refs[4]==0);
 nvg_fdpb_map(&f,3,0);assert(f.map[3]==0&&f.refs[0]==1);
 nvg_fdpb_map(&f,3,3);assert(f.refs[0]==0&&f.refs[3]==1);
 nvg_fdpb g=f;nvg_fdpb_map(&f,-1,1);nvg_fdpb_map(&f,8,1);assert(!memcmp(&f,&g,sizeof f));
 f.refs[3]=0;nvg_fdpb_map(&f,3,-1);assert(f.refs[3]==0&&f.map[3]==-1);
 nvg_fdpb_map(&f,2,-5);assert(f.map[2]==-1);return 0;}
