// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_fdpb_init (metal/video/nvg_fdpb.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/video/nvg_fdpb.c"

#include <assert.h>
int main(void){nvg_fdpb f;int ns[]={0,3,11,12,13,100};
 for(int k=0;k<6;k++){memset(&f,0x5a,sizeof f);nvg_fdpb_init(&f,ns[k]);
  assert(f.nslots==(ns[k]>12?12:ns[k]));
  for(int i=0;i<8;i++)assert(f.map[i]==-1);
  for(int i=0;i<12;i++)assert(!f.refs[i]&&!f.held[i]&&!f.busy[i]);}
 return 0;}
