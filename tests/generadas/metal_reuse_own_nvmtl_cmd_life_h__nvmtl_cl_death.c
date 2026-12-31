// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_cl_death (metal/reuse-own/nvmtl_cmd_life.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_cmd_life.h"

int main(void){static nvmtl_cl_state s;nvmtl_cl_tag a={0},b={0};nvmtl_cl_mark m={9,9,9,9},q;
 s.submitted=5;nvmtl_cl_begin(&s,&a);nvmtl_cl_death(&s,&m);
 assert(m.cohort==0&&m.seq==5&&m.resolved==0&&m.pad==0&&s.n==2&&s.front==0&&s.open[1]==0&&s.merged==0);
 nvmtl_cl_begin(&s,&b);assert(b.cohort==1);
 static nvmtl_cl_state e;e.open[1]=7;nvmtl_cl_death(&e,&q);assert(q.cohort==0&&q.seq==0&&e.n==1&&e.front==1&&e.open[1]==0&&e.merged==0);
 static nvmtl_cl_state f;nvmtl_cl_tag t={0};nvmtl_cl_begin(&f,&t);
 for(int i=0;i<63;i++){nvmtl_cl_death(&f,&q);assert(q.cohort==(uint64_t)i);}
 assert(f.n==64&&f.merged==0);
 nvmtl_cl_tag u={0};nvmtl_cl_begin(&f,&u);assert(u.cohort==63);
 nvmtl_cl_death(&f,&q);assert(q.cohort==63&&f.n==64&&f.merged==1&&f.open[63]==1&&f.open[0]==1);
 nvmtl_cl_death(&f,&q);assert(f.merged==2&&q.cohort==63);
 return 0;}
