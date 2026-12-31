// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_convert_sparse_tile_regions (metal/core/nvg_sparse.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_sparse.c"

int main(void){
 struct nvg_size ts={100,10,4};struct nvg_region t[2]={{{1,2,3},{4,5,6}},{{7,8,9},{2,3,5}}},p[3]={0};p[2].origin.x=77;
 nvg_convert_sparse_tile_regions(t,p,ts,2);
 assert(p[0].origin.x==100&&p[0].origin.y==20&&p[0].origin.z==12&&p[0].size.width==400&&p[0].size.height==50&&p[0].size.depth==24);
 assert(p[1].origin.x==700&&p[1].origin.y==80&&p[1].origin.z==36&&p[1].size.width==200&&p[1].size.height==30&&p[1].size.depth==20);
 assert(p[2].origin.x==77);
 return 0;}
