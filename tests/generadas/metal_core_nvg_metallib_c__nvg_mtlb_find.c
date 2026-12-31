// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_mtlb_find (metal/core/nvg_metallib.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_metallib.c"

#include <assert.h>
int main(void){struct nvg_mtlb_function fn[3]={{.name="a"},{.name="bb"},{.name="a"}};struct nvg_mtlb m={0,0,3,fn};
 assert(nvg_mtlb_find(&m,"a")==&fn[0]&&nvg_mtlb_find(&m,"bb")==&fn[1]&&!nvg_mtlb_find(&m,"b")&&!nvg_mtlb_find(&m,""));
 m.count=1;assert(!nvg_mtlb_find(&m,"bb"));m.count=0;assert(!nvg_mtlb_find(&m,"a"));
 return 0;}
