// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_format_lookup (metal/core/nvg_rules.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_rules.c"

int main(void){
  size_t n=nvg_format_count(); assert(n>10);
  for(size_t i=0;i<n;i++){const struct nvg_format*f=nvg_format_at(i); assert(nvg_format_lookup(f->mtl)==f);}
  assert(!nvg_format_lookup(0)); assert(!nvg_format_lookup(2)); assert(!nvg_format_lookup(19)); assert(!nvg_format_lookup(100000)); assert(!nvg_format_lookup(0xffffffffu));
  return 0;}
