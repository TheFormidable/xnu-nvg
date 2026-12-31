// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de index_of_pci (kernel/gpusel/src/nvgsel_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/gpusel/src/nvgsel_core.c"

int main(void){ struct nvgsel_gpu g[3]; memset(g,0,sizeof g); for(int i=0;i<3;i++){g[i].online=1;g[i].pci_loc=10+i;}
 assert(index_of_pci(g,3,10)==0); assert(index_of_pci(g,3,11)==1); assert(index_of_pci(g,3,12)==2); assert(index_of_pci(g,2,12)==-1);
 assert(index_of_pci(g,3,99)==-1); assert(index_of_pci(g,0,10)==-1); g[1].online=0; assert(index_of_pci(g,3,11)==-1);
 g[2].pci_loc=11; assert(index_of_pci(g,3,11)==2); }
