// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_pres_is_scanout (kernel/accel/kext/nvga_present_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_present_core.c"

static struct nvga_pres p;
int main(void){ int m; struct nvga_pres_scan *s=&p.scans[NVGA_PRES_SCANS-1];
 assert(!nvga_pres_is_scanout(&p,5));
 s->state=NVGA_PRES_LIVE; s->rm_memory=5; s->kmem=&m;
 assert(nvga_pres_is_scanout(&p,5)==1); assert(!nvga_pres_is_scanout(&p,6));
 s->kmem=0; assert(!nvga_pres_is_scanout(&p,5)); s->kmem=&m;
 s->state=NVGA_PRES_FORGETTING; assert(!nvga_pres_is_scanout(&p,5));
 s->state=NVGA_PRES_LIVE; s->rm_memory=0; assert(!nvga_pres_is_scanout(&p,0));
 p.scans[0]=(struct nvga_pres_scan){NVGA_PRES_LIVE,9,&m,0}; assert(nvga_pres_is_scanout(&p,9)); return 0;}
