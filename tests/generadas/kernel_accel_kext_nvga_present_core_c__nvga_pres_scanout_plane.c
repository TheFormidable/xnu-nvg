// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_pres_scanout_plane (kernel/accel/kext/nvga_present_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_present_core.c"

static struct nvga_plane_desc d; static struct nvga_pres_head h; static uint32_t f;
static void r(void){ d=(struct nvga_plane_desc){0}; d.width=100; d.height=10; d.bytes_per_row=512; d.format=NVGA_FOURCC_BGRA; d.bytes=5120; d.layout=NVGA_LAYOUT_PITCH;
 h=(struct nvga_pres_head){0}; h.width=100; h.height=10; h.pitch_align=256; h.formats=1u<<5; f=999; }
#define Y assert(nvga_pres_scanout_plane(&d,&h,&f)==1)
#define N assert(nvga_pres_scanout_plane(&d,&h,&f)==0 && f==999)
int main(void){
 r(); Y; assert(f==5); assert(nvga_pres_scanout_plane(&d,&h,0)==1);
 r(); assert(!nvga_pres_scanout_plane(0,&h,&f)); assert(!nvga_pres_scanout_plane(&d,0,&f));
 r(); d.layout=NVGA_LAYOUT_BLOCK_LINEAR; N;
 r(); d.vram_pitch=512; Y; r(); d.vram_pitch=768; N;
 r(); d.width=0; h.width=0; N; r(); d.width=99; N; r(); d.height=9; N;
 r(); d.format=0; N; r(); h.formats=0; N;
 r(); d.bytes_per_row=400; h.pitch_align=0; Y; r(); d.bytes_per_row=399; h.pitch_align=0; N;
 r(); d.bytes_per_row=500; N; r(); d.bytes_per_row=500; h.pitch_align=0; Y;
 r(); d.bytes=5119; N; r(); d.bytes=6000; Y;
 return 0;}
