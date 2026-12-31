// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_rebar_state (kernel/xnu/include/nvxnu_pcie.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_pcie.h"

int main(void){
 assert(!strcmp(nvxnu_rebar_state(0,1ull<<34),"none"));assert(!strcmp(nvxnu_rebar_state(1,256ull<<20),"off"));
 assert(!strcmp(nvxnu_rebar_state(1,(256ull<<20)+1),"on"));assert(!strcmp(nvxnu_rebar_state(5,0),"off"));assert(!strcmp(nvxnu_rebar_state(1,1ull<<32),"on"));
 return 0;}
