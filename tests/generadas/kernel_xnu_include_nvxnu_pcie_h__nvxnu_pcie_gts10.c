// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_pcie_gts10 (kernel/xnu/include/nvxnu_pcie.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_pcie.h"

int main(void){
 unsigned t[]={0,25,50,80,160,320,640};for(unsigned i=0;i<7;i++)assert(nvxnu_pcie_gts10(i)==t[i]);
 assert(nvxnu_pcie_gts10(7)==0);assert(nvxnu_pcie_gts10(100)==0);assert(nvxnu_pcie_gts10(~0u)==0);
 return 0;}
