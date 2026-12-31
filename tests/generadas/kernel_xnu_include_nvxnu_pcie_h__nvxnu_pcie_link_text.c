// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_pcie_link_text (kernel/xnu/include/nvxnu_pcie.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_pcie.h"

int main(void){
 char b[128];struct nvxnu_pcie_link l={4,16,1,4};
 nvxnu_pcie_link_text(b,sizeof b,&l);assert(!strcmp(b,"x4 2.5 GT/s (card supports x16 16.0 GT/s) - below capability"));
 struct nvxnu_pcie_link m={5,8,5,8};nvxnu_pcie_link_text(b,sizeof b,&m);assert(!strcmp(b,"x8 32.0 GT/s (card supports x8 32.0 GT/s)"));
 nvxnu_pcie_link_text(b,4,&m);assert(!strcmp(b,"x8 "));
 return 0;}
