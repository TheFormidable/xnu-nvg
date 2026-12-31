// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgfb_dt_twins_native (kernel/nvgfb/include/nvgfb_dtrot.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/nvgfb/include/nvgfb_dtrot.h"

int main(void){
 struct nvgfb_dt_totals n={1000,1920,1080,2200,1125};
 struct nvgfb_dtrot_req b={.pixel_clock=1000,.h_active=1920,.v_active=1080},r=b;
 assert(nvgfb_dt_twins_native(&r,2200,1125,&n)==1);
 r.scaler_flags=1;assert(nvgfb_dt_twins_native(&r,2200,1125,&n)==1);
 r.scaler_flags=0x10;assert(!nvgfb_dt_twins_native(&r,2200,1125,&n));
 r=b;r.h_scaled=1920;r.v_scaled=1080;assert(nvgfb_dt_twins_native(&r,2200,1125,&n));
 r.h_scaled=1921;assert(!nvgfb_dt_twins_native(&r,2200,1125,&n));
 r.h_scaled=1920;r.v_scaled=1;assert(!nvgfb_dt_twins_native(&r,2200,1125,&n));
 r=b;r.h_scaled=5;assert(!nvgfb_dt_twins_native(&r,2200,1125,&n));
 r=b;r.v_scaled=5;assert(!nvgfb_dt_twins_native(&r,2200,1125,&n));
 r=b;r.h_active=1;assert(!nvgfb_dt_twins_native(&r,2200,1125,&n));
 r=b;r.v_active=1;assert(!nvgfb_dt_twins_native(&r,2200,1125,&n));
 r=b;r.pixel_clock=999;assert(!nvgfb_dt_twins_native(&r,2200,1125,&n));
 assert(!nvgfb_dt_twins_native(&b,2201,1125,&n));assert(!nvgfb_dt_twins_native(&b,2200,1126,&n));
 return 0;}
