// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_perf_pick_sensor (kernel/accel/kext/nvga_fam_perf_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_fam_perf_core.c"

static struct nvga_perf_therm_info I; static struct nvga_perf_insn in(uint32_t a,uint32_t b){struct nvga_perf_insn x={1,0,a,b};return x;}
static void rs(void){memset(&I,0,sizeof I); I.sensors=in(2,0); I.targets=in(2,0); I.sensor_target[0]=in(0,0); I.sensor_target[1]=in(1,1); I.target_type[0]=in(0,4); I.target_type[1]=in(1,NVGA_PERF_THERM_TARGET_GPU);}
static uint32_t s; static uint32_t go(void){s=99; return nvga_perf_pick_sensor(&I,&s);}
int main(void){ rs(); assert(go()==NVGA_PERF_OK && s==1);
 rs(); I.status=1; assert(go()==NVGA_PERF_RM && s==99);
 rs(); I.sensors.executed=0; assert(go()==NVGA_PERF_NOT_RUN); rs(); I.targets.result=1; assert(go()==NVGA_PERF_NOT_RUN);
 rs(); I.sensors.a=1; assert(go()==NVGA_PERF_NO_SENSOR && s==99);
 rs(); I.targets.a=1; assert(go()==NVGA_PERF_NO_SENSOR);
 rs(); I.sensor_target[1].a=0; assert(go()==NVGA_PERF_NO_SENSOR);
 rs(); I.sensor_target[1].executed=0; assert(go()==NVGA_PERF_NO_SENSOR);
 rs(); I.target_type[1].a=0; assert(go()==NVGA_PERF_NO_SENSOR);
 rs(); I.target_type[1].executed=0; assert(go()==NVGA_PERF_NO_SENSOR);
 /* limites de 8 */
 rs(); I.sensors.a=100; I.targets.a=100; I.sensor_target[1].b=8; assert(go()==NVGA_PERF_NO_SENSOR);
 rs(); I.sensors.a=100; I.targets.a=100; I.sensor_target[1].b=0; I.sensor_target[7]=in(7,7); I.target_type[7]=in(7,1); assert(go()==0 && s==7);
 rs(); I.sensors.a=8; I.target_type[1].b=4; I.target_type[0].b=1; assert(go()==0 && s==0); return 0;}
