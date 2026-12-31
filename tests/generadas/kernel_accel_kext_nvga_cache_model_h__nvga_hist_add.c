// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_hist_add (kernel/accel/kext/nvga_cache_model.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_cache_model.h"

int main(void){ static struct nvga_hist h;
 struct nvga_hist_ev *e=nvga_hist_add(&h,'A',10,3,7,100); assert(e==&h.ev[0] && h.n==1 && e->what=='A' && e->pid==10 && e->valid==3 && e->status==7 && e->count==1 && e->ms==100 && !e->who[0]);
 assert(!nvga_hist_add(&h,'A',10,3,7,200) && h.n==1 && e->count==2 && e->ms==200);
 assert(!nvga_hist_add(&h,'A',10,0x103,0x10007,201) && e->count==3);
 assert(nvga_hist_add(&h,'B',10,3,7,1)==&h.ev[1]); assert(nvga_hist_add(&h,'B',11,3,7,1)==&h.ev[2]);
 assert(nvga_hist_add(&h,'B',11,2,7,1)==&h.ev[3]); assert(nvga_hist_add(&h,'B',11,2,8,1)==&h.ev[4] && h.n==5);
 for(int i=0;i<3;i++) assert(nvga_hist_add(&h,'C',i,0,0,0)==&h.ev[5+i]);
 h.ev[0].who[0]='x'; e=nvga_hist_add(&h,'D',1,0,0,9); assert(e==&h.ev[0] && h.n==9 && e->what=='D' && e->count==1 && !e->who[0]);
 assert(!nvga_hist_add(&h,'D',1,0,0,10) && h.ev[0].count==2); return 0;}
