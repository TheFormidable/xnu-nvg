// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_pcie_link_decode (kernel/xnu/include/nvxnu_pcie.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_pcie.h"

int main(void){
 struct nvxnu_pcie_link l;
 nvxnu_pcie_link_decode(0xfffffc00u|(0x21<<4)|5,0xfffffc00u|(0x12<<4)|3,&l);
 assert(l.max_speed==5&&l.max_width==0x21&&l.cur_speed==3&&l.cur_width==0x12);
 nvxnu_pcie_link_decode(0x3ff,0,&l);assert(l.max_speed==15&&l.max_width==63&&!l.cur_speed&&!l.cur_width);
 nvxnu_pcie_link_decode(0,0xffffffffu,&l);assert(l.cur_speed==15&&l.cur_width==63&&!l.max_speed&&!l.max_width);
 return 0;}
