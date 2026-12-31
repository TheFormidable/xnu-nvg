// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_aspm_l1_exit_ns (kernel/xnu/include/nvxnu_pcie.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_pcie.h"

int main(void){
 unsigned t[]={1000,2000,4000,8000,16000,32000,64000,1000000};
 for(unsigned i=0;i<32;i++)assert(nvxnu_aspm_l1_exit_ns(i)==t[i%8]);
 return 0;}
