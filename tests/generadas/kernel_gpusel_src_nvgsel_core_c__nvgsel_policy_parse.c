// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvgsel_policy_parse (kernel/gpusel/src/nvgsel_core.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/gpusel/src/nvgsel_core.c"

static void ok(const char*s,unsigned pci,int pi){struct nvgsel_policy p={1234,7};assert(nvgsel_policy_parse(s,&p)==0);assert(p.forced_pci==pci);assert(p.prefer_integrated==pi);}
static void bad(const char*s){struct nvgsel_policy p={1234,7};assert(nvgsel_policy_parse(s,&p)==-1);assert(p.forced_pci==NVGSEL_NO_FORCE);assert(p.prefer_integrated==0);}
int main(void){
 assert(nvgsel_policy_parse("auto",NULL)==-1);
 ok(NULL,NVGSEL_NO_FORCE,0);ok("",NVGSEL_NO_FORCE,0);ok("auto",NVGSEL_NO_FORCE,0);ok("discrete",NVGSEL_NO_FORCE,0);
 ok("integrated",NVGSEL_NO_FORCE,1);
 ok("01:00.0",0x100,0);ok("pci=01:00.0",0x100,0);ok("ff:1f.7",0xffff,0);ok("Ab:02.3",(0xab<<8)|(2<<3)|3,0);ok("1:2.1",(1<<8)|(2<<3)|1,0);
 bad("x");bad(":00.0");bad("01-00.0");bad("01:.0");bad("01:00:0");bad("01:00.");bad("01:00.0x");bad("01:20.0");bad("01:00.8");bad("001:00.0");bad("pci=");bad("01:000.0");bad("01:00.00");
 return 0;}
