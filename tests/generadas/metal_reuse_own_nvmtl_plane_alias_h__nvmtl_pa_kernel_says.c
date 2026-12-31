// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_pa_kernel_says (metal/reuse-own/nvmtl_plane_alias.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_plane_alias.h"

#include <assert.h>
#include <string.h>
int main(void){
 assert(nvmtl_pa_kernel_says(1,1)==NULL);
 const char *a=nvmtl_pa_kernel_says(0,1),*b=nvmtl_pa_kernel_says(1,0),*c=nvmtl_pa_kernel_says(0,0),*d=nvmtl_pa_kernel_says(2,1),*e=nvmtl_pa_kernel_says(1,2),*f=nvmtl_pa_kernel_says(-1,1);
 assert(a&&strstr(a,"offers no plane grants")); assert(c&&!strcmp(a,c)); assert(d&&!strcmp(a,d)); assert(f&&!strcmp(a,f));
 assert(b&&strstr(b,"unlocked_wait is not 1")); assert(e&&!strcmp(b,e));
 return 0;}
