// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_bar1_pick_window (kernel/xnu/include/nvxnu_bar1_auto.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_bar1_auto.h"

#define G4 (1ull<<32)
int main(void){
 struct nvxnu_win w={1,2};
 assert(!nvxnu_bar1_pick_window(NULL,0,39,&w)&&w.min==1);
 struct nvxnu_win a[]={{0,G4-1},{G4,G4},{1ull<<40,1ull<<41}};
 assert(!nvxnu_bar1_pick_window(a,3,39,&w)&&w.min==1);
 struct nvxnu_win b[]={{0,G4+99},{2*G4,2*G4+999},{3*G4,3*G4+49}};
 assert(nvxnu_bar1_pick_window(b,3,39,&w)&&w.min==2*G4&&w.max==2*G4+999);
 assert(nvxnu_bar1_pick_window(b,1,39,&w)&&w.min==G4&&w.max==G4+99);
 struct nvxnu_win c[]={{G4,G4+9},{2*G4,2*G4+9}};
 assert(nvxnu_bar1_pick_window(c,2,39,&w)&&w.min==G4);
 struct nvxnu_win d[]={{G4,~0ull}};
 assert(nvxnu_bar1_pick_window(d,1,39,&w)&&w.max==(1ull<<39)-1&&w.min==G4);
 struct nvxnu_win e[]={{5,G4}};
 assert(!nvxnu_bar1_pick_window(e,1,39,&w));
 struct nvxnu_win f[]={{5,G4+1}};
 assert(nvxnu_bar1_pick_window(f,1,39,&w)&&w.min==G4&&w.max==G4+1);
 struct nvxnu_win h[]={{G4,G4+10},{2*G4,2*G4+11}};
 assert(nvxnu_bar1_pick_window(h,2,39,&w)&&w.min==2*G4);
 return 0;}
