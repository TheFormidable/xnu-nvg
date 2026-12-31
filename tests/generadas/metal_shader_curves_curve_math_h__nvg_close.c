// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_close (metal/shader/curves/curve_math.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/shader/curves/curve_math.h"

static int t(float miss,float pt){ nvg_best h={1,5,9,0}; nvg_pass p={miss,pt,0.5f}; nvg_close(&h,&p); assert(p.miss==2.0f);
 if(h.hit){ assert(h.hit==1&&h.hi==pt&&h.u==0.5f&&h.lo==1); return 1; } assert(h.hi==5&&h.u==9); return 0; }
int main(void){ assert(t(0,3)); assert(t(1.0f,3)); assert(!t(1.001f,3)); assert(!t(2,3)); assert(!t(0,1)); assert(!t(0,0.5f)); assert(!t(0,5)); assert(!t(0,6)); assert(t(0.5f,1.01f)); assert(t(0.5f,4.99f)); return 0; }
