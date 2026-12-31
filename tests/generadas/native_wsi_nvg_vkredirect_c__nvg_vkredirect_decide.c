// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_vkredirect_decide (native/wsi/nvg_vkredirect.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/wsi/nvg_vkredirect.c"

int main(void){
    const char *m="libMoltenVK.dylib";
    for(int k=0;k<32;k++){struct nvg_vkredirect_env e={k&1,(k>>1)&1,(k>>2)&1,(k>>3)&1,(k>>4)&1};
      int w=e.off?NVG_VKREDIRECT_OFF:e.excluded?NVG_VKREDIRECT_EXCLUDED:(e.have_loader&&e.have_manifest&&e.have_facade)?NVG_VKREDIRECT_LOADER:NVG_VKREDIRECT_MISSING;
      assert(nvg_vkredirect_decide(&e,m)==w);assert(nvg_vkredirect_decide(&e,"libz.dylib")==NVG_VKREDIRECT_PASS);}
    return 0;}
