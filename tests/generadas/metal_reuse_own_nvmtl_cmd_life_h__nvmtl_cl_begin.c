// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_cl_begin (metal/reuse-own/nvmtl_cmd_life.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_cmd_life.h"

int main(void){static nvmtl_cl_state s;nvmtl_cl_tag a={9,0,9},b={9,0,9};
 assert(nvmtl_cl_begin(&s,&a)==1&&a.open==1&&a.pad==0&&a.cohort==0&&s.open[0]==1&&s.begun==1&&s.n==1);
 assert(nvmtl_cl_begin(&s,&b)==2&&b.cohort==0&&s.open[0]==2&&nvmtl_cl_open(&s)==2);
 static nvmtl_cl_state r;r.front=66;r.open[2]=5;assert(nvmtl_cl_begin(&r,&a)==1&&a.cohort==66&&r.open[2]==1);
 r.n=3;r.open[4]=0;nvmtl_cl_begin(&r,&b);assert(b.cohort==68&&r.open[4]==1&&b.open==1);
 return 0;}
