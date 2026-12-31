// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_pres_set_armed (kernel/accel/kext/nvga_present_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_present_core.c"

#include <string.h>
int main(void){ struct nvga_pres_arming s={0};
 assert(nvga_pres_set_armed(&s,0,3,"x")==0 && !s.pid && !s.disarms);
 assert(nvga_pres_set_armed(&s,5,3,"abc")==1 && s.armed==1 && s.pid==3 && !strcmp(s.by,"abc") && s.arms==1 && !s.disarms);
 assert(nvga_pres_set_armed(&s,1,4,"z")==0 && s.pid==3 && s.arms==1);
 assert(nvga_pres_set_armed(&s,0,-1,0)==1 && !s.armed && s.pid==-1 && !s.by[0] && s.disarms==1 && s.arms==1);
 char ln[80]; memset(ln,'q',79); ln[79]=0; s.arms=0;
 assert(nvga_pres_set_armed(&s,1,1,ln)==1 && strlen(s.by)==31 && s.arms==1 && s.disarms==1); return 0;}
