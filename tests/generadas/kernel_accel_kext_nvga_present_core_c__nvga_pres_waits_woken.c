// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_pres_waits_woken (kernel/accel/kext/nvga_present_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_present_core.c"

static struct nvga g; static struct nvga_plane pl[3];
static void r(void){ g=(struct nvga){0}; for(int i=0;i<3;i++) pl[i]=(struct nvga_plane){0}; g.planes=pl; g.nplanes=3; }
static void tx(int h){ g.heads[h].q[0].state=NVGA_TX_WAITING; g.heads[h].q[0].surface=5; g.heads[h].q[0].plane=1; }
static void hold(int k,int a,int w){ pl[2].holds[k].id=1; pl[2].holds[k].armed=a; pl[2].holds[k].waiting=w; }
int main(void){
 r(); assert(nvga_pres_waits_woken(&g)==1);
 r(); g.heads[0].q[0].state=NVGA_TX_FLIPPED; assert(nvga_pres_waits_woken(&g)==1);
 r(); tx(0); assert(!nvga_pres_waits_woken(&g));
 pl[0].surface=5; pl[0].plane=0; pl[1].surface=6; pl[1].plane=1; assert(!nvga_pres_waits_woken(&g));
 pl[2].surface=5; pl[2].plane=1; assert(!nvga_pres_waits_woken(&g));
 hold(NVGA_MAX_HOLDS-1,1,1); assert(nvga_pres_waits_woken(&g)==1);
 hold(0,0,1); assert(!nvga_pres_waits_woken(&g));
 hold(0,1,0); assert(!nvga_pres_waits_woken(&g));
 hold(0,1,1); assert(nvga_pres_waits_woken(&g)==1);
 g.nplanes=2; assert(!nvga_pres_waits_woken(&g)); g.nplanes=3;
 tx(NVGA_MAX_HEADS-1); g.heads[NVGA_MAX_HEADS-1].q[0].surface=77; assert(!nvga_pres_waits_woken(&g));
 /* free slot never matches surface 0 */
 r(); g.heads[0].q[0].state=NVGA_TX_WAITING; pl[0].holds[0].id=1; pl[0].holds[0].armed=1; pl[0].holds[0].waiting=1; assert(!nvga_pres_waits_woken(&g));
 return 0;}
