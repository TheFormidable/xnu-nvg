// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_bar_addr_max (kernel/xnu/include/nvxnu_bar1_auto.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_bar1_auto.h"

int main(void){
 uint64_t io=(0xffffffffull<<12)-1;
 assert(nvxnu_bar_addr_max(0)==(1ull<<39)-1);assert(nvxnu_bar_addr_max(36)==(1ull<<36)-1);assert(nvxnu_bar_addr_max(1)==1);
 assert(nvxnu_bar_addr_max(43)==(1ull<<43)-1);assert(nvxnu_bar_addr_max(44)==io);assert(nvxnu_bar_addr_max(52)==io);
 assert(nvxnu_bar_addr_max(63)==io);assert(nvxnu_bar_addr_max(64)==io);assert(nvxnu_bar_addr_max(200)==io);
 return 0;}
