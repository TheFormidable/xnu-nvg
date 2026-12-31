// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvga_selstat_rc (kernel/accel/kext/nvga_selstat.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/accel/kext/nvga_selstat.h"

int main(void){
 struct nvga_selstat_rec r; memset(&r,0,sizeof r);
 nvga_selstat_rc(&r,5); assert(r.rc_code[0]==5&&r.rc_n[0]==1&&!r.rc_code[1]);
 nvga_selstat_rc(&r,5); assert(r.rc_n[0]==2&&!r.rc_code[1]);
 nvga_selstat_rc(&r,6); nvga_selstat_rc(&r,7); nvga_selstat_rc(&r,8);
 assert(r.rc_code[1]==6&&r.rc_code[3]==8&&r.rc_n[3]==1&&!r.rc_other);
 nvga_selstat_rc(&r,9); nvga_selstat_rc(&r,10); assert(r.rc_other==2);
 nvga_selstat_rc(&r,8); assert(r.rc_n[3]==2&&r.rc_other==2);
 return 0;}
