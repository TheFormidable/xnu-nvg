// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_fps_pace_wait (metal/core/nvg_fps_limit.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_fps_limit.h"

#include <assert.h>
int main(void){struct nvg_fps_pace p;
 nvg_fps_pace_init(&p,0);assert(nvg_fps_pace_wait(&p,100)==0&&p.next==0);
 p.step=100;p.next=0;
 assert(nvg_fps_pace_wait(&p,1000)==0&&p.next==1100);
 assert(nvg_fps_pace_wait(&p,1030)==70&&p.next==1200);
 assert(nvg_fps_pace_wait(&p,1200)==0&&p.next==1300);
 assert(nvg_fps_pace_wait(&p,1350)==0&&p.next==1400);
 assert(nvg_fps_pace_wait(&p,1500)==0&&p.next==1500);
 assert(nvg_fps_pace_wait(&p,1601)==0&&p.next==1701);
 p.next=0;assert(nvg_fps_pace_wait(&p,50)==0&&p.next==150);
 return 0;}
