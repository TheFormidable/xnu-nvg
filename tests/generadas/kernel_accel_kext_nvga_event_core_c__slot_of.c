// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de slot_of (kernel/accel/kext/nvga_event_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_event_core.c"

int main(void){
 static struct nvga_ev ev; static uint32_t w[NVGA_EV_FIRST+NVGA_EV_STAMPS+4];
 ev.words=w; ev.nwords=NVGA_EV_FIRST+NVGA_EV_STAMPS+4;
 assert(slot_of(&ev,NVGA_EV_FIRST)==&ev.slot[0]);
 assert(slot_of(&ev,NVGA_EV_FIRST+NVGA_EV_STAMPS-1)==&ev.slot[NVGA_EV_STAMPS-1]);
 assert(!slot_of(&ev,NVGA_EV_FIRST-1)); assert(!slot_of(&ev,NVGA_EV_FIRST+NVGA_EV_STAMPS));
 ev.nwords=NVGA_EV_FIRST+2;
 assert(slot_of(&ev,NVGA_EV_FIRST+1)==&ev.slot[1]); assert(!slot_of(&ev,NVGA_EV_FIRST+2)); assert(!slot_of(&ev,NVGA_EV_FIRST+3));
 return 0;}
