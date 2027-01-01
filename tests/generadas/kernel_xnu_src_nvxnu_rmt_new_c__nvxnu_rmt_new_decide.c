// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_rmt_new_decide (kernel/xnu/src/nvxnu_rmt_new.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/src/nvxnu_rmt_new.c"

#include <assert.h>
int main(void){int x;void*p=&x;
 assert(nvxnu_rmt_new_decide(0,p,0,0,1)==NVXNU_RMT_NEW_BAD_ARGUMENT);
 assert(nvxnu_rmt_new_decide(p,0,0,0,1)==NVXNU_RMT_NEW_BAD_ARGUMENT);
 assert(nvxnu_rmt_new_decide(p,p,3,0,1)==NVXNU_RMT_NEW_BAD_ARGUMENT);
 assert(nvxnu_rmt_new_decide(p,p,2,0,1)==NVXNU_RMT_NEW_CREATE_UVM);
 assert(nvxnu_rmt_new_decide(p,p,0,0,0)==NVXNU_RMT_NEW_CREATE);
 assert(nvxnu_rmt_new_decide(p,p,1,0,1)==NVXNU_RMT_NEW_CREATE);
 assert(nvxnu_rmt_new_decide(p,p,1,0,0)==NVXNU_RMT_NEW_NOT_READY);
 assert(nvxnu_rmt_new_decide(p,p,0,1,1)==NVXNU_RMT_NEW_NOT_READY);
 assert(nvxnu_rmt_new_decide(p,p,1,1,1)==NVXNU_RMT_NEW_NOT_READY);
 return 0;}
