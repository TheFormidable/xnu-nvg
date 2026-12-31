// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_present_record_note (metal/core/nvg_present_records.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_present_records.h"

#include <assert.h>
int main(void){struct nvg_present_record r={0};
 nvg_present_record_note(&r,0,1);assert(r.count==0);
 nvg_present_record_note(&r,5,1);assert(r.count==1&&r.surface[0]==5&&r.plane_mask[0]==2);
 nvg_present_record_note(&r,5,3);nvg_present_record_note(&r,5,3);assert(r.count==1&&r.plane_mask[0]==10);
 nvg_present_record_note(&r,6,33);assert(r.count==2&&r.plane_mask[1]==2);
 nvg_present_record_note(&r,6,31);assert(r.plane_mask[1]==(2u|1u<<31)&&r.plane_mask[0]==10);
 for(uint32_t i=2;i<16;i++)nvg_present_record_note(&r,100+i,0);
 assert(r.count==16&&!r.overflow&&r.surface[15]==115&&r.plane_mask[15]==1);
 nvg_present_record_note(&r,115,2);assert(!r.overflow&&r.plane_mask[15]==5);
 nvg_present_record_note(&r,999,0);assert(r.overflow==1&&r.count==16&&r.surface[15]==115);
 return 0;}
