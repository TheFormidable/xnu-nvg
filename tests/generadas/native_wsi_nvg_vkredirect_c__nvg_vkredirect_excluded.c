// SPDX-FileCopyrightText: 2026 TheFormidable
// SPDX-License-Identifier: GPL-3.0-only
/* Prueba de nvg_vkredirect_excluded (native/wsi/nvg_vkredirect.c), escrita por Claude */
#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "native/wsi/nvg_vkredirect.c"

#define E nvg_vkredirect_excluded
int main(void){
    assert(!E(0,"a"));assert(!E("a",0));assert(!E("a",""));assert(!E("","a"));
    assert(E("java","java"));assert(E("a\njava\n","java"));assert(E("x\ny\njava","java"));
    assert(E("  java \t\r\n","java"));assert(E("\tjava","java"));
    assert(!E("javaw\n","java"));assert(!E("jav\n","java"));assert(!E("#java\n","java"));assert(!E("#x","#x"));assert(!E("\n\n","java"));
    assert(!E("   \n","java"));assert(E("\n\njava","java"));assert(E("my app\n","my app"));
    return 0;}
