// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_cl_end_ (metal/reuse-own/nvmtl_cmd_life.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_cmd_life.h"

#include <assert.h>
#include <string.h>
int main(void){
 nvmtl_cl_state s; memset(&s,0,sizeof s); nvmtl_cl_tag t={0,0,0};
 assert(nvmtl_cl_end_(&s,&t)==0); assert(s.strays==0);
 nvmtl_cl_begin(&s,&t); assert(t.open==1 && s.open[0]==1);
 assert(nvmtl_cl_end_(&s,&t)==1); assert(t.open==0 && s.open[0]==0 && s.strays==0);
 assert(nvmtl_cl_end_(&s,&t)==0); assert(s.strays==0);
 /* trim on end */
 nvmtl_cl_tag a,b; nvmtl_cl_mark m; nvmtl_cl_begin(&s,&a); nvmtl_cl_death(&s,&m); nvmtl_cl_begin(&s,&b);
 assert(s.n==2 && s.front==0);
 assert(nvmtl_cl_end_(&s,&a)==1); assert(s.front==1 && s.n==1);
 /* cohort below front */
 nvmtl_cl_tag x={0,1,0}; assert(nvmtl_cl_end_(&s,&x)==1); assert(s.strays==1 && x.open==0); assert(s.open[1]==1);
 /* cohort past the last kept */
 nvmtl_cl_tag y={2,1,0}; s.open[2]=3; assert(nvmtl_cl_end_(&s,&y)==1); assert(s.strays==2 && s.open[2]==3);
 nvmtl_cl_tag y2={s.front+s.n,1,0}; assert(nvmtl_cl_end_(&s,&y2)==1); assert(s.strays==3);
 /* aliasing cohort */
 nvmtl_cl_tag z={1+NVMTL_CL_COHORTS,1,0}; assert(nvmtl_cl_end_(&s,&z)==1); assert(s.strays==4 && s.open[1]==1);
 /* kept cohort with zero open */
 assert(nvmtl_cl_end_(&s,&b)==1); assert(s.open[1]==0 && s.strays==4);
 nvmtl_cl_tag w={1,1,0}; assert(nvmtl_cl_end_(&s,&w)==1); assert(s.strays==5 && s.open[1]==0);
 return 0;}
