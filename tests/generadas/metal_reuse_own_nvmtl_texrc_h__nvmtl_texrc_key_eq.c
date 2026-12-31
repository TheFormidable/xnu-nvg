// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvmtl_texrc_key_eq (metal/reuse-own/nvmtl_texrc.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/reuse-own/nvmtl_texrc.h"

int main(void){ nvmtl_texrc_key a={1,2,3,4,5,6,7,8,9},b=a; assert(nvmtl_texrc_key_eq(&a,&b)==1);
 for(int i=0;i<9;i++){ b=a; ((uint32_t*)&b)[i]++; assert(nvmtl_texrc_key_eq(&a,&b)==0); b=a; ((uint32_t*)&b)[i]--; assert(!nvmtl_texrc_key_eq(&a,&b)); } return 0; }
