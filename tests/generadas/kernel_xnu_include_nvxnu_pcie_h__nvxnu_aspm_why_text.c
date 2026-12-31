// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_aspm_why_text (kernel/xnu/include/nvxnu_pcie.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_pcie.h"

int main(void){
 const char*k[]={"may be enabled","no PCIe capability","card does not support","upstream port does not","exit latency","already on"};
 for(int i=0;i<6;i++)assert(strstr(nvxnu_aspm_why_text((enum nvxnu_aspm_why)i),k[i]));
 assert(!strcmp(nvxnu_aspm_why_text((enum nvxnu_aspm_why)6),"?"));
 return 0;}
