// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_cl_submit (metal/reuse-own/nvmtl_cmd_life.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_cmd_life.h"

int main(void){static nvmtl_cl_state s;nvmtl_cl_tag a={0},b={0},z={0};
 nvmtl_cl_begin(&s,&a);nvmtl_cl_begin(&s,&b);
 assert(nvmtl_cl_submit(&s,&a)==1&&s.own==1&&s.uncounted==0&&!a.open&&s.open[0]==1&&s.submitted==1);
 assert(nvmtl_cl_submit(&s,&a)==2&&s.own==1&&s.uncounted==1&&s.open[0]==1);
 assert(nvmtl_cl_submit(&s,&z)==3&&s.uncounted==2&&s.submitted==3);
 assert(nvmtl_cl_submit(&s,&b)==4&&s.own==2&&nvmtl_cl_open(&s)==0&&s.rode==0&&s.dropped==0);
 return 0;}
