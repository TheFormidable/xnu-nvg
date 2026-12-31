// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_pres_set_rgb10a2 (kernel/accel/kext/nvga_present_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_present_core.c"

int main(void){
 assert(nvga_pres_set_rgb10a2(0x77)==NVGA_ST_OK && nvga_pres_rgb10a2()==0x77);
 uint32_t bad[4]={NVGA_FOURCC_BGRA,NVGA_FOURCC_RGBA,NVGA_FOURCC_RGHA,NVGA_FOURCC_L10R};
 for(int i=0;i<4;i++) assert(nvga_pres_set_rgb10a2(bad[i])==NVGA_ST_INVALID && nvga_pres_rgb10a2()==0x77);
 assert(nvga_pres_set_rgb10a2(0)==NVGA_ST_OK && nvga_pres_rgb10a2()==0); return 0;}
