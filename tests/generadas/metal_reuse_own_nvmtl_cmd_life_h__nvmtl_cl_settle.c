// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_cl_settle (metal/reuse-own/nvmtl_cmd_life.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_cmd_life.h"

int main(void){static nvmtl_cl_state s;nvmtl_cl_tag a={0},b={0};nvmtl_cl_mark m,n;
 nvmtl_cl_begin(&s,&a);nvmtl_cl_death(&s,&m);nvmtl_cl_begin(&s,&b);
 assert(nvmtl_cl_settle(&s,&m,0)==0&&m.resolved==0&&m.seq==0);
 nvmtl_cl_submit(&s,&b);assert(!nvmtl_cl_settle(&s,&m,0));
 nvmtl_cl_submit(&s,&a);assert(nvmtl_cl_settle(&s,&m,0)==1&&m.seq==2&&s.forced==0);
 nvmtl_cl_submit(&s,&b);assert(nvmtl_cl_settle(&s,&m,5000)==1&&m.seq==2&&s.forced==0);
 /* sin abiertos, seq mayor conservada */
 nvmtl_cl_death(&s,&n);n.seq=100;assert(nvmtl_cl_settle(&s,&n,0)==1&&n.seq==100);
 static nvmtl_cl_state f;nvmtl_cl_tag c={0};f.submitted=10;nvmtl_cl_begin(&f,&c);nvmtl_cl_death(&f,&m);f.submitted=20;
 assert(nvmtl_cl_settle(&f,&m,10+NVMTL_CL_PATIENCE-1)==0&&f.forced==0);
 assert(nvmtl_cl_settle(&f,&m,10+NVMTL_CL_PATIENCE)==2&&m.seq==10&&f.forced==1);
 assert(nvmtl_cl_settle(&f,&m,10+NVMTL_CL_PATIENCE+5)==2&&f.forced==1);
 assert(NVMTL_CL_PATIENCE==1024);
 return 0;}
