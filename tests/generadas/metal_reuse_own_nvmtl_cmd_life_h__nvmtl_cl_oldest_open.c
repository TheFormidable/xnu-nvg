// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_cl_oldest_open (metal/reuse-own/nvmtl_cmd_life.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_cmd_life.h"

#include <assert.h>
#include <string.h>
int main(void){
 nvmtl_cl_state s; memset(&s,0,sizeof s);
 assert(nvmtl_cl_oldest_open(&s)==1);
 s.front=5; assert(nvmtl_cl_oldest_open(&s)==6);
 s.open[5]=2; assert(nvmtl_cl_oldest_open(&s)==6); /* n==0: open ignored */
 s.n=3; assert(nvmtl_cl_oldest_open(&s)==5);
 s.open[5]=0; assert(nvmtl_cl_oldest_open(&s)==8);
 s.n=1; assert(nvmtl_cl_oldest_open(&s)==6);
 s.front=NVMTL_CL_COHORTS+2; s.open[2]=1; assert(nvmtl_cl_oldest_open(&s)==NVMTL_CL_COHORTS+2);
 return 0;}
