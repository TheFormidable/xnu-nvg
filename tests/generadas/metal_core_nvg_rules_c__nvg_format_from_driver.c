// SPDX-FileCopyrightText: 2027 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_format_from_driver (metal/core/nvg_rules.c), escrita por Claude: las capacidades de cada formato son
 * las que responde el driver de la tarjeta en uso, no las medidas en la RTX 5050 */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "metal/core/nvg_rules.c"

static uint32_t asked;
static uint32_t none(void *ctx, uint32_t vk) { (void)ctx; (void)vk; asked++; return 0; }   /* a driver that offers nothing */
static uint32_t table_of(void *ctx, uint32_t vk) {   /* the answer of a driver that agrees with the table */
    (void)ctx; asked++;
    for (size_t i = 0; i < nvg_format_count(); i++) if (nvg_format_at(i)->vk == vk) return nvg_format_at(i)->vk_features;
    return 0; }
static uint32_t no_bc(void *ctx, uint32_t vk) {      /* BC1..BC7 (131..146): a GPU without BC */
    uint32_t v = table_of(ctx, vk); return vk >= 131 && vk <= 146 ? 0 : v; }

int main(void){
  size_t n = nvg_format_count(), with_vk = 0;
  for (size_t i = 0; i < n; i++) with_vk += nvg_format_at(i)->vk != 0;
  char diff[256];
  assert(nvg_format_from_driver(NULL, NULL, diff, sizeof diff) == 0 && !diff[0]);
  asked = 0; assert(nvg_format_from_driver(table_of, NULL, diff, sizeof diff) == 0 && asked == with_vk && !diff[0]);
  assert(nvg_supports_bc() == 1);
  asked = 0; size_t c = nvg_format_from_driver(no_bc, NULL, diff, sizeof diff);
  assert(c > 0 && asked == with_vk && strstr(diff, "BC1_RGBA 0x") && strlen(diff) < sizeof diff);
  assert(nvg_supports_bc() == 0);
  assert(nvg_format_lookup(70)->vk_features != 0);   /* RGBA8Unorm untouched */
  asked = 0;                                          /* every format says 0: nothing offered, diff cut to its buffer */
  char small[16]; c = nvg_format_from_driver(none, NULL, small, sizeof small);
  assert(c > 0 && strlen(small) < sizeof small && nvg_format_lookup(70)->vk_features == 0);
  assert(nvg_format_from_driver(none, NULL, NULL, 0) == 0);   /* the same answer again changes nothing */
  return 0;}
