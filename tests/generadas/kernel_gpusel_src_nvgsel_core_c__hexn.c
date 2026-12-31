// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de hexn (kernel/gpusel/src/nvgsel_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/gpusel/src/nvgsel_core.c"

static void t(const char *s,unsigned maxd,int r,unsigned v,int used){ const char *p=s; unsigned o=999; assert(hexn(&p,maxd,&o)==r); assert(o==v); assert(p-s==used); }
int main(void){ t("1a:",2,0,26,2); t("ff",2,0,255,2); t("123",2,0,18,2); t("7",2,0,7,1); t("0",1,0,0,1); t("",2,-1,0,0); t(":1",2,-1,0,0); t("5",0,-1,0,0); t("ABCD",4,0,0xabcd,4); t("10g",4,0,16,2); }
