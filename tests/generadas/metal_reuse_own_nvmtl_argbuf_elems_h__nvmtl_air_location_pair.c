// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_air_location_pair (metal/reuse-own/nvmtl_argbuf_elems.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_argbuf_elems.h"

int main(void){long i=-7,c=-7;
 assert(!nvmtl_air_location_pair(0,&i,&c));assert(!nvmtl_air_location_pair("!5 = !{}",&i,&c));assert(i==-7&&c==-7);
 assert(nvmtl_air_location_pair("x, !\"air.location_index\", i32 3, i32 8, !\"air.read\"}",&i,&c)==1&&i==3&&c==8);
 assert(nvmtl_air_location_pair("!\"air.location_index\", i32 12}",&i,&c)==1&&i==12&&c==1);
 assert(nvmtl_air_location_pair("!\"air.location_index\", i32 010, i32 020",&i,&c)==1&&i==10&&c==20);
 assert(nvmtl_air_location_pair("!\"air.location_index\", i32 4, !\"x\"",&i,&c)==1&&i==4&&c==1);
 return 0;}
