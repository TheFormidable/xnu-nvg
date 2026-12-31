// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_pa_test_layout (metal/reuse-own/nvmtl_plane_alias.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_plane_alias.h"

#include <assert.h>
#include <string.h>
int main(void){
 nvmtl_pa_surface s; memset(&s,0xee,sizeof s); nvmtl_pa_test_layout(&s);
 assert(s.planes==2);
 assert(s.p[0].off==256&&s.p[0].row==128&&s.p[0].w==128&&s.p[0].h==64&&s.p[0].bpe==1&&s.p[0].ew==1&&s.p[0].eh==1);
 assert(s.p[1].off==256+8192+96&&s.p[1].row==128&&s.p[1].w==64&&s.p[1].h==32&&s.p[1].bpe==2&&s.p[1].ew==1&&s.p[1].eh==1);
 assert(s.alloc==256+8192+96+4096+256);
 return 0;}
