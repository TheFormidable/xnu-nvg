// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_vkredirect_is_moltenvk (native/wsi/nvg_vkredirect.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/wsi/nvg_vkredirect.c"

#define I nvg_vkredirect_is_moltenvk
int main(void){
    assert(!I(0));assert(!I(""));assert(I("libMoltenVK.dylib"));assert(I("/a/libMoltenVK.dylib"));assert(!I("/a/libother.dylib"));
    assert(!I("MoltenVK"));assert(!I("/MoltenVK"));assert(!I("/x/MoltenVK"));
    assert(I("MoltenVK.framework/MoltenVK"));assert(I("/a/MoltenVK.framework/MoltenVK"));
    assert(I("/a/MoltenVK.framework/Versions/A/MoltenVK"));assert(I("MoltenVK.framework/Versions/Current/MoltenVK"));
    assert(!I("/a/XMoltenVK.framework/MoltenVK"));assert(!I("XMoltenVK.framework/MoltenVK"));assert(!I("/a/MoltenVK.framework/Versions/B/MoltenVK"));
    assert(!I("/a/MoltenVK.framework/Other"));
    return 0;}
