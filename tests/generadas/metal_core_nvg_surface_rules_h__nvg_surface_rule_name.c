// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_surface_rule_name (metal/core/nvg_surface_rules.h), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_surface_rules.h"

#include <assert.h>
#include <string.h>
int main(void){
 const char *n[]={"eligible","unsupported plane count","plane index out of range","empty plane geometry","block elements unsupported","row shorter than plane width","row pitch is not 32-byte aligned","plane range exceeds grant or allocation bounds","plane ranges overlap","texture pixel size differs from plane element size","texture size differs from plane geometry"};
 for(int i=0;i<11;i++) assert(!strcmp(nvg_surface_rule_name(i),n[i]));
 assert(!strcmp(nvg_surface_rule_name(11),"unknown surface rule")); assert(!strcmp(nvg_surface_rule_name(-1),"unknown surface rule"));
 return 0;}
