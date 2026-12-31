// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvxnu_assigned_lookup (kernel/xnu/include/nvxnu_pcie.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "kernel/xnu/include/nvxnu_pcie.h"

int main(void){
 uint64_t a=7,s=8;
 uint32_t c[]={0x01000010,0,0x100,0,0x10, 0x02000014,0,0x200,0,0x10, 0x02000010,0,0,0,0x10, 0x02000010,0,5,0,0,
   0x02000010,1,2,3,4, 0x03000018,9,0,0,7, 0x0300001c,0,6,8,0};
 assert(!nvxnu_assigned_lookup(NULL,35,0x10,&a,&s));
 assert(!nvxnu_assigned_lookup(c,0,0x10,&a,&s));assert(!nvxnu_assigned_lookup(c,4,0x14,&a,&s));
 assert(!nvxnu_assigned_lookup(c,24,0x10,&a,&s)&&a==7&&s==8);
 assert(nvxnu_assigned_lookup(c,25,0x10,&a,&s)&&a==0x100000002ull&&s==0x300000004ull);
 assert(nvxnu_assigned_lookup(c,10,0x14,&a,&s)&&a==0x200&&s==0x10);
 assert(nvxnu_assigned_lookup(c,35,0x18,&a,&s)&&a==0x900000000ull&&s==7);
 assert(nvxnu_assigned_lookup(c,35,0x1c,&a,&s)&&a==6&&s==0x800000000ull);
 assert(!nvxnu_assigned_lookup(c,35,0x20,&a,&s));
 uint32_t d[]={0x00000010,0,1,0,1};assert(!nvxnu_assigned_lookup(d,5,0x10,&a,&s));
 return 0;}
