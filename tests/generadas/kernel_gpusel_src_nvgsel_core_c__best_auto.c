// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de best_auto (kernel/gpusel/src/nvgsel_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/gpusel/src/nvgsel_core.c"

int main(void){ struct nvgsel_gpu g[3]; struct nvgsel_policy p={NVGSEL_NO_FORCE,0}; memset(g,0,sizeof g); enum nvgsel_why w;
 for(int i=0;i<3;i++){g[i].online=1;g[i].pci_loc=10+i;}
 w=NVGSEL_WHY_KEPT; assert(best_auto(g,0,&p,&w)==-1 && w==NVGSEL_WHY_NONE);
 assert(best_auto(g,1,&p,&w)==0 && w==NVGSEL_WHY_ONLY);
 assert(best_auto(g,3,&p,&w)==0 && w==NVGSEL_WHY_LOWEST_LOC);
 g[2].boot_display=1; g[1].heads_connected=2; assert(best_auto(g,3,&p,&w)==2 && w==NVGSEL_WHY_BOOT_DISPLAY);
 g[2].boot_display=0; assert(best_auto(g,3,&p,&w)==1 && w==NVGSEL_WHY_MOST_HEADS);
 g[1].heads_connected=0; g[0].integrated=1; g[2].integrated=1; assert(best_auto(g,3,&p,&w)==1 && w==NVGSEL_WHY_DISCRETE);
 g[0].online=g[1].online=g[2].online=0; assert(best_auto(g,3,&p,&w)==-1 && w==NVGSEL_WHY_NONE);
}
