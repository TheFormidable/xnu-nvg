// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de check_spec (native/inproc/nvg_s3_tess.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/inproc/nvg_s3_tess.c"

#include <assert.h>
static struct nvg_s3_tess_spec g(void){struct nvg_s3_tess_spec s;memset(&s,0,sizeof s);s.n_attrs=2;
 s.attr[0].location=0;s.attr[0].size=4;s.attr[0].read=15;s.attr[1].location=31;s.attr[1].size=1;s.attr[1].type=NVG_S3_TWIN_U32;s.attr[1].read=1;
 s.domain=1;s.control_points=3;return s;}
#define T(stmt,w) do{struct nvg_s3_tess_spec s=g();stmt;assert(check_spec(&s)==w);}while(0)
int main(void){assert(!check_spec(NULL));T(,1);
 T(s.n_attrs=0,0);T(s.n_attrs=17,0);T(s.n_attrs=1,1);
 T(s.n_attrs=16;for(int i=0;i<16;i++){s.attr[i].location=(uint8_t)i;s.attr[i].size=1;s.attr[i].read=0;},1);
 T(s.domain=0,0);T(s.domain=2,1);T(s.domain=3,0);T(s.control_points=0,0);T(s.control_points=1,1);T(s.control_points=32,1);T(s.control_points=33,0);
 T(s.spacing=2,1);T(s.spacing=3,0);
 T(s.attr[1].location=32,0);T(s.attr[1].size=0,0);T(s.attr[1].size=5,0);T(s.attr[0].size=1;s.attr[0].read=1,1);
 T(s.attr[1].type=NVG_S3_TWIN_U32+1,0);T(s.attr[1].read=2,0);T(s.attr[0].read=16,0);T(s.attr[0].size=3;s.attr[0].read=8,0);T(s.attr[0].size=3;s.attr[0].read=7,1);
 T(s.attr[1].location=0,0);return 0;}
