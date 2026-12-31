// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_mm_pool_target (metal/core/nvg_memmgr.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_memmgr.h"

#include <assert.h>
#define P nvg_mm_pool_target
int main(void){
 assert(P(0,100,64)==2&&P(1000,0,64)==2&&P(512,0,64)==2&&P(511,0,64)==1&&P(256,0,64)==1&&P(255,0,64)==0);
 assert(P(1000,1000,64)==0&&P(1000,2000,64)==0&&P(1000,488,64)==2&&P(1000,489,64)==1);
 return 0;}
