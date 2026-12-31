// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de best_of (kernel/gpusel/src/nvgsel_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/gpusel/src/nvgsel_core.c"

int main(void){ struct nvgsel_gpu g[4]; struct nvgsel_policy p={NVGSEL_NO_FORCE,0}; memset(g,0,sizeof g);
 for(int i=0;i<4;i++){g[i].online=1;g[i].pci_loc=10+i;}
 assert(best_of(g,0,&p,-1)==-1); assert(best_of(g,4,&p,-1)==0); assert(best_of(g,4,&p,0)==1);
 g[2].heads_connected=1; assert(best_of(g,4,&p,-1)==2); assert(best_of(g,2,&p,-1)==0); assert(best_of(g,4,&p,2)==0);
 g[2].online=0; assert(best_of(g,4,&p,-1)==0); g[3].boot_display=1; assert(best_of(g,4,&p,-1)==3);
 for(int i=0;i<4;i++)g[i].online=0; assert(best_of(g,4,&p,-1)==-1);
 g[1].online=1; assert(best_of(g,4,&p,-1)==1); assert(best_of(g,4,&p,1)==-1);
}
