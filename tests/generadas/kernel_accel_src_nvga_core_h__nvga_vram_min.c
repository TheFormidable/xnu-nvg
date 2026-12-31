// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_vram_min (kernel/accel/src/nvga_core.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/src/nvga_core.h"

#include <assert.h>
int main(void){
 assert(nvga_vram_min(7680,1080)==8847360); assert(nvga_vram_min(1,1)==65536);
 assert(nvga_vram_min(512,128)==65536); assert(nvga_vram_min(513,128)==131072);
 assert(nvga_vram_min(512,129)==131072);
 assert(nvga_vram_min(0,10)==UINT64_MAX); assert(nvga_vram_min(10,0)==UINT64_MAX);
 assert(nvga_vram_min(0xffffffffu,0xffffffffu)==UINT64_MAX);
 uint64_t v=nvga_vram_min(0xffffffffu,0xffffff80u); assert(v==((uint64_t)0xffffff80u<<32));
}
